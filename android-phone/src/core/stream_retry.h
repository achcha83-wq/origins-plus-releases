#ifndef SB_STREAM_RETRY_H
#define SB_STREAM_RETRY_H
#include <string.h>

/* A chain belongs to one play request, never the account or next episode. */
enum { RETRY_STALL_SECONDS = 30, RETRY_MAX_CHANGES = 3 };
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
#endif
