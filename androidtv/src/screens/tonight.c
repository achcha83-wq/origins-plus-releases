/* A short, profile-specific evening selection. Use the regular title page
   so that choosing a suggestion never starts playback without confirmation. */
#include "screens/tonight.h"
#include "core/surf.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/hit.h"
#include "core/json.h"
#include "core/profiles.h"
#include "core/store.h"
#include "core/taste.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/icon.h"
#include <math.h>
#include "ui/text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { MIX, FILMS, SHOWS, RELATED, SHUFFLE, TRAILERS };
enum { RESUMES = 16, PICKS = 64 + RESUMES, VISIBLE = 7 };
static const struct {
  const char *label;
  int minutes;
} limits[] = {{"Any time", 0}, {"15 min", 15}, {"30 min", 30}, {"45 min", 45},
              {"1 hour", 60}, {"90 min", 90}, {"2 hours", 120}};
enum { NTIMES = sizeof limits / sizeof limits[0] };
enum { WAITING, FETCHING, DONE };
typedef struct {
  int state, minutes, estimate, season, number;
  char vid[SB_VID];
} Fit;
typedef struct {
  Item items[PICKS];
  Fit fit[PICKS];
  int n;
} Shelf;
static struct {
  char profile[64];
  Shelf mix, related;
  Item seed;
  int mode, button, cards, selected, first, pending, relatedPending, shuffled;
  int time, clock, menu, highlight, inflight;
  unsigned random;
} view;
static unsigned generation;
static Screen page;

#include "core/discovery.h"
#include "core/net.h"
#include "core/httpd.h"
#include "ui/qr.h"
#include "ui/face.h"
#include <strings.h>
enum { CLOSED, EXPLORE, ASK, GROUP, MOOD, WHY, GEMS };
static struct {
  int panel, row, enabled, busy, catalogues, seedType, fromMenu;
  unsigned ticket, profileHash;
  char heading[256], query[512], qr[256], error[160], why[3][220];
  double qrExpires;
  char people[PROF_MAX][12]; /* picker draft */
  char viewers[PROF_MAX][12], reasons[PROF_MAX][DC_REASON]; /* confirmed group */
  int count, checked[PROF_MAX];
  Discovery model;
  Shelf results;
  float score[PICKS];
  DcFacts facts[PICKS];
} ex;
static unsigned revision, reasonId;
static void leave_panel(void) {
  if (ex.panel==ASK) {
    tonight_keyboard(0);
    httpd_discovery_close();
    ex.ticket=0;
    memset(ex.qr,0,sizeof ex.qr);
  }
  ex.panel=CLOSED; ex.row=0; ++reasonId;
}
static void reset_discovery(void) {
  leave_panel();
  dc_clear(&ex.model);
  ++revision;
  memset(&ex,0,sizeof ex);
}
int tonight_active(void) {
  return app_overlay == &page;
}
static int current(void *context) {
  return (unsigned)(uintptr_t)context == generation && tonight_active() &&
         !strcmp(view.profile, profiles_active());
}
static void dismiss(void) {
  reset_discovery();
  ++generation;
  if (tonight_active()) app_overlay = NULL;
  memset(&view, 0, sizeof view);
}
void tonight_close(void) { dismiss(); }
static int supported(const char *type) {
  return !strcmp(type, "movie") || !strcmp(type, "series");
}
static int started(const cJSON *state) {
  return js_num(state, "timesWatched", 0) > 0 || js_num(state, "flaggedWatched", 0) > 0 ||
         js_num(state, "overallTimeWatched", 0) > 0 || js_num(state, "timeOffset", 0) > 0;
}
/* A time limit is local to this visit. Don't fetch episode lists or extra
   film details when the user is browsing the original unrestricted shelf. */
