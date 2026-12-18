/* Mobile is a read-only client of the encrypted profile carrier. No write
   queue, legacy migration or push-back on this path. Stremio's ordinary
   main library still uses its own normal sync. Callbacks run on the UI thread. */
#include "sbcrypto.h"
#include <sys/stat.h>
#include <errno.h>
#include <ctype.h>
#include <unistd.h>
__attribute__((weak)) void profcarry_applied(void) {}
void profcarry_lib_changed(const cJSON *item) {
  (void)item;
}

typedef struct {
  char id[25];
  double mt, received, pending;
} MobileItem;
enum { GET_LIST, GET_PREFS, GET_LIBRARY };
static struct {
  char account[80], dir[1200];
  int paired, candidate, status, step, offered, paused;
  uintptr_t token;
  cJSON *list;
  MobileItem *items;
  int count, capacity;
} pull;

static const char *current_account(void) {
  const char *a = sb_signed_in() ? sb_user_id() : NULL;
  return a && strlen(a) < sizeof pull.account ? a : "";
}
static int secure_folder(const char *path) {
  struct stat s;
  return (!mkdir(path, 0700) || errno == EEXIST) && !lstat(path, &s) && S_ISDIR(s.st_mode) &&
         s.st_uid == geteuid() && !(s.st_mode & 0077);
}
static int account_folder(void) {
  uint8_t hash[32];
  char root[1100], sub[65];
  sbc_sha256(pull.account, strlen(pull.account), hash);
  for (int i = 0; i < 32; i++)
    snprintf(sub + 2 * i, 3, "%02x", hash[i]);
  if (snprintf(root, sizeof root, "%s/profile-sync", store_data_dir()) >= (int)sizeof root ||
      !secure_folder(root))
    return 0;
  snprintf(pull.dir, sizeof pull.dir, "%s/%s", root, sub);
  return secure_folder(pull.dir);
}
static void complete_pull(int status) {
  cJSON_Delete(pull.list);
  pull.list = NULL;
  if (pull.candidate)
    sbx_forget_local();
  pull.candidate = 0;
  pull.status = status;
  ++pull.token;
}
static int same_account(void) {
  return pull.account[0] && !strcmp(pull.account, current_account());
}
int profcloud_paired(void) {
  return pull.paired && same_account();
}
void profcloud_cancel(void) {
  if (pull.status == CLOUD_BUSY) complete_pull(CLOUD_IDLE);
}
int profcloud_status(void) {
  return pull.status;
}
int profcloud_offer(void) {
  if (!same_account() || pull.paused || pull.paired || pull.candidate || pull.offered || !pull.dir[0])
    return 0;
  pull.offered = 1;
  char flag[1280];
  snprintf(flag, sizeof flag, "%s/cloud-v1", pull.dir);
  if (!access(flag, F_OK))
    return 0;
  FILE *f = fopen(flag, "w");
  if (f)
    fclose(f);
  return 1;
}
static void mobile_response(int status, const unsigned char *bytes, size_t len, void *ud);
static void request_rows(int step, cJSON *ids) {
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", sb_auth_key());
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  cJSON_AddItemToObject(o, "ids", ids);
  cJSON_AddBoolToObject(o, "all", 0);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  pull.step = step;
  pull.status = CLOUD_BUSY;
  if (!body || !net_post_json(STREMIO_API "/api/datastoreGet", body, mobile_response, (void *)++pull.token))
    complete_pull(CLOUD_NETWORK);
  free(body);
}
static void request_list(void) {
  char id[25];
  sbx_id(nm_list(), id);
  cJSON *ids = cJSON_CreateArray();
  cJSON_AddItemToArray(ids, cJSON_CreateString(id));
  request_rows(GET_LIST, ids);
}
void profcloud_pull(void) {
  if (profcloud_paired() && keys_for_account() && pull.status != CLOUD_BUSY)
    request_list();
}
void profcloud_adopt(const uint8_t secret[32]) {
  if (!same_account() || pull.paired || pull.status == CLOUD_BUSY)
    return;
  if (!pull.dir[0] || !sbx_candidate(pull.account, secret)) {
    pull.status = CLOUD_STORAGE;
    return;
  }
  pull.candidate = 1;
  request_list();
}
/* Only a successful sign-in provides a new choice. A cold start keeps
   the preference for that account, including a previous opt-out. */
