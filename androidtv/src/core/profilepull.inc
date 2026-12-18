/* A manual pull never needs another device. Validate all live preferences
   before committing a new key. Pause background sync during this transaction. */
#include <ctype.h>
enum { GET_LIST, GET_PREFS };
static struct {
  char account[80], dir[1200];
  int candidate, status, step;
  uintptr_t token;
  cJSON *list;
} pull;
static int same_account(void) {
  const char *a = sb_signed_in() ? sb_user_id() : NULL;
  return a && *a && !strcmp(a, pull.account);
}
static void complete_pull(int status) {
  cJSON_Delete(pull.list);
  pull.list = NULL;
  if (pull.candidate) {
    pthread_mutex_lock(&kmu);
    sbx_forget_local();
    pthread_mutex_unlock(&kmu);
  }
  pull.candidate = 0;
  pull.status = status;
  ++pull.token;
}
int profcloud_paired(void) {
  return sb_signed_in() && sbx_local() && keys_for_account();
}
void profcloud_cancel(void) {
  if (pull.status == CLOUD_BUSY)
    complete_pull(CLOUD_IDLE);
}
int profcloud_status(void) {
  return pull.status;
}
static void restore_response(int status, const unsigned char *bytes, size_t len, void *ud);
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
  if (!body || !net_post_json(STREMIO_API "/api/datastoreGet", body, restore_response, (void *)++pull.token))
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
static int begin_restore(void) {
  const char *a = sb_signed_in() ? sb_user_id() : NULL;
  if (!a || !*a || strlen(a) >= sizeof pull.account || !store_data_dir())
    return 0;
  snprintf(pull.account, sizeof pull.account, "%s", a);
  int n = snprintf(pull.dir, sizeof pull.dir, "%s", store_data_dir());
  return n > 0 && n < (int)sizeof pull.dir;
}
void profcloud_pull(void) {
  if (!begin_restore() || !profcloud_paired()) {
    complete_pull(CLOUD_STORAGE);
    return;
  }
  request_list();
}
void profcloud_adopt(const uint8_t secret[32]) {
  if (!begin_restore()) {
    complete_pull(CLOUD_STORAGE);
    return;
  }
  pthread_mutex_lock(&kmu);
  pull.candidate = sbx_candidate(pull.account, secret);
  pthread_mutex_unlock(&kmu);
  if (!pull.candidate) {
    complete_pull(CLOUD_STORAGE);
    return;
  }
  request_list();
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
  pull.candidate = 0;
  int changed = profiles_restore(pull.list);
  remember_list(pull.list);
  cJSON_ArrayForEach(it, pull.list) if (!removed(it)) {
    const char *id = record_id(it);
    remember_row(id, cJSON_GetObjectItemCaseSensitive(prefs, id));
    changed += profsync_restore_bundle(id, cJSON_GetObjectItemCaseSensitive(prefs, id));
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
  if (first)
    sb_sync_soon(1);
}
static void restore_response(int status, const unsigned char *bytes, size_t len, void *ud) {
  (void)len;
  if ((uintptr_t)ud != pull.token || !same_account())
    return;
  cJSON *j = status == 200 && bytes ? net_json(bytes) : NULL;
  const cJSON *rows = cJSON_GetObjectItemCaseSensitive(j, "result");
  if (!cJSON_IsArray(rows))
    complete_pull(CLOUD_NETWORK);
  else if (pull.step == GET_LIST)
    receive_list(rows);
  else
    receive_prefs(rows);
  net_json_free(j);
}
