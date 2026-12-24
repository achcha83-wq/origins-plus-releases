#ifndef SB_DISCOVERY_H
#define SB_DISCOVERY_H
#include "core/stremio.h"
#include "core/profiles.h"
#include "core/homeslots.h"

/* Inputs live only for the current visit to Tonight. */
enum { DC_MOODS = 8, DC_GENRES = 20, DC_DIM = 1024, DC_SEEDS = 3, DC_REASON = 640 };
typedef struct {
  unsigned genres;
  float stars, popularity;
  int year, seasons, minutes;
  char country[80];
} DcFacts;
typedef struct {
  float terms[DC_DIM], genres[DC_GENRES], films, shows;
  cJSON *blocked, *liked;
  struct {
    char id[24];
    int series;
  } seeds[DC_SEEDS];
  int nseeds, signals;
} DcViewer;
typedef struct {
  int group, mood, gems, kind, minutes, seasons, year, viewers, family;
  char country[32], title[112], reference[128], refId[SB_ID];
  unsigned require, exclude;
  DcFacts ref;
  float terms[DC_DIM];
  DcViewer audience[PROF_MAX];
} Discovery;
const char *dc_mood(int i);
void dc_facts(DcFacts *f, const cJSON *m);
void dc_reference(Discovery *d, const cJSON *m);
int dc_title_id(const char *s);
int dc_same_title(const char *title, const char *normalTitle);
int dc_parse(Discovery *d, const char *text);
const char *dc_genre(const Discovery *d);
void dc_learn(Discovery *d, const cJSON *profile);
void dc_enrich(DcViewer *v, const char *id, const cJSON *meta);
void dc_normalize(Discovery *d);
void dc_clear(Discovery *d);
float dc_score(const Discovery *d, const DcFacts *f, const Item *it);
void dc_viewer_reason(const DcViewer *viewer, const DcFacts *facts, int limit, char out[DC_REASON]);
void dc_reasons(const Discovery *d, const Item *it, const DcFacts *f, int mins, char lines[3][220]);
int dc_period(int hour, int weekday);
void dc_home(HomeSlot *slots, int n, const CatalogDef *defs, int period);
void dc_order(ItemList *items, int period);
#endif
