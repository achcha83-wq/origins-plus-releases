#ifndef SB_STREAM_RETRY_H
#define SB_STREAM_RETRY_H
#include <string.h>

/* A chain belongs to one play request, never the account or next episode. */
enum { RETRY_STALL_SECONDS = 15, RETRY_MAX_CHANGES = 3 };
typedef struct {
  unsigned long long tried[RETRY_MAX_CHANGES];
  int count, allowPeers;
} RetrySources;
typedef struct {
  double since, position;
  int armed;
} RetryClock;

static inline int retry_due(RetryClock *clock, double now, double position, int suspended) {
  if (suspended) {
    clock->armed = 0;
    return 0;
  }
  if (!clock->armed || now < clock->since || position >= clock->position + 0.1 ||
      position < clock->position - 1) {
    clock->armed = 1;
    clock->since = now;
    clock->position = position;
  }
  return now - clock->since >= RETRY_STALL_SECONDS;
}

static inline unsigned long long retry_url_id(const char *url) {
  unsigned long long h = 1469598103934665603ull;
  for (; *url; url++) { h ^= (unsigned char)*url; h *= 1099511628211ull; }
  return h;
}
static inline int retry_eligible(const RetrySources *sources, const char *url, int peer) {
  if (!url || !*url) return 0;
  if (peer || !strncmp(url, "p2p://", 6)) {
    if (!sources->allowPeers) return 0; /* a direct stream never opts into sharing */
  } else if (strncmp(url, "https://", 8) && strncmp(url, "http://", 7)) return 0;
  unsigned long long key = retry_url_id(url);
  for (int i = 0; i < sources->count; i++) if (sources->tried[i] == key) return 0;
  return 1;
}
static inline int retry_record(RetrySources *sources, const char *url, int peer) {
  if (!sources->count) sources->allowPeers = peer;
  if (sources->count >= RETRY_MAX_CHANGES || !retry_eligible(sources, url, peer)) return 0;
  sources->tried[sources->count++] = retry_url_id(url);
  return 1;
}
static inline double retry_position(double position, double last, double start) {
  return position > 0 ? position : last > 0 ? last : start;
}

/* Android's decoders can report "playing" with no advancing media clock,
   or oscillate between playing and buffering. Only a real change in the
   playhead buys another window. Do not age a pause, seek or suspension. */
typedef struct {
  double progress, stable;
  long long positionMs;
  int armed;
} LiveClock;
enum { LIVE_WAIT, LIVE_MOVING, LIVE_STABLE, LIVE_STUCK };

static inline int live_progress(LiveClock *clock, double now, long long positionMs,
                                int playing, int suspended) {
  if (suspended) {
    *clock = (LiveClock){0};
    return LIVE_WAIT;
  }
  if (!clock->armed || now < clock->progress) {
    *clock = (LiveClock){now, now, positionMs, 1};
    return LIVE_WAIT;
  }
  if (!playing || now - clock->progress > 2 || positionMs < clock->positionMs)
    clock->stable = now;
  if (playing && positionMs > 0 && positionMs != clock->positionMs) {
    clock->progress = now;
    clock->positionMs = positionMs;
    return now - clock->stable >= 30 ? LIVE_STABLE : LIVE_MOVING;
  }
  /* Allow the relay to repair a brief interruption first. */
  return now - clock->progress >= 10 ? LIVE_STUCK : LIVE_WAIT;
}

static inline double live_retry_delay(int tries) {
  static const double delay[] = {1.5, 3, 6, 10, 16, 24};
  return tries >= 0 && tries < (int)(sizeof delay / sizeof delay[0]) ? delay[tries] : 0;
}

/* Media3 treats a progressive TS response as one timestamp timeline.
   A new provider connection may restart PTS at zero. Finish the old
   response so Media3 drains it and the player opens a fresh extractor. */
static inline int live_splice_allowed(void) {
#ifdef SB_ANDROIDTV
  return 0;
#else
  return 1;
#endif
}

/* A direct Xtream TS response has no natural end. Only continue after a
   sustained stream. A minute of service resets the short outage budget. */
static inline int retry_ts_prefix(const unsigned char *p, size_t n) {
  return n >= 377 && p[0] == 0x47 && p[188] == 0x47 && p[376] == 0x47;
}
static inline unsigned retry_live_delay(unsigned *burst, unsigned elapsedMs, int received) {
  if (!*burst && (!received || elapsedMs < 5000)) return 0;
  if (received && elapsedMs >= 60000) *burst = 0;
  if (*burst >= 3) return 0;
  return 250u << (*burst)++;
}
#endif
