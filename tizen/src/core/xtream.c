#include "core/applog.h"
#include "core/xtream.h"
#include "core/xcstatus.h"
#include "core/addons.h"
#include "core/json.h"
#include "core/hproxy.h"
#include "core/logseal.h"
#include "core/net.h"
#include "core/store.h"
#include <ctype.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

static XcCatalog catalog;
static int loaded;
static const char *error;
static void clear_schedules(void);

/* Device-only credentials. Keep these out of synced preferences, exports and channel IDs. */
static const char *account_path(void) {
  static char file[1200];
  snprintf(file, sizeof file, "%s/xtream.json", store_data_dir());
  return file;
}

const XcAccount *xc_account(void) {
  XcAccount *a = &catalog.account;
  if (!loaded) {
    loaded = 1;
    cJSON *j = store_read_json(account_path(), NULL);
    snprintf(a->host, sizeof a->host, "%s", js_str(j, "server", ""));
    snprintf(a->user, sizeof a->user, "%s", js_str(j, "username", ""));
    snprintf(a->pass, sizeof a->pass, "%s", js_str(j, "password", ""));
    snprintf(a->label, sizeof a->label, "%s", js_str(j, "name", "IPTV"));
    a->uk_gr_only = js_bool(j, "uk_gr_only", 0);
    cJSON_Delete(j);
  }
  return a;
}

int xc_configured(void) { return xc_account()->host[0] != 0; }
const XcCatalog *xc_catalog(void) { return &catalog; }
const char *xc_error(void) { return error; }

static int save(const XcAccount *a) {
  char tmp[1250];
  snprintf(tmp, sizeof tmp, "%s.XXXXXX", account_path());
  int fd = mkstemp(tmp);
  if (fd < 0) return 0;
  cJSON *j = cJSON_CreateObject();
  int ok = j && cJSON_AddStringToObject(j, "server", a->host)
             && cJSON_AddStringToObject(j, "username", a->user)
             && cJSON_AddStringToObject(j, "password", a->pass)
             && cJSON_AddStringToObject(j, "name", a->label)
             && cJSON_AddBoolToObject(j, "uk_gr_only", a->uk_gr_only);
  char *s = ok ? cJSON_PrintUnformatted(j) : NULL;
  cJSON_Delete(j);
  ok = s && write(fd, s, strlen(s)) == (ssize_t)strlen(s);
  free(s);
  if (close(fd) || !ok || rename(tmp, account_path())) { unlink(tmp); return 0; }
  return 1;
}

/* Device provisioning on webOS. Opt in only for a pre-existing account that
   predates the Channels selector. A saved choice always takes precedence. */
void xc_initial_guide(const char *launch) {
  if (!launch || !strstr(launch, "guideCountries")) return;
  cJSON *args = cJSON_Parse(launch);
  const cJSON *params = js_obj(args, "parameters");
  int limited = !strcmp(js_str(params ? params : args, "guideCountries", ""), "uk-gr");
  cJSON_Delete(args);
  if (!limited) return;
  cJSON *previous = store_read_json(account_path(), NULL);
  int legacy = previous && !cJSON_GetObjectItemCaseSensitive(previous, "uk_gr_only");
  cJSON_Delete(previous);
  if (!legacy || !xc_configured() || !catalog.account.pass[0] || !catalog.account.user[0]) return;
  XcAccount next = catalog.account;
  next.uk_gr_only = 1;
  if (save(&next)) {
    catalog.account = next;
    fprintf(stderr, "[guide] Channels set to UK + Greece on this TV\n");
  }
}

static void release(XcCatalog *c) {
  for (int i = 0; i < c->count; ++i) free(c->channels[i].logo);
  free(c->channels);
  free(c->groups);
  free(c->aliases);
  memset(c, 0, sizeof *c);
}

static void api_url(const XcAccount *a, const char *action, char url[SB_URL_MAX]) {
  char user[392], pass[392];
  addon_urlenc(a->user, user, sizeof user);
  addon_urlenc(a->pass, pass, sizeof pass);
  snprintf(url, SB_URL_MAX, "%s/player_api.php?username=%s&password=%s%s", a->host, user, pass, action);
}

