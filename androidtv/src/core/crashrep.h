/* Automatic crash and freeze diagnostics default off and send only numeric fields. */
#ifndef SB_CRASHREP_H
#define SB_CRASHREP_H
#include <stddef.h>

void crashrep_snapshot(const char *dataDir, const char *logPath);
void crashrep_start(void);
void crashrep_tick(void);
int  crashrep_asking(void);
void crashrep_answer(int choice);
int  crashrep_available(void);
const char *crashrep_platform(void);
const char *crashrep_arch(void);
const char *crashrep_form(void);
void crashrep_stage(const char *name);
const char *crashrep_net(void);
int  crashrep_power_on(void);
void crashrep_power(const char *state);

void crashrep_ctx(const char *topic, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void crashrep_ctx_soft(const char *topic, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int  crashrep_ctx_dump(char *out, size_t cap);
void crashrep_film_weight(int w);
void crashrep_perf_second(int fps, double targetFps, int film, const char *screen);
void crashrep_perf_mem(int rssMb, int tvFreeMb, int tvTotalMb);
void crashrep_perf_note(const char *note);
void crashrep_film_end(void);
void crashrep_set_net(const char *now);

/* Live TV diagnostics are opt-in for sharing and independent of crash reports. */
#include "core/video.h"

/* One recent incident, measured on a monotonic clock. Source and generation are
   local proxy handles only. Neither is part of a report. Never accept addresses,
   exception strings, device identifiers or media metadata here. */
typedef enum {
  LD_NONE, LD_HTTP, LD_TIMEOUT, LD_DNS, LD_CONNECT, LD_TLS, LD_TRANSFER,
  LD_EOF, LD_STALL, LD_END, LD_ERROR, LD_REOPEN
} LiveEvent;

typedef struct {
  unsigned cause, seconds, network, change, http, format, retries, resumed, player;
} LiveIncident;

typedef struct {
  unsigned source, generation, network, change, format, http, playing, waiting, connected;
  uint32_t start, changed, progress, resumeAt, lastAt;
  int64_t position;
  unsigned incidentGeneration, incidentSource;
  LiveIncident last;
} LiveTrace;

static inline void ld_begin(LiveTrace *t, unsigned source, unsigned format, uint32_t now) {
  if (!++t->generation) ++t->generation;
  t->source = source;
  t->start = t->progress = now;
  t->format = format;
  t->position = -1;
  t->change = t->http = t->connected = t->playing = t->waiting = t->resumeAt = 0;
  /* A player reload can tear down the decoder before requesting the same
     stream. Keep its first failure, but invalidate every old worker. */
  if (source && source == t->incidentSource && !t->last.resumed && now - t->lastAt < 30000)
    t->incidentGeneration = t->generation;
}

static inline void ld_network(LiveTrace *t, unsigned network, uint32_t now) {
  if (t->source && t->network != network) {
    t->changed = now;
    t->change = network == 4 || t->network == 4 ? 2 : 1;
    if (t->incidentGeneration == t->generation && !t->last.resumed && now - t->lastAt <= 10000
        && t->change > t->last.change) t->last.change = t->change;
  }
  t->network = network;
}

static inline int ld_current(const LiveTrace *t, unsigned generation) {
  return t->source && generation && generation == t->generation;
}

/* A successful HTTP header alone is insufficient to declare recovery. */
static inline void ld_connected(LiveTrace *t, unsigned generation) {
  if (ld_current(t,generation)) t->connected = 1;
}

static inline unsigned ld_request(LiveTrace *t, unsigned source, int retry) {
  if (!source || t->source != source) return 0;
  if (retry && t->incidentGeneration == t->generation && !t->last.resumed && t->last.retries < 3)
    t->last.retries++;
  return t->generation;
}

/* Preserve transport evidence across downstream decoder errors and a later
   successful response. A failed reconnect may provide the first HTTP refusal. */
static inline int ld_event(LiveTrace *t, unsigned generation, LiveEvent event, unsigned http, uint32_t now) {
  if (!ld_current(t,generation) || event <= LD_NONE || event > LD_REOPEN) return 0;
  unsigned player = event >= LD_STALL ? (1u << (event - LD_STALL)) : 0;
  LiveIncident *d = &t->last;
  if (t->incidentGeneration != generation || d->resumed || now - t->lastAt > 30000) {
    t->incidentGeneration = generation;
    t->incidentSource = t->source;
    t->lastAt = now;
    unsigned elapsed = (now - t->start) / 1000;
    *d = (LiveIncident){event, elapsed > 86400 ? 86400 : elapsed, t->network,
      now - t->changed <= 10000 ? t->change : 0, http, t->format, 0, 0, player};
  } else {
    if ((player && (d->player & player)) || (!player && d->cause == (unsigned)event && d->http == http)) return 0;
    d->player |= player;
    if (event == LD_HTTP || (event < LD_STALL && d->cause >= LD_STALL)) {
      d->cause = event;
      d->http = http;
    }
  }
  if (!player || event == LD_REOPEN) t->connected = 0;
  t->resumeAt = 0;
  return 1;
}

/* The existing player tick supplies VidState and media time. Neither a
   paused clock nor a seek should count as a stall. */
static inline int ld_player(LiveTrace *t, VidState state, int64_t pos, uint32_t now) {
  if (!t->source) return 0;
  if (state == VID_ENDED || state == VID_ERROR) {
    if (t->waiting == (unsigned)state) return 0;
    t->waiting = (unsigned)state;
    return ld_event(t,t->generation,state == VID_ENDED ? LD_END : LD_ERROR,t->http,now);
  }
  if (state != VID_PLAYING && state != VID_BUFFERING) {
    t->progress = now;
    t->resumeAt = t->playing = t->waiting = 0;
    t->position = pos;
  } else if (state == VID_PLAYING && pos > 0 && pos != t->position) {
    t->playing = 1;
    t->waiting = 0;
    if (t->connected && t->incidentGeneration == t->generation && !t->last.resumed) {
      if (!t->resumeAt || now - t->progress > 2000 || pos < t->position) t->resumeAt = now;
      else if (now - t->resumeAt >= 3000) {
        t->last.resumed = 1;
        t->progress = now;
        t->position = pos;
        return 1;
      }
    }
    t->progress = now;
    t->position = pos;
  } else if (!t->waiting && t->playing && now - t->progress >= 5000) {
    t->waiting = 1;
    return ld_event(t,t->generation,LD_STALL,t->http,now);
  }
  return 0;
}

static inline int ld_recent(const LiveTrace *t, uint32_t now) {
  return t->last.cause && now - t->lastAt < 1800000;
}
#endif
