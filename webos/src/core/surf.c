/* Trailer Surf. All events, including network completions, run on the UI thread.
   Candidate metadata and signed playback URLs live for this visit only. */
#include "core/surf.h"
#include "core/app.h"
#include "core/discovery.h"
#include "core/json.h"
#include "core/keys.h"
#include "core/net.h"
#include "core/store.h"
#include "core/taste.h"
#include "screens/player.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/icon.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <stdint.h>

extern int app_behind(void);
enum { POOL = 320, SURF_HISTORY = 48, AHEAD = 3, CAST = 6, MAX_PAGES = 12 };
enum { BROWSE, ACTIONS, TIME_PICK, PEOPLE };
enum { WATCH, SAVE, LIKE, LOVE, MORE, DETAILS, TIME, GROUP, UNDO, ACTION_COUNT };
static const int limits[] = {0, 15, 30, 45, 60, 90, 120};
static const char *const times[] = {"Any time", "15 min", "30 min", "45 min", "1 hour", "90 min", "2 hours"};
typedef struct {
  Item item;
  DcFacts facts;
  unsigned actors[CAST];
  char genre[48];
  float trend, random;
  int used, series;
} Pick;
typedef struct {
  int index, order;
  unsigned job;
  Trailer clip;
  double at;
} Slot;
typedef struct {
  SurfOptions opt;
  char profile[12], account[128];
  unsigned peopleHash, seed;
  Discovery model;
  int pending, page, received, trained, learning, seedJobs, n, scanned, failures;
  double until, started, lastMove, pos, dur, hint, messageUntil, hold;
  unsigned requests[2];
  Pick pool[POOL], back[SURF_HISTORY], now;
  int backN, cursor, playing, shown, state, order, manual;
  unsigned waitBack;
  Slot slots[AHEAD];
  unsigned historyGenres[DC_GENRES], actors[128];
  float quiet[DC_GENRES], live[DC_GENRES];
  int historyN, actorN;
  char anchor[256], notice[160], reason[280], empty[180];
  unsigned similar;
  int menu, row, resume, held, finger, count, checked[PROF_MAX];
  char people[PROF_MAX][12];
  float x, y;
  Item undo;
  int undoMark;
} Surf;
static Surf *s;
static uintptr_t serial, watchRequest;
static void start_catalogue(void);
static void open_menu(int menu);
static void navigate(int dir);
static void feedback(int end);
static void hint(const char *text) {
  snprintf(s->notice, sizeof s->notice, "%s", text);
  s->messageUntil = app_now() + 2.3;
  s->hint = app_now() + 4.8;
}
static int same_user(void) {
  return s && !strcmp(profiles_active(), s->profile) && !strcmp(sb_user_id(), s->account) &&
         profiles_list_hash() == s->peopleHash;
}
static int valid(void *ud) { return (uintptr_t)ud == serial && same_user(); }
int surf_active(void) { return s != NULL; }
static unsigned actor(const char *name) {
  if (!name || !*name)
    return 0;
  unsigned h = 2166136261u;
  while (*name)
    h = (h ^ (unsigned char)*name++) * 16777619u;
  return h;
}
static void read_cast(unsigned *out, const cJSON *m) {
  int i = 0;
  const cJSON *a;
  cJSON_ArrayForEach(a, js_arr(m, "cast")) {
    unsigned h = actor(cJSON_IsString(a) ? a->valuestring : js_str(a, "name", ""));
    if (h)
      out[i++] = h;
    if (i == CAST)
      break;
  }
}
static void learn_watch(const cJSON *m) {
  if (!m || s->historyN >= 40)
    return;
  DcFacts f;
  dc_facts(&f, m);
  for (int g = 0; g < DC_GENRES; ++g)
    if (f.genres & (1u << g))
      ++s->historyGenres[g];
  unsigned cast[CAST] = {0};
  read_cast(cast, m);
  for (int i = 0; i < CAST && cast[i] && s->actorN < 128; ++i)
    s->actors[s->actorN++] = cast[i];
  if (f.genres || cast[0])
    ++s->historyN;
}
static void learn_seeds(cJSON *m, void *ud) {
  if (!valid(ud) || s->trained)
    return;
  if (m) {
    const char *id = js_str(m, "id", js_str(m, "imdb_id", ""));
    for (int j = 0; j < s->model.viewers; ++j)
      dc_enrich(&s->model.audience[j], id, m);
    if (!s->opt.count)
      learn_watch(m);
  }
  --s->learning;
}
static void learn_history(const cJSON *tree) {
  const cJSON *e;
  cJSON_ArrayForEach(e, js_obj(tree, "lib")) {
    const cJSON *st = js_obj(e, "state");
    if (!(js_num(st, "timeOffset", 0) > 0 || js_num(st, "timesWatched", 0) > 0 ||
          js_num(st, "overallTimeWatched", 0) > 0 || js_num(st, "flaggedWatched", 0) > 0))
      continue;
    const char *id = js_str(e, "_id", e->string), *ty = js_str(e, "type", "");
    if (!id || !dc_title_id(id) || (strcmp(ty, "movie") && strcmp(ty, "series")))
      continue;
    const cJSON *m = sb_meta_cached(ty, id);
    if (m)
      learn_watch(m);
    else {
      learn_watch(e);
      if (s->seedJobs++ < 4) {
        ++s->learning;
        sb_meta(ty, id, learn_seeds, (void *)serial);
      }
    }
  }
}
static int learn(const char *id) {
  const Profile *p = profiles_get(id);
  int here = !strcmp(id, s->profile);
  if (!here && (!p || p->del || p->pin[0]))
    return 0;
  if (p && p->kids)
    s->model.family = 1;
  char path[1200];
  cJSON *file = NULL;
  const cJSON *tree = here                     ? store_tree(0)
                      : !strcmp(id, PROF_MAIN) ? store_tree(1)
                                               : (file = store_peek_json(profiles_file_of(id, path, sizeof path)));
  int ok = cJSON_IsObject(tree);
  if (ok)
    dc_learn(&s->model, tree);
  if (ok && !s->opt.count)
    learn_history(tree);
  cJSON_Delete(file);
  return ok;
}
static int seen(const char *id) {
  return cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(store_node("surfSeen"), id));
}
static void remember(const char *id) {
  if (seen(id) || !dc_title_id(id))
    return;
  const cJSON *old = store_node("surfSeen");
  cJSON *now = cJSON_IsObject(old) ? cJSON_Duplicate(old, 1) : cJSON_CreateObject();
  if (!now)
    return;
  cJSON_AddNumberToObject(now, id, (double)time(NULL));
  /* Bound encrypted activity and reclaim oldest entries across device merges. */
  while (cJSON_GetArraySize(now) > 1000) {
    cJSON *v, *first = now->child;
    cJSON_ArrayForEach(v, now) if (v->valuedouble < first->valuedouble) first = v;
    cJSON_Delete(cJSON_DetachItemViaPointer(now, first));
  }
  store_set_node("surfSeen", now);
}
static void learn_clip(float *weights, unsigned mask, float change) {
  for (int g = 0; g < DC_GENRES; g++)
    if (mask & (1u << g))
      weights[g] = fmaxf(-1, fminf(1, weights[g] + change));
}
static void catalogue(int code, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!valid(ud))
    return;
  cJSON *root = code == 200 ? net_json(body) : NULL;
  const cJSON *m, *items = js_arr(root, "metas");
  int rank = 0;
  time_t today = time(NULL);
  struct tm *date = localtime(&today);
  int year = date ? date->tm_year + 1900 : 0;
  cJSON_ArrayForEach(m, items) {
    ++rank;
    const char *id = js_str(m, "id", ""), *type = js_str(m, "type", "");
    if (!dc_title_id(id) || strlen(id) < 7 || strlen(id) > 12 || (strcmp(type, "movie") && strcmp(type, "series")))
      continue;
    int series = !strcmp(type, "series");
    if (s->opt.kind && s->opt.kind != 1 + series)
      continue;
    DcFacts f;
    dc_facts(&f, m);
    if (!s->opt.count) {
      const cJSON *q = cJSON_GetObjectItemCaseSensitive(store_node("tasteQuiet"), id);
      if (cJSON_IsArray(q))
        learn_clip(s->quiet, f.genres, (float)cJSON_GetNumberValue(cJSON_GetArrayItem(q, 0)));
    }
    if (taste_hidden(id) || seen(id) || (s->opt.minutes && (!f.minutes || f.minutes > s->opt.minutes)))
      continue;
    int dup = 0;
    for (int k = 0; k < s->n; ++k)
      if (!strcmp(s->pool[k].item.id, id)) {
        dup = 1;
        break;
      }
    if (dup || s->n == POOL)
      continue;
    Pick *p = &s->pool[s->n];
    sb_fill_item(&p->item, m, type);
    if (!p->item.name[0] || lib_item_watched(&p->item))
      continue;
    p->facts = f;
    const cJSON *genre = cJSON_GetArrayItem(js_arr(m, "genres"), 0);
    if (cJSON_IsString(genre) && strlen(genre->valuestring) < sizeof p->genre)
      strcpy(p->genre, genre->valuestring);
    p->series = series;
    if (series && year && f.year >= year)
      p->series = 2;
    read_cast(p->actors, m);
    p->trend = 1.f / (1.f + rank * .032f + s->page * .15f);
    s->seed = s->seed * 1664525u + 1013904223u;
    p->random = (float)(s->seed >> 8) / 16777216.f;
    ++s->n;
    s->scanned = 0;
  }
  if (rank)
    ++s->received;
  if (root)
    net_json_free(root);
  --s->pending;
}
static void start_catalogue(void) {
  int skip = s->page++ * 50;
  s->pending = s->opt.kind ? 1 : 2;
  s->received = 0;
  for (int t = 1; t <= 2; t++) {
    if (s->opt.kind && s->opt.kind != t)
      continue;
    char url[200];
    snprintf(url, sizeof url, CINEMETA "/catalog/%s/top/skip=%d.json", t == 1 ? "movie" : "series", skip);
    s->requests[t - 1] = net_get_timeout(url, 9000, catalogue, (void *)serial);
  }
}
/* Each ten fresh picks have six taste slots, two history slots, one trending
   and one wildcard. All lanes honour group vetoes, time limits and kids mode. */