static int minutes(const cJSON *m) {
  int n = sb_runtime_min(js_str(m, "runtime", ""));
  if (n > 0) return n;
  double value = js_num(m, "runtime", 0);
  return value > 0 && value <= 1440 ? (int)ceil(value) : 0;
}
static int aired(const cJSON *v) {
  const char *date = js_str(v, "released", js_str(v, "firstAired", ""));
  if (!strcmp(js_str(v, "name", ""), "TBA")) return 0;
  int y, m, d, hour = 0, min = 0, sec = 0;
  if (sscanf(date, "%4d-%2d-%2dT%2d:%2d:%2d", &y, &m, &d, &hour, &min, &sec) < 3) return 1;
  struct tm stamp = {.tm_year = y - 1900, .tm_mon = m - 1, .tm_mday = d,
                     .tm_hour = hour, .tm_min = min, .tm_sec = sec};
  return timegm(&stamp) <= time(NULL);
}
/* Pick the current or next episode first, then test its length. Never skip
   ahead in the story just because a later episode would fit. */
static const cJSON *episode(const Item *it, const cJSON *meta, Fit *fit) {
  const cJSON *videos = js_arr(meta, "videos"), *v, *next = NULL;
  if (!videos) return NULL;
  int flags[WATCH_MAX], i = 0;
  int resume = it->cw && it->videoId[0] && strcmp(it->videoId, it->id);
  if (!resume) lib_ep_watched_map(lib_get(it->id), videos, flags);
  cJSON_ArrayForEach(v, videos) {
    if (!resume && (i >= WATCH_MAX || flags[i++])) continue;
    const char *id = js_str(v, "id", "");
    if (!*id || strlen(id) >= sizeof fit->vid || (resume && strcmp(id, it->videoId))) continue;
    double s = js_num(v, "season", 0), e = js_num(v, "episode", js_num(v, "number", 0));
    if (!(s >= 1 && s <= 9999 && e >= 1 && e <= 99999)) continue;
    if (next && (s > fit->season || (s == fit->season && e >= fit->number))) continue;
    next = v;
    fit->season = (int)s;
    fit->number = (int)e;
  }
  if (!next || !aired(next)) return NULL;
  snprintf(fit->vid, sizeof fit->vid, "%s", js_str(next, "id", ""));
  return next;
}
static void measure(const Item *it, Fit *fit, const cJSON *meta) {
  int n = minutes(meta);
  if (!strcmp(it->type, "series")) {
    const cJSON *ep = episode(it, meta, fit);
    if (!ep) return;
    int exact = minutes(ep);
    if (exact) n = exact;
    else {
      if (!n) n = sb_runtime_min(it->metaLine);
      fit->estimate = 1;
    }
  }
  if (it->cw && it->progress > 0 && it->progress < 1) {
    n = (int)ceil(n * (1.0 - it->progress) - 0.0001);
    fit->estimate = 1;
  }
  fit->minutes = n;
}
static void prepare_fit(const Item *it, Fit *fit) {
  if (it->cw && it->left > 0 && it->left <= 1440) {
    fit->minutes = (int)ceilf(it->left);
    if (!strcmp(it->type, "series"))
      sscanf(it->videoId, "%*[^:]:%4d:%5d", &fit->season, &fit->number);
  } else if (!strcmp(it->type, "movie") && !it->cw) {
    fit->minutes = sb_runtime_min(it->metaLine);
  }
  fit->state = fit->minutes > 0 ? DONE : WAITING;
}
static void continued_titles(void) {
  ItemList list = {0};
  lib_cw_items(&list);
  for (int i = 0; i < list.n && view.mix.n < RESUMES; ++i) {
    const Item *it = &list.items[i];
    if (!supported(it->type) || !it->id[0] || !it->name[0] || taste_hidden(it->id)) continue;
    int pos = view.mix.n++;
    view.mix.items[pos] = *it;
    prepare_fit(it, &view.mix.fit[pos]);
  }
  itemlist_clear(&list);
}
static void offer(Shelf *s, const Item *it) {
  if (s->n >= PICKS || !it->id[0] || !it->name[0] || !supported(it->type) || taste_hidden(it->id) || it->cw ||
      !strcmp(it->id, view.seed.id) || started(js_obj(lib_get(it->id), "state")) || lib_item_watched(it))
    return;
  for (int i = 0; i < s->n; ++i)
    if (!strcmp(it->id, s->items[i].id)) return;
  prepare_fit(it, &s->fit[s->n]);
  s->items[s->n++] = *it;
}
static void append(Shelf *s, const ItemList *l) {
  for (int i = 0; l && i < l->n && s->n < PICKS; ++i)
    offer(s, &l->items[i]);
}
static void mix_ready(ItemList *l, int cached, void *ud) {
  (void)cached;
  if (current(ud)) {
    append(&view.mix, l);
    if (view.pending) --view.pending;
  }
  itemlist_free(l);
}
static void related_ready(ItemList *l, int cached, void *ud) {
  (void)cached;
  if (current(ud)) {
    append(&view.related, l);
    view.relatedPending = 0;
  }
  itemlist_free(l);
}
static void genre_ready(cJSON *meta, void *ud) {
  if (!current(ud)) return;
  const cJSON *genres = js_arr(meta, "_genresEn");
  if (!cJSON_GetArraySize(genres)) genres = js_arr(meta, "genres");
  const cJSON *g = cJSON_GetArrayItem(genres, 0);
  if (!cJSON_IsString(g) || !*g->valuestring) {
    view.relatedPending = 0;
    return;
  }
  char url[512], genre[200];
  addon_urlenc(g->valuestring, genre, sizeof genre);
  snprintf(url, sizeof url, CINEMETA "/catalog/%s/top/genre=%s.json", view.seed.type, genre);
  sb_catalog_url(url, view.seed.type, 28, related_ready, ud);
}
/* Taste's existing recommendation graph is optional. With no TMDB key,
   use the same genre catalogue as More like this, never unrelated trends. */