unsigned xc_check_account(NetCb cb, void *ud) {
  if (!xc_configured()) return 0;
  char url[SB_URL_MAX];
  api_url(&catalog.account, "", url);
  return net_get_timeout(url, 3500, cb, ud);
}

static unsigned char *request(const XcAccount *a, const char *action, size_t *len) {
  char url[SB_URL_MAX];
  api_url(a, action, url);
  int status;
  unsigned char *body = net_fetch_sync(url, len, &status, 60000);
  op_status(1, status);
  return body;
}

static cJSON *read_json(const XcAccount *a, const char *action) {
  size_t len;
  unsigned char *data = request(a, action, &len);
  cJSON *j = data ? cJSON_ParseWithLength((char *)data, len) : NULL;
  free(data);
  return j;
}

static int number(const cJSON *j, const char *name) {
  double n = js_numstr(j, name, 0);
  return n > 0 && n <= 2147483647 ? (int)n : 0;
}

/* Match the provider's country tag, never a station name in another market. */
static int country_tag(const char *name, const char **after) {
  while (*name && strchr(" [|(", *name)) ++name;
  const char *tags[] = { "UK", "GB", "GBR", "United Kingdom", "GR", "GRC", "Greece", "Greek", "ΕΛΛΑΔΑ" };
  for (size_t i = 0; i < sizeof tags / sizeof *tags; ++i) {
    size_t n = strlen(tags[i]);
    if (!strncasecmp(name, tags[i], n) && (!name[n] || strchr("| :/-])", name[n]))) {
      if (after) *after = name + n;
      return i < 4 ? 1 : 2;
    }
  }
  return 0;
}

static int region(const char *name) { return country_tag(name, NULL); }

/* Greek children's services may also be filed under the broadcaster's film package. */
static int kids_label(const char *s) {
  return strcasestr(s, "kids") || strcasestr(s, "children") || strcasestr(s, "cartoon") ||
         strstr(s, "ΠΑΙΔΙΚ") || strstr(s, "Παιδικ") || strstr(s, "παιδικ");
}

static void groups(XcCatalog *c) {
  cJSON *list = read_json(&c->account, "&action=get_live_categories");
  int n = cJSON_GetArraySize(list);
  if (n > 0 && n <= 10000) c->groups = calloc(n, sizeof *c->groups);
  const cJSON *obj;
  if (c->groups) cJSON_ArrayForEach(obj, list) {
    int id = number(obj, "category_id");
    const char *name = js_str(obj, "category_name", "");
    if (!id || (c->account.uk_gr_only && !region(name))) continue;
    XcCategory *g = &c->groups[c->group_count++];
    g->id = id;
    g->region = region(name);
    snprintf(g->name, sizeof g->name, "%s", name);
  }
  cJSON_Delete(list);
}

/* Rank only explicitly labelled HD feeds. Keep programme variants (+1,
   regions, languages, alternate broadcasts) in the station identity. */
typedef struct { char key[96]; int region, row, quality; } Station;

static int quality(const char *s) {
  if (!strcmp(s, "fhd") || !strcmp(s, "fullhd") || !strcmp(s, "1080p") || !strcmp(s, "1080i") || !strcmp(s, "1080")) return 3;
  if (!strcmp(s, "hd") || !strcmp(s, "ᴴᴰ") || !strcmp(s, "720p") || !strcmp(s, "720")) return 2;
  if (!strcmp(s, "4k") || !strcmp(s, "uhd") || !strcmp(s, "qhd") || !strcmp(s, "2160p")) return 1;
  return 0;
}