static void select_account(int automatic) {
  const char *a = current_account();
  if (automatic < 0 && !strcmp(a, pull.account))
    return;
  uintptr_t token = pull.token + 1;
  cJSON_Delete(pull.list);
  free(pull.items);
  memset(&pull, 0, sizeof pull);
  pull.token = token;
  sbx_forget_local();
  if (!*a)
    return;
  snprintf(pull.account, sizeof pull.account, "%s", a);
  if (!account_folder()) {
    pull.dir[0] = 0;
    pull.status = CLOUD_STORAGE;
    return;
  }
  char flag[1280];
  snprintf(flag, sizeof flag, "%s/paused", pull.dir);
  if (automatic >= 0) {
    profcloud_offer(); /* An explicit choice replaces the upgrade prompt. */
    if (automatic)
      unlink(flag);
    else {
      FILE *f = fopen(flag, "w");
      if (f)
        fclose(f);
    }
  }
  pull.paused = automatic == 0 || !access(flag, F_OK);
  if (sbx_load_local(pull.dir)) {
    if (!sbx_account(a)) {
      sbx_forget_local();
      pull.status = CLOUD_STORAGE;
      return;
    }
    pull.paired = 1;
    if (!pull.paused)
      profcloud_pull();
  }
}
void profcloud_signin(int automatic) {
  select_account(!!automatic);
}
int profcloud_auto(void) {
  return profcloud_paired() && !pull.paused;
}
void profcarry_tick(void) {
  select_account(-1);
}
void profcarry_fetch(void) {
  if (!pull.paused)
    profcloud_pull();
}

