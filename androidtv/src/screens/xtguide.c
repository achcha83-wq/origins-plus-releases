#include "screens/xtguide.h"
#include "core/app.h"
#include "core/hit.h"
#include "core/keys.h"
#include "core/profiles.h"
#include "core/store.h"
#include "core/xtream.h"
#include "platform/plat.h"
#include "screens/board.h"
#include "screens/livehub.h"
#include "screens/livepeek.h"
#include "screens/player.h"
#include "ui/gfx.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/osk.h"
#include "ui/text.h"
#include <stdio.h>
#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { GUIDE, FORM, LOADING, SEARCH, SOURCE, REMOVE };
enum { ROWS, TABS, TOP };
enum { ALL, FAVORITES, RECENT, UK, GREECE, SPORTS, NEWS, MOVIES, KIDS_GR, KIDS, GROUPS };
enum { PROVIDER, FIND, SETTINGS, VIEW };
enum { SERVER, USER, PASSWORD, LABEL, COUNTRIES, CONNECT, FORGET };
#define PER_PAGE 5
#define INTERVAL 1800
#define GUIDE_X 354
#define GUIDE_WIDTH 1506
#define WHITE WHITE_A(255)
#define MUTED WHITE_A(183)

static struct {
  int active, player, mode, zone, top, tab, firstTab, tiles, expanded;
  int *order, nTabs, prefix, holding, moving, startPos, startFirst;
  double pressedAt;
  char owner[12], *savedOrder;
  unsigned orderSerial;
  int *rows, n, selected, first, field, offset, refreshing;
  char query[96], editing[96], playing[SB_ID];
  XcAccount draft;
  char before[384];
  const char *message;
  Osk osk;
} G;

static void page_draw(void) { if (!G.player) xt_draw(); }
static void page_tick(float dt) { if (!G.player) xt_tick(dt); }
static Screen overlay = { .key = xt_key, .tick = page_tick, .draw = page_draw, .text = xt_text };

int xt_active(void) { return G.active; }
int xt_over_player(void) { return G.active && G.player; }

static int selected(void) {
  return G.n && G.selected >= 0 && G.selected < G.n ? G.rows[G.selected] : -1;
}

static const char *tab_name(int i) {
  static const char *names[] = { "All channels", "Favorites", "Recent", "UK", "Greece", "Sports", "News", "Movies", "Kids GR", "Kids" };
  return i < GROUPS ? names[i] : xc_catalog()->groups[i - GROUPS].name;
}

static int page_size(void) { return G.expanded ? 10 : PER_PAGE; }

static int can_expand(void) {
  return G.zone == TABS && !G.expanded && G.n && (G.tab == UK || G.tab == GREECE || G.tab == KIDS_GR);
}

static void reveal(void) {
  if (G.selected < 0 || !G.n) G.selected = 0;
  else if (G.selected >= G.n) G.selected = G.n - 1;
  if (G.tiles) {
    G.first -= G.first % PER_PAGE;
    int row = G.selected - G.selected % PER_PAGE;
    if (row < G.first) G.first = row;
    if (row >= G.first + 2*PER_PAGE) G.first = row - PER_PAGE;
    return;
  }
  if (G.selected < G.first) G.first = G.selected;
  int rows = page_size();
  if (G.selected >= G.first + rows) G.first = G.selected - rows + 1;
  if (G.first + rows > G.n) G.first = G.n > rows ? G.n - rows : 0;
}

/* Filter IDs stay put. Only the display positions move. Built-in keys don't
   depend on language, and provider groups use IDs instead of names or indices. */
static const char *const tab_keys[GROUPS] = {
  "all", "fav", "recent", "uk", "gr", "sport", "news", "movies", "kidsgr", "kids"
};

static int tab_position(void) {
  for (int i = 0; i < G.nTabs; ++i)
    if (G.order[i] == G.tab) return i;
  return 0;
}

static int tab_id(const char *key) {
  for (int i = 0; i < GROUPS; ++i)
    if (!strcmp(key, tab_keys[i])) return i;
  char *end;
  long id = strtol(key, &end, 10);
  if (!id || *end || end - key > 11) return -1;
  const XcCatalog *c = xc_catalog();
  for (int i = 0; i < c->group_count; ++i)
    if (c->groups[i].id == id) return i + GROUPS;
  return -1;
}

static int load_order(void) {
  int count = GROUPS + xc_catalog()->group_count;
  const char *saved = store_get("liveTabOrder", "");
  char *copy = strdup(saved);
  unsigned char *used = calloc(count, 1);
  int *order = malloc(count * sizeof *order);
  if (!order || !used || !copy) {
    free(order); free(used); free(copy);
    return 0;
  }
  int n = 0;
  char *next;
  for (char *key = strtok_r(copy, ",", &next); key && n < count; key = strtok_r(NULL, ",", &next)) {
    int tab = tab_id(key);
    if (tab < 0 || used[tab]) continue;
    used[tab] = 1;
    order[n++] = tab;
  }
  /* Missing groups drop out and new ones follow the saved prefix. */
  G.prefix = n;
  for (int i = 0; i < count; ++i) if (!used[i]) order[n++] = i;
  free(used);
  free(G.order);
  free(G.savedOrder);
  G.order = order;
  G.nTabs = n;
  G.savedOrder = copy;
  memcpy(copy, saved, strlen(saved) + 1);
  G.orderSerial = store_serial();
  snprintf(G.owner, sizeof G.owner, "%s", profiles_active());
  G.moving = G.holding = 0;
  G.firstTab = 0;
  return 1;
}

static void move_tab(int step) {
  int pos = tab_position(), dest = pos + step;
  if (dest < 0 || dest >= G.nTabs) return;
  G.order[pos] = G.order[dest];
  G.order[dest] = G.tab;
}

static void cancel_move(void) {
  if (G.moving) {
    int pos = tab_position();
    while (pos != G.startPos) {
      int step = pos > G.startPos ? -1 : 1;
      G.order[pos] = G.order[pos + step];
      pos += step;
    }
    G.order[pos] = G.tab;
    G.firstTab = G.startFirst;
  }
  G.moving = G.holding = 0;
}