static void station_key(const XcChannel *ch, Station *s) {
  /* Only UK/GR feeds have a reliable country key. Other markets can
     share identical channel names and must never be folded together. */
  if (!ch->region) return;
  const char *name = ch->name;
  if (strlen(name) == sizeof ch->name - 1) return; /* truncated, unsafe to match */
  const char *after;
  if (country_tag(name, &after) == ch->region) {
    name = after;
    /* Branded UK sublists repeat the main channel with a different prefix. */
    if (!strncasecmp(name, "-BBCI|", 6)) name += 6;
    else if (!strncasecmp(name, "-NOWTV|", 7)) name += 7;
  }
  char words[sizeof ch->name], *ctx = NULL;
  snprintf(words, sizeof words, "%s", name);
  for (char *p = words; *p; ++p) if (*p >= 'A' && *p <= 'Z') *p += 'a' - 'A';
  const char *sep = " \t\r\n|:[]()/._-";
  size_t n = 0;
  for (char *w = strtok_r(words, sep, &ctx); w; w = strtok_r(NULL, sep, &ctx)) {
    int q = quality(w);
    if (q) {
      if (q == 2 && n >= 4 && !strcmp(s->key + n - 4, "full")) { n -= 4; s->key[n] = 0; q = 3; }
      if (q > s->quality) s->quality = q;
      continue;
    }
    if (!strcmp(w, "sd") || !strcmp(w, "480p") || !strcmp(w, "576p") || !strcmp(w, "576i") ||
        !strcmp(w, "hevc") || !strcmp(w, "h265") || !strcmp(w, "h264") || !strcmp(w, "◉") ||
        !strcmp(w, "ᴿᴬᵂ") || !strcmp(w, "ˢᵃᵗ") || !strcmp(w, "ᴱᴼᴺ")) continue;
    size_t len = strlen(w);
    memcpy(s->key + n, w, len + 1);
    n += len;
  }
  /* Prefer a guide-backed HD or Full HD stream to an unlisted encode.
     With equivalent listings prefer Full HD, then the provider's order. */
  if (s->quality >= 2 && ch->guide) s->quality += 2;
  /* Greek providers label the same numbered public channels EPT, ΕΡΤ or ERT. */
  if (ch->region == 2 && n && strchr("123", s->key[n-1]) &&
      ((n == 4 && !strncmp(s->key, "ept", 3)) || (n == 7 && !strncmp(s->key, "ΕΡΤ", 6)))) {
    char num = s->key[n-1];
    snprintf(s->key, sizeof s->key, "ert%c", num);
  }
}

static void use_star_logo(XcChannel *ch) {
  Station station = {0};
  station_key(ch, &station);
  if (strcmp(station.key, "star")) return;
  /* Official wordmark from https://www.star.gr/tv/Content/Media/logo.svg */
  extern const char *plat_asset_dir(void);
  char path[1100];
  int written = snprintf(path, sizeof path, "file://%s/guide/star-gr.png", plat_asset_dir());
  if (written < 0 || (size_t)written >= sizeof path) return;
  free(ch->logo);
  ch->logo = strdup(path);
}

/* The GREECENEW feed serves START TV's badge for STAR.png too.
   Keep the selected stream, guide and channel number intact. */
static void correct_station_logo(XcChannel *ch) {
  if (ch->region != 2 || !ch->logo) return;
  const char suffix[] = "/GREECENEW/STAR.png";
  size_t n = strcspn(ch->logo, "?#"), len = sizeof suffix - 1;
  if (n < len || strncasecmp(ch->logo + n - len, suffix, len)) return;
  use_star_logo(ch);
}

static int by_station(const void *a, const void *b) {
  const Station *x = a, *y = b;
  if (x->region != y->region) return x->region - y->region;
  int cmp = strcmp(x->key, y->key);
  return cmp ? cmp : x->row - y->row;
}

static int by_source(const void *a, const void *b) {
  return ((const XcAlias *)a)->source - ((const XcAlias *)b)->source;
}

/* Work on a sorted index once, off the UI thread. A station retains its
   first position, the preferred stream's ID and any better guide or logo. */
