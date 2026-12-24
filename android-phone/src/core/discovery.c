#include "core/discovery.h"
#include "core/json.h"
#include "core/taste.h"
#include "core/tastegraph.h"
#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <strings.h>
#include <stdlib.h>
#include <string.h>

/* A small content-based recommender, independent of an API key. Classify
   short English requests against labelled examples, then use cosine similarity
   between the request, reference synopsis and local viewer centroids. */
enum {
  COMEDY,
  CRIME,
  MYSTERY,
  DRAMA,
  THRILLER,
  FAMILY,
  ADVENTURE,
  SCIFI,
  HORROR,
  ACTION,
  ROMANCE,
  FANTASY,
  ANIMATION,
  DOCUMENTARY,
  HISTORY,
  WAR,
  MUSIC,
  WESTERN,
  SPORT,
  BIOGRAPHY
};
#define BIT(i) (1u << (i))
static const struct {
  const char *name, *examples;
} genres[DC_GENRES] = {
    {"Comedy", "comedy comedies funny laugh laughing hilarious humour humor lighthearted sitcom laughs goofy "
               "cheerful witty"},
    {"Crime", "crime crimes police cop cops detective detectives murder investigation procedural serial "
              "killer gang mafia heist gangsters"},
    {"Mystery", "mystery mysteries puzzle puzzles whodunit twists clues secrets twist mind bending"},
    {"Drama", "drama dramas dramatic emotional character relationships tears moving heartfelt"},
    {"Thriller",
     "thriller thrillers tense tension suspense suspenseful nail biting gripping edge seat spy espionage"},
    {"Family", "family families kids children wholesome kid friendly"},
    {"Adventure", "adventure adventures journey quest exploration exploring treasure"},
    {"Sci-Fi",
     "sci fi science fiction futuristic robots space galaxy aliens alien dystopian time travel scifi"},
    {"Horror", "horror scary terrifying ghosts spooky creepy slasher haunted gore nightmares"},
    {"Action", "action fight fighting stunts adrenaline chase explosive superhero superheroes"},
    {"Romance", "romantic romance romances love dating wedding couple date night"},
    {"Fantasy", "fantasy epic magic magical dragons wizard supernatural"},
    {"Animation", "animation cartoon cartoons animated anime"},
    {"Documentary", "documentary documentaries true factual nature wildlife animals real investigate"},
    {"History", "history period historical medieval ancient"},
    {"War", "war military battle soldiers combat army"},
    {"Music", "music musical dancing musicals band concert singer"},
    {"Western", "western cowboys cowboy frontier"},
    {"Sport", "sports football soccer sport racing basketball"},
    {"Biography", "biographical biography biopic biographies"}};
static const struct {
  const char *label;
  unsigned include, avoid;
} moods[] = {{"Any mood", 0, 0},
             {"Make me laugh", BIT(COMEDY), BIT(HORROR)},
             {"Easy watching", BIT(COMEDY) | BIT(FAMILY) | BIT(ROMANCE) | BIT(ANIMATION),
              BIT(HORROR) | BIT(WAR) | BIT(THRILLER) | BIT(CRIME)},
             {"Keep me guessing", BIT(MYSTERY) | BIT(THRILLER) | BIT(CRIME), 0},
             {"An adrenaline rush", BIT(ACTION) | BIT(ADVENTURE), 0},
             {"Something heartfelt", BIT(ROMANCE) | BIT(DRAMA), BIT(HORROR) | BIT(WAR)},
             {"Out of this world", BIT(SCIFI) | BIT(FANTASY), 0},
             {"For the family", BIT(FAMILY), BIT(HORROR) | BIT(THRILLER) | BIT(CRIME) | BIT(WAR)}};