static int order_changed(void) {
  return strcmp(G.owner, profiles_active()) || strcmp(G.savedOrder, store_get("liveTabOrder", ""));
}

static void save_order(void) {
  if (order_changed()) {
    cancel_move();
    load_order();
    toast("The profile changed. Please move the category again.", 3000, NULL);
    return;
  }
  int pos = tab_position();
  if (pos == G.startPos) { G.moving = 0; return; }
  /* Don't export the entire provider catalogue for a move among the shortcuts. */
  int n = pos > G.startPos ? pos + 1 : G.startPos + 1;
  if (n < G.prefix) n = G.prefix;
  if (n < GROUPS) n = GROUPS;
  size_t cap = (size_t)n * 12 + 1;
  char *saved = malloc(cap);
  if (!saved) { toast("Unable to save the category order.", 2500, NULL); return; }
  size_t len = 0;
  for (int i = 0; i < n; ++i) {
    int id = G.order[i];
    if (i) saved[len++] = ',';
    if (id < GROUPS) len += snprintf(saved + len, cap - len, "%s", tab_keys[id]);
    else len += snprintf(saved + len, cap - len, "%d", xc_catalog()->groups[id - GROUPS].id);
  }
  store_set("liveTabOrder", saved);
  free(G.savedOrder);
  G.savedOrder = saved;
  G.orderSerial = store_serial();
  G.prefix = n;
  G.moving = 0;
  toast("Category order saved for this profile", 1800, NULL);
}

static void activate_tab(void) {
  if (can_expand()) {
    G.expanded = 1;
    G.tiles = 0;
    reveal();
  }
  if (G.n) G.zone = ROWS;
}

static void tab_tick(void) {
  if (G.orderSerial != store_serial() && !G.moving && !G.holding) {
    if (order_changed()) load_order();
    else G.orderSerial = store_serial();
  }
  if (!G.holding) return;
  if (!app_ok_down()) {
    G.holding = 0;
    if (!G.moving) activate_tab();
  } else if (!G.moving && app_hold_k(G.pressedAt) >= 1) {
    G.moving = 1;
    G.startPos = tab_position();
    G.startFirst = G.firstTab;
  }
}

/* Fold Greek accents, Latin case and spacing. Keep other UTF-8 scripts
   searchable and treat the provider's HD labels separately from the name. */
static void search_key(const char *s, char out[192]) {
  static const char *letters[] = {"ΑΆαά",    "Ββ",  "Γγ", "Δδ",      "ΕΈεέ", "Ζζ", "ΗΉηή", "Θθ",
                                  "ΙΊΪιίϊΐ", "Κκ",  "Λλ", "Μμ",      "Νν",   "Ξξ", "ΟΌοό", "Ππ",
                                  "Ρρ",      "Σσς", "Ττ", "ΥΎΫυύϋΰ", "Φφ",   "Χχ", "Ψψ",   "ΩΏωώ"};
  static const char *latin[] = {"a", "v", "g", "d", "e", "z", "i", "th", "i", "k",  "l",  "m",
                                "n", "x", "o", "p", "r", "s", "t", "y",  "f", "ch", "ps", "o"};
  int n = 0;
  for (const unsigned char *p = (const unsigned char *)s; *p && n < 189; ++p) {
    if ((*p == 0xce || *p == 0xcf) && p[1]) {
      char pair[] = {(char)*p, (char)p[1], 0};
      ++p;
      for (int k = 0; k < 24; ++k)
        if (strstr(letters[k], pair)) {
          out[n++] = latin[k][0];
          if (latin[k][1]) out[n++] = latin[k][1];
          break;
        }
    } else if (*p == 0xcc && p[1] == 0x81)
      ++p;
    else if (*p >= 128 || *p == '+' || isalnum(*p))
      out[n++] = (char)tolower(*p);
  }
  out[n] = 0;
}
static const char *alternate(const char *s, int gr) {
  if (!strcmp(s, "nikelodeon")) return "nickelodeon";
  if (!strcmp(s, "bbcone")) return "bbc1";
  if (!strcmp(s, "bbctwo")) return "bbc2";
  if (!strcmp(s, "bbcthree")) return "bbc3";
  if (!strcmp(s, "bbcfour")) return "bbc4";
  if (!gr) return s;
  if (!strcmp(s, "keedoo") || !strcmp(s, "nikelonteon")) return "nickelodeon";
  if (!strcmp(s, "antenna") || !strcmp(s, "antena") || !strcmp(s, "ant1")) return "ant1";
  if (!strcmp(s, "alfa")) return "alpha";
  if (!strcmp(s, "sky")) return "skai";
  if (!strncmp(s, "ept", 3) && strlen(s) == 4 && strchr("123", s[3]))
    return s[3] == '1' ? "ert1" : s[3] == '2' ? "ert2" : "ert3";
  return s;
}
typedef struct {
  char key[192], words[12][192];
  int n;
} GuideQuery;
static GuideQuery parse_query(const char *q) {
  GuideQuery result = {0};
  search_key(q, result.key);
  char buf[96], *ctx = NULL;
  snprintf(buf, sizeof buf, "%s", q);
  for (char *w = strtok_r(buf, " |/-", &ctx); w && result.n < 12; w = strtok_r(NULL, " |/-", &ctx)) {
    search_key(w, result.words[result.n]);
    if (*result.words[result.n]) ++result.n;
  }
  return result;
}
/* Exact number, exact station / alias, prefix, substring, out-of-order words.
   Scoring is independent of the provider's listing order and guide coverage. */