static void prefer_hd(XcCatalog *c) {
  if (c->count < 2) return;
  Station *stations = calloc(c->count, sizeof *stations);
  int *dest = calloc(c->count, sizeof *dest);
  XcAlias *aliases = calloc(c->count, sizeof *aliases);
  if (!stations || !dest || !aliases) { free(stations); free(dest); free(aliases); return; }
  for (int i = 0; i < c->count; ++i) {
    stations[i].row = dest[i] = i;
    stations[i].region = c->channels[i].region;
    station_key(&c->channels[i], &stations[i]);
  }
  qsort(stations, c->count, sizeof *stations, by_station);
  for (int start = 0, end; start < c->count; start = end) {
    Station *first = &stations[start], *best = first;
    int has_lower = !first->quality;
    end = start + 1;
    while (end < c->count && stations[end].region == first->region && !strcmp(stations[end].key, first->key)) {
      Station *next = &stations[end++];
      if (!next->quality) has_lower = 1;
      if (next->quality > best->quality || (next->quality == best->quality &&
          c->channels[next->row].guide > c->channels[best->row].guide)) best = next;
    }
    if (!first->key[0] || !best->quality || !has_lower) continue;
    XcChannel *keep = &c->channels[first->row];
    XcChannel tmp = *keep;
    *keep = c->channels[best->row];
    c->channels[best->row] = tmp;
    for (int j = start + 1; j < end; ++j) {
      int row = stations[j].row;
      XcChannel *alt = &c->channels[row];
      if (alt->kids_gr) keep->kids_gr = 1;
      if (!keep->guide && alt->guide) { keep->guide = 1; keep->epg_id = alt->id; }
      if (!keep->logo) { keep->logo = alt->logo; alt->logo = NULL; }
      dest[row] = first->row;
    }
  }
  free(stations);
  int kept = 0;
  for (int i = 0; i < c->count; ++i) {
    if (dest[i] == i) {
      dest[i] = kept;
      c->channels[kept++] = c->channels[i];
    } else {
      int target = dest[dest[i]];
      if (c->channels[i].id != c->channels[target].id)
        aliases[c->alias_count++] = (XcAlias){c->channels[i].id, target};
      free(c->channels[i].logo);
    }
  }
  free(dest);
  c->count = kept;
  qsort(aliases, c->alias_count, sizeof *aliases, by_source);
  c->aliases = aliases;
}

/* Some providers file radio stations as "live" alongside TV. In mixed groups
   with country-tagged TV, omit untagged entries without either a logo or EPG.
   Keep providers with consistently untagged station names usable. */
static int finish_channels(XcCatalog *c) {
  int kept = 0;
  for (int i = 0; i < c->count; ++i) {
    XcChannel ch = c->channels[i];
    XcCategory *group = NULL;
    for (int j = 0; j < c->group_count; ++j)
      if (c->groups[j].id == ch.category) { group = &c->groups[j]; break; }
    if (c->account.uk_gr_only && group && group->tagged && !ch.logo && !ch.guide && !region(ch.name)) continue;
    c->channels[kept++] = ch;
  }
  c->count = kept;
  prefer_hd(c);
  for (int i = 0; i < c->count; ++i) correct_station_logo(&c->channels[i]);
  for (int i = 0; i < c->count; ++i)
    for (int j = 0; j < c->group_count; ++j)
      if (c->groups[j].id == c->channels[i].category) { ++c->groups[j].count; break; }
  kept = 0;
  for (int i = 0; i < c->group_count; ++i)
    if (c->groups[i].count) c->groups[kept++] = c->groups[i];
  c->group_count = kept;
  return c->count > 0;
}

/* Parse one element at a time: a full cJSON tree for a 50k-channel subscription
   can use more memory than the TV gives the entire player. */
