/* The main library has its own Stremio transport. Retain unsent title
   versions in the local store, including removals, across app restarts.
   Only one batch is in flight. A late reply cannot clear a newer edit. */
static cJSON *main_attempt;
static unsigned main_generation;
static int main_dirty;
static Uint32 main_retry;
static cJSON *main_edits(int create) {
  const char *me = sb_user_id();
  if (!me || !*me) return NULL;
  cJSON *p = store_root_node("libraryEdits");
  if (!p || strcmp(js_str(p, "account", ""), me)) {
    if (!create) return NULL;
    p = cJSON_CreateObject();
    cJSON_AddStringToObject(p, "account", me);
    cJSON_AddObjectToObject(p, "versions");
    store_root_set_node("libraryEdits", p);
  }
  return cJSON_GetObjectItemCaseSensitive(p, "versions");
}
static void save_main_edits(cJSON *edits) {
  if (edits && edits->child) store_root_set_node("libraryEdits", store_root_node("libraryEdits"));
  else store_remove("libraryEdits");
}
static void main_edits_reset(void) {
  main_generation++;
  cJSON_Delete(main_attempt);
  main_attempt = NULL;
  main_retry = 0;
  main_dirty = 0;
  store_remove("libraryEdits");
}
static void main_result(int st, const unsigned char *b, size_t n, void *ud) {
  (void)n;
  if ((uintptr_t)ud != main_generation || !main_attempt) return;
  cJSON *reply = st == 200 && b ? net_json(b) : NULL;
  int ok = reply && !cJSON_GetObjectItemCaseSensitive(reply, "error");
  net_json_free(reply);
  cJSON *edits = main_edits(0);
  if (ok && edits) {
    const cJSON *v;
    cJSON_ArrayForEach(v, main_attempt) {
      if (cJSON_Compare(v, cJSON_GetObjectItemCaseSensitive(edits, v->string), 1))
        cJSON_DeleteItemFromObjectCaseSensitive(edits, v->string);
    }
    save_main_edits(edits);
  }
  cJSON_Delete(main_attempt);
  main_attempt = NULL;
  main_dirty = main_edits(0) != NULL;
  main_retry = !ok && main_dirty ? SDL_GetTicks() + 60000 : 0;
}
void sb_library_flush(void) {
  if (!main_dirty || main_attempt || libSyncing ||
      (main_retry && (int32_t)(SDL_GetTicks() - main_retry) < 0) || !sb_auth_key()) return;
  cJSON *edits = main_edits(0);
  main_dirty = 0;
  if (!edits) return;
  cJSON *changes = cJSON_CreateArray(), *v = edits->child;
  main_attempt = cJSON_CreateObject();
  while (v && cJSON_GetArraySize(changes) < 50) {
    cJSON *next = v->next;
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root_lib(), v->string);
    if (!it || sb_hidden_id(v->string) || !cJSON_IsString(v) ||
        strcmp(js_str(it, "_id", ""), v->string) || strcmp(js_str(it, "_mtime", ""), v->valuestring)) {
      cJSON_Delete(cJSON_DetachItemViaPointer(edits, v));
    } else {
      cJSON_AddItemToArray(changes, cJSON_Duplicate(it, 1));
      cJSON_AddItemToObject(main_attempt, v->string, cJSON_Duplicate(v, 1));
    }
    v = next;
  }
  save_main_edits(edits);
  if (!changes->child) {
    cJSON_Delete(main_attempt);
    main_attempt = NULL;
    cJSON_Delete(changes);
    return;
  }
  cJSON *o = cJSON_CreateObject();
  cJSON_AddStringToObject(o, "authKey", sb_auth_key());
  cJSON_AddStringToObject(o, "collection", "libraryItem");
  cJSON_AddItemToObject(o, "changes", changes);
  char *body = cJSON_PrintUnformatted(o);
  cJSON_Delete(o);
  void *token = (void *)(uintptr_t)++main_generation;
  if (!body || !net_post_json(STREMIO_API "/api/datastorePut", body, main_result, token))
    main_result(0, NULL, 0, token);
  free(body);
}
static void push_raw(cJSON *it) {
  const char *id = js_str(it, "_id", ""), *version = js_str(it, "_mtime", "");
  if (!sb_auth_key() || !*id || !*version || sb_hidden_id(id)) return;
  cJSON *edits = main_edits(1);
  if (!edits) return;
  cJSON_DeleteItemFromObjectCaseSensitive(edits, id);
  cJSON_AddStringToObject(edits, id, version);
  save_main_edits(edits);
  main_dirty = 1;
  main_retry = 0;
  sb_library_flush();
}