static int search_rank(const XcChannel *ch, const GuideQuery *q) {
  char num[16], name[192], key[192];
  snprintf(num, sizeof num, "%d", ch->number);
  if (!strcmp(num, q->key)) return 1;
  search_key(ch->name, name);
  const char *station = strchr(ch->name, '|');
  search_key(station ? station + 1 : ch->name, key);
  size_t n = strlen(key);
  if (n > 3 && !strcmp(key + n - 3, "fhd"))
    key[n - 3] = 0;
  else if (n > 2 && (!strcmp(key + n - 2, "hd") || !strcmp(key + n - 2, "sd")))
    key[n - 2] = 0;
  int gr = ch->region == 2;
  const char *term = alternate(q->key, gr), *alias = alternate(key, gr);
  if (!strcmp(alias, term) || !strcmp(name, q->key)) return 2;
  if (!strncmp(alias, term, strlen(term)) || !strncmp(key, q->key, strlen(q->key))) return 3;
  if (strstr(name, q->key) || strstr(alias, term)) return 4;
  for (int i = 0; i < q->n; ++i)
    if (!strstr(name, q->words[i]) && !strstr(alias, alternate(q->words[i], gr)) &&
        !(ch->region == 1 && !strcmp(q->words[i], "uk")) && !(gr && !strcmp(q->words[i], "gr")))
      return 0;
  return q->n ? 5 : 0;
}
static void search_all(const XcCatalog *c, const GuideQuery *q, int keep) {
  unsigned char *scores = malloc(c->count);
  if (!scores) return;
  int offsets[12] = {0};
  for (int i = 0; i < c->count; ++i) {
    int rank = search_rank(&c->channels[i], q);
    int score = rank ? 2 * rank - 1 + !c->channels[i].guide : 0;
    scores[i] = (unsigned char)score;
    if (score) ++offsets[score + 1];
  }
  for (int k = 2; k < 12; ++k)
    offsets[k] += offsets[k - 1];
  G.n = offsets[11];
  for (int i = 0; i < c->count; ++i)
    if (scores[i]) {
      int pos = offsets[scores[i]]++;
      G.rows[pos] = i;
      if (i == keep) G.selected = pos;
    }
  free(scores);
}

static void filter(int keep) {
  const XcCatalog *c = xc_catalog();
  G.first = G.n = G.selected = G.offset = 0;
  if (!G.rows) return;
  GuideQuery q=parse_query(G.query);
  if (G.tab==ALL && *q.key) search_all(c,&q,keep);
  else if (G.tab == RECENT || G.tab == FAVORITES) {
    ItemList items;
    if (G.tab == RECENT) live_recent(&items);
    else live_pins(&items);
    for (int k = 0; k < items.n && G.n < c->count; ++k) {
      const char *id = items.items[k].id;
      if (!xc_matches(id)) continue;
      int stream = atoi(id + strlen(c->prefix));
      for (int i = 0; i < c->count; ++i) {
        if (c->channels[i].id != stream) continue;
        if (i == keep) G.selected = G.n;
        G.rows[G.n++] = i;
        break;
      }
    }
    itemlist_clear(&items);
  } else {
    int category = G.tab >= GROUPS ? c->groups[G.tab - GROUPS].id : 0;
    for (int priority = 1; priority >= 0; --priority) {
      for (int i = 0; i < c->count; ++i) {
        const XcChannel *ch = &c->channels[i];
        if (ch->guide != priority) continue;
        if (G.tab == UK && ch->region != 1) continue;
        if (G.tab == GREECE && ch->region != 2) continue;
        if (G.tab == KIDS_GR) {
          if (!ch->kids_gr) continue;
        } else if (G.tab >= SPORTS && G.tab <= KIDS) {
          const char *group = "";
          for (int j = 0; j < c->group_count; ++j)
            if (c->groups[j].id == ch->category) { group = c->groups[j].name; break; }
          if (!strcasestr(group, tab_name(G.tab)) &&
              !(G.tab == MOVIES && (strcasestr(group, "cinema") || strcasestr(group, "film"))) &&
              !(G.tab == SPORTS && strcasestr(group, "sport"))) continue;
        }
        if (category && ch->category != category) continue;
        if (i == keep) G.selected = G.n;
        G.rows[G.n++] = i;
      }
    }
  }
  reveal();
}

static void setup(void) {
  G.draft = *xc_account();
  G.field = 0;
  G.mode = FORM;
  G.message = NULL;
}

static void connect_account(void) {
  G.refreshing = 0;
  G.message = xc_connect(G.draft);
  if (!G.message) G.mode = LOADING;
}

static int prepare_guide(void) {
  free(G.rows);
  G.rows = malloc(xc_catalog()->count * sizeof *G.rows);
  if (G.rows && load_order()) return 1;
  free(G.rows);
  G.rows = NULL;
  setup();
  G.message = "Insufficient memory for the guide.";
  return 0;
}

static void ready(void) {
  const XcCatalog *c = xc_catalog();
  if (!prepare_guide()) return;
  G.mode = GUIDE;
  G.tab = G.firstTab = G.zone = G.expanded = 0;
  G.query[0] = 0;
  int pos = -1;
  if (xc_matches(G.playing)) {
    int id = atoi(G.playing + strlen(c->prefix));
    for (int i = 0; i < c->count; ++i) if (c->channels[i].id == id) { pos = i; break; }
  }
  filter(pos);
  memset(&G.draft, 0, sizeof G.draft);
}

void xt_close(void) {
  if (!G.active) return;
  cancel_move();
  if (G.player && app_overlay == &overlay && xc_catalog()->count) {
    G.player = 0;
    G.zone = G.n ? ROWS : TABS;
    return;
  }
  if (app_overlay == &overlay) app_overlay = NULL;
  xc_cancel();
  free(G.rows);
  free(G.order);
  free(G.savedOrder);
  memset(&G, 0, sizeof G);
}

void xt_open(int edit, const char *playing) {
  if (playing && G.active && G.mode == GUIDE && app_overlay == &overlay) {
    G.player = 1;
    snprintf(G.playing, sizeof G.playing, "%s", playing);
    for (int i = 0; i < G.n; ++i) {
      LiveCh ch;
      xc_channel(G.rows[i], &ch);
      if (!strcmp(ch.id, playing)) { G.selected = i; reveal(); break; }
    }
    return;
  }
  xt_close();
  G.active = 1;
  G.osk.symbols = 1;
  G.player = playing != NULL;
  if (playing) snprintf(G.playing, sizeof G.playing, "%s", playing);
  else app_overlay = &overlay;
  if (edit || !xc_configured()) setup();
  else if (xc_catalog()->count) ready();
  else {
    setup();
    G.message = xc_open_saved();
    if (!G.message) G.mode = LOADING;
  }
}