static int channels(XcCatalog *c, const char *p, size_t length) {
  const char *end = p + length;
  int capacity = 0;
  while (p < end && isspace((unsigned char)*p)) ++p;
  if (p == end || *p++ != '[') return 0;
  while (p < end) {
    while (p < end && isspace((unsigned char)*p)) ++p;
    if (p == end) return 0;
    if (*p == ']') return finish_channels(c);
    cJSON *obj = cJSON_ParseWithLengthOpts(p, end - p, &p, 0);
    if (!obj) return 0;
    int id = number(obj, "stream_id");
    int category = number(obj, "category_id");
    const char *name = js_str(obj, "name", "Channel");
    int country = 0;
    XcCategory *group = NULL;
    for (int i = 0; i < c->group_count; ++i)
      if (c->groups[i].id == category) { group = &c->groups[i]; country = group->region; break; }
    if (!c->group_count || !category) country = region(name);
    if (id && (!c->account.uk_gr_only || country) && strncmp(name, "##", 2) && !strcasestr(name, "NO EVENT")
        && !number(obj, "is_radio") && strcasecmp(js_str(obj, "stream_type", ""), "radio")) {
      if (group && region(name) == country) group->tagged = 1;
      if (c->count == capacity) {
        capacity += 4096;
        XcChannel *rows = realloc(c->channels, capacity * sizeof *rows);
        if (!rows) { cJSON_Delete(obj); return 0; }
        c->channels = rows;
      }
      XcChannel *ch = &c->channels[c->count++];
      ch->id = ch->epg_id = id;
      ch->number = number(obj, "num");
      if (!ch->number) ch->number = c->count;
      ch->category = category;
      ch->region = country;
      ch->kids_gr = country == 2 && ((group && kids_label(group->name)) || kids_label(name));
      ch->guide = *js_str(obj, "epg_channel_id", "") != 0;
      snprintf(ch->name, sizeof ch->name, "%s", js_str(obj, "name", "Channel"));
      const char *icon = js_str(obj, "stream_icon", "");
      ch->logo = (!strncmp(icon, "https://", 8) || !strncmp(icon, "http://", 7))
                 && strlen(icon) < 300 && !strstr(icon, c->account.pass)
                 && !strstr(icon, c->account.user) ? strdup(icon) : NULL;
    }
    cJSON_Delete(obj);
    while (p < end && isspace((unsigned char)*p)) ++p;
    if (p == end || (*p != ',' && *p != ']')) return 0;
    if (*p == ',') ++p;
  }
  return 0;
}

#include "core/xcguide_cache.h"
static time_t refreshAt, pagePrune;
static void restore_pages(void);

typedef struct {
  XcCatalog result;
  const char *error;
  int done, cancelled, restore, background;
  char tmp[1300];
  time_t saved;
} Load;
static pthread_mutex_t mutex = PTHREAD_MUTEX_INITIALIZER;
static Load *job;

static const char *download(XcCatalog *c) {
  cJSON *root = read_json(&c->account, "");
  if (!root) return "Provider unavailable. Check the server address and try again.";
  const cJSON *info = js_obj(root, "user_info");
  const char *status = js_str(info, "status", "Active");
  int reason = xc_account_reason(info, XC_UNKNOWN, time(NULL));
  if (!reason && strcasecmp(status, "Active")) reason = xc_reason(js_str(info, "message", ""));
  int active = (number(info, "auth") == 1 || js_bool(info, "auth", 0)) && !strcasecmp(status, "Active");
  const cJSON *formats = js_arr(info, "allowed_output_formats"), *f;
  c->hls = !formats;
  cJSON_ArrayForEach(f, formats)
    if (cJSON_IsString(f) && (!strcasecmp(f->valuestring, "m3u8") || !strcasecmp(f->valuestring, "hls"))) c->hls = 1;
  cJSON_Delete(root);
  if (reason) { op_status(10, 0); return xc_message(reason); }
  if (!active) { op_status(10, 0); return "Sign-in failed. Check your credentials and subscription."; }
  groups(c);
  size_t len;
  unsigned char *data = request(&c->account, "&action=get_live_streams", &len);
  int ok = data && channels(c, (char *)data, len);
  free(data);
  if (!ok) return c->account.uk_gr_only
      ? "No channels for UK + Greece. Try All countries."
      : "No live channels loaded. Check the provider and try again.";
  make_prefix(c);
  return NULL;
}

static void discard_load(Load *load) {
  if (load->tmp[0]) unlink(load->tmp);
  release(&load->result);
  free(load);
}

static void *worker(void *arg) {
  Load *load = arg;
  if (load->restore) load->saved=restore_guide(&load->result);
  if (!load->saved) {
    load->error = download(&load->result);
    if (!load->error) stage_guide(load->tmp,&load->result);
  }
  pthread_mutex_lock(&mutex);
  int discard = load->cancelled;
  load->done = 1;
  pthread_mutex_unlock(&mutex);
  if (discard) discard_load(load);
  return NULL;
}

