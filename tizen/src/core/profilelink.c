/* Restore only. Private account records hold an envelope and a random factor
   per purpose. The server contributing to HKDF receives only SHA256(factor ||
   seed). A signed-in account with both records can recover that backup. */
#include "core/profilelink.h"
#include "core/profcarry.h"
#include "core/sbx.h"
#include "core/stremio.h"
#include "core/net.h"
#include "core/xtream.h"
#include "sbcrypto.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RESTORE_URL "https://origins-plus-restore.ach-cha83.workers.dev/v1"
enum { IDLE, READING, UNLOCKING, PROFILES, PROVIDER, DONE, FAILED };
enum { LOGIN_BYTES = 704, OVERHEAD = 32 + 12 + 16 };
static uintptr_t sequence;
static struct {
  int state, iptv;
  char account[80], id[25], ref[25];
  uint8_t box[LOGIN_BYTES + OVERHEAD];
  const char *message;
} job;
static void clear_bytes(void *p, size_t n) {
  volatile uint8_t *v = p;
  while (n--)
    *v++ = 0;
}
static int active(void) {
  const char *a = sb_signed_in() ? sb_user_id() : NULL;
  return a && *a && !strcmp(a, job.account);
}
int cloud_busy(void) {
  return job.state >= READING && job.state <= PROVIDER;
}
int cloud_success(void) {
  return job.state == DONE;
}
const char *cloud_message(void) {
  return job.message ? job.message : "";
}
void cloud_close(void) {
  ++sequence;
  if (job.state == PROVIDER)
    xc_cancel();
  if (job.state == PROFILES)
    profcloud_cancel();
  clear_bytes(&job, sizeof job);
}
static void finish(int success, const char *message) {
  ++sequence;
  clear_bytes(job.box, sizeof job.box);
  job.state = success ? DONE : FAILED;
  job.message = message;
}
static void invalid(void) {
  finish(0, "Could not verify this backup. Your existing data is unchanged.");
}
static void offline(void) {
  finish(0, "Could not reach cloud sync. Check your connection and try again.");
}
static void hex(const uint8_t *p, size_t n, char *out) {
  for (size_t i = 0; i < n; i++)
    snprintf(out + i * 2, 3, "%02x", p[i]);
}
static int decode(const char *s, uint8_t *out, size_t n) {
  if (!s || strlen(s) != 2 * n)
    return 0;
  for (size_t i = 0; i < 2 * n; i++) {
    char c = s[i];
    int x = (c >= '0' && c <= '9') ? c - '0' : (c >= 'a' && c <= 'f') ? c - 'a' + 10 : -1;
    if (x < 0)
      return 0;
    if (i % 2)
      out[i / 2] |= x;
    else
      out[i / 2] = x << 4;
  }
  return 1;
}
static void record_id(char out[25], const char *kind) {
  char label[150];
  uint8_t hash[32];
  snprintf(label, sizeof label, "Origins+ sync 1/%s/%s", kind, job.account);
  sbc_sha256(label, strlen(label), hash);
  memcpy(out, "opx1", 4);
  hex(hash, 10, out + 4);
}
static void install(const uint8_t *plain) {
  if (!job.iptv) {
    job.state = PROFILES;
    job.message = "Restoring profiles and settings…";
    profcloud_adopt(plain);
    return;
  }
  XcAccount a = {0};
  _Static_assert(sizeof a.host + sizeof a.user + sizeof a.pass + sizeof a.label == LOGIN_BYTES,
                 "v1 provider encoding");
  memcpy(a.host, plain, 384);
  memcpy(a.user, plain + 384, 128);
  memcpy(a.pass, plain + 512, 128);
  memcpy(a.label, plain + 640, 64);
  a.uk_gr_only = xc_account()->uk_gr_only;
  if (a.host[383] || a.user[127] || a.pass[127] || a.label[63] || strncmp(a.host, "https://", 8) ||
      !a.user[0] || !a.pass[0] || xc_connect(a))
    invalid();
  else {
    job.state = PROVIDER;
    job.message = "Checking the saved login with your IPTV provider…";
  }
  clear_bytes(&a, sizeof a);
}
static void unlock(int status, const unsigned char *bytes, size_t len, void *ud) {
  if ((uintptr_t)ud != sequence || job.state != UNLOCKING || !active())
    return;
  uint8_t salt[32] = {0}, key[32] = {0}, plain[LOGIN_BYTES] = {0};
  size_t n = job.iptv ? LOGIN_BYTES : 32;
  if (status != 200 || len != 64 || !decode((const char *)bytes, salt, 32))
    offline();
  else {
    sbx_hkdf(salt, 32, job.box, 32, (const uint8_t *)job.id, 24, key, 32);
    if (sbc_gcm_decrypt(key, 256, job.box + 32, (const uint8_t *)job.id, 24, job.box + 44, n,
                        job.box + 44 + n, plain))
      install(plain);
    else
      invalid();
  }
  clear_bytes(job.box, sizeof job.box);
  clear_bytes(plain, sizeof plain);
  clear_bytes(key, sizeof key);
  clear_bytes(salt, sizeof salt);
}
static const char *value(const cJSON *o, const char *k) {
  return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, k));
}
static int read_records(const cJSON *rows, char challenge[65]) {
  const char *box = NULL, *factor = NULL;
  const cJSON *row;
  cJSON_ArrayForEach(row, rows) {
    const char *id = value(row, "_id"), *type = value(row, "type");
    if (!id || !type || strcmp(type, "other") ||
        !cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(row, "removed")))
      return 0;
    if (!strcmp(id, job.id))
      box = value(row, "name");
    if (!strcmp(id, job.ref))
      factor = value(row, "name");
  }
  uint8_t input[64] = {0}, digest[32];
  int ok = box && factor && !strncmp(box, "OPC1", 4) && !strncmp(factor, "OPF1", 4) &&
           decode(box + 4, job.box, (job.iptv ? LOGIN_BYTES : 32) + OVERHEAD) &&
           decode(factor + 4, input, 32);
  if (ok) {
    memcpy(input + 32, job.box, 32);
    sbc_sha256(input, 64, digest);
    hex(digest, 32, challenge);
  }
  clear_bytes(input, sizeof input);
  return ok;
}
static void receive(int status, const unsigned char *bytes, size_t len, void *ud) {
  (void)len;
  if ((uintptr_t)ud != sequence || job.state != READING || !active())
    return;
  cJSON *j = status == 200 && bytes ? net_json(bytes) : NULL;
  const cJSON *rows = cJSON_GetObjectItemCaseSensitive(j, "result");
  char challenge[65];
  if (!cJSON_IsArray(rows))
    offline();
  else if (!cJSON_GetArraySize(rows))
    finish(0, job.iptv ? "No IPTV backup was found for this account."
                       : "No profile backup was found for this account.");
  else if (cJSON_GetArraySize(rows) != 2 || !read_records(rows, challenge))
    invalid();
  else {
    job.state = UNLOCKING;
    if (!net_post_hdr_t(RESTORE_URL, challenge, "text/plain", NULL, 15000, unlock, (void *)++sequence))
      offline();
  }
  net_json_free(j);
}
void cloud_start(int iptv) {
  cloud_close();
  const char *a = sb_signed_in() ? sb_user_id() : NULL;
  if (!a || !*a || strlen(a) >= sizeof job.account || !sb_auth_key() || !*sb_auth_key()) {
    finish(0, "Sign in to sync your account.");
    return;
  }
  strcpy(job.account, a);
  job.iptv = !!iptv;
  if (!iptv && profcloud_paired()) {
    job.state = PROFILES;
    job.message = "Refreshing profiles and settings…";
    profcloud_pull();
    return;
  }
  job.state = READING;
  job.message = "Retrieving your encrypted backup…";
  record_id(job.id, iptv ? "iptv" : "profiles");
  record_id(job.ref, iptv ? "iptv-factor" : "profiles-factor");
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", sb_auth_key());
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  cJSON_AddBoolToObject(o, "all", 0);
  const char *ids[] = {job.id, job.ref};
  cJSON_AddItemToObject(o, "ids", cJSON_CreateStringArray(ids, 2));
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  if (!body || !net_post_json(STREMIO_API "/api/datastoreGet", body, receive, (void *)++sequence))
    offline();
  if (body) {
    clear_bytes(body, strlen(body));
    free(body);
  }
}
void cloud_tick(void) {
  if (!cloud_busy())
    return;
  if (!active()) {
    cloud_close();
    finish(0, "Account changed. Sync stopped.");
    return;
  }
  if (job.state == PROVIDER) {
    int result = xc_poll();
    if (result > 0)
      finish(1, "IPTV login synced. Your channel filter is unchanged.");
    else if (result < 0)
      finish(0, "Could not verify or save the IPTV login. Your previous login is unchanged.");
  } else if (job.state == PROFILES) {
    switch (profcloud_status()) {
    case CLOUD_BUSY:
      break;
    case CLOUD_OK:
      finish(1, "Your profiles and settings are up to date.");
      break;
    case CLOUD_STORAGE:
      finish(0, "Could not save the account key. Check device storage.");
      break;
    case CLOUD_NETWORK:
      offline();
      break;
    default:
      invalid();
      break;
    }
  }
}