void xt_tick(float dt) {
  if (!G.active) return;
  if (G.rows && !xc_catalog()->count) {
    xt_close();
    return;
  }
  if (!G.player && app_overlay != &overlay) {
    xt_close();
    return;
  }
  osk_tick(&G.osk, dt);
  if (G.mode == GUIDE) tab_tick();
  /* Keep the catalogue stable until the current press or edit finishes. */
  if (G.mode == GUIDE && !G.player && !player_open() && !G.holding && !G.moving) {
    if (!G.refreshing) G.refreshing = xc_refresh_due();
    if (G.refreshing) {
      const XcCatalog *c = xc_catalog();
      int row = selected(), id = row >= 0 ? c->channels[row].id : 0;
      int group = G.tab >= GROUPS ? c->groups[G.tab - GROUPS].id : 0;
      int result = xc_poll();
      if (result) G.refreshing = 0;
      if (result < 0) toast(xc_error(), 3500, NULL);
      if (result > 0) {
        if (!prepare_guide()) return;
        if (group) {
          G.tab = ALL;
          G.firstTab = 0;
          for (int i = 0; i < c->group_count; ++i)
            if (c->groups[i].id == group) G.tab = i + GROUPS;
        }
        int keep = -1, offset = G.offset;
        for (int i = 0; i < c->count; ++i)
          if (c->channels[i].id == id) {
            keep = i;
            break;
          }
        filter(keep);
        G.offset = offset;
        board_invalidate();
      }
    }
  }
  if (G.mode == LOADING) {
    int status = xc_poll();
    if (status > 0) {
      ready();
      board_invalidate();
    }
    if (status < 0) {
      G.mode = FORM;
      G.message = xc_error();
    }
  }
}

static char *input(size_t *cap) {
  if (G.mode == SEARCH) { *cap = sizeof G.editing; return G.editing; }
  switch (G.field) {
    case SERVER: *cap = sizeof G.draft.host; return G.draft.host;
    case USER: *cap = sizeof G.draft.user; return G.draft.user;
    case PASSWORD: *cap = sizeof G.draft.pass; return G.draft.pass;
    default: *cap = sizeof G.draft.label; return G.draft.label;
  }
}

int xt_typing(void) { return G.active && G.osk.open; }

void xt_text(const char *s) {
  if (!G.osk.open || !s || !*s) return;
  size_t cap;
  char *buf = input(&cap);
  if (!strcmp(s, "\b")) osk_key(&G.osk, K_BACK, buf, cap);
  else if ((unsigned char)*s >= 32 && strlen(buf) + strlen(s) < cap) strcat(buf, s);
}

int xt_back(void) {
  if (G.moving || G.holding) { cancel_move(); return 1; }
  if (G.osk.open) {
    osk_close(&G.osk);
    if (G.mode == SEARCH) G.mode = GUIDE;
    else {
      size_t cap;
      char *buf = input(&cap);
      snprintf(buf, cap, "%s", G.before);
      memset(G.before, 0, sizeof G.before);
    }
  } else if (G.mode == LOADING) { xc_cancel(); G.mode = FORM; }
  else if (G.mode == REMOVE) G.mode = FORM;
  else if (G.mode != GUIDE && G.rows) { G.mode = GUIDE; G.zone = TOP; }
  else if (G.mode == GUIDE && G.expanded) {
    G.expanded = G.offset = 0;
    G.zone = TABS;
    reveal();
  } else if (G.mode == GUIDE && G.offset) G.offset = 0;
  else if (G.mode == GUIDE && G.query[0]) { G.query[0] = 0; filter(-1); }
  else return 0;
  return 1;
}

static void favorite(void) {
  if (selected() < 0) return;
  LiveCh ch;
  xc_channel(selected(), &ch);
  Item it;
  live_item(&ch, &it);
  int on = !live_pinned(it.id);
  live_pin(&it, on);
  toast(on ? "Added to favorites" : "Removed from favorites", 1600, NULL);
  if (G.tab == FAVORITES) {
    int pos = G.selected;
    filter(-1);
    G.selected = pos;
    reveal();
    if (!G.n) G.zone = TABS;
  }
}

static void watch(void) {
  if (selected() < 0) return;
  LiveCh ch;
  xc_channel(selected(), &ch);
  if (!G.player || strcmp(G.playing, ch.id))
    live_xtream_list(G.rows, G.n, G.selected, G.player);
  if (G.player) xt_close();
}

static void toggle_tiles(void) {
  G.expanded = 0;
  G.tiles = !G.tiles;
  reveal();
}

static void top_action(void) {
  switch (G.top) {
    case PROVIDER: G.mode = SOURCE; G.field = 0; break;
    case FIND:
      strcpy(G.editing, G.query);
      G.mode = SEARCH;
      osk_open(&G.osk);
      break;
    case SETTINGS: setup(); break;
    case VIEW: toggle_tiles(); G.zone = G.n ? ROWS : TABS; break;
  }
}

static void change_tab(int tab) {
  if (tab < 0 || tab >= GROUPS + xc_catalog()->group_count) return;
  G.tab = tab;
  G.query[0] = 0;
  filter(-1);
}

static void form_key(int k) {
  if (G.mode == REMOVE) {
    if (k == K_OK) {
      xc_disconnect();
      board_invalidate();
      xt_close();
      toast("IPTV account removed", 2000, NULL);
    }
    return;
  }
  if (G.mode == SOURCE) {
    if (k == K_DOWN && live_catalogs()) G.field = 1;
    if (k == K_UP) G.field = 0;
    if (k == K_OK) {
      if (G.field) { xt_close(); hub_open_addons(); }
      else G.mode = GUIDE;
    }
    return;
  }
  if (G.mode != FORM) return;
  if (k == K_UP && G.field) --G.field;
  if (k == K_DOWN && G.field < (xc_configured() ? FORGET : CONNECT)) ++G.field;
  if (k != K_OK) return;
  G.message = NULL;
  if (G.field == COUNTRIES) G.draft.uk_gr_only = !G.draft.uk_gr_only;
  else if (G.field == CONNECT) connect_account();
  else if (G.field == FORGET) G.mode = REMOVE;
  else {
    size_t cap;
    snprintf(G.before, sizeof G.before, "%s", input(&cap));
    osk_open(&G.osk);
  }
}

