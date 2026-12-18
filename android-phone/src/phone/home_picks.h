#ifndef SB_HOME_PICKS_H
#define SB_HOME_PICKS_H
#include "core/taste.h"
#include "core/catalog_genres.h"
#include <string.h>
#include <time.h>

/* Rank the visible Home catalogues locally while the recommendation graph
   is unavailable. Borrow input only for this call: catalogue callbacks can
   replace entire rows, and changing profiles replaces the library. */
typedef struct {
  const Item *title;
  int score, order;
} HomePick;

static int home_pick_order(const void *a, const void *b) {
  const HomePick *x = a, *y = b;
  return x->score == y->score ? x->order - y->order : y->score - x->score;
}
static int home_pick_started(const cJSON *entry) {
  const cJSON *s = js_obj(entry, "state");
  return js_num(s, "timesWatched", 0) > 0 || js_num(s, "flaggedWatched", 0) > 0 ||
         js_bool(s, "flaggedWatched", 0) || js_num(s, "timeOffset", 0) > 0 ||
         js_num(s, "overallTimeWatched", 0) > 0 || js_num(s, "timeWatched", 0) > 0;
}
static int home_pick_weight(int mark) {
  return mark == TASTE_LOVE ? 5 : mark == TASTE_LIKE ? 3 : mark == TASTE_NO ? -3 : 0;
}
static int home_pick_limit(int n, int max) { return n > max ? max : n < -max ? -max : n; }
static void home_picks(ItemList *out, int limit, int filter, const ItemList **rows, int count,
                       const cJSON *lib, const cJSON *marks, const cJSON *hidden,
                       const cJSON *rest, double now) {
  enum { MAX_CANDIDATES = 512, PER_ROW = 32 };
  HomePick picks[MAX_CANDIDATES];
  int n = 0, types[2] = {0}, genres[CATALOG_GENRE_COUNT] = {0};
  const cJSON *v;
  cJSON_ArrayForEach(v, marks)
    types[!strcmp(js_str(v, "ty", ""), "series")] += home_pick_weight((int)js_num(v, "m", 0));
  cJSON_ArrayForEach(v, lib) {
    const char *type = js_str(v, "type", "");
    if ((!strcmp(type, "movie") || !strcmp(type, "series")) && home_pick_started(v))
      types[!strcmp(type, "series")]++;
  }
  for (int i = 0; i < count && n < MAX_CANDIDATES; i++) {
    const ItemList *row = rows[i];
    int begin = n, affinity = 0;
    for (int k = 0; k < row->n && k < PER_ROW && n < MAX_CANDIDATES; k++) {
      const Item *it = &row->items[k];
      int series = !strcmp(it->type, "series");
      if ((!series && strcmp(it->type, "movie")) || !it->id[0] || !it->name[0]) continue;
      const cJSON *entry = cJSON_GetObjectItemCaseSensitive(lib, it->id);
      int mark = taste_mark(it->id), started = home_pick_started(entry);
      int weight = mark ? home_pick_weight(mark) : started;
      if (weight) {
        affinity += weight;
        for (unsigned g = 0; g < CATALOG_GENRE_COUNT; g++)
          if (it->genreMask & (1u << g)) genres[g] += weight;
      }
      if (mark || started || (entry && !js_bool(entry, "removed", 1)) || !it->poster[0] ||
          (filter && series != (filter == 1)) || cJSON_GetObjectItemCaseSensitive(hidden, it->id) ||
          js_num(cJSON_GetObjectItemCaseSensitive(rest, it->id), "z", 0) > now) continue;
      /* Interleave catalogues for a new viewer instead of copying row one. */
      int type_bias = home_pick_limit(types[series] - types[!series], 6);
      picks[n] = (HomePick){it, type_bias * 2 - k * 4, n};
      n++;
    }
    for (int j = begin; j < n; j++) picks[j].score += home_pick_limit(affinity, 6) * 2;
  }
  for (int j = 0; j < n; j++) {
    int match = 0;
    for (unsigned g = 0; g < CATALOG_GENRE_COUNT; g++)
      if (picks[j].title->genreMask & (1u << g)) match += genres[g];
    picks[j].score += home_pick_limit(match, 8) * 2;
  }
  qsort(picks, (size_t)n, sizeof *picks, home_pick_order);
  for (int i = 0; i < n && out->n < limit; i++) {
    int j = 0;
    while (j < out->n && strcmp(picks[i].title->id, out->items[j].id)) j++;
    if (j == out->n) out->items[out->n++] = *picks[i].title;
  }
  out->total = out->n;
}
#endif
