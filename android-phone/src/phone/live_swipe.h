#ifndef ORIGINS_PHONE_LIVE_SWIPE_H
#define ORIGINS_PHONE_LIVE_SWIPE_H
#include <math.h>

/* Match physical finger movement on local video and the Cast remote. */
static inline int live_swipe_step(float dx, float width, double elapsed, double since_move) {
  float speed = elapsed > 0 && since_move < 0.08 ? dx / (float)elapsed : 0;
  if (fabsf(dx) <= width * 0.12f && fabsf(speed) <= 900) return 0;
  return dx < 0 ? 1 : -1;
}
#endif