int xt_key(int k) {
  if (k == K_BACK || (G.player && k == K_YELLOW)) {
    if (!xt_back()) xt_close();
    return 1;
  }
  if (G.osk.open) {
    size_t cap;
    char *buf = input(&cap);
    int result = osk_key(&G.osk, k, buf, cap);
    if (result == 2 || (!result && k == K_UP)) {
      osk_close(&G.osk);
      if (G.mode == SEARCH) {
        size_t len = strlen(G.editing);
        while (len && G.editing[len-1] == ' ') G.editing[--len] = 0;
        strcpy(G.query, G.editing);
        G.mode = GUIDE;
        G.tab = G.firstTab = ALL;
        filter(-1);
        G.zone = G.n ? ROWS : TOP;
      } else {
        if (G.field == SERVER && strcmp(buf, G.before)) memset(G.draft.pass, 0, sizeof G.draft.pass);
        memset(G.before, 0, sizeof G.before);
        ++G.field;
      }
    }
    return 1;
  }
  if (G.mode != GUIDE) { form_key(k); return 1; }
  int step = k == K_RIGHT ? 1 : k == K_LEFT ? -1 : 0;
  if (G.moving) {
    if (step) move_tab(step);
    else if (k == K_OK && !G.holding) save_order();
    return 1;
  }
  if (G.holding) return 1;
  if (k == K_GREEN) favorite();
  else if (k == K_BLUE) toggle_tiles();
  else if (k == K_RED && !G.player) { G.top = FIND; top_action(); }
  else if (G.zone == TOP) {
    if (step && G.top + step >= 0 && G.top + step <= VIEW) G.top += step;
    if (k == K_DOWN) G.zone = TABS;
    if (k == K_OK) top_action();
  } else if (G.zone == TABS) {
    int pos = tab_position();
    if (step && pos+step >= 0 && pos+step < G.nTabs) change_tab(G.order[pos+step]);
    if (k == K_UP && !G.player) { G.zone = TOP; G.top = PROVIDER; }
    /* Both a remote press and a pointer press use OK. Only a tap activates. */
    if (k == K_OK) {
      if (app_ok_down()) {
        G.pressedAt = app_now();
        G.holding = 1;
      } else activate_tab();
    }
    if (k == K_DOWN && G.n) G.zone = ROWS;
    if (k == K_CH_UP || k == K_CH_DOWN) {
      int next = pos + (k == K_CH_DOWN ? 8 : -8);
      change_tab(G.order[next < 0 ? 0 : next >= G.nTabs ? G.nTabs-1 : next]);
    }
  } else if (k == K_OK || k == K_PLAY) watch();
  else if (k == K_UP && (G.selected == 0 || (G.tiles && G.selected < PER_PAGE))) G.zone = TABS;
  else if (step && !G.tiles) {
    if (G.offset + step >= 0 && G.offset + step <= 44) G.offset += step;
  } else {
    int stride = G.tiles ? PER_PAGE : 1;
    if (k == K_DOWN) G.selected += stride;
    else if (k == K_UP) G.selected -= stride;
    else if (k == K_CH_UP) G.selected -= page_size();
    else if (k == K_CH_DOWN) G.selected += page_size();
    else G.selected += step;
    reveal();
  }
  return 1;
}

static void focus_key(int row, int col) {
  if (!G.osk.open) return;
  G.osk.r = row;
  G.osk.c = col;
}

static void focus(int zone, int i) {
  if (G.osk.open || G.moving || G.holding) return;
  if (G.mode != GUIDE) { G.field = i; return; }
  G.zone = zone;
  if (zone == ROWS) G.selected = i;
  else if (zone == TOP) G.top = i;
  else if (i != G.tab) change_tab(i);
}

static void label(const char *s, float x, float y, float width, int size, int weight, uint32_t color) {
  text_draw(s, x, y, size, weight, color, 0, width, ALIGN_LEFT);
}

static void panel(float x, float y, float w, float h, int r, int focused) {
  gfx_rrect(x, y, w, h, r, focused ? col_alpha(ACC, 0.39f) : WHITE_A(19));
  if (focused) gfx_ring(x, y, w, h, r, 3, ACC2);
}

static void form_draw(void) {
  gfx_rect(0, 0, SB_W, SB_H, RGB(12, 10, 21));
  const float x = 520, w = 880;
  if (G.mode == LOADING || G.mode == REMOVE) {
    int remove = G.mode == REMOVE;
    label(remove ? "Remove this IPTV account?" : "Connecting to Xtream Codes…", x, 416, w, 46, 750, WHITE);
    label(remove ? "OK to remove from this TV    ·    Back to cancel" : "Loading live channels    ·    Back to cancel", x, 505, w, 27, 500, MUTED);
    return;
  }
  if (G.mode == SOURCE) {
    label("Live TV source", x, 290, w, 48, 750, WHITE);
    for (int i = 0; i < (live_catalogs() ? 2 : 1); i++) {
      float y = 390 + i * 96;
      panel(x, y, w, 82, 18, G.field == i);
      label(i ? "Stremio addons" : xc_account()->label, x+26, y+22, w-50, 30, 650, WHITE);
      hit_add(x, y, w, 82, focus, NULL, 0, i);
    }
    return;
  }
  if (G.mode == SEARCH) {
    label("Search all channels", x, 172, w, 50, 750, WHITE);
    panel(x, 275, w, 82, 16, 1);
    label(G.editing[0] ? G.editing : "Channel name, alias or number", x+24, 298, w-48, 29, 500, WHITE);
    label("Try BBC One, ERT1 or ΣΚΑΪ    ·    Done to search", x, 392, w, 24, 500, MUTED);
  } else {
    const char *names[] = { "Server URL", "Username", "Password", "Playlist name", "Channels", "Connect", "Remove account" };
    const char *mask = "••••••••";
    int editing = G.osk.open ? G.field : -1;
    const char *values[] = {
      xc_configured() && editing != SERVER ? mask : G.draft.host,
      xc_configured() && editing != USER ? mask : G.draft.user,
      G.draft.pass[0] ? mask : "", G.draft.label,
      G.draft.uk_gr_only ? "UK + Greece" : "All countries"
    };
    float top = G.osk.open ? 48 : 150;
    label("Xtream Codes", x, top, w, 52, 780, WHITE);
    label("Saved on this TV only   ·   Select Connect to apply", x, top+75, w, 26, 500, MUTED);
    for (int i = 0; i <= (G.osk.open ? LABEL : xc_configured() ? FORGET : CONNECT); ++i) {
      float y = top+144+i*86;
      panel(x, y, w, 74, 16, G.field == i);
      label(names[i], x+22, y+20, w-44, 27, 650, i == FORGET ? RGB(255,157,153) : WHITE);
      if (i < CONNECT) {
        const char *v = i == SERVER && !values[i][0] ? "https://" : values[i];
        while (*v && text_width(v, 26, 500, 0) > w-285) {
          ++v;
          while ((*v & 192) == 128) ++v;
        }
        label(v, x+250, y+21, w-270, 26, 500, MUTED);
      }
      if (!G.osk.open) hit_add(x, y, w, 74, focus, NULL, 0, i);
    }
    if (!G.osk.open) label(G.message ? G.message : "OK to edit or switch    ·    Back to cancel", x, 914, w+200, 24, 500, G.message ? RGB(255,169,150) : MUTED);
  }
  if (G.osk.open) {
    label("Shift for capitals and symbols    ·    Back to cancel", x+22, 556, w, 23, 500, MUTED);
    osk_draw_pointer(&G.osk, 544, 626, 832, focus_key);
  }
}