void xc_cancel(void) {
  if (!job) return;
  pthread_mutex_lock(&mutex);
  Load *old = job;
  job = NULL;
  old->cancelled = 1;
  int done = old->done;
  pthread_mutex_unlock(&mutex);
  if (done) discard_load(old);
}

static void stream_prefix(char *out, size_t cap) {
  char user[392], pass[392];
  addon_urlenc(catalog.account.user, user, sizeof user);
  addon_urlenc(catalog.account.pass, pass, sizeof pass);
  snprintf(out, cap, "%s/live/%s/%s/", catalog.account.host, user, pass);
}

static void clear_catalog(void) {
  hproxy_forget_live();
  clear_schedules();
  live_xtream_reset();
  release(&catalog);
}

void xc_disconnect(void) {
  xc_cancel();
  clear_catalog();
  loaded = 1;
  forget_guide();
  unlink(account_path());
}

static const char *begin_load(XcAccount a, int restore, int background) {
  xc_cancel();
  size_t n = strlen(a.host);
  while (n && a.host[n - 1] == '/')
    a.host[--n] = 0;
  int scheme = !strncmp(a.host, "https://", 8) ? 8 : !strncmp(a.host, "http://", 7) ? 7 : 0;
  if (!scheme || !a.host[scheme] || a.host[scheme] == '/' || strpbrk(a.host, " \t\r\n?#@\\"))
    return "Enter the server URL including http:// or https://";
  if (!a.user[0] || !a.pass[0]) return "Enter your username and password.";
  if (!a.label[0]) strcpy(a.label, "IPTV");
  job = calloc(1, sizeof *job);
  if (!job) return "Insufficient memory.";
  job->result.account = a;
  job->restore = restore;
  job->background = background;
  pthread_t thread;
  if (pthread_create(&thread, NULL, worker, job)) {
    free(job);
    job = NULL;
    return "Could not start the connection.";
  }
  pthread_detach(thread);
  return NULL;
}

const char *xc_connect(XcAccount a) { return begin_load(a, 0, 0); }
const char *xc_open_saved(void) { return begin_load(*xc_account(), 1, 0); }
int xc_refresh_due(void) {
  time_t now = time(NULL);
  if (!catalog.count || job) return 0;
  if (now >= pagePrune) {
    /* If the guide stays open for hours, rotate the on-disk pages too. */
    char path[1250];
    guide_path(path, 1);
    unlink(path);
    pagePrune = now + XC_EPG_TTL;
  }
  if (now < refreshAt && refreshAt - now <= XC_REFRESH) return 0;
  refreshAt = now + 90;
  return !begin_load(catalog.account, 0, 1);
}

int xc_poll(void) {
  if (!job) return 0;
  pthread_mutex_lock(&mutex);
  int done = job->done;
  pthread_mutex_unlock(&mutex);
  if (!done) return 0;
  error = job->error;
  if (!job->background && !job->restore && !error && !save(&job->result.account))
    error = "Could not save this account on the TV.";
  if (error) {
    if (job->restore) forget_guide();
    discard_load(job);
  } else {
    if (job->background) {
      /* Same account and filter. Keep active relays and EPG slots alive. */
      release(&catalog);
    } else {
      clear_catalog();
      if (!job->restore) forget_guide();
      pagePrune = time(NULL) + XC_EPG_TTL;
    }
    catalog = job->result;
    if (job->tmp[0]) {
      char path[1250];
      guide_path(path, 0);
      if (rename(job->tmp, path)) unlink(job->tmp);
    }
    refreshAt = (job->saved ? job->saved : time(NULL)) + XC_REFRESH;
    if (!job->background) restore_pages();
    loaded = 1;
    free(job);
  }
  job = NULL;
  return error ? -1 : 1;
}

void xc_channel(int index, LiveCh *out) {
  memset(out, 0, sizeof *out);
  if (index < 0 || index >= catalog.count) return;
  const XcChannel *ch = &catalog.channels[index];
  snprintf(out->id, sizeof out->id, "%s%d", catalog.prefix, ch->id);
  strcpy(out->type, "tv");
  strcpy(out->name, ch->name);
  if (ch->logo) snprintf(out->logo, sizeof out->logo, "%s", ch->logo);
}

