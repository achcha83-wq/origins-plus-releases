/* Initial sign-in and explicit restore. Ongoing changes use the same
   encrypted revision merge and write queue as the TV and Mac clients. */
#include "sbcrypto.h"
#include <sys/stat.h>
#include <errno.h>
#include <ctype.h>
#include <unistd.h>
enum { GET_LIST, GET_PREFS };
static struct {
  char account[80], dir[1200];
  int paired, candidate, status, step, offered, paused;
  uintptr_t token;
  cJSON *list;
  int background;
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
  pull.background = 0;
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
  pthread_mutex_lock(&kmu);
  sbx_id(nm_list(), id);
  pthread_mutex_unlock(&kmu);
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
  reset_session();
  memset(&pull, 0, sizeof pull);
  pull.token = token;
  pthread_mutex_lock(&kmu);
  sbx_forget_local();
  pthread_mutex_unlock(&kmu);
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
    if (!pull.paused) {
      pull.background = 1;
      profcloud_pull();
    }
  }
}
void profcloud_signin(int automatic) {
  select_account(!!automatic);
}
void profcloud_enable(void) {
  if (!same_account() || !pull.dir[0] || !pull.paused) return;
  char flag[1280];
  snprintf(flag, sizeof flag, "%s/paused", pull.dir);
  if (!unlink(flag) || errno == ENOENT) pull.paused = 0;
}
int profcloud_auto(void) {
  return profcloud_paired() && !pull.paused;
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
    pthread_mutex_lock(&kmu);
    sbx_id(name, id);
    pthread_mutex_unlock(&kmu);
    cJSON_AddItemToArray(ids, cJSON_CreateString(id));
    snprintf(name, sizeof name, "activity:%s", record_id(e));
    pthread_mutex_lock(&kmu);
    sbx_id(name, id);
    pthread_mutex_unlock(&kmu);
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
    else if (v && !strncmp(name, "activity:", 9) && cJSON_IsArray(cJSON_GetObjectItemCaseSensitive(v, "items")))
      cJSON_AddItemToObject(prefs, name, v);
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
  int changed = pull.background ? profiles_merge(pull.list) : profiles_restore(pull.list);
  remember_list(pull.list);
  cJSON_ArrayForEach(it, pull.list) if (!removed(it)) {
    const char *id = record_id(it);
    remember_row(id, cJSON_GetObjectItemCaseSensitive(prefs, id));
    if (pull.background) changed += profsync_merge_bundle(id, cJSON_GetObjectItemCaseSensitive(prefs, id), NULL);
    else changed += profsync_restore_bundle(id, cJSON_GetObjectItemCaseSensitive(prefs, id));
    char name[32];
    snprintf(name, sizeof name, "activity:%s", id);
    const cJSON *activity = cJSON_GetObjectItemCaseSensitive(prefs, name);
    int missing = 0;
    changed += profsync_activity_take(id, activity, &missing);
    if (missing) resend(id);
    else {
      snprintf(name, sizeof name, "@%.10s", id);
      remember_row(name, activity);
    }
  }
  cJSON_Delete(prefs);
  if (first || changed) {
    store_flush();
    profcarry_applied();
  }
  complete_pull(CLOUD_OK);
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

  net_json_free(j);
}
