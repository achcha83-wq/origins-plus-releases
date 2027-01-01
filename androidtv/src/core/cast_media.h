#ifndef ORIGINS_CAST_MEDIA_H
#define ORIGINS_CAST_MEDIA_H

#include "cJSON.h"
#include <string.h>
#include <math.h>

/* The playback protocol contains public catalogue references, never arbitrary
   add-on strings, links or player objects. Unknown IDs require direct casting. */
static inline int cast_media_title(const char *type, const char *id, const char *vid) {
  if (!type || !id || !vid || (strcmp(type, "movie") && strcmp(type, "series"))) return 0;
  if (strncmp(id, "tt", 2)) return 0;
  size_t n = strspn(id + 2, "0123456789");
  if (n < 5 || n > 12 || id[n + 2] || strncmp(vid, id, n + 2)) return 0;
  const char *p = vid + n + 2;
  if (!*p) return 1;
  if (strcmp(type, "series")) return 0;
  for (int i = 0; i < 2; ++i) {
    if (*p++ != ':') return 0;
    size_t count = strspn(p, "0123456789");
    if (!count || count > 6) return 0;
    p += count;
  }
  return !*p;
}

static inline int cast_media_channel(const char *id) {
  if (!id || strncmp(id, "xc:", 3) || strspn(id + 3, "0123456789abcdef") != 8 || id[11] != ':') return 0;
  size_t n = strspn(id + 12, "0123456789");
  return n && n <= 10 && !id[12 + n];
}

static inline const char *cast_field(const cJSON *o, const char *k) {
  const cJSON *v = cJSON_GetObjectItemCaseSensitive(o, k);
  return cJSON_IsString(v) ? v->valuestring : "";
}

/* Reconstruct from the allowlist at BOTH ends. Never forward the input JSON,
   including unexpected nested keys in an otherwise valid command. */
static inline cJSON *cast_media_command(const cJSON *in) {
  const char *t = cast_field(in, "t");
  cJSON *out = cJSON_CreateObject();
  if (!out || !cJSON_AddStringToObject(out, "t", t)) goto bad;
  if (!strcmp(t, "playbest") || !strcmp(t, "play")) {
    const cJSON *meta = cJSON_GetObjectItemCaseSensitive(in, "meta");
    const char *id = cast_field(meta, "id"), *type = cast_field(meta, "type"), *vid = cast_field(meta, "vid");
    int live = !strcmp(t, "play");
    if (live ? (strcmp(type, "tv") || !cast_media_channel(id)) : !cast_media_title(type, id, vid)) goto bad;
    cJSON *m = cJSON_AddObjectToObject(out, "meta");
    if (!m || !cJSON_AddStringToObject(m, "type", type) || !cJSON_AddStringToObject(m, "id", id)) goto bad;
    if (live) return out;
    if (!cJSON_AddStringToObject(m, "vid", vid)) goto bad;
  }
  if (!strcmp(t, "seek") || !strcmp(t, "playbest") || !strcmp(t, "subdelay")) {
    const char *k = !strcmp(t, "subdelay") ? "ms" : "pos";
    const cJSON *v = cJSON_GetObjectItemCaseSensitive(in, k);
    if (!cJSON_IsNumber(v) || !isfinite(v->valuedouble) || fabs(v->valuedouble) > 1000000) goto bad;
    if (!cJSON_AddNumberToObject(out, k, v->valuedouble)) goto bad;
    return out;
  }
  if (!strcmp(t, "pointer")) {
    const cJSON *x = cJSON_GetObjectItemCaseSensitive(in, "x"), *y = cJSON_GetObjectItemCaseSensitive(in, "y");
    if (!cJSON_IsNumber(x) || !cJSON_IsNumber(y) || !(fabs(x->valuedouble) <= 512) || !(fabs(y->valuedouble) <= 512)) goto bad;
    cJSON_AddNumberToObject(out, "x", x->valueint);
    cJSON_AddNumberToObject(out, "y", y->valueint);
    if (cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(in, "click"))) cJSON_AddTrueToObject(out, "click");
    return out;
  }
  if (!strcmp(t, "audio") || !strcmp(t, "sub")) {
    const char *id = cast_field(in, "id");
    if (!*id || strlen(id) > 32 || id[strspn(id, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789:_-")]) goto bad;
    cJSON_AddStringToObject(out, "id", id);
    return out;
  }
  if (!strcmp(t, "pause") || !strcmp(t, "resume") || !strcmp(t, "stop") ||
      !strcmp(t, "playnow") || !strcmp(t, "tracks?") || !strcmp(t, "subsync")) return out;
bad:
  cJSON_Delete(out);
  return NULL;
}
#endif