static void similar_ready(ItemList *l, void *ud) {
  if (current(ud)) {
    append(&view.related, l);
    if (view.related.n >= VISIBLE)
      view.relatedPending = 0;
    else
      sb_meta(view.seed.type, view.seed.id, genre_ready, ud);
  }
  itemlist_free(l);
}
static void from_library(void) {
  const cJSON *list = store_node("lib"), *l, *latest = NULL;
  const char *last = "";
  int saved = 0;
  cJSON_ArrayForEach(l, list) {
    const char *id = js_str(l, "_id", l->string), *type = js_str(l, "type", "");
    if (!id || !supported(type) || !sb_is_imdb(id) || !*js_str(l, "name", "") || taste_hidden(id)) continue;
    const cJSON *state = js_obj(l, "state");
    if (!started(state)) {
      if (saved < 10 && !js_bool(l, "removed", 0) && !js_bool(l, "temp", 0)) {
        Item it;
        sb_fill_item(&it, l, type);
        offer(&view.mix, &it);
        ++saved;
      }
      continue;
    }
    const char *date = js_str(state, "lastWatched", "");
    int watched = !strcmp(type, "movie")
                      ? lib_movie_watched(l)
                      : js_num(state, "timesWatched", 0) > 0 || js_num(state, "flaggedWatched", 0) > 0 ||
                            js_num(state, "overallTimeWatched", 0) >= 20 * 60000;
    if (watched && (!latest || strcmp(date, last) > 0)) {
      latest = l;
      last = date;
    }
  }
  if (latest) sb_fill_item(&view.seed, latest, js_str(latest, "type", ""));
}
void tonight_open(void) {
  dismiss();
  app_overlay = &page;
  snprintf(view.profile, sizeof view.profile, "%s", profiles_active());
  view.random = (unsigned)time(NULL) ^ (unsigned)(app_now() * 1000) ^ generation;
  void *context = (void *)(uintptr_t)generation;
  continued_titles();
  from_library();
  ItemList list = {0};
  taste_row(&list, 20);
  append(&view.mix, &list);
  itemlist_clear(&list);
  view.pending = 2;
  sb_catalog_url(CINEMETA "/catalog/movie/top.json", "movie", 18, mix_ready, context);
  sb_catalog_url(CINEMETA "/catalog/series/top.json", "series", 18, mix_ready, context);
  if (view.seed.id[0]) {
    view.relatedPending = 1;
    taste_similar(view.seed.type, view.seed.id, similar_ready, context);
  }
}
static Shelf *active_shelf(void) {
  return ex.enabled ? &ex.results : view.mode == RELATED ? &view.related : &view.mix;
}
static int matches(const Item *it) {
  return (view.mode != FILMS || !strcmp(it->type, "movie")) &&
         (view.mode != SHOWS || !strcmp(it->type, "series"));
}
static int choices(const Item **out) {
  if (ex.busy) return 0;
  int n = 0, limit = limits[view.time].minutes;
  const Shelf *s = active_shelf();
  for (int i = 0; i < s->n; ++i) {
    const Item *it = &s->items[i];
    if (!matches(it)) continue;
    if (!limit ? it->cw : (s->fit[i].minutes <= 0 || s->fit[i].minutes > limit)) continue;
    out[n++] = it;
  }
  return n;
}
static const Fit *timing(const Item *it) {
  Shelf *s = active_shelf();
  return &s->fit[it - s->items];
}
static void reveal(int n) {
  if (view.selected < view.first) view.first = view.selected;
  if (view.selected >= view.first + VISIBLE) view.first = view.selected - VISIBLE + 1;
  if (view.first > n - VISIBLE) view.first = n > VISIBLE ? n - VISIBLE : 0;
}
typedef struct {
  unsigned generation;
  Shelf *shelf;
  int index;
  unsigned revision;
} Lookup;
static void duration_ready(cJSON *meta, void *ud) {
  Lookup job = *(Lookup *)ud;
  free(ud);
  if (!current((void *)(uintptr_t)job.generation)) return;
  --view.inflight;
  if (job.shelf == &ex.results && job.revision != revision) return;
  const Item *items[PICKS];
  int n = choices(items);
  const Item *selected = view.cards && view.selected < n ? items[view.selected] : NULL;
  Fit *fit = &job.shelf->fit[job.index];
  fit->state = DONE;
  measure(&job.shelf->items[job.index], fit, meta);
  if (selected) {
    n = choices(items);
    for (int i = 0; i < n; ++i)
      if (items[i] == selected) view.selected = i;
    reveal(n);
  }
}
/* Keep requests bounded on TVs. sb_meta may also answer synchronously
   from memory, so never start another request from its callback. */