static void format_time(time_t t, char out[16]) {
  struct tm local;
  localtime_r(&t, &local);
  strftime(out, 16, app_clock_12() ? "%I:%M %p" : "%H:%M", &local);
}

static void logo(const XcChannel *ch, float x, float y, float w, float h) {
  float aspect = 1;
  GLuint tex = ch->logo ? img_get(ch->logo, 280, 144, &aspect) : 0;
  if (tex && aspect > 0) {
    float iw = h * aspect < w ? h * aspect : w;
    float ih = iw / aspect;
    gfx_image(tex, x+(w-iw)/2, y+(h-ih)/2, iw, ih, 0, WHITE, 0, 0, 1, 1);
  } else {
    const char *name = strchr(ch->name, '|');
    label(name ? name+1 : ch->name, x, y+h/2-15, w, 23, 700, WHITE);
  }
}

static void heading(time_t now) {
  char icon[1100], clock[16];
  snprintf(icon, sizeof icon, "file://%s/icon.png", plat_asset_dir());
  float aspect;
  GLuint tex = img_get(icon, 128, 128, &aspect);
  if (tex) gfx_image(tex, 56, 35, 64, 64, 32, WHITE, 0, 0, 1, 1);
  label("Live TV", 138, 38, 190, 46, 800, WHITE);
  gfx_rect(334, 44, 2, 46, WHITE_A(105));
  panel(366, 39, 295, 56, 15, G.zone == TOP && G.top == PROVIDER);
  label(xc_account()->label, 389, 49, 211, 28, 600, WHITE);
  if (!G.player) {
    label("⌄", 615, 41, 38, 30, 600, WHITE);
    hit_add(366, 39, 295, 56, focus, NULL, TOP, PROVIDER);
    for (int i = FIND; i <= SETTINGS; ++i) {
      float x = 1516 + 90*(i-FIND);
      if (G.zone == TOP && G.top == i) panel(x, 31, 70, 70, 35, 1);
      icon_draw(i == FIND ? "nav_search" : "nav_set", x+13, 44, 44, WHITE);
      hit_add(x, 31, 70, 70, focus, NULL, TOP, i);
    }
  }
  format_time(now, clock);
  text_draw(clock, 1860, 46, 33, 700, WHITE, 0, 175, ALIGN_RIGHT);
}

static void hero(time_t now) {
  int i = selected();
  if (i < 0) {
    label(G.query[0] ? "No matching channels" : "No channels in this group", 60, 218, 1470, 62, 750, WHITE);
    label(G.query[0] ? "Back to clear your search" : "Select another group", 62, 318, 1300, 30, 500, MUTED);
    return;
  }
  const XcChannel *ch = &xc_catalog()->channels[i];
  LiveCh live;
  xc_channel(i, &live);
  if (!G.player) {
    Item it;
    live_item(&live, &it);
    lpk_want(&it, 0, 0, SB_W, SB_H);
    if (lpk_full_a() < 0.01f) logo(ch, 1190, 142, 495, 242);
  }
  const XcSchedule *schedule = xc_schedule(ch->epg_id);
  const XcShow *show = NULL, *next = NULL;
  for (int j = 0; j < schedule->count; ++j) {
    const XcShow *entry = &schedule->shows[j];
    if (entry->start <= now && entry->stop > now) show = entry;
    if (entry->start > now) { next = entry; break; }
  }
  gfx_circle(70, 166, 10, RGB(255,65,86));
  label("LIVE", 94, 147, 86, 30, 800, WHITE);
  gfx_rect(189, 151, 2, 31, WHITE_A(150));
  label(ch->name, 216, 147, 940, 30, 600, WHITE);
  const char *title = show ? show->title : ch->name;
  int size = 82;
  while (size > 46 && text_width(title, size, 800, 0) > 1110) size -= 3;
  label(title, 53, 211+(82-size)/2, 1110, size, 800, WHITE);
  char line[380], start[16], end[16];
  if (show) {
    format_time(show->start, start);
    format_time(show->stop, end);
    snprintf(line, sizeof line, "%s – %s", start, end);
    label(line, 60, 332, 400, 30, 600, WHITE);
    float x = 92 + text_width(line, 30, 600, 0);
    float progress = (float)(now-show->start)/(show->stop-show->start);
    gfx_rrect(x, 346, 280, 13, 7, WHITE_A(65));
    gfx_rrect(x, 346, 280*progress, 13, 7, ACC2);
    snprintf(line, sizeof line, "%d min left", (int)((show->stop-now+59)/60));
    label(line, x+303, 332, 340, 30, 600, WHITE);
  } else label(schedule->pending ? "Loading guide…" : "Programme information unavailable", 60, 330, 940, 29, 550, MUTED);
  if (!G.player && lpk_state(live.id, NULL, 0) < 0)
    label("Preview unavailable   ·   Press OK to try playback", 60, 389, 980, 27, 550, MUTED);
  else if (next) {
    format_time(next->start, start);
    snprintf(line, sizeof line, "Up next    %s    %s", start, next->title);
    label(line, 60, 388, 1100, 29, 550, MUTED);
  }
}

