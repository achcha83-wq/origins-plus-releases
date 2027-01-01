/* Sender-only policy. A local address is a route, never a remembered TV's identity. */
#ifndef ORIGINS_PHONE_CAST_SESSION_H
#define ORIGINS_PHONE_CAST_SESSION_H
#include "cJSON.h"
#include <string.h>
#include <strings.h>

static inline int cast_same_id(const char *a, const char *b) {
  return a[0] && !strcmp(a, b);
}

/* A remote launch key belongs to the TV's SSDP UUID, even before its app starts.
   Do not reuse legacy IP keys or persist a remote key for an unidentified device. */
static inline int cast_remote_id(const char *line, char *out, size_t cap) {
  while (*line == ' ' || *line == '\t') ++line;
  if (strncasecmp(line, "uuid:", 5)) return 0;
  line += 5;
  size_t n = strspn(line, "0123456789abcdefABCDEF-");
  if (n != 36 || n >= cap || (line[n] && line[n] != ':' && line[n] != '\r' && line[n] != '\n')) return 0;
  for (size_t i = 0; i < n; ++i)
    if ((line[i] == '-') != (i == 8 || i == 13 || i == 18 || i == 23)) return 0;
  memcpy(out, line, n);
  out[n] = 0;
  return 1;
}

/* A person entering a PIN may take their time. Only requests awaiting a reply
   from the receiver get a short deadline. Never accept ready before hello. */
typedef enum { CAST_ENTER_CODE, CAST_WAIT_TOKEN, CAST_WAIT_READY, CAST_LINKED } CastStage;
typedef struct { CastStage stage; double deadline; } CastHandshake;

static inline void cast_wait(CastHandshake *h, CastStage stage, double now) {
  h->stage = stage;
  h->deadline = (stage == CAST_WAIT_TOKEN || stage == CAST_WAIT_READY) ? now + 10.0 : 0;
}
static inline int cast_expired(const CastHandshake *h, double now) {
  return h->deadline > 0 && now >= h->deadline;
}
static inline int cast_accept_token(const CastHandshake *h, const char *token, size_t cap) {
  return h->stage == CAST_WAIT_TOKEN && token[0] && strlen(token) < cap;
}
/* A receiver with the same guide resolves this reference locally. The
   serializer deliberately has no URL, artwork, account or Stream argument. */
static inline char *cast_iptv_message(const char *id) {
  if (!id || strncmp(id, "xc:", 3) || strspn(id + 3, "0123456789abcdef") != 8 || id[11] != ':') return NULL;
  const char *number = id + 12;
  if (!number[0] || strlen(number) > 10 || strspn(number, "0123456789") != strlen(number)) return NULL;
  cJSON *o = cJSON_CreateObject();
  cJSON *meta = cJSON_AddObjectToObject(o, "meta");
  if (!meta || !cJSON_AddStringToObject(o, "t", "play") || !cJSON_AddStringToObject(o, "url", "") ||
      !cJSON_AddStringToObject(o, "title", "Live TV") || !cJSON_AddStringToObject(meta, "type", "tv") ||
      !cJSON_AddStringToObject(meta, "id", id)) {
    cJSON_Delete(o);
    return NULL;
  }
  char *request = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  return request;
}
#endif