/* The standard library metadata pass discovers secondary library rows. */
void profcarry_seen(const char *id, double mt) {
  if (!profcloud_paired() || !id || !strncmp(id, "opx1", 4) || strlen(id) != 24 || !profcarry_ours(id))
    return;
  for (int i = 0; i < pull.count; i++)
    if (!strcmp(pull.items[i].id, id)) {
      pull.items[i].mt = mt;
      return;
    }
  if (pull.count == pull.capacity) {
    int cap = pull.capacity + 128;
    MobileItem *n = realloc(pull.items, sizeof(*n) * cap);
    if (!n)
      return;
    pull.items = n;
    pull.capacity = cap;
  }
  MobileItem *m = pull.items + pull.count++;
  *m = (MobileItem){.mt = mt};
  memcpy(m->id, id, 25);
}
static void next_library_batch(void) {
  cJSON *ids = cJSON_CreateArray();
  int n = 0;
  for (int i = 0; i < pull.count && n < 64; i++) {
    MobileItem *m = pull.items + i;
    if (m->mt <= m->received)
      continue;
    m->pending = m->mt;
    cJSON_AddItemToArray(ids, cJSON_CreateString(m->id));
    n++;
  }
  if (n)
    request_rows(GET_LIBRARY, ids);
  else {
    cJSON_Delete(ids);
    complete_pull(CLOUD_OK);
  }
}
static void library_rows(const cJSON *rows) {
  int changed = 0;
  const cJSON *it;
  cJSON_ArrayForEach(it, rows) {
    char name[200];
    cJSON *v = carry_unwrap(it, name, sizeof name);
    size_t ll = strlen(nm_lib());
    if (v && !strncmp(name, nm_lib(), ll)) {
      char *pid = name + ll, *end = strchr(pid, ':');
      if (end && end > pid && end - pid <= 10) {
        *end = 0;
        const Profile *p = profiles_get(pid);
        if (p && !p->del && strcmp(pid, PROF_MAIN)) {
          cJSON *a = cJSON_CreateArray();
          cJSON_AddItemToArray(a, v);
          v = NULL;
          changed += profsync_plib_take(pid, a);
          cJSON_Delete(a);
        }
      }
    }
    cJSON_Delete(v);
  }
  for (int i = 0; i < pull.count; i++) {
    MobileItem *m = pull.items + i;
    if (m->pending > 0) {
      m->received = m->pending;
      m->pending = 0;
    }
  }
  if (changed)
    profcarry_applied();
  next_library_batch();
}
static const char *record_id(const cJSON *entry) {
  return cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(entry, "id"));
}
static int removed(const cJSON *entry) {
  const cJSON *d = cJSON_GetObjectItemCaseSensitive(entry, "del");
  return cJSON_IsNumber(d) && d->valueint;
}
static int valid_list(const cJSON *list) {
  if (!cJSON_IsArray(list) || cJSON_GetArraySize(list) > 15)
    return 0;
  const cJSON *e, *prev;
  int mainFound = 0, liveCount = 0;
  cJSON_ArrayForEach(e, list) {
    const char *id = record_id(e);
    if (!id || !*id || strlen(id) > 10)
      return 0;
    for (const char *p = id; *p; p++)
      if (!isalnum((unsigned char)*p) && *p != '_' && *p != '-')
        return 0;
    cJSON_ArrayForEach(prev, list) {
      if (prev == e)
        break;
      if (!strcmp(id, record_id(prev)))
        return 0;
    }
    if (!removed(e)) {
      liveCount++;
      if (!strcmp(id, PROF_MAIN))
        mainFound = 1;
    }
  }
  return mainFound && liveCount <= PROF_MAX;
}
static void receive_list(const cJSON *rows) {
  char name[200];
  cJSON *v = carry_unwrap(cJSON_GetArrayItem(rows, 0), name, sizeof name);
  const cJSON *list = cJSON_GetObjectItemCaseSensitive(v, "list");
  if (v && !strcmp(name, nm_list()) && valid_list(list))
    pull.list = cJSON_Duplicate(list, 1);
  cJSON_Delete(v);
  if (!pull.list) {
    complete_pull(CLOUD_INCOMPLETE);
    return;
  }
  const cJSON *e;
  cJSON *ids = cJSON_CreateArray();
  cJSON_ArrayForEach(e, pull.list) if (!removed(e)) {
    char id[25];
    snprintf(name, sizeof name, "%s%s", nm_pref(), record_id(e));
    sbx_id(name, id);
    cJSON_AddItemToArray(ids, cJSON_CreateString(id));
  }
  request_rows(GET_PREFS, ids);
}
static void receive_prefs(const cJSON *rows) {
  const cJSON *it;
  cJSON *prefs = cJSON_CreateObject();
  size_t len = strlen(nm_pref());
  cJSON_ArrayForEach(it, rows) {
    char name[200];
    cJSON *v = carry_unwrap(it, name, sizeof name);
    if (v && !strncmp(name, nm_pref(), len) && cJSON_IsObject(cJSON_GetObjectItemCaseSensitive(v, "k")))
      cJSON_AddItemToObject(prefs, name + len, v);
    else
      cJSON_Delete(v);
  }
  /* No partial snapshot, and no trust persisted until we decrypt
     this account's list and every live profile's preferences. */
  cJSON_ArrayForEach(it,
                     pull.list) if (!removed(it) && !cJSON_GetObjectItemCaseSensitive(prefs, record_id(it))) {
    cJSON_Delete(prefs);
    complete_pull(CLOUD_INCOMPLETE);
    return;
  }
  int first = pull.candidate;
  if (first && !sbx_commit_local(pull.dir)) {
    cJSON_Delete(prefs);
    complete_pull(CLOUD_STORAGE);
    return;
  }
  pull.paired = 1;
  pull.candidate = 0;
  int changed = profiles_restore(pull.list);
  cJSON_ArrayForEach(it, pull.list) if (!removed(it)) {
    const char *id = record_id(it);
    changed += profsync_restore_bundle(id, cJSON_GetObjectItemCaseSensitive(prefs, id));
  }
  cJSON_Delete(prefs);
  if (first || changed) {
    store_flush();
    profcarry_applied();
  }
  next_library_batch();
  if (first)
    sb_sync_soon(1);
}
static void mobile_response(int status, const unsigned char *bytes, size_t len, void *ud) {
  (void)len;
  if ((uintptr_t)ud != pull.token || !same_account())
    return;
  cJSON *j = status == 200 && bytes ? net_json(bytes) : NULL;
  const cJSON *rows = cJSON_GetObjectItemCaseSensitive(j, "result");
  if (!cJSON_IsArray(rows))
    complete_pull(CLOUD_NETWORK);
  else if (pull.step == GET_LIST)
    receive_list(rows);
  else if (pull.step == GET_PREFS)
    receive_prefs(rows);
  else
    library_rows(rows);
  net_json_free(j);
}