static float rank_pick(const Pick *p, int lane) {
  float fit = dc_score(&s->model, &p->facts, &p->item);
  if (fit < 0)
    return -1;
  float history = 0, learned = 0;
  unsigned mask = p->facts.genres;
  for (int g = 0; g < DC_GENRES; g++)
    if (mask & (1u << g)) {
      history += s->historyGenres[g] / (float)(1 + s->historyN);
      learned += s->live[g] + s->quiet[g] * .2f;
    }
  for (int i = 0; i < CAST && p->actors[i]; i++)
    for (int j = 0; j < s->actorN; j++)
      if (s->actors[j] == p->actors[i])
        history += .4f;
  if (s->similar) {
    unsigned both = mask & s->similar;
    fit += 4.f * __builtin_popcount(both) / __builtin_popcount(mask | s->similar);
  }
  float score = fit + .35f * learned + .10f * p->random;
  if (lane == 2 || lane == 7)
    score += s->opt.count ? fit : history;
  else if (lane == 4)
    score = score * .4f + p->trend;
  else if (lane == 9)
    score = score * .2f + p->random;
  return fmaxf(.001f, score);
}
static int choose(int lane) {
  int best = -1;
  float top = -1;
  for (int i = 0; i < s->n; i++) {
    const Pick *p = &s->pool[i];
    if (p->used || taste_hidden(p->item.id) || seen(p->item.id))
      continue;
    float score = rank_pick(p, lane);
    if (score > top) {
      top = score;
      best = i;
    }
  }
  return best;
}
static void clip_done(const Trailer *t, const char *err, void *ud) {
  (void)err;
  uintptr_t key = (uintptr_t)ud;
  if (!valid((void *)(key >> 2)))
    return;
  Slot *slot = &s->slots[key & 3];
  slot->job = 0;
  if (t && t->url[0]) {
    slot->clip = *t;
    slot->at = app_now();
  } else {
    slot->index = -1;
    ++s->failures;
  }
}
static void release_slot(Slot *slot) {
  if (slot->job)
    trailer_cancel(slot->job);
  slot->job = 0;
  slot->index = -1;
  slot->clip.url[0] = 0;
}
static void clear_ahead(int rerank) {
  for (int i = 0; i < AHEAD; i++) {
    Slot *a = &s->slots[i];
    if (rerank && a->index >= 0)
      s->pool[a->index].used = 0;
    release_slot(a);
  }
}
static void reset_slots(void) {
  clear_ahead(1);
  s->scanned = 0;
  s->order = s->manual;
}
static void fill(void) {
  if (!s->trained) {
    if (s->learning && app_now() < s->until)
      return;
    dc_normalize(&s->model);
    s->trained = 1;
    if (s->model.group) {
      int rated = 0;
      for (int i = 0; i < s->model.viewers; i++)
        rated += s->model.audience[i].signals;
      if (!rated) {
        snprintf(s->empty, sizeof s->empty, "Like or Love a few titles before watching together");
        return;
      }
    }
  }
  if ((s->pending && (!s->n || app_now() - s->started < 1.5)) || s->empty[0])
    return;
  int count = 0;
  for (int k = 0; k < AHEAD; k++) {
    Slot *a = &s->slots[k];
    if (a->index < 0)
      continue;
    const char *id = s->pool[a->index].item.id;
    if (seen(id) || taste_hidden(id))
      release_slot(a);
    else
      ++count;
  }
  /* Only one decoder. Resolve and warm two HLS playlists while the current
     trailer plays. Do not start parallel video streams or background loads. */
  int need = s->playing ? 2 : 3;
  for (int k = 0; k < AHEAD && count < need && s->failures < 12; k++) {
    Slot *a = &s->slots[k];
    if (a->index >= 0)
      continue;
    if (s->scanned)
      break;
    int id = choose(s->order % 10);
    if (id < 0) {
      s->scanned = 1;
      break;
    }
    Pick *p = &s->pool[id];
    p->used = 1;
    a->index = id;
    a->order = s->order++;
    a->at = app_now();
    a->job = trailer_surf(p->item.id, p->series, clip_done, (void *)((serial << 2) | k));
    if (!a->job) {
      a->index = -1;
      ++s->failures;
    } else
      ++count;
  }
  if (count || s->playing || s->pending)
    return;
  if (s->scanned && s->received && s->page < MAX_PAGES && s->failures < 12) {
    memset(s->pool, 0, sizeof s->pool);
    s->n = s->scanned = 0;
    start_catalogue();
  } else if (s->scanned || s->failures >= 12) {
    const char *msg = !s->received        ? "Couldn’t load the catalogue"
                      : s->failures >= 12 ? "No playable trailers found"
                      : s->opt.count      ? "No more shared picks. Try another group"
                                          : "No more new trailers for these filters";
    snprintf(s->empty, sizeof s->empty, "%s", msg);
  }
}
static void describe(void) {
  unsigned mask = s->now.facts.genres;
  const char *why = NULL;
  int best = 0, loved = 0;
  for (int i = 0; i < s->model.viewers; i++) {
    const cJSON *e;
    cJSON_ArrayForEach(e, s->model.audience[i].liked) {
      int weight = js_num(e, "m", 0);
      int score = __builtin_popcount(mask & (unsigned)js_num(e, "genres", 0)) * weight;
      const char *name = js_str(e, "name", "");
      if (score > best && name[0]) {
        why = name;
        best = score;
        loved = weight == TASTE_LOVE;
      }
    }
  }
  if (s->anchor[0] && (s->similar & mask))
    snprintf(s->reason, sizeof s->reason, "More like %s", s->anchor);
  else if (s->opt.count)
    snprintf(s->reason, sizeof s->reason, "Watch Together   /   %d viewers", s->opt.count);
  else if (why)
    snprintf(s->reason, sizeof s->reason, "Because you %s %s", loved ? "loved" : "liked", why);
  else
    snprintf(s->reason, sizeof s->reason, "%s", s->now.trend > .45f ? "Trending now" : "A new pick for you");
}
static void play(const Trailer *clip) {
  const Item *it = &s->now.item;
  Stream stream = {0};
  snprintf(stream.url, sizeof stream.url, "%s", clip->url);
  snprintf(stream.name, sizeof stream.name, "%s", clip->name[0] ? clip->name : "Trailer");
  player_next_art(it->name, it->poster, it->background, it->logo);
  player_trailer_subs(clip->subs, clip->nsubs);
  player_fallback(clip->alt);
  s->playing = 1;
  s->shown = s->state = 0;
  s->pos = s->dur = 0;
  s->lastMove = s->started = app_now();
  s->hint = app_now() + 5;
  s->empty[0] = 0;
  describe();
  app_play(&stream, "other", it->id, it->id, 0);
}
static void back_ready(const Trailer *clip, const char *err, void *ud) {
  (void)err;
  if (!valid(ud))
    return;
  s->waitBack = 0;
  if (clip)
    play(clip);
  else {
    hint("That trailer is unavailable");
    ++s->cursor;
  }
}
static void feedback(int end) {
  if (!s->shown || !same_user())
    return;
  s->shown = 0;
  const Item *it = &s->now.item;
  if (end || (s->dur > 0 && s->pos >= .9 * s->dur)) {
    taste_quiet(it->id, it->type, TQ_TRAILER_END);
    learn_clip(s->live, s->now.facts.genres, .18f);
  } else if (s->pos <= 3.0 && taste_mark(it->id) < TASTE_LIKE && !lib_has(it->id)) {
    taste_quiet(it->id, it->type, TQ_TRAILER_QUIT);
    learn_clip(s->live, s->now.facts.genres, -.07f);
  }
}
static void navigate(int dir) {

  int dest = s->cursor + dir;
  while (dest >= 0 && dest < s->backN && taste_hidden(s->back[dest].item.id))
    dest += dir;
  if (dest < 0) {
    hint("You’re at the first trailer");
    return;
  }
  if (s->waitBack) {
    trailer_cancel(s->waitBack);
    s->waitBack = 0;
  }
  if (s->playing)
    feedback(0);
  s->empty[0] = 0;
  s->playing = 0;
  s->held = s->finger = 0;
  s->menu = BROWSE;
  if (dest < s->backN) {
    s->cursor = dest;
    s->now = s->back[dest];
    player_prepare("other", s->now.item.id, s->now.item.id, "Trailer Surf");
    s->waitBack = trailer_surf(s->now.item.id, s->now.series, back_ready, (void *)serial);
  } else {
    s->cursor = s->backN;
    Slot *warm = NULL;
    for (int k = 0; k < AHEAD; k++) {
      Slot *a = &s->slots[k];
      if (a->index < 0 || a->job || !a->clip.url[0] || app_now() - a->at > 900)
        continue;
      const char *id = s->pool[a->index].item.id;
      if (!seen(id) && !taste_hidden(id) && (!warm || a->order < warm->order))
        warm = a;
    }
    if (warm && !app_behind()) {
      s->now = s->pool[warm->index];
      play(&warm->clip);
      release_slot(warm);
    } else
      player_prepare("other", "surf", "surf", "Trailer Surf");
  }
  s->started = app_now();
}
void surf_next(int finished) {
  if (!s)
    return;
  if (!finished && s->state == 5) {
    s->shown = 0;
    ++s->failures;
  }
  if (finished)
    feedback(1);
  navigate(1);
}
void surf_stop(void) {
  if (!s)
    return;
  feedback(0);
  ++serial;
  ++watchRequest;
  for (int i = 0; i < 2; i++)
    if (s->requests[i])
      net_cancel(s->requests[i]);
  if (s->waitBack)
    trailer_cancel(s->waitBack);
  clear_ahead(0);
  dc_clear(&s->model);
  free(s);
  s = NULL;
}
static void begin(const SurfOptions *options) {
  SurfOptions opt = options ? *options : (SurfOptions){0};
  surf_stop();
  s = calloc(1, sizeof *s);
  if (!s) {
    if (player_open())
      player_close();
    return;
  }
  ++serial;
  s->opt = opt;
  s->seed = (unsigned)time(NULL) ^ (unsigned)(app_now() * 1000);
  snprintf(s->account, sizeof s->account, "%s", sb_user_id());
  snprintf(s->profile, sizeof s->profile, "%s", profiles_active());
  s->peopleHash = profiles_list_hash();
  s->cursor = -1;
  const Profile *owner = profiles_get(s->profile);
  if (owner && owner->kids)
    s->model.family = 1;
  clear_ahead(0);
  player_prepare("other", "surf", "surf", "Trailer Surf");
  s->model.group = 1; /* collect missing rated seeds for solo visits too */
  for (int i = 0; i < (opt.count ? opt.count : 1); i++) {
    if (!learn(opt.count ? opt.people[i] : s->profile)) {
      snprintf(s->empty, sizeof s->empty, "A viewer is unavailable. Choose another group");
      return;
    }
  }
  s->model.group = opt.count > 1;
  s->until = app_now() + 2.5;
  s->started = app_now();
  for (int i = 0; i < s->model.viewers; i++) {
    DcViewer *v = &s->model.audience[i];
    for (int j = 0; j < v->nseeds; j++) {
      ++s->learning;
      sb_meta(v->seeds[j].series ? "series" : "movie", v->seeds[j].id, learn_seeds, (void *)serial);
    }
  }
  start_catalogue();
}
void surf_open(const SurfOptions *options) {
  if (options && (options->count < 0 || options->count > PROF_MAX))
    return;
  if (!player_open() && !s && !app_behind())
    begin(options);
}
/* Wait until the trailer decoder and the phone's close transition have both
   finished before asking the ordinary title player for an actual stream. */