static int stream_number(const char *id) {
  if (!id || !catalog.count || strncmp(id, catalog.prefix, strlen(catalog.prefix))) return 0;
  const char *num = id + strlen(catalog.prefix);
  if (!*num || strlen(num) > 10 || strspn(num, "0123456789") != strlen(num)) return 0;
  unsigned long n = strtoul(num, NULL, 10);
  return n <= 2147483647 ? (int)n : 0;
}

int xc_alias_index(const char *id) {
  if (!catalog.alias_count) return -1;
  XcAlias key = {stream_number(id), 0};
  if (!key.source) return -1;
  const XcAlias *a = bsearch(&key, catalog.aliases, catalog.alias_count, sizeof key, by_source);
  return a ? a->index : -1;
}

int xc_matches(const char *id) {
  int wanted = stream_number(id);
  if (!wanted) return 0;
  for (int i = 0; i < catalog.count; ++i) if (catalog.channels[i].id == wanted) return 1;
  return 0;
}

int xc_stream(const char *id, Stream *out) {
  if (!xc_matches(id)) return 0;
  char prefix[1200], url[SB_URL_MAX];
  stream_prefix(prefix, sizeof prefix);
  snprintf(url, sizeof url, "%s%s.%s", prefix, id + strlen(catalog.prefix), catalog.hls ? "m3u8" : "ts");
  memset(out, 0, sizeof *out);
  strcpy(out->addon, "Xtream Codes");
  strcpy(out->name, "Live TV");
  /* Credentials belong to the HTTP client only, never the media pipeline or its logs. */
  op_status(4, catalog.hls);
  return hproxy_live_url(url, out->url, sizeof out->url);
}

/* A small LRU of short guides, at most three outstanding requests while scrolling. */
typedef struct {
  int id;
  unsigned request, used;
  time_t refresh, expires;
  XcSchedule schedule;
} Slot;
static Slot cache[XC_SLOTS];
static unsigned serial;

/* One fixed-size page per LRU slot. A programme response changes at most
   one page, and a short write can only invalidate that page. */
static void keep_page(const Slot *s) {
  if (!catalog.count || !catalog.prefix[0]) return;
  int i = 0;
  while (i < XC_SLOTS && s != &cache[i])
    ++i;
  if (i == XC_SLOTS) return;
  char path[1250];
  guide_path(path, 1);
  int fd = open(path, O_WRONLY | O_CREAT | O_NOFOLLOW, 0600);
  if (fd < 0) return;
  GuidePage p = {
      .limited = catalog.account.uk_gr_only, .id = s->id, .count = s->schedule.count, .saved = time(NULL)};
  snprintf(p.prefix, sizeof p.prefix, "%s", catalog.prefix);
  for (int j = 0; j < p.count; ++j)
    p.shows[j] = s->schedule.shows[j];
  off_t pos = (off_t)i * sizeof p;
  if (pwrite(fd, &p, sizeof p, pos) != sizeof p) (void)ftruncate(fd, pos);
  close(fd);
}
static void restore_pages(void) {
  char path[1250];
  guide_path(path, 1);
  FILE *f = fopen(path, "r+b");
  if (!f) return;
  time_t now = time(NULL);
  int kept = 0;
  for (int i = 0; i < XC_SLOTS; ++i) {
    GuidePage p;
    if (fread(&p, sizeof p, 1, f) != 1) break;
    Slot *slot = &cache[i];
    if (p.id > 0 && p.count > 0 && p.count <= 32 && age_ok(now, p.saved, XC_EPG_TTL) &&
        !memcmp(p.prefix, catalog.prefix, sizeof p.prefix) && p.limited == catalog.account.uk_gr_only) {
      for (int j = 0; j < p.count; ++j) {
        XcShow *show = &p.shows[j];
        if (show->start <= 0 || show->stop <= now || show->start >= show->stop) continue;
        show->title[sizeof show->title - 1] = 0;
        slot->schedule.shows[slot->schedule.count++] = *show;
      }
      if (slot->schedule.count) {
        slot->id = p.id;
        slot->refresh = p.saved + 600;
        slot->expires = p.saved + XC_EPG_TTL;
        slot->used = ++serial;
        ++kept;
        continue;
      }
    }
    if (p.saved) {
      memset(&p, 0, sizeof p);
      if (fseek(f, (long)i * sizeof p, SEEK_SET) || fwrite(&p, sizeof p, 1, f) != 1 || fseek(f, 0, SEEK_CUR))
        break;
    }
  }
  fclose(f);
  if (!kept) unlink(path);
}