static float tab_width(int i) {
  float w = text_width(tab_name(i), 27, 650, 0) + 55;
  return w > 470 ? 470 : w;
}

static void move_action(int key, int unused) {
  (void)unused;
  if (G.moving) xt_key(key);
}

static float tab_span(int pos) {
  int id = G.order[pos];
  return tab_width(id) + (G.moving && id == G.tab ? 72 : 0);
}

static void tabs(float y) {
  int pos = tab_position();
  /* Walk back only as far as one screen, even after a long jump. */
  int first = pos;
  float extent = tab_span(pos);
  while (first > G.firstTab) {
    float w = tab_span(first - 1);
    if (extent + w > 1590) break;
    extent += w;
    --first;
  }
  G.firstTab = first;
  float x = 56;
  for (int j = G.firstTab; j < G.nTabs; ++j) {
    int i = G.order[j];
    float w = tab_span(j);
    if (x+w > 1650) break;
    int active = G.tab == i;
    if (active && G.moving) {
      uint32_t ink = RGB(34, 20, 62);
      gfx_rrect(x, y, w-6, 62, 18, WHITE);
      gfx_ring(x, y, w-6, 62, 18, 4, ACC2);
      if (j) icon_draw("k_left", x+15, y+18, 26, ink);
      if (j+1 < G.nTabs) icon_draw("k_right", x+w-47, y+18, 26, ink);
      label(tab_name(i), x+57, y+13, w-111, 27, 700, ink);
      hit_act(x, y, 51, 62, move_action, K_LEFT, 0);
      hit_act(x+51, y, w-108, 62, move_action, K_OK, 0);
      hit_act(x+w-57, y, 51, 62, move_action, K_RIGHT, 0);
    } else {
      if (active) panel(x, y, w-6, 62, 18, G.zone == TABS);
      if (active && G.zone != TABS) gfx_ring(x, y, w-6, 62, 18, 2, col_alpha(ACC2, .7f));
      label(tab_name(i), x+21, y+13, w-39, 27, 650, active ? WHITE : WHITE_A(210));
      if (active && G.holding) {
        float progress = app_hold_k(G.pressedAt);
        if (progress > 0) gfx_rrect(x+16, y+53, (w-38)*progress, 4, 2, WHITE);
      }
      if (!G.moving) hit_add(x, y, w-6, 62, focus, NULL, TABS, i);
    }
    x += w;
  }
  if (G.moving) {
    char position[40];
    snprintf(position, sizeof position, "%d / %d", pos+1, G.nTabs);
    text_draw(position, 1856, y+14, 26, 650, WHITE, 0, 190, ALIGN_RIGHT);
    return;
  }
  panel(1680, y, 180, 62, 18, G.zone == TOP && G.top == VIEW);
  label(G.tiles ? "TV guide" : "Tiles", 1742, y+16, 114, 23, 650, WHITE);
  for (int i = 0; i < 3; ++i) {
    if (G.tiles) gfx_rect(1702, y+18+i*10, 26, 5, ACC2);
    else for (int j = 0; j < 3; ++j) gfx_rect(1701+j*10, y+18+i*10, 7, 7, ACC2);
  }
  if (!G.player) hit_add(1680, y, 180, 62, focus, NULL, TOP, VIEW);
}

/* No background probes. A blank position means untried or aged out. */
static void health(const char *id, float x, float y) {
  int state = live_reach(id);
  int preview = lpk_state(id, NULL, 0);
  if (preview == 2)
    state = 1;
  else if (preview == 1)
    state = 2;
  else if (preview < 0)
    state = -1;
  if (state)
    gfx_circle(x, y, 7, state < 0 ? RGB(255, 112, 121) : state == 2 ? RGB(255, 197, 84) : RGB(68, 220, 162));
}

static void schedule_row(int pos, float y, time_t base) {
  const XcChannel *ch = &xc_catalog()->channels[G.rows[pos]];
  int active = G.zone == ROWS && pos == G.selected;
  const XcSchedule *s = xc_schedule(ch->epg_id);
  char number[16];
  snprintf(number, sizeof number, "%d", ch->number);
  gfx_rrect(50, y, 299, 67, 10, WHITE_A(12));
  label(number, 68, y+17, 97, 25, 600, MUTED);
  logo(ch, 164, y+7, 145, 53);
  LiveCh live;
  xc_channel(G.rows[pos], &live);
  int pinned=live_pinned(live.id);
  if (pinned) icon_draw("star", 310, y+8, 25, RGB(255,203,55));
  health(live.id,322,y+(pinned ? 48 : 33));
  int shown = 0;
  for (int j = 0; j < s->count; ++j) {
    const XcShow *show = &s->shows[j];
    if (show->stop <= base || show->start >= base+7200) continue;
    float left = show->start < base ? 0 : (show->start-base)*GUIDE_WIDTH/7200.f;
    float right = show->stop > base+7200 ? GUIDE_WIDTH : (show->stop-base)*GUIDE_WIDTH/7200.f;
    float w = right-left-5;
    if (w < 8) continue;
    float x = GUIDE_X+left;
    panel(x, y, w, 67, 10, active && !shown);
    if (w > 65) label(show->title, x+20, y+16, w-38, 27, active && !shown ? 750 : 600, WHITE);
    shown++;
  }
  if (!shown) {
    panel(GUIDE_X, y, GUIDE_WIDTH-5, 67, 10, active);
    label(s->pending ? "Loading…" : ch->name, GUIDE_X+20, y+16, GUIDE_WIDTH-50, 27, 600, MUTED);
  }
  hit_add(50, y, 1810, 67, focus, NULL, ROWS, pos);
}

