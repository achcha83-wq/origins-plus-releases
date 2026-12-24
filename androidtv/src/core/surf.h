#ifndef SB_SURF_H
#define SB_SURF_H
#include "core/profiles.h"

/* kind 0 = mixed, 1 = films, 2 = shows. A group contains confirmed, unlocked
   profile ids only. All actions (including ratings) belong to the active viewer. */
typedef struct {
  int minutes, kind, count;
  char people[PROF_MAX][12];
} SurfOptions;
void surf_open(const SurfOptions *options);
int surf_active(void);
void surf_key(int key, int down);
void surf_touch(int phase, float x, float y);
void surf_tick(void);
void surf_draw(void);
void surf_stop(void);
void surf_next(int finished);
#endif