static void clear_schedules(void) {
  for (int i = 0; i < XC_SLOTS; ++i) if (cache[i].request) net_cancel(cache[i].request);
  memset(cache, 0, sizeof cache);
}

static void show_title(const char *s, char *out, size_t cap) {
  size_t n = strlen(s);
  if (n && !(n % 4) && strspn(s, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789+/=") == n) {
    unsigned char buf[512];
    size_t size = logseal_unb64(s, buf, sizeof buf - 1);
    buf[size] = 0;
    size_t i = 0;
    while (i < size && buf[i] >= 32) ++i;
    if (i == size && size) {
      int valid = 1;
      for (size_t j = 0; j < size; ) {
        unsigned char b = buf[j++];
        int more = b < 128 ? 0 : b >= 194 && b <= 223 ? 1 : b >= 224 && b <= 239 ? 2 : b >= 240 && b <= 244 ? 3 : -1;
        if (more < 0) { valid = 0; break; }
        while (more--) if (j >= size || (buf[j++] & 192) != 128) { valid = 0; break; }
        if (!valid) break;
      }
      if (valid) { snprintf(out, cap, "%s", buf); return; }
    }
  }
  snprintf(out, cap, "%s", s);
}

static void epg_ready(int status, const unsigned char *data, size_t len, void *ud) {
  if (status == -1) return;
  Slot *slot = ud;
  slot->request = 0;
  XcSchedule *s = &slot->schedule;
  s->pending = 0;
  time_t now = time(NULL);
  slot->refresh = now + 90;
  op_status(2, status == 200 && !len ? -1 : status);
  if (status != 200 || !len) return;
  cJSON *root = net_json(data);
  const cJSON *list = js_arr(root, "epg_listings"), *obj;
  if (list) {
    s->count = 0;
    cJSON_ArrayForEach(obj, list) {
      if (s->count == 32) break;
      time_t start = (time_t)js_numstr(obj, "start_timestamp", 0);
      time_t stop = (time_t)js_numstr(obj, "stop_timestamp", 0);
      if (start <= 0 || stop <= now || stop <= start) continue;
      XcShow *show = &s->shows[s->count++];
      memset(show,0,sizeof *show);
      show->start = start;
      show->stop = stop;
      show_title(js_str(obj, "title", "Untitled"), show->title, sizeof show->title);
    }
    slot->refresh = now + (s->count ? 600 : 300);
    slot->expires=now+XC_EPG_TTL;
    keep_page(slot);
  }
  if (!list || !s->count) op_status(2, -1);
  net_json_free(root);
}

const XcSchedule *xc_schedule(int id) {
  Slot *oldest = NULL, *hit = NULL;
  int pending = 0;
  for (int i = 0; i < XC_SLOTS; ++i) {
    Slot *s = &cache[i];
    if (s->request) ++pending;
    else if (!oldest || s->used < oldest->used) oldest = s;
    if (s->id == id) hit = s;
  }
  if (!hit) {
    hit = oldest;
    memset(hit, 0, sizeof *hit);
    hit->id = id;
    hit->schedule.pending = 1;
  }
  hit->used = ++serial;
  time_t now=time(NULL);
  if (hit->expires && now>=hit->expires) {
    hit->schedule.count=0;
    hit->refresh=hit->expires=0;
  }
  if (pending < 3 && !hit->request && now >= hit->refresh) {
    char action[100], url[SB_URL_MAX];
    snprintf(action, sizeof action, "&action=get_short_epg&stream_id=%d&limit=32", id);
    api_url(&catalog.account, action, url);
    hit->request = net_get_timeout(url, 12000, epg_ready, hit);
    hit->schedule.pending = hit->request != 0;
    if (!hit->request) hit->refresh=time(NULL)+10;
  }
  return &hit->schedule;
}