static void grid(time_t now, float tab_y) {
  float axis = tab_y + 90, top = tab_y + 146;
  int visible = G.n - G.first < page_size() ? G.n - G.first : page_size();
  time_t base = now - now % INTERVAL + G.offset*INTERVAL;
  char clock[16], day[32];
  struct tm current, then;
  localtime_r(&now, &current);
  localtime_r(&base, &then);
  strftime(day, sizeof day, current.tm_yday == then.tm_yday ? "Today" : "%a %d %b", &then);
  label(G.query[0] ? G.query : day, 56, axis, 285, 28, 700, WHITE);
  for (int i = 0; i < 4; ++i) {
    format_time(base+i*INTERVAL, clock);
    label(clock, GUIDE_X+12+i*GUIDE_WIDTH/4.f, axis, 275, 28, 680, WHITE);
  }
  if (!visible && G.expanded)
    label(G.query[0] ? "No matching channels" : "No channels in this group", 56, top+30, 1600, 42, 700, WHITE);
  for (int i = 0; i < visible; ++i)
    schedule_row(G.first+i, top+i*72, base);
  if (base <= now && visible) {
    float x = GUIDE_X+(now-base)*GUIDE_WIDTH/7200.f;
    gfx_circle(x, top-9, 7, RGB(255,80,107));
    gfx_rect(x-1, top-9, 2, visible*72+11, RGBA(255,80,107,181));
  }
}

static void tiles(void) {
  int start = G.first;
  for (int i = 0; i < PER_PAGE*2 && i+start < G.n; ++i) {
    int pos = i+start;
    const XcChannel *ch = &xc_catalog()->channels[G.rows[pos]];
    float x = 56 + i%PER_PAGE*364, y = 552 + i/PER_PAGE*214;
    panel(x, y, 345, 196, 18, G.zone == ROWS && pos == G.selected);
    LiveCh live;
    xc_channel(G.rows[pos],&live);
    health(live.id,x+319,y+26);
    logo(ch, x+63, y+18, 218, 105);
    label(ch->name, x+18, y+143, 309, 24, 650, WHITE);
    hit_add(x, y, 345, 196, focus, NULL, ROWS, pos);
  }
}

void xt_draw(void) {
  if (!G.active || (!G.player && (player_open() || app_overlay != &overlay))) return;
  hit_shield(0, 0, SB_W, SB_H);
  if (G.mode != GUIDE) { form_draw(); return; }
  time_t now = time(NULL);
  uint32_t dark = RGB(10, 9, 15);
  float tab_y = G.expanded ? 102 : 462;
  if (G.expanded) {
    gfx_rect(0, 0, SB_W, SB_H, dark);
    gfx_rrect_v(0, 0, SB_W, 242, 0, RGB(32,26,56), dark);
  } else {
    if (!G.player) {
      gfx_rrect_h(0, 0, SB_W, 580, 0, dark, RGB(46,34,80));
      if (lpk_full_a() > 0) gfx_hole(0, 0, SB_W, 580, 0, lpk_full_a());
    }
    gfx_rrect_h(0, 0, 1350, 580, 0, col_alpha(dark,.94f), col_alpha(dark,0));
    gfx_rrect_v(0, 0, SB_W, 176, 0, BLACK_A(126), BLACK_A(0));
    gfx_rrect_v(0, 324, SB_W, 256, 0, col_alpha(dark,0), dark);
    gfx_rect(0, 580, SB_W, 500, dark);
  }
  heading(now);
  if (!G.expanded) hero(now);
  tabs(tab_y);
  if (G.tiles) tiles();
  else grid(now, tab_y);
  if (G.moving) {
    /* No underlying channel or header hits while placing a category. */
    hit_shield(0, 0, SB_W, tab_y);
    hit_shield(0, tab_y+62, SB_W, SB_H-tab_y-62);
    icon_draw("k_left", 57, 1007, 28, ACC2);
    icon_draw("k_right", 91, 1007, 28, ACC2);
    label("Move category", 135, 1004, 245, 26, 650, WHITE);
    gfx_ring(400, 1001, 62, 40, 10, 2, WHITE_A(194));
    label("OK", 411, 1006, 52, 23, 700, WHITE);
    label("Save", 479, 1004, 110, 26, 550, WHITE);
    gfx_ring(617, 1001, 88, 40, 10, 2, WHITE_A(194));
    label("Back", 630, 1006, 77, 23, 700, WHITE);
    label("Cancel", 722, 1004, 160, 26, 550, WHITE);
    hit_act(385, 985, 199, 73, move_action, K_OK, 0);
    hit_act(602, 985, 238, 73, move_action, K_BACK, 0);
    text_draw("This profile only", 1856, 1004, 25, 500, MUTED, 0, 520, ALIGN_RIGHT);
    return;
  }
  gfx_ring(56, 1001, 62, 40, 10, 2, WHITE_A(194));
  label("OK", 67, 1006, 52, 23, 700, WHITE);
  label(can_expand() ? "Expand" : G.zone == ROWS ? "Watch" : "Select", 136, 1004, 116, 26, 550, WHITE);
  gfx_circle(280, 1021, 13, RGB(37,210,93));
  label("Favorite", 309, 1004, 150, 26, 550, WHITE);
  gfx_circle(486, 1021, 13, RGB(69,142,255));
  label(G.tiles ? "Guide" : "Tiles", 515, 1004, 138, 26, 550, WHITE);
  label(G.zone == TABS ? "Hold OK to move" : G.expanded ? "Back to preview" : "Back", 655, 1004, 270, 26, 550, WHITE);
  gfx_circle(947,1021,7,RGB(68,220,162));
  label("Played",964,1006,115,23,550,MUTED);
  gfx_circle(1080,1021,7,RGB(255,197,84));
  label("Tuning",1097,1006,115,23,550,MUTED);
  gfx_circle(1213,1021,7,RGB(255,112,121));
  label("Failed",1230,1006,120,23,550,MUTED);
  char count[80];
  snprintf(count, sizeof count, "%d / %d channels", G.n ? G.selected+1 : 0, G.n);
  text_draw(count, 1856, 1004, 25, 500, MUTED, 0, 460, ALIGN_RIGHT);
}