static int fill_times(void) {
  if (!view.time || ex.busy) return 0;
  Shelf *s = active_shelf();
  int pending = 0;
  for (int i = 0; i < s->n; ++i) {
    const Item *it = &s->items[i];
    Fit *fit = &s->fit[i];
    if (fit->state == DONE || !matches(it)) continue;
    if (fit->state == WAITING && view.inflight < 3) {
      Lookup *job = malloc(sizeof *job);
      if (!job) break;
      *job = (Lookup){generation, s, i, revision};
      fit->state = FETCHING;
      ++view.inflight;
      sb_meta(it->type, it->id, duration_ready, job);
    }
    if (fit->state != DONE) pending = 1;
  }
  return pending;
}
static void surprise(int n) {
  if (!n) {
    toast("No new titles in this selection yet", 2000, NULL);
    return;
  }
  view.random = view.random * 1664525u + 1013904223u;
  if (n > 1) view.selected = (view.selected + 1 + (view.random >> 8) % (n - 1)) % n;
  view.shuffled = view.cards = 1;
  reveal(n);
}
static void focus(int cards, int index) {
  view.clock = 0;
  view.cards = cards;
  if (cards) {
    if (index != view.selected) view.shuffled = 0;
    view.selected = index;
  } else
    view.button = index;
}
static void clock_focus(int unused, int index) {
  (void)unused;
  (void)index;
  view.cards = 0;
  view.clock = 1;
}
static void time_focus(int unused, int index) {
  (void)unused;
  view.highlight = index;
}
static void cancel_menu(int unused, int index) {
  (void)unused;
  (void)index;
  view.menu = 0;
}
static void select_time(int index) {
  view.menu = view.clock = 0;
  if (view.time == index) return;
  view.time = index;
  view.first = view.selected = view.shuffled = 0;
  view.button = view.mode;
}
static int time_key(int k) {
  if (view.menu) {
    if (k == K_BACK || k == K_EXIT) view.menu = 0;
    if (k == K_UP && view.highlight > 0) --view.highlight;
    if (k == K_DOWN && view.highlight + 1 < NTIMES) ++view.highlight;
    if (k == K_OK) select_time(view.highlight);
    return 1;
  }
  if (view.clock) {
    if (k == K_BACK || k == K_EXIT) return 0;
    if (k == K_DOWN || k == K_LEFT) view.clock = 0;
    if (k == K_OK) {
      view.highlight = view.time;
      view.menu = 1;
    }
    return 1;
  }
  return 0;
}
#include "discovery_panel.inc"
static int key(int k) {
  if (!current((void *)(uintptr_t)generation)) {
    dismiss();
    return 1;
  }
  if (ex.panel) return panel_key(k);
  if (time_key(k)) return 1;
  if (k == K_BACK || k == K_EXIT) {
    dismiss();
    return 1;
  }
  const Item *items[PICKS];
  int n = choices(items);
  int d = k == K_LEFT ? -1 : k == K_RIGHT ? 1 : 0;
  if (view.cards) {
    if (k == K_DOWN || k == K_INFO) explain(0,0);
    else if (k == K_UP)
      view.cards = 0;
    else if (d && view.selected + d >= 0 && view.selected + d < n) {
      view.selected += d;
      view.shuffled = 0;
      reveal(n);
    } else if (k == K_OK && view.selected < n) {
      const Item *it = items[view.selected];
      Item pick = *it;
      pick.cw = 0; /* Opening a suggestion always goes to details, including a resume. */
      if (view.time && timing(it)->vid[0])
        snprintf(pick.videoId, sizeof pick.videoId, "%s", timing(it)->vid);
      dismiss();
      taste_row_opened(pick.id);
      app_open_item(&pick);
    }
  } else if (k == K_UP || (k == K_RIGHT && view.button == TRAILERS)) {
    view.clock = 1;
  } else if (d) {
    int next = view.button + d;
    if (next == RELATED && (ex.enabled || !view.seed.id[0])) next += d;
    if (next >= MIX && next <= TRAILERS) view.button = next;
  } else if (k == K_DOWN && n)
    view.cards = 1;
  else if (k == K_OK) {
    if (view.button == MIX) show_panel(EXPLORE);
    else if (view.button == TRAILERS) {
      SurfOptions options = {.minutes=limits[view.time].minutes,
                             .kind=view.mode==FILMS ? 1 : view.mode==SHOWS ? 2 : 0};
      if (ex.enabled && ex.model.group) {
        options.count=ex.model.viewers;
        memcpy(options.people,ex.viewers,sizeof options.people);
      }
      surf_open(&options);
    }
    else if (view.button == SHUFFLE)
      surprise(n);
    else {
      view.mode = view.button;
      view.selected = view.first = view.shuffled = 0;
      view.cards = choices(items) > 0;
    }
  }
  return 1;
}
static void picture(const char *url, float x, float y, float w, float h, int r) {
  if (!url || !*url) return;
  float aspect = 0, u, v, u1, v1;
  GLuint tex = img_get(url, (int)w, (int)h, &aspect);
  if (!tex || aspect <= 0) return;
  img_cover_uv(aspect, w / h, 0, &u, &v, &u1, &v1);
  gfx_image(tex, x, y, w, h, r, WHITE_A(255), u, v, u1, v1);
}
static void draw_time(void) {
  const float x = 1594, y = 44, w = 252, h = 66;
  uint32_t ink = RGB(18, 16, 29), white = WHITE_A(255);
  uint32_t fg = view.clock ? ink : white;
  gfx_rrect(x, y, w, h, 33, view.clock ? white : view.time ? ACC : RGBA(28, 26, 40, 239));
  if (!view.clock) gfx_ring(x, y, w, h, 33, 2, view.time ? ACC2 : WHITE_A(80));
  icon_draw("st_clock", x + 22, y + 17, 32, fg);
  text_draw(limits[view.time].label, x + w / 2, y + 14, 28, 650, fg, 0, 148, ALIGN_CENTER);
  icon_draw_rot("peek_down", x + w - 54, y + 15, 36, fg, view.menu ? 180 : 0);
  hit_add(x, y, w, h, clock_focus, NULL, 0, 0);
  if (!view.menu) return;
  hit_act(0, 0, SB_W, SB_H, cancel_menu, 0, 0);
  const float left = 1382, top = y + h + 14, width = 1846 - left, row = 66;
  const float height = 80 + NTIMES * row + 16;
  gfx_rrect(left - 5, top - 2, width + 10, height + 12, 32, BLACK_A(62));
  gfx_rrect(left, top, width, height, 28, RGB(28, 26, 42));
  gfx_ring(left, top, width, height, 28, 2, WHITE_A(45));
  hit_shield(left, top, width, height);
  text_draw("How much time do you have?", left + 30, top + 22, 26, 650, white, 0, width - 60, ALIGN_LEFT);
  for (int i = 0; i < NTIMES; ++i) {
    float py = top + 80 + i * row;
    int focused = view.highlight == i, selected = view.time == i;
    uint32_t color = focused ? ink : selected ? ACC3 : white;
    if (focused || selected)
      gfx_rrect(left + 14, py, width - 28, row - 4, 16, focused ? white : col_alpha(ACC, .24f));
    text_draw(limits[i].label, left + 34, py + 12, 28, 600, color, 0, width - 110, ALIGN_LEFT);
    if (selected) icon_draw("check", left + width - 65, py + 16, 30, color);
    hit_add(left + 14, py, width - 28, row, time_focus, NULL, 0, i);
  }
}
static void describe(const Item *it, char *caption, size_t cap) {
  const char *prefix = view.shuffled ? "Surprise pick    ·    " : "";
  const char *type = !strcmp(it->type, "series") ? "Series" : "Movie";
  if (!view.time) {
    snprintf(caption, cap, "%s%s%s%s", prefix, type, *it->metaLine ? "    ·    " : "", it->metaLine);
    return;
  }
  const Fit *fit = timing(it);
  char episode[48] = "";
  if (fit->season && fit->number)
    snprintf(episode, sizeof episode, "    ·    S%d E%d", fit->season, fit->number);
  snprintf(caption, cap, "%s%s%s    ·    %s%d min%s", prefix, type, episode,
           fit->estimate ? "About " : "", fit->minutes, it->cw && it->progress > 0 ? " left" : "");
}
static void draw(void) {
  if (!tonight_active()) return;
  if (strcmp(view.profile, profiles_active())) {
    dismiss();
    return;
  }
  if (ex.model.group && ex.profileHash != profiles_list_hash()) apply_discovery(0,0);
  int measuring = fill_times();
  const Item *items[PICKS];
  int n = choices(items);
  const Item *it = view.selected < n ? items[view.selected] : NULL;
  char url[1024], caption[380], count[40];
  uint32_t ink = RGB(12, 11, 20), white = WHITE_A(255);
  hit_shield(0, 0, SB_W, SB_H);
  gfx_rect(0, 0, SB_W, SB_H, ink);
  if (it) picture(sb_bg_mid(it, url, sizeof url), 570, 0, 1350, 760, 0);
  gfx_rrect_h(570, 0, 1200, 760, 0, ink, col_alpha(ink, .08f));
  gfx_rrect_v(0, 220, SB_W, 540, 0, col_alpha(ink, 0), ink);
  text_draw(ex.enabled ? ex.heading : "What can I watch tonight?", 72, 48, 42, 750, white, 0, 1300, ALIGN_LEFT);
  int loading = ex.enabled ? ex.busy : view.mode == RELATED ? view.relatedPending : view.pending;
  if (it) {
    describe(it, caption, sizeof caption);
    text_draw(caption, 74, 155, 26, 650, ACC2, 0, 1000, ALIGN_LEFT);
    int size = 72;
    while (size > 46 && text_width(it->name, size, 800, 0) > 1060)
      size -= 2;
    text_draw(it->name, 70, 206, size, 800, white, 0, 1080, ALIGN_LEFT);
    text_draw_wrapped(it->description, 74, 310, 946, 3, 28, 450, WHITE_A(210), 0, ALIGN_LEFT, 39);
  } else
    text_draw(measuring ? "Checking runtimes…" : loading ? "Finding suggestions…" :
              ex.error[0] ? ex.error : ex.enabled && !ex.results.n ? "No matches. Open For you to change your selection." :
              view.time ? "Nothing fits here yet. Try a longer time or another category." :
                          "No new titles here yet. Try another selection.",
              74, 232, 38, 600, white, 0, 1500, ALIGN_LEFT);
  const char *labels[] = {"For you", "Movies", "Series", "Because you watched", "Surprise Me", "Trailer Surf"};
  float x = 74;
  for (int i = MIX; i <= TRAILERS; ++i) {
    if (i == RELATED && (ex.enabled || !view.seed.id[0])) continue;
    const char *name = labels[i];
    if (i == RELATED) {
      snprintf(caption, sizeof caption, "%s %s", name, view.seed.name);
      name = caption;
    }
    float w = text_width(name, 28, 650, 0) + 62 + (i == MIX ? 26 : 0);
    if (w > 545) w = 545;
    int on = !view.clock && !view.cards && i == view.button;
    gfx_rrect(x, 470, w, 66, 33, on ? white : i == view.mode ? ACC : WHITE_A(24));
    if ((i == SHUFFLE || i == TRAILERS) && !on) gfx_ring(x, 470, w, 66, 33, 2, ACC2);
    text_draw(name, x + 31, 484, 28, 650, on ? ink : white, 0, w - 60, ALIGN_LEFT);
    if (i == MIX) icon_draw("peek_down", x + w - 53, 486, 34, on ? ink : white);
    hit_add(x, 470, w, 66, focus, NULL, 0, i);
    x += w + 18;
  }
  for (int j = 0; j < VISIBLE && view.first + j < n; ++j) {
    int i = view.first + j;
    float px = 74 + j * 256;
    int active = i == view.selected && view.cards;
    gfx_rrect(px, 584, 232, 348, 14, WHITE_A(24));
    text_draw_wrapped(items[i]->name, px + 16, 700, 200, 3, 25, 650, white, 0, ALIGN_LEFT, 32);
    picture(sb_poster_of(items[i], url, sizeof url), px, 584, 232, 348, 14);
    if (active)
      gfx_ring(px - 6, 578, 244, 360, 19, 5, white);
    else if (i != view.selected)
      gfx_rrect(px, 584, 232, 348, 14, BLACK_A(58));
    hit_add(px, 584, 232, 348, focus, NULL, 1, i);
  }
  text_draw(view.menu ? "↑ ↓   Choose time      OK   Apply      Back   Cancel" :
            view.clock ? "OK   Choose time      ↓   Categories      Back   Close" :
            view.cards ? "OK   View details      ↓   Convince Me      ↑   Options      Back   Close" :
            view.button == MIX ? "OK   Explore      ↑   Time      ↓   Browse      Back   Close" :
                         "OK   Select      ↑   Time      ↓   Browse      Back   Close",
            74, 990, 25, 550, WHITE_A(195), 0, 1260, ALIGN_LEFT);
  if (n) {
    snprintf(count, sizeof count, "%d / %d", view.selected + 1, n);
    text_draw(count, 1844, 990, 25, 600, WHITE_A(195), 0, 290, ALIGN_RIGHT);
  }
  if (view.cards) hit_act(303, 975, 235, 72, explain, 0, 0);
  draw_time();
  draw_panel();
}
static Screen page = {.key = key, .draw = draw, .text = discovery_text};