static struct {
  Item item;
  char owner[12], account[128];
  int pending, watch;
} handoff;
static void watch_meta(cJSON *m, void *ud) {
  if (!same_user() || (uintptr_t)ud != watchRequest || s->menu != ACTIONS || (s->row != WATCH && s->row != DETAILS))
    return;
  const cJSON *v, *first = NULL;
  cJSON_ArrayForEach(v, js_arr(m, "videos")) {
    int a = js_num(v, "season", 0), b = js_num(v, "episode", js_num(v, "number", 0));
    if (a <= 0 || b <= 0 || !*js_str(v, "id", ""))
      continue;
    if (!first || a < js_num(first, "season", 0) ||
        (a == js_num(first, "season", 0) && b < js_num(first, "episode", js_num(first, "number", 0))))
      first = v;
  }
  handoff.item = s->now.item;
  int series = !strcmp(handoff.item.type, "series");
  handoff.watch = s->row == WATCH && (!series || first);
  snprintf(handoff.item.videoId, sizeof handoff.item.videoId, "%s",
           handoff.watch ? (series ? js_str(first, "id", "") : handoff.item.id) : "");
  snprintf(handoff.owner, sizeof handoff.owner, "%s", s->profile);
  snprintf(handoff.account, sizeof handoff.account, "%s", s->account);
  handoff.pending = 1;
  s->shown = 0;
  player_close();
}
static void save(void) {
  const Item *it = &s->now.item;
  if (!lib_has(it->id))
    lib_toggle(it);
  hint(lib_has(it->id) ? "Saved to your watchlist" : "Couldn’t save this title");
}
static void open_menu(int menu) {
  if (s->menu == BROWSE && menu) {
    s->resume = s->playing && s->state != 3;
    if (s->resume)
      player_cast(1, 0);
  }
  ++watchRequest;
  s->menu = menu;
  s->row = 0;
  if (menu == TIME_PICK) {
    for (int i = 0; i < 7; i++)
      if (s->opt.minutes == limits[i])
        s->row = i;
  } else if (menu == PEOPLE) {
    s->count = 0;
    int any = 0, here = 0;
    for (int i = 0; i < profiles_count() && s->count < PROF_MAX; i++) {
      const Profile *p = profiles_at(i);
      if (!p || p->del || (p->pin[0] && strcmp(p->id, s->profile)))
        continue;
      int at = s->count++;
      snprintf(s->people[at], 12, "%s", p->id);
      if (!strcmp(p->id, s->profile))
        here = at;
      s->checked[at] = js_bool(store_node("watchGroup"), p->id, 0);
      any += s->checked[at];
    }
    if (!any)
      s->checked[here] = 1;
  } else if (!menu) {
    if (s->resume && s->playing)
      player_cast(2, 0);
    s->resume = 0;
    s->hint = app_now() + 4;
  }
}
static int rows(void) {
  if (s->menu == PEOPLE)
    return s->count + 2;
  if (s->menu == TIME_PICK)
    return 7;
  return ACTION_COUNT - (!s->undo.id[0]) - (s->playing ? 0 : TIME);
}
static void action(void) {
  int row = s->row;
  SurfOptions opt = s->opt;
  if (s->menu == TIME_PICK) {
    opt.minutes = limits[row];
    if (opt.minutes == s->opt.minutes)
      open_menu(BROWSE);
    else
      begin(&opt);
    return;
  }
  if (s->menu == PEOPLE) {
    if (row < s->count) {
      s->checked[row] ^= 1;
      return;
    }
    opt.count = 0;
    if (row == s->count) {
      for (int i = 0; i < s->count; i++)
        if (s->checked[i])
          strcpy(opt.people[opt.count++], s->people[i]);
      if (opt.count < 2) {
        hint("Select at least two viewers");
        return;
      }
      cJSON *saved = cJSON_CreateObject();
      for (int i = 0; i < opt.count; i++)
        cJSON_AddBoolToObject(saved, opt.people[i], 1);
      store_set_node("watchGroup", saved);
    }
    begin(&opt);
    return;
  }
  if (!s->playing)
    row += TIME;
  if (row == TIME) {
    open_menu(TIME_PICK);
    return;
  }
  if (row == GROUP) {
    open_menu(PEOPLE);
    return;
  }
  if (row == UNDO) {
    taste_set_mark(s->undo.id, s->undo.type, s->undoMark);
    s->undo.id[0] = 0;
    hint("Restored. Go up to replay");
    open_menu(BROWSE);
    return;
  }
  if (!s->playing) {
    hint("Choose a trailer first");
    return;
  }
  Item *it = &s->now.item;
  if (row == WATCH || row == DETAILS) {
    if (row == WATCH && !strcmp(it->type, "series")) {
      hint("Finding the first episode…");
      sb_meta(it->type, it->id, watch_meta, (void *)++watchRequest);
    } else
      watch_meta(NULL, (void *)++watchRequest);
    return;
  }
  if (row == SAVE)
    save();
  if (row == LIKE || row == LOVE) {
    int mark = row == LOVE ? TASTE_LOVE : TASTE_LIKE;
    taste_set_mark(it->id, it->type, mark);
    learn_clip(s->live, s->now.facts.genres, row == LOVE ? .75f : .45f);
    hint(row == LOVE ? "Loved" : "Liked");
    reset_slots();
  }
  if (row == MORE) {
    s->similar = s->now.facts.genres;
    snprintf(s->anchor, sizeof s->anchor, "%s", it->name);
    reset_slots();
    hint("Finding similar titles");
    surf_next(0);
    return;
  }
  open_menu(BROWSE);
}
void surf_key(int k, int down) {
  if (!same_user())
    return;
  if (!down) {
    if (k == K_OK && s->held) {
      s->held = 0;
      if (s->empty[0]) {
        begin(&s->opt);
        return;
      }
      if (s->playing)
        player_cast(s->state == 3 ? 2 : 1, 0);
      s->hint = app_now() + 4;
    }
    return;
  }
  app_touch();
  if (k == K_EXIT || k == K_STOP) {
    player_close();
    return;
  }
  if (k == K_BACK) {
    if (s->menu)
      open_menu(BROWSE);
    else
      player_close();
    return;
  }
  if (s->menu) {
    if (k >= K_LEFT && k <= K_DOWN)
      ++watchRequest;
    if (k == K_DOWN || k == K_RIGHT)
      s->row = (s->row + 1) % rows();
    if (k == K_UP || k == K_LEFT)
      s->row = (s->row + rows() - 1) % rows();
    if (k == K_OK)
      action();
    return;
  }
  if (k == K_INFO) {
    open_menu(ACTIONS);
    return;
  }
  if (k == K_UP || k == K_CH_UP) {
    navigate(-1);
    return;
  }
  if (k == K_DOWN || k == K_CH_DOWN) {
    if (s->playing)
      surf_next(0);
    else {
      int oldest = -1;
      for (int i = 0; i < AHEAD; i++)
        if (s->slots[i].index >= 0 && (oldest < 0 || s->slots[i].order < s->slots[oldest].order))
          oldest = i;
      if (oldest >= 0)
        release_slot(&s->slots[oldest]);
      if (s->waitBack)
        navigate(1);
    }
    return;
  }
  if (k == K_OK) {
    s->held = 1;
    s->hold = app_now();
    return;
  }
  if (!s->playing)
    return;
  if (k == K_RIGHT)
    save();
  if (k == K_LEFT) {
    Item *it = &s->now.item;
    s->undo = *it;
    s->undoMark = taste_mark(it->id);
    taste_set_mark(it->id, it->type, TASTE_NO);
    learn_clip(s->live, s->now.facts.genres, -.5f);
    hint("Not interested   ·   Undo in options");
    surf_next(0);
  }
  if (k == K_PLAY || k == K_PLAYPAUSE || k == K_PAUSE)
    player_cast(k == K_PLAY || (k == K_PLAYPAUSE && s->state == 3) ? 2 : 1, 0);
}
void surf_tick(void) {
  if (handoff.pending && !player_open()) {
    handoff.pending = 0;
    if (app_behind() || strcmp(profiles_active(), handoff.owner) || strcmp(sb_user_id(), handoff.account))
      return;
    Item it = handoff.item;
    memset(&handoff, 0, sizeof handoff);
    app_overlay_close();
    if (it.videoId[0])
      player_choose_best(it.type, it.id, it.videoId);
    else
      app_open_item(&it);
    return;
  }
  if (!s)
    return;
  if (!same_user()) {
    player_close();
    return;
  }
  if (!player_open() || player_closing()) {
    surf_stop();
    return;
  }
  double now = app_now();
  if (app_behind()) {
    s->lastMove = now;
    s->held = s->finger = 0;
    return;
  }
  if (s->held && now - s->hold >= .55) {
    s->held = 0;
    s->finger = 0;
    open_menu(ACTIONS);
  }
  if (s->menu) {
    if (s->playing && player_cast_state(&s->pos, &s->dur, NULL, 0) == 2)
      player_cast(1, 0);
    s->lastMove = now;
    return;
  }
  if (s->playing) {
    double last = s->pos;
    s->state = player_cast_state(&s->pos, &s->dur, NULL, 0);
    if (s->state == 3 || s->pos > last)
      s->lastMove = now;
    if (!s->shown && s->state == 2 && player_live()) {
      s->shown = 1;
      s->hint = now + 5;
      s->failures = 0;
      remember(s->now.item.id);
      if (s->cursor >= s->backN || !s->backN) {
        if (s->backN == SURF_HISTORY) {
          memmove(s->back, s->back + 1, (SURF_HISTORY - 1) * sizeof(Pick));
          --s->backN;
        }
        s->cursor = s->backN;
        s->back[s->backN++] = s->now;
        ++s->manual;
      }
    }
    if (s->state == 5 && now - s->lastMove > 1.0) {
      surf_next(0);
      return;
    }
    if (s->state == 4) {
      surf_next(1);
      return;
    }
    if (now - s->lastMove > 12) {
      ++s->failures;
      s->shown = 0;
      surf_next(0);
      return;
    }
  }
  if (s->waitBack || s->empty[0])
    return;
  fill();
  if (s->playing)
    return;
  Slot *next = NULL;
  for (int i = 0; i < AHEAD; i++) {
    Slot *a = &s->slots[i];
    if (a->index >= 0 && a->clip.url[0] && (!next || a->order < next->order))
      next = a;
  }
  if (!next)
    return;
  for (int i = 0; i < AHEAD; i++) {
    Slot *a = &s->slots[i];
    if (a->job && a->order < next->order && now - a->at < .8)
      return;
  }
  s->now = s->pool[next->index];
  if (now - next->at > 900) {
    s->pool[next->index].used = s->scanned = 0;
  } else
    play(&next->clip);
  release_slot(next);
}
#include "screens/surf_ui.inc"
