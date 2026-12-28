/* A separate sealed row per profile keeps older clients that write
   preferences from replacing activity. A full snapshot includes removals
   and has no 200-entry limit from the peer-to-peer transport. */
static int safe_entry(int f, const char *key, const cJSON *v) {
  if (!key || !*key || strlen(key) >= 200 || strpbrk(key, "/?#@\t\r\n") ||
      (!strncmp(key, "xc:", 3) && !live_family(f))) return 0;
  if (!v || cJSON_IsNull(v)) return 1;
  if (!strcmp(FAM[f], "surfSeen"))
    return !strncmp(key, "tt", 2) && strlen(key) >= 7 && strlen(key) <= 12 &&
           !key[2 + strspn(key+2, "0123456789")] && cJSON_IsNumber(v) && v->valuedouble > 0;
  if (live_family(f))
    return !strcmp(ps(v, "id", ""), key) && cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(v, "at"));
  if (!strcmp(FAM[f], "cwHide")) {
    const char *lw = ps(v, "lw", "");
    return cJSON_IsNumber(cJSON_GetObjectItemCaseSensitive(v, "at")) &&
           strlen(lw) <= 40 && !lw[strspn(lw, "0123456789TtZz:.+- ")];
  }
  if (!strcmp(FAM[f], "twPbDrop")) return cJSON_IsTrue(v);
  if (!strcmp(FAM[f], "upHide") || !strcmp(FAM[f], "twHide")) return cJSON_IsNumber(v);
  if (!strcmp(FAM[f], "tasteStarts") || !strcmp(FAM[f], "tasteQuiet") || !strcmp(FAM[f], "tasteMoods"))
    return cJSON_IsArray(v) && cJSON_GetArraySize(v) >= 2;
  return cJSON_IsObject(v);
}
static cJSON *activity_value(int f, const cJSON *v) {
  if (cJSON_IsNull(v)) return cJSON_CreateNull();
  if (!live_family(f) && strcmp(FAM[f], "cwHide")) return cJSON_Duplicate(v, 1);
  cJSON *o = cJSON_CreateObject();
  cJSON_AddNumberToObject(o, "at", cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(v, "at")));
  if (live_family(f)) {
    /* Rebuild channel artwork from the local catalogue. Provider media
       URLs can contain credentials and must never go in this row. */
    cJSON_AddStringToObject(o, "id", ps(v, "id", ""));
    cJSON_AddStringToObject(o, "type", ps(v, "type", "tv"));
    const char *name = ps(v, "name", "");
    if (!strstr(name, "://")) cJSON_AddStringToObject(o, "name", name);
  } else cJSON_AddStringToObject(o, "lw", ps(v, "lw", ""));
  return o;
}
cJSON *profsync_activity(const char *id) {
  Src s;
  if (!src_open(&s, id)) return NULL;
  cJSON *objs[NFAM] = {0};
  for (int f = 0; FAM[f]; f++) {
    const cJSON *node = src_get(&s, FAM[f]);
    set_diff(id, f, node);
    objs[f] = set_obj(node, f);
  }
  cJSON *data = cJSON_CreateObject(), *items = cJSON_AddArrayToObject(data, "items");
  cJSON_AddNumberToObject(data, "v", 1);
  const cJSON *e;
  cJSON_ArrayForEach(e, rev_node(id, 0)) {
    const char *key;
    int f;
    if (!e->string || !split(e->string, &f, &key) || cJSON_GetArraySize(e) < 3) continue;
    const cJSON *value = cJSON_GetObjectItemCaseSensitive(objs[f], key);
    if (value ? !safe_entry(f, key, value) : (cJSON_GetArrayItem(e, 2)->valuedouble || !safe_entry(f, key, NULL))) continue;
    cJSON *row = cJSON_CreateArray();
    cJSON_AddItemToArray(row, cJSON_CreateString(e->string));
    cJSON_AddItemToArray(row, value ? activity_value(f, value) : cJSON_CreateNull());
    cJSON_AddItemToArray(row, cJSON_Duplicate(cJSON_GetArrayItem(e, 0), 1));
    cJSON_AddItemToArray(row, cJSON_Duplicate(cJSON_GetArrayItem(e, 1), 1));
    cJSON_AddItemToArray(items, row);
  }
  for (int f = 0; FAM[f]; f++) cJSON_Delete(objs[f]);
  src_close(&s);
  if (!items->child) { cJSON_Delete(data); return NULL; }
  return data;
}
int profsync_activity_take(const char *id, const cJSON *data, int *missing) {
  const cJSON *items = cJSON_GetObjectItemCaseSensitive(data, "items"), *e;
  if (!cJSON_IsArray(items) || cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(data, "v")) != 1) return 0;
  cJSON *valid = cJSON_CreateArray(), *seen = cJSON_CreateObject();
  cJSON_ArrayForEach(e, items) {
    const char *k = cJSON_GetStringValue(cJSON_GetArrayItem(e, 0)), *key;
    const cJSON *v = cJSON_GetArrayItem(e, 1);
    const char *by = cJSON_GetStringValue(cJSON_GetArrayItem(e, 3));
    double r = cJSON_GetNumberValue(cJSON_GetArrayItem(e, 2));
    int f;
    if (!cJSON_IsArray(e) || !k || !split(k, &f, &key) || !by || strlen(by) > 11 ||
        !(r >= 0 && r < 9007199254740991.0) || !v || !safe_entry(f, key, v)) continue;
    cJSON *row = cJSON_CreateArray();
    cJSON_AddItemToArray(row, cJSON_CreateString(k));
    cJSON_AddItemToArray(row, activity_value(f, v));
    cJSON_AddItemToArray(row, cJSON_CreateNumber(r));
    cJSON_AddItemToArray(row, cJSON_CreateString(by));
    cJSON_AddItemToArray(valid, row);
    cJSON_AddItemReferenceToObject(seen, k, row);
  }
  int changed = profsync_set_take(id, valid);
  if (missing) cJSON_ArrayForEach(e, rev_node(id, 0)) {
    int f;
    const char *key;
    if (!e->string || !split(e->string, &f, &key) || !safe_entry(f, key, NULL)) continue;
    const cJSON *row = cJSON_GetObjectItemCaseSensitive(seen, e->string);
    const char *by = cJSON_GetStringValue(cJSON_GetArrayItem(e, 1));
    if (!row || (by && newer((long long)cJSON_GetArrayItem(e, 0)->valuedouble, by,
                            (long long)cJSON_GetArrayItem(row, 2)->valuedouble,
                            cJSON_GetArrayItem(row, 3)->valuestring))) { *missing = 1; break; }
  }
  cJSON_Delete(seen);
  cJSON_Delete(valid);
  return changed;
}