const char *dc_mood(int i) { return moods[i].label; }
static void normal(const char *text, char *out, size_t cap) {
  size_t n = 0;
  for (const unsigned char *p = (const unsigned char *)text; *p && n + 2 < cap; ++p) {
    if (isalnum(*p) || *p >= 128)
      out[n++] = (char)tolower(*p);
    else if (n && out[n - 1] != ' ')
      out[n++] = ' ';
  }
  if (n && out[n - 1] == ' ')
    --n;
  out[n] = 0;
}
int dc_title_id(const char *s) {
  return s && !strncmp(s, "tt", 2) && s[2] && strlen(s) < 24 && !s[2 + strspn(s + 2, "0123456789")];
}
int dc_same_title(const char *title, const char *normalTitle) {
  char formatted[240];
  normal(title, formatted, sizeof formatted);
  return !strcmp(formatted, normalTitle);
}
static int word(const char *s, const char *w) {
  size_t n = strlen(w);
  for (const char *p = s; (p = strstr(p, w)); ++p)
    if ((p == s || p[-1] == ' ') && (!p[n] || p[n] == ' '))
      return 1;
  return 0;
}
static void embed(float *v, const char *text, float weight) {
  char clean[1152], *save = NULL;
  normal(text, clean, sizeof clean);
  for (char *w = strtok_r(clean, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
    size_t n = strlen(w);
    if (n < 3 || word("the and for how her his they you all any but movie movies series film films show "
                      "shows watch some into are one from that their who with him out this when have like "
                      "about more than what after life find something want please",
                      w))
      continue;
    if (n > 4 && w[n - 1] == 's')
      w[--n] = 0;
    unsigned h = 2166136261u;
    for (size_t i = 0; i < n; ++i)
      h = (h ^ (unsigned char)w[i]) * 16777619u;
    v[h % DC_DIM] += weight;
  }
}
static float cosine(const float *a, const float *b) {
  float p = 0, q = 0, dot = 0;
  for (int i = 0; i < DC_DIM; ++i) {
    p += a[i] * a[i];
    q += b[i] * b[i];
    dot += a[i] * b[i];
  }
  return p && q ? dot / sqrtf(p * q) : 0;
}
static int nearest(const float *v) {
  float best = 0;
  int choice = -1;
  for (int i = 0; i < DC_GENRES; ++i) {
    float model[DC_DIM] = {0};
    embed(model, genres[i].examples, 1);
    float score = cosine(v, model);
    if (score > best) {
      best = score;
      choice = i;
    }
  }
  return choice;
}
static unsigned genre_bit(const char *s) {
  if (!strcasecmp(s, "Science Fiction") || !strcasecmp(s, "Sci-Fi & Fantasy"))
    return BIT(SCIFI);
  if (!strcasecmp(s, "Kids"))
    return BIT(FAMILY);
  if (!strcasecmp(s, "Action & Adventure"))
    return BIT(ACTION) | BIT(ADVENTURE);
  for (int i = 0; i < DC_GENRES; ++i)
    if (!strcasecmp(s, genres[i].name))
      return BIT(i);
  return 0;
}
void dc_facts(DcFacts *f, const cJSON *m) {
  *f = (DcFacts){.popularity = -1};
  const cJSON *g = js_arr(m, "_genresEn"), *v;
  if (!g)
    g = js_arr(m, "genres");
  if (!g)
    g = js_arr(m, "genre");
  cJSON_ArrayForEach(v, g) if (cJSON_IsString(v)) f->genres |= genre_bit(v->valuestring);
  f->stars = js_numstr(m, "imdbRating", 0);
  f->popularity = js_num(m, "popularity", -1);
  f->year = (int)fmin(9999, fmax(0, js_numstr(m, "year", js_numstr(m, "releaseInfo", 0))));
  f->minutes = sb_runtime_min(js_str(m, "runtime", ""));
  if (!f->minutes)
    f->minutes = (int)fmin(1440, fmax(0, js_num(m, "runtime", 0)));
  snprintf(f->country, sizeof f->country, "%s", js_str(m, "country", ""));
  cJSON_ArrayForEach(v, js_arr(m, "videos")) {
    double season = js_num(v, "season", 0);
    if (season > f->seasons && season < 10000)
      f->seasons = (int)season;
  }
}
void dc_reference(Discovery *d, const cJSON *m) {
  dc_facts(&d->ref, m);
  snprintf(d->reference, sizeof d->reference, "%s", js_str(m, "name", d->title));
  snprintf(d->refId, sizeof d->refId, "%s", js_str(m, "id", ""));
  embed(d->terms, js_str(m, "description", ""), 1);
  embed(d->terms, js_str(m, "name", ""), 1);
  if (!d->kind)
    d->kind = !strcmp(js_str(m, "type", "movie"), "series") ? 2 : 1;
}
static int number(const char *w) {
  static const char *const numbers[] = {"zero", "one",   "two",   "three", "four", "five",
                                        "six",  "seven", "eight", "nine",  "ten"};
  for (int i = 1; i <= 10; ++i)
    if (!strcmp(numbers[i], w))
      return i;
  if (!strcmp(w, "half"))
    return 30;
  if (!strcmp(w, "thirty"))
    return 30;
  if (!strcmp(w, "ninety"))
    return 90;
  if (!strcmp(w, "sixty"))
    return 60;
  if (!strcmp(w, "fifteen"))
    return 15;
  return strlen(w) <= 4 && isdigit((unsigned char)*w) ? atoi(w) : 0;
}
int dc_parse(Discovery *d, const char *text) {
  if (!text || strstr(text, "://") || strchr(text, '@') || strchr(text, '=') || strstr(text, "magnet:"))
    return 0;
  char s[512], all[512];
  normal(text, s, sizeof s);
  if (!*s)
    return 0;
  snprintf(all, sizeof all, "%s", s);
  /* Never put a dictated sentence in a catalogue URL. Only the explicitly
     named title is looked up. Other filters are interpreted here. */
  const char *lead[] = {"similar to ",         "reminds me of ", "in the style of ",
                        "along the lines of ", "like ",          "more of "};
  for (int i = 0; i < 6; ++i) {
    char *p = strstr(s, lead[i]);
    if (!p || (p != s && p[-1] != ' '))
      continue;
    if (i == 4 && ((p - s >= 6 && !strncmp(p - 6, "would ", 6)) ||
                   (p - s >= 2 && !strncmp(p - 2, "d ", 2) && p - s >= 4 && !strncmp(p - 4, "i d ", 4))))
      continue;
    char *begin = p + strlen(lead[i]), *end = begin + strlen(begin);
    const char *boundary[] = {" under ",        " less than ", " fewer than ", " with ", " without ",
                              " for ",          " but ",       " from the ",   " that ", " no more ",
                              " shorter than ", " around ",    " in under "};
    for (size_t j = 0; j < sizeof boundary / sizeof boundary[0]; ++j) {
      char *t = strstr(begin, boundary[j]);
      if (t && t < end)
        end = t;
    }
    if (end <= begin || end - begin >= 90)
      return 0;
    snprintf(d->title, sizeof d->title, "%.*s", (int)(end - begin), begin);
    memset(p, ' ', end - p);
    break;
  }
  if (word(s, "series") || word(s, "shows") || (word(s, "show") && !word(s, "show me")) ||
      word(s, "episodes") || word(s, "tv"))
    d->kind = 2;
  if (word(s, "film") || word(s, "movie") || word(s, "movies") || word(s, "films"))
    d->kind = 1;
  static const char *const places[][2] = {
      {"british", "United Kingdom"}, {"uk", "United Kingdom"},   {"american", "United States"},
      {"greek", "Greece"},           {"french", "France"},       {"korean", "South Korea"},
      {"spanish", "Spain"},          {"italian", "Italy"},       {"indian", "India"},
      {"japanese", "Japan"},         {"german", "Germany"},      {"irish", "Ireland"},
      {"canadian", "Canada"},        {"australian", "Australia"}};
  for (size_t i = 0; i < sizeof places / sizeof places[0]; ++i)
    if (word(s, places[i][0]))
      snprintf(d->country, sizeof d->country, "%s", places[i][1]);
  if (word(s, "hidden gems") || word(s, "underrated") || word(s, "lesser known"))
    d->gems = 1;
  if (word(s, "light") || word(s, "easy") || word(s, "tired") || word(s, "relax") || word(s, "feel good") ||
      word(s, "exhausted"))
    d->mood = 2;
  if (word(s, "family") || word(s, "kids") || word(s, "children"))
    d->mood = 7;
  if (word(s, "nostalgic") || word(s, "nostalgia"))
    d->year = -2005;
  if (word(s, "science fiction") || word(s, "sci fi"))
    d->require = BIT(SCIFI);
  if (word(s, "half an hour"))
    d->minutes = 30;
  char *save = NULL, *prev = NULL, *prev2 = NULL;
  for (char *w = strtok_r(s, " ", &save); w; w = strtok_r(NULL, " ", &save)) {
    int n = prev ? number(prev) : 0;
    int strict = prev2 && (!strcmp(prev2, "under") || !strcmp(prev2, "than"));
    if (n > 0 && n <= 240 && (!strncmp(w, "min", 3) || !strncmp(w, "hour", 4))) {
      int t = n * (!strncmp(w, "hour", 4) ? 60 : 1);
      if (t <= 240 && t > strict)
        d->minutes = t - strict;
    }
    if (n > 0 && n <= 99 && !strncmp(w, "season", 6)) {
      d->seasons = n > strict ? n - strict : 1;
      d->kind = 2;
    }
    if (prev && number(w) >= 1900 && number(w) <= 2100 && (!strcmp(prev, "since") || !strcmp(prev, "after")))
      d->year = number(w) + !strcmp(prev, "after");
    int no = prev && (!strcmp(prev, "no") || !strcmp(prev, "not") || !strcmp(prev, "without") ||
                      !strcmp(prev, "avoid"));
    for (int j = 0; j < DC_GENRES; ++j)
      if (strlen(w) >= 3 && word(genres[j].examples, w)) {
        if (no)
          d->exclude |= BIT(j);
        else if (!d->require)
          d->require = BIT(j);
      }
    if (!no)
      embed(d->terms, w, 1);
    prev2 = prev;
    prev = w;
  }
  if (!d->require && !d->mood && !*d->title && !d->exclude && !d->kind && !d->minutes && !d->gems &&
      !*d->country && !d->year) {
    int k = nearest(d->terms);
    if (k >= 0)
      d->require = BIT(k);
    else if (strlen(all) < 60 && !strchr(all, ' '))
      snprintf(d->title, sizeof d->title, "%s", all);
    else
      return 0;
  }
  return 1;
}
static int first_bit(unsigned mask) {
  for (int i = 0; i < DC_GENRES; ++i)
    if (mask & BIT(i))
      return i;
  return -1;
}
const char *dc_genre(const Discovery *d) {
  unsigned mask = d->require ? d->require : d->mood ? moods[d->mood].include : d->ref.genres;
  int k = first_bit(mask);
  if (d->family)
    k = FAMILY;
  if (k < 0 && d->viewers > 1) {
    float best = 0;
    for (int j = 0; j < DC_GENRES; ++j) {
      float v = 0;
      for (int i = 0; i < d->viewers; ++i)
        v += d->audience[i].genres[j];
      if (v > best) {
        best = v;
        k = j;
      }
    }
  }
  return k >= 0 ? genres[k].name : "";
}

/* Build compact, per-person interests without switching profiles or mixing
   libraries. Keep only weights and membership sets for this session. */
static void learn_genres(DcViewer *v, unsigned mask, float w) {
  for (int i = 0; i < DC_GENRES; ++i)
    if (mask & BIT(i))
      v->genres[i] += w;
}
/* Evidence is copied into the temporary viewer model. In particular we
   never keep pointers into a secondary profile after its file is freed. */
static void remember_evidence(cJSON *entry, const char *name, unsigned genresMask) {
  if (!entry)
    return;
  if (genresMask) {
    cJSON *g = cJSON_GetObjectItemCaseSensitive(entry, "genres");
    if (g)
      cJSON_SetNumberValue(g, ((unsigned)g->valueint | genresMask));
    else
      cJSON_AddNumberToObject(entry, "genres", genresMask);
  }
  if (!name || !*name || js_str(entry, "name", NULL))
    return;
  char clean[136];
  size_t len = strlen(name);
  if (len >= sizeof clean) {
    len = sizeof clean - 4;
    while (len && (name[len] & 0xc0) == 0x80)
      --len;
    memcpy(clean + len, "…", 4);
  } else
    clean[len] = 0;
  for (size_t i = 0; i < len; i++)
    clean[i] = (unsigned char)name[i] < 32 ? ' ' : name[i];
  cJSON_AddStringToObject(entry, "name", clean);
}
/* Ratings can exist without a library entry. Weight a Love twice as
   strongly as a Like, and average only after normalizing each viewer. */
void dc_enrich(DcViewer *v, const char *id, const cJSON *meta) {
  if (!meta)
    return;
  cJSON *entry = cJSON_GetObjectItemCaseSensitive(v->liked, id);
  int mark = js_num(entry, "m", 0);
  if (mark != TASTE_LOVE && mark != TASTE_LIKE)
    return;
  float w = mark == TASTE_LOVE ? 2 : 1;
  DcFacts f;
  dc_facts(&f, meta);
  remember_evidence(entry, js_str(meta, "name", ""), f.genres);
  if (f.genres || *js_str(meta, "description", "") || *js_str(meta, "name", ""))
    ++v->signals;
  learn_genres(v, f.genres, w);
  embed(v->terms, js_str(meta, "name", ""), w);
  embed(v->terms, js_str(meta, "description", ""), w);
}
void dc_learn(Discovery *d, const cJSON *profile) {
  if (d->viewers >= PROF_MAX)
    return;
  DcViewer *v = &d->audience[d->viewers++];
  v->blocked = cJSON_CreateObject();
  v->liked = cJSON_CreateObject();
  const cJSON *e, *lib = js_obj(profile, "lib");
  cJSON_ArrayForEach(e, js_obj(profile, "tasteMarks")) {
    int m = js_num(e, "m", 0);
    if (!e->string)
      continue;
    if (m == TASTE_NO) {
      cJSON_AddBoolToObject(v->blocked, e->string, 1);
      continue;
    }
    if (m != TASTE_LIKE && m != TASTE_LOVE)
      continue;
    cJSON *entry = cJSON_AddObjectToObject(v->liked, e->string);
    if (!entry)
      continue;
    cJSON_AddNumberToObject(entry, "m", m);
    const char *ty = js_str(e, "ty", "movie");
    int series = !strcmp(ty, "series");
    float weight = m == TASTE_LOVE ? 2 : 1;
    if (series)
      v->shows += weight;
    else
      v->films += weight;
    const cJSON *meta = sb_meta_cached(ty, e->string);
    const cJSON *saved = cJSON_GetObjectItemCaseSensitive(lib, e->string);
    if (!meta)
      meta = saved;
    dc_enrich(v, e->string, meta);
    if (d->group && saved && saved != meta) {
      DcFacts f;
      dc_facts(&f, saved);
      remember_evidence(entry, js_str(saved, "name", ""), f.genres);
    }
    if (d->group && dc_title_id(e->string) && strlen(e->string) < sizeof v->seeds[0].id &&
        !js_num(entry, "genres", 0)) {
      /* Keep only the latest few misses per person. */
      if (v->nseeds == DC_SEEDS) {
        memmove(v->seeds, v->seeds + 1, (DC_SEEDS - 1) * sizeof v->seeds[0]);
        --v->nseeds;
      }
      snprintf(v->seeds[v->nseeds].id, sizeof v->seeds[0].id, "%s", e->string);
      v->seeds[v->nseeds++].series = series;
    }
  }
  cJSON_ArrayForEach(e, js_obj(profile, "tasteStarts")) {
    const cJSON *g = cJSON_GetArrayItem(e, 12), *id = cJSON_GetArrayItem(e, 0);
    cJSON *entry = cJSON_IsString(id) ? cJSON_GetObjectItemCaseSensitive(v->liked, id->valuestring) : NULL;
    int m = js_num(entry, "m", 0);
    if (cJSON_IsNumber(g) && m) {
      unsigned bit = genre_bit(tg_genre_name(g->valueint));
      learn_genres(v, bit, m == TASTE_LOVE ? 2 : 1);
      remember_evidence(entry, NULL, bit);
    }
  }
  cJSON_ArrayForEach(e, lib) {
    const char *id = js_str(e, "_id", e->string), *ty = js_str(e, "type", "");
    if (!id || (strcmp(ty, "movie") && strcmp(ty, "series")))
      continue;
    const cJSON *state = js_obj(e, "state");
    int watched = js_num(state, "timesWatched", 0) > 0 || js_num(state, "flaggedWatched", 0) > 0 ||
                  js_num(state, "timeOffset", 0) > 0 || js_num(state, "overallTimeWatched", 0) > 0;
    if (watched)
      cJSON_AddBoolToObject(v->blocked, id, 1);
    /* In Watch Together unmarked titles can never influence interests. */
    if (d->group || cJSON_GetObjectItemCaseSensitive(v->liked, id) ||
        cJSON_GetObjectItemCaseSensitive(v->blocked, id) || js_bool(e, "removed", 0) || js_bool(e, "temp", 0))
      continue;
    if (!strcmp(ty, "movie"))
      v->films += .25f;
    else
      v->shows += .25f;
    DcFacts f;
    dc_facts(&f, e);
    learn_genres(v, f.genres, .25f);
    embed(v->terms, js_str(e, "name", ""), .25f);
  }
}
void dc_normalize(Discovery *d) {
  for (int j = 0; j < d->viewers; ++j) {
    DcViewer *v = &d->audience[j];
    float sum = v->films + v->shows;
    if (sum > 0) {
      v->films /= sum;
      v->shows /= sum;
    }
    sum = 0;
    for (int i = 0; i < DC_GENRES; ++i)
      sum += v->genres[i];
    if (sum > 0)
      for (int i = 0; i < DC_GENRES; ++i)
        v->genres[i] /= sum;
  }
}
void dc_clear(Discovery *d) {
  for (int i = 0; i < d->viewers; ++i) {
    cJSON_Delete(d->audience[i].blocked);
    cJSON_Delete(d->audience[i].liked);
  }
  memset(d, 0, sizeof *d);
}
static float affinity(const DcViewer *v, unsigned mask, const float *text) {
  float score = 0;
  for (int i = 0; i < DC_GENRES; ++i)
    if (mask & BIT(i))
      score += v->genres[i];
  if (text)
    score += cosine(v->terms, text);
  return score;
}
float dc_score(const Discovery *d, const DcFacts *f, const Item *it) {
  int series = !strcmp(it->type, "series");
  if (!it->name[0] || (!series && strcmp(it->type, "movie")) || !strcmp(it->id, d->refId) ||
      (d->kind && d->kind != 1 + series) || (d->seasons && (!f->seasons || f->seasons > d->seasons)) ||
      (d->year > 0 && f->year < d->year) || (d->year < 0 && (!f->year || f->year >= -d->year)) ||
      (d->country[0] && !strstr(f->country, d->country)) ||
      (d->minutes && (!f->minutes || f->minutes > d->minutes)) || (d->require && !(d->require & f->genres)) ||
      (f->genres & d->exclude) ||
      (d->mood && (!(f->genres & moods[d->mood].include) || (f->genres & moods[d->mood].avoid))) ||
      (d->family && (!(f->genres & BIT(FAMILY)) || (f->genres & moods[7].avoid))) ||
      (d->gems && (f->stars < 7.2f || f->popularity < 0 || f->popularity >= .35f)))
    return -1;
  float vector[DC_DIM] = {0};
  embed(vector, it->name, 1);
  embed(vector, it->description, 1);
  for (int i = 0; i < DC_GENRES; ++i)
    if (f->genres & BIT(i))
      embed(vector, genres[i].name, 2);
  float fit = cosine(vector, d->terms);
  if (d->ref.genres && !(f->genres & d->ref.genres))
    return -1;
  unsigned both = f->genres & d->ref.genres, either = f->genres | d->ref.genres;
  if (both)
    fit += 1.5f * __builtin_popcount(both) / __builtin_popcount(either);
  if (d->ref.country[0] && !strcmp(d->ref.country, f->country))
    fit += .24f;
  float total = 0, least = 100;
  int rated = 0;
  char id[SB_ID];
  snprintf(id, sizeof id, "%s", it->id);
  char *suffix = strchr(id, ':');
  if (suffix)
    *suffix = 0;
  for (int i = 0; i < d->viewers; ++i) {
    const DcViewer *v = &d->audience[i];
    if (cJSON_GetObjectItemCaseSensitive(v->blocked, id))
      return -1;
    if (d->group && cJSON_GetObjectItemCaseSensitive(v->liked, id))
      return -1;
    if (d->group && !v->signals)
      continue;
    ++rated;
    float a = affinity(v, f->genres, vector);
    if (a > 0)
      a *= 1 + .22f * (series ? v->shows : v->films);
    total += a;
    if (a < least)
      least = a;
  }
  if (d->group && (!rated || total < .12f))
    return -1;
  if (rated)
    fit += .5f * (least + total / rated);
  return fit + f->stars * .065f + (d->gems ? (.35f - f->popularity) : 0);
}
/* Use exact genre overlap for named examples. A positive ranking based on
   synopsis similarity alone is not enough to claim a personal connection.
   The caller can reduce the number of examples to fit a TV row. */
void dc_viewer_reason(const DcViewer *viewer, const DcFacts *facts, int limit, char out[DC_REASON]) {
  static const char *const themes[DC_GENRES] = {
      "comedy",  "crime",  "mystery", "drama",   "suspense", "family themes", "adventure",
      "sci-fi",  "horror", "action",  "romance", "fantasy",  "animation",     "documentary",
      "history", "war",    "music",   "western", "sports",   "biography"};
  static const char *const suggestions[DC_GENRES] = {"Here’s another comedy for your queue.",
                                                     "Try this for another crime story.",
                                                     "Here’s another mystery to unravel.",
                                                     "This is another drama to try.",
                                                     "Here’s another thriller to keep you guessing.",
                                                     "This is another family pick.",
                                                     "Try this for your next adventure.",
                                                     "Here’s another sci-fi world to explore.",
                                                     "Try this for another dose of horror.",
                                                     "This one’s for your next action night.",
                                                     "Here’s another love story to follow.",
                                                     "Step into another fantasy world.",
                                                     "Try this for another animated story.",
                                                     "Here’s another documentary to explore.",
                                                     "This one also takes you into the past.",
                                                     "This is another story about war.",
                                                     "Music takes centre stage here too.",
                                                     "Here’s another western to try.",
                                                     "Sport is at the heart of this one too.",
                                                     "This is another real life story."};
  const cJSON *entry;
  const cJSON *best[3] = {0};
  int scores[3] = {0}, n = 0;
  unsigned common = facts->genres & (BIT(DC_GENRES) - 1);
  /* Keep up to three distinct favourites. Every title mentioned must share
     the same connection with this pick, not just one of its unrelated tags. */
  while (n < 3 && n < limit && common) {
    cJSON_ArrayForEach(entry, viewer->liked) {
      const char *name = js_str(entry, "name", "");
      unsigned overlap = common & (unsigned)js_num(entry, "genres", 0);
      if (!name[0] || !overlap)
        continue;
      int duplicate = 0;
      for (int i = 0; i < n; i++)
        if (!strcasecmp(name, js_str(best[i], "name", "")))
          duplicate = 1;
      if (duplicate)
        continue;
      int score = 2 * __builtin_popcount(overlap) + (js_num(entry, "m", 0) == TASTE_LOVE);
      if (score >= scores[n]) {
        scores[n] = score;
        best[n] = entry;
      }
    }
    if (!best[n])
      break;
    common &= (unsigned)js_num(best[n++], "genres", 0);
  }
  if (!n) {
    const char *fallback = !cJSON_GetArraySize(viewer->liked)
                               ? "Like or Love a few titles to get a personal explanation."
                               : "I couldn’t match this pick to a title you liked or loved.";
    snprintf(out, DC_REASON, "%s", fallback);
    return;
  }
  /* Keep marks accurate when the three examples mix Likes and Loves. */
  char examples[512] = "";
  for (int mark = TASTE_LOVE; mark >= TASTE_LIKE; --mark) {
    int count = 0;
    for (int i = 0; i < n; i++)
      if (js_num(best[i], "m", 0) == mark)
        ++count;
    if (!count)
      continue;
    size_t offset = strlen(examples);
    snprintf(examples + offset, sizeof examples - offset, "%s%s ",
             offset ? (n == 3 ? ". You also " : " and ") : "You ", mark == TASTE_LOVE ? "loved" : "liked");
    int seen = 0;
    for (int i = 0; i < n; i++) {
      if (js_num(best[i], "m", 0) != mark)
        continue;
      const char *join = !seen ? "" : seen == count - 1 ? " and " : ", ";
      offset = strlen(examples);
      snprintf(examples + offset, sizeof examples - offset, "%s“%s”", join, js_str(best[i], "name", ""));
      ++seen;
    }
  }
  int first = first_bit(common), second = first_bit(common & ~BIT(first));
  if (second >= 0)
    snprintf(out, DC_REASON, "%s. Try this for a similar mix of %s and %s.", examples, themes[first],
             themes[second]);
  else
    snprintf(out, DC_REASON, "%s. %s", examples, suggestions[first]);
}
void dc_reasons(const Discovery *d, const Item *it, const DcFacts *f, int mins, char lines[3][220]) {
  int i = first_bit(f->genres & d->ref.genres);
  int g = first_bit(f->genres), g2 = g < 0 ? -1 : first_bit(f->genres & ~BIT(g));
  int match = 0;
  for (int j = 0; j < d->viewers; ++j)
    if (affinity(&d->audience[j], f->genres, NULL) > .25f)
      ++match;
  int series = !strcmp(it->type, "series");
  int second = i < 0 ? -1 : first_bit(f->genres & d->ref.genres & ~BIT(i));
  if (second >= 0 && d->reference[0])
    snprintf(lines[0], 220, "Enjoyed the mix of %s and %s in %.105s? You’ll find both here.", genres[i].name,
             genres[second].name, d->reference);
  else if (i >= 0 && d->reference[0])
    snprintf(lines[0], 220, "It shares the %s genre with %.110s.", genres[i].name, d->reference);
  else if (match && match == d->viewers && match > 1)
    snprintf(lines[0], 220, "It shares genres with favourites from all %d viewers.", match);
  else if (match && d->group)
    snprintf(lines[0], 220, "It shares genres with favourites from %d of your %d viewers.", match,
             d->viewers);
  else if (match && d->viewers == 1)
    snprintf(lines[0], 220, "It shares a genre with your favourites or saved titles.");
  else if (g2 >= 0)
    snprintf(lines[0], 220, "It brings %s and %s together in one %s.", genres[g].name, genres[g2].name,
             series ? "series" : "film");
  else if (g >= 0)
    snprintf(lines[0], 220, "A %s pick for your next %s.", genres[g].name,
             series ? "episode" : "movie night");
  else
    snprintf(lines[0], 220, "%s",
             it->cw ? "You can pick up where you left off." : "A fresh pick outside your watched list.");
  if (f->stars > 0)
    snprintf(lines[1], 220, "Rated %.1f out of 10 on IMDb%s.", f->stars,
             d->gems ? " and outside the most popular picks" : "");
  else if (f->country[0])
    snprintf(lines[1], 220, "A production from %s.", f->country);
  else if (f->year)
    snprintf(lines[1], 220, "First released in %d.", f->year);
  else
    lines[1][0] = 0;
  if (mins > 0)
    snprintf(lines[2], 220, "You have room for it in your time limit of %d minutes.", mins);
  else if (f->minutes > 0)
    snprintf(lines[2], 220, series ? "An episode takes about %d minutes." : "The film runs for %d minutes.",
             f->minutes);
  else if (series && f->seasons > 0)
    snprintf(lines[2], 220, "The catalogue lists %d season%s.", f->seasons, f->seasons == 1 ? "" : "s");
  else
    lines[2][0] = 0;
}

/* Stable ordering of a temporary copy, never the saved Home Studio layout. */
int dc_period(int hour, int weekday) {
  if (hour < 6 || hour >= 23)
    return 4;
  if (hour < 12)
    return 1;
  if (weekday == 0 || weekday == 6)
    return 3;
  return hour >= 17 ? 2 : 0;
}
static int priority(const HomeSlot *slot, const CatalogDef *defs, int period) {
  const char *type = slot->kind == 3 ? defs[slot->d].type : "";
  if (slot->kind == 0)
    return period == 1 ? 1 : 0;
  if (slot->kind == 1)
    return period == 1 ? 2 : 5;
  if (slot->kind == 2)
    return period == 1 ? 0 : 6;
  if (slot->kind == 4)
    return period == 3 ? 2 : 1;
  if (!strcmp(type, "series"))
    return period == 4 ? 1 : period == 1 ? 3 : 4;
  if (!strcmp(type, "movie"))
    return period == 3 ? 1 : period == 2 ? 2 : 5;
  return 6;
}
void dc_home(HomeSlot *slots, int n, const CatalogDef *defs, int period) {
  if (!period)
    return;
  for (int i = 1; i < n; ++i) {
    HomeSlot t = slots[i];
    int j = i;
    while (j && priority(&slots[j - 1], defs, period) > priority(&t, defs, period)) {
      slots[j] = slots[j - 1];
      --j;
    }
    slots[j] = t;
  }
}
void dc_order(ItemList *l, int period) {
  if (!period)
    return;
  int next = 0;
  for (int i = 0; i < l->n && i < 48; ++i) {
    Item *it = &l->items[i];
    if (strcmp(it->type, "movie") && strcmp(it->type, "series"))
      continue;
    int minutes = sb_runtime_min(it->metaLine);
    if (minutes <= 0 || ((period == 1 || period == 4) ? minutes > 40 : minutes < 90))
      continue;
    Item tmp = *it;
    memmove(&l->items[next + 1], &l->items[next], sizeof tmp * (i - next));
    l->items[next++] = tmp;
  }
}
