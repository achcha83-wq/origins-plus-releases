/* A short, profile-specific evening selection. Use the regular title page
   so that choosing a suggestion never starts playback without confirmation. */
#include "screens/tonight.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/hit.h"
#include "core/json.h"
#include "core/profiles.h"
#include "core/store.h"
#include "core/taste.h"
#include "ui/gfx.h"
#include "ui/img.h"
#include "ui/text.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

enum { MIX, FILMS, SHOWS, RELATED, SHUFFLE };
enum { PICKS = 64, VISIBLE = 7 };
typedef struct {
  Item items[PICKS];
  int n;
} Shelf;
static struct {
  char profile[64];
  Shelf mix, related;
  Item seed;
  int mode, button, cards, selected, first, pending, relatedPending, shuffled;
  unsigned random;
} view;
static unsigned generation;
static Screen page;

int tonight_active(void) {
  return app_overlay == &page;
}
static int current(void *context) {
  return (unsigned)(uintptr_t)context == generation && tonight_active() &&
         !strcmp(view.profile, profiles_active());
}
static void dismiss(void) {
  ++generation;
  if (tonight_active()) app_overlay = NULL;
  memset(&view, 0, sizeof view);
}
static int supported(const char *type) {
  return !strcmp(type, "movie") || !strcmp(type, "series");
}
static int started(const cJSON *state) {
  return js_num(state, "timesWatched", 0) > 0 || js_num(state, "flaggedWatched", 0) > 0 ||
         js_num(state, "overallTimeWatched", 0) > 0 || js_num(state, "timeOffset", 0) > 0;
}
static void offer(Shelf *s, const Item *it) {
  if (s->n >= PICKS || !it->id[0] || !it->name[0] || !supported(it->type) || taste_hidden(it->id) || it->cw ||
      !strcmp(it->id, view.seed.id) || started(js_obj(lib_get(it->id), "state")) || lib_item_watched(it))
    return;
  for (int i = 0; i < s->n; ++i)
    if (!strcmp(it->id, s->items[i].id)) return;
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
static int choices(const Item **out) {
  int n = 0;
  const Shelf *s = view.mode == RELATED ? &view.related : &view.mix;
  for (int i = 0; i < s->n; ++i) {
    const Item *it = &s->items[i];
    if (view.mode == FILMS && strcmp(it->type, "movie")) continue;
    if (view.mode == SHOWS && strcmp(it->type, "series")) continue;
    out[n++] = it;
  }
  return n;
}
static void reveal(int n) {
  if (view.selected < view.first) view.first = view.selected;
  if (view.selected >= view.first + VISIBLE) view.first = view.selected - VISIBLE + 1;
  if (view.first > n - VISIBLE) view.first = n > VISIBLE ? n - VISIBLE : 0;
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
  view.cards = cards;
  if (cards) {
    if (index != view.selected) view.shuffled = 0;
    view.selected = index;
  } else
    view.button = index;
}
static int key(int k) {
  if (!current((void *)(uintptr_t)generation)) {
    dismiss();
    return 1;
  }
  if (k == K_BACK || k == K_EXIT) {
    dismiss();
    return 1;
  }
  const Item *items[PICKS];
  int n = choices(items);
  int d = k == K_LEFT ? -1 : k == K_RIGHT ? 1 : 0;
  if (view.cards) {
    if (k == K_UP)
      view.cards = 0;
    else if (d && view.selected + d >= 0 && view.selected + d < n) {
      view.selected += d;
      view.shuffled = 0;
      reveal(n);
    } else if (k == K_OK && view.selected < n) {
      Item pick = *items[view.selected];
      dismiss();
      taste_row_opened(pick.id);
      app_open_item(&pick);
    }
  } else if (d) {
    int next = view.button + d;
    if (next == RELATED && !view.seed.id[0]) next += d;
    if (next >= MIX && next <= SHUFFLE) view.button = next;
  } else if (k == K_DOWN && n)
    view.cards = 1;
  else if (k == K_OK) {
    if (view.button == SHUFFLE)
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
static void draw(void) {
  if (!tonight_active()) return;
  if (strcmp(view.profile, profiles_active())) {
    dismiss();
    return;
  }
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
  text_draw("What can I watch tonight?", 72, 48, 42, 750, white, 0, 1300, ALIGN_LEFT);
  int loading = view.mode == RELATED ? view.relatedPending : view.pending;
  if (it) {
    snprintf(caption, sizeof caption, "%s%s%s%s", view.shuffled ? "Surprise pick    ·    " : "",
             !strcmp(it->type, "series") ? "Series" : "Movie", *it->metaLine ? "    ·    " : "",
             it->metaLine);
    text_draw(caption, 74, 155, 26, 650, ACC2, 0, 1000, ALIGN_LEFT);
    int size = 72;
    while (size > 46 && text_width(it->name, size, 800, 0) > 1060)
      size -= 2;
    text_draw(it->name, 70, 206, size, 800, white, 0, 1080, ALIGN_LEFT);
    text_draw_wrapped(it->description, 74, 310, 946, 3, 28, 450, WHITE_A(210), 0, ALIGN_LEFT, 39);
  } else
    text_draw(loading ? "Finding suggestions…" : "No new titles here yet. Try another selection.", 74, 232,
              38, 600, white, 0, 1500, ALIGN_LEFT);
  const char *labels[] = {"For you", "Movies", "Series", "Because you watched", "Surprise Me"};
  float x = 74;
  for (int i = MIX; i <= SHUFFLE; ++i) {
    if (i == RELATED && !view.seed.id[0]) continue;
    const char *name = labels[i];
    if (i == RELATED) {
      snprintf(caption, sizeof caption, "%s %s", name, view.seed.name);
      name = caption;
    }
    float w = text_width(name, 28, 650, 0) + 62;
    if (w > 760) w = 760;
    int on = !view.cards && i == view.button;
    gfx_rrect(x, 470, w, 66, 33, on ? white : i == view.mode ? ACC : WHITE_A(24));
    if (i == SHUFFLE && !on) gfx_ring(x, 470, w, 66, 33, 2, ACC2);
    text_draw(name, x + 31, 484, 28, 650, on ? ink : white, 0, w - 60, ALIGN_LEFT);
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
  text_draw(view.cards ? "OK   View details      ↑   Options      Back   Close"
                       : "OK   Select      ↓   Browse      Back   Close",
            74, 990, 25, 550, WHITE_A(195), 0, 1260, ALIGN_LEFT);
  if (n) {
    snprintf(count, sizeof count, "%d / %d", view.selected + 1, n);
    text_draw(count, 1844, 990, 25, 600, WHITE_A(195), 0, 290, ALIGN_RIGHT);
  }
}
static Screen page = {.key = key, .draw = draw};
