/* The optional modes in Tonight share the existing shelf, time filter and
   details page. All callbacks run on the main thread. Revision tokens ensure
   a late catalogue or metadata reply cannot revive a dismissed selection. */
static int fresh(void *ud) {
  return (unsigned)(uintptr_t)ud == revision && tonight_active() && !strcmp(view.profile, profiles_active());
}
static void failed(const char *message) {
  ex.busy = 0;
  snprintf(ex.error, sizeof ex.error, "%s", message);
}
static void rank_candidate(const cJSON *meta) {
  Item it;
  sb_fill_item(&it, meta, js_str(meta, "type", ""));
  if (!it.id[0] || !supported(it.type))
    return;
  if (!ex.model.group && (taste_hidden(it.id) || lib_item_watched(&it)))
    return;
  DcFacts f;
  dc_facts(&f, meta);
  float score = dc_score(&ex.model, &f, &it);
  if (score < 0)
    return;
  Shelf *s = &ex.results;
  int pos = 0;
  for (int j = 0; j < s->n; j++) {
    if (!strcmp(it.id, s->items[j].id))
      return;
    if (ex.score[j] >= score)
      pos++;
  }
  if (pos >= PICKS)
    return;
  if (s->n < PICKS)
    ++s->n;
  int move = s->n - 1 - pos;
  memmove(s->items + pos + 1, s->items + pos, move * sizeof it);
  memmove(s->fit + pos + 1, s->fit + pos, move * sizeof(Fit));
  memmove(ex.facts + pos + 1, ex.facts + pos, move * sizeof f);
  memmove(ex.score + pos + 1, ex.score + pos, move * sizeof score);
  s->items[pos] = it;
  ex.facts[pos] = f;
  ex.score[pos] = score;
  s->fit[pos] = (Fit){0};
  prepare_fit(&it, &s->fit[pos]);
  if (js_arr(meta, "videos") && !strcmp(it.type, "series")) {
    measure(&it, &s->fit[pos], meta);
    if (s->fit[pos].minutes)
      s->fit[pos].state = DONE;
  }
}
static void candidates_ready(int status, const unsigned char *body, size_t length, void *ud) {
  (void)length;
  if (!fresh(ud))
    return;
  cJSON *j = status == 200 ? net_json(body) : NULL;
  const cJSON *items = js_arr(j, "metas"), *m;
  if (items)
    ++ex.catalogues;
  cJSON_ArrayForEach(m, items) rank_candidate(m);
  if (j)
    net_json_free(j);
  if (!--ex.busy && !ex.catalogues)
    failed("Couldn’t reach the catalogue. Try again in a moment.");
}
static void find_candidates(void) {
  Discovery *d = &ex.model;
  dc_normalize(d);
  if (d->group) {
    int signals = 0;
    for (int i = 0; i < d->viewers; ++i)
      signals += d->audience[i].signals;
    if (!signals) {
      failed("No usable favourites yet. Like or Love a few titles, then try again.");
      return;
    }
  }
  char genre[100], url[512];
  addon_urlenc(dc_genre(d), genre, sizeof genre);
  int pages = d->gems || d->country[0] || d->seasons || d->group || d->refId[0] ? 2 : 1;
  ex.busy = pages * (d->kind ? 1 : 2);
  for (int t = 1; t <= 2; t++) {
    if (d->kind && d->kind != t)
      continue;
    for (int i = 0; i < pages; i++) {
      int skip = d->gems ? 1000 * (i + 1) : 100 * i;
      int genrePage = genre[0] && !(d->group && i);
      snprintf(url, sizeof url, CINEMETA "/catalog/%s/top/%s%s%sskip=%d.json", t == 1 ? "movie" : "series",
               genrePage ? "genre=" : "", genrePage ? genre : "", genrePage ? "&" : "", skip);
      net_get_timeout(url, 12000, candidates_ready, (void *)(uintptr_t)revision);
    }
  }
}
static void reference_ready(cJSON *meta, void *ud) {
  if (!fresh(ud))
    return;
  if (!meta) {
    failed("Couldn’t load that title. Try its full name or another title.");
    return;
  }
  dc_reference(&ex.model, meta);
  if (!ex.model.ref.genres && !*js_str(meta, "description", "")) {
    failed("No details for that title yet. Try a new title or a genre.");
    return;
  }
  snprintf(ex.heading, sizeof ex.heading, "More like %s", ex.model.reference);
  find_candidates();
}
static void find_reference(int type);
static void search_ready(int status, const unsigned char *body, size_t len, void *ud) {
  (void)len;
  if (!fresh(ud))
    return;
  cJSON *j = status == 200 ? net_json(body) : NULL;
  const cJSON *it, *pick = NULL;
  cJSON_ArrayForEach(it, js_arr(j, "metas")) {
    if (!dc_title_id(js_str(it, "id", "")))
      continue;
    if (dc_same_title(js_str(it, "name", ""), ex.model.title)) {
      pick = it;
      break;
    }
    if (!pick && ex.model.kind)
      pick = it;
  }
  if (pick) {
    ex.model.kind = ex.seedType;
    sb_meta(ex.seedType == 1 ? "movie" : "series", js_str(pick, "id", ""), reference_ready, ud);
  } else if (!ex.model.kind && ex.seedType == 1)
    find_reference(2);
  else
    failed(status == 200 ? "No matching title. Try its full name and say movie or series."
                         : "Couldn’t search the catalogue. Try again.");
  if (j)
    net_json_free(j);
}
static void find_reference(int type) {
  char title[360], url[512];
  addon_urlenc(ex.model.title, title, sizeof title);
  ex.seedType = type;
  snprintf(url, sizeof url, CINEMETA "/catalog/%s/top/search=%s.json", type == 1 ? "movie" : "series", title);
  net_get_timeout(url, 10000, search_ready, (void *)(uintptr_t)revision);
}
static void show_panel(int panel) {
  leave_panel();
  ex.panel = panel;
  if (panel == ASK) {
    httpd_discovery_open(ex.qr, sizeof ex.qr);
    ex.qrExpires = app_now() + 295;
    /* On TV the system keyboard can cover the examples and QR code. */
#ifdef SB_MAC
    tonight_keyboard(1);
#endif
  }
  if (panel != GROUP)
    return;
  ex.count = 0;
  const cJSON *saved = store_node("watchGroup");
  int selected = 0, currentIndex = -1;
  for (int i = 0; i < profiles_count() && ex.count < PROF_MAX; i++) {
    const Profile *p = profiles_at(i);
    if (!p || p->del)
      continue;
    int currentProfile = !strcmp(p->id, view.profile);
    if (!currentProfile && p->pin[0])
      continue;
    int n = ex.count++;
    snprintf(ex.people[n], sizeof ex.people[n], "%s", p->id);
    if (currentProfile)
      currentIndex = n;
    ex.checked[n] = js_bool(saved, p->id, 0);
    selected += ex.checked[n];
  }
  if (!selected && currentIndex >= 0)
    ex.checked[currentIndex] = 1;
}
static int learn_profile(Discovery *d, const char *id) {
  const Profile *p = profiles_get(id);
  if (p && p->kids)
    d->family = 1;
  if (!strcmp(view.profile, id)) {
    dc_learn(d, store_tree(0));
    return 1;
  }
  if (!p || p->del || p->pin[0])
    return 0;
  if (!strcmp(id, PROF_MAIN)) {
    dc_learn(d, store_tree(1));
    return 1;
  }
  char path[1200];
  cJSON *j = store_peek_json(profiles_file_of(id, path, sizeof path));
  int valid = cJSON_IsObject(j);
  if (valid)
    dc_learn(d, j);
  cJSON_Delete(j);
  return valid;
}
static void group_meta(cJSON *meta, void *ud) {
  uintptr_t token = (uintptr_t)ud;
  if (!fresh((void *)(token >> 5)))
    return;
  int slot = token & 31;
  DcViewer *v = &ex.model.audience[slot / DC_SEEDS];
  dc_enrich(v, v->seeds[slot % DC_SEEDS].id, meta);
  if (!--ex.busy)
    find_candidates();
}
static void apply_discovery(int option, int mood) {
  /* Capture the current choices before replacing the old results. */
  char query[sizeof ex.query], people[PROF_MAX][12];
  int n = 0;
  snprintf(query, sizeof query, "%s", ex.query);
  if (option == GROUP) {
    for (int i = 0; i < ex.count; i++)
      if (ex.checked[i])
        strcpy(people[n++], ex.people[i]);
    if (n < 2) {
      toast("Choose at least two unlocked profiles", 2500, NULL);
      return;
    }
  }
  reset_discovery();
  view.mode = view.button = MIX;
  view.first = view.selected = view.shuffled = view.cards = view.clock = 0;
  if (!option)
    return;
  Discovery *d = &ex.model;
  ex.enabled = ex.busy = 1;
  if (option == ASK) {
    snprintf(ex.query, sizeof ex.query, "%s", query);
    if (!dc_parse(d, query)) {
      failed("Try a genre, a mood or a title, such as “Movies like Dune”.");
      snprintf(ex.heading, sizeof ex.heading, "Smart Discovery");
      return;
    }
    snprintf(ex.heading, sizeof ex.heading, "Smart Discovery   ·   %.190s", query);
  } else if (option == MOOD) {
    d->mood = mood;
    snprintf(ex.heading, sizeof ex.heading, "%s", dc_mood(mood));
  } else if (option == GROUP) {
    d->group = 1;
    ex.profileHash = profiles_list_hash();
    snprintf(ex.heading, sizeof ex.heading, "Watch Together   ·   %d viewers", n);
    for (int i = 0; i < n; i++)
      if (!learn_profile(d, people[i])) {
        failed("A profile is unavailable. Choose the group again.");
        return;
      }
    cJSON *saved = cJSON_CreateObject();
    for (int i = 0; i < n; i++) {
      strcpy(ex.viewers[i], people[i]);
      cJSON_AddBoolToObject(saved, people[i], 1);
    }
    store_set_node("watchGroup", saved);
    ex.busy = 0;
    for (int i = 0; i < n; i++)
      ex.busy += d->audience[i].nseeds;
    if (ex.busy) {
      for (int i = 0; i < n; i++) {
        DcViewer *v = &d->audience[i];
        for (int j = 0; j < v->nseeds; j++) {
          uintptr_t token = ((uintptr_t)revision << 5) | (i * DC_SEEDS + j);
          sb_meta(v->seeds[j].series ? "series" : "movie", v->seeds[j].id, group_meta, (void *)token);
        }
      }
      return;
    }
  } else {
    d->gems = 1;
    snprintf(ex.heading, sizeof ex.heading, "Hidden Gems");
  }
  if (!d->group)
    learn_profile(d, view.profile);
  if (d->title[0])
    find_reference(d->kind ? d->kind : 1);
  else
    find_candidates();
}
static const Item *highlighted(void) {
  const Item *items[PICKS];
  int n = choices(items);
  return view.selected < n ? items[view.selected] : NULL;
}
static void reason_ready(cJSON *meta, void *ud) {
  if ((unsigned)(uintptr_t)ud != reasonId || ex.panel != WHY || !tonight_active() ||
      strcmp(view.profile, profiles_active()))
    return;
  const Item *it = highlighted();
  if (!it)
    return;
  DcFacts f;
  dc_facts(&f, meta);
  if (ex.enabled)
    f = ex.facts[it - ex.results.items];
  if (!f.minutes)
    f.minutes = timing(it)->minutes;
  if (!ex.enabled && !ex.model.viewers) {
    learn_profile(&ex.model, view.profile);
    dc_normalize(&ex.model);
  }
  dc_reasons(&ex.model, it, &f, limits[view.time].minutes, ex.why);
  if (ex.model.group) {
    for (int i = 0; i < ex.model.viewers; i++) {
      for (int count = 3; count > 0; --count) {
        dc_viewer_reason(&ex.model.audience[i], &f, count, ex.reasons[i]);
        if (text_width(ex.reasons[i], 26, 500, 0) <= 1850)
          break;
      }
    }
  }
}
static void explain(int menu, int unused) {
  (void)unused;
  const Item *it = highlighted();
  if (!it) {
    toast("Choose a suggestion first", 1800, NULL);
    return;
  }
  show_panel(WHY);
  ex.fromMenu = menu;
  memset(ex.why, 0, sizeof ex.why);
  if (ex.enabled)
    reason_ready(NULL, (void *)(uintptr_t)reasonId);
  else
    sb_meta(it->type, it->id, reason_ready, (void *)(uintptr_t)reasonId);
}

static const char *const options[] = {"Smart Discovery", "Watch Together", "Choose a mood",
                                      "Hidden Gems",     "Convince Me",    "All recommendations"};
static const char *const hints[] = {"Ask for something similar by voice or text",
                                    "Choose who’s here and blend your favourites",
                                    "Start with how you feel",
                                    "Highly rated finds away from the top of the charts",
                                    "Why the highlighted title might work for you",
                                    "Clear the selection and return to For you"};
static const char *const prompts[] = {"Find suggestions",
                                      "A British crime series like Broadchurch",
                                      "A feel-good movie under 2 hours",
                                      "Movies like Dune",
                                      "Clear text"
#ifdef SB_ANDROIDTV
                                      ,
                                      "Speak using this device"
#endif
};
static int rows(void) {
  switch (ex.panel) {
  case GROUP:
    return ex.count + 1;
  case ASK:
    return sizeof prompts / sizeof prompts[0];
  case MOOD:
    return DC_MOODS;
  case EXPLORE:
    return sizeof options / sizeof options[0];
  default:
    return 1;
  }
}
static void panel_focus(int unused, int i) {
  (void)unused;
  if (i >= 0 && i < rows())
    ex.row = i;
}
static void panel_back(int unused, int b) {
  (void)unused;
  (void)b;
  if (ex.panel == EXPLORE || (ex.panel == WHY && !ex.fromMenu))
    leave_panel();
  else {
    int previous = ex.panel;
    show_panel(EXPLORE);
    ex.row = previous == WHY ? 4 : previous == MOOD ? 2 : previous == GROUP ? 1 : 0;
  }
}
static void discovery_text(const char *text) {
  if (ex.panel != ASK || !text)
    return;
  size_t n = strlen(ex.query);
  if (!strcmp(text, "\b")) {
    if (n) {
      do
        --n;
      while (n && (ex.query[n] & 0xc0) == 0x80);
      ex.query[n] = 0;
    }
  } else if (strlen(text) + n < sizeof ex.query && *text && (unsigned char)*text >= 32)
    strcpy(ex.query + n, text);
  ex.row = 0;
}
void tonight_voice(const char *reply) {
  if (ex.panel != ASK || !ex.ticket || !reply || strcmp(view.profile, profiles_active()))
    return;
  char *end = NULL;
  if (strtoul(reply, &end, 10) != ex.ticket || *end != ':')
    return;
  ex.ticket = 0;
  if (end[1]) {
    ex.query[0] = 0;
    discovery_text(end + 1);
  } else
    toast("No speech received. Use phone dictation or type instead.", 3000, NULL);
}
static int panel_key(int k) {
  if (k == K_BACK || k == K_EXIT) {
    panel_back(0, 0);
    return 1;
  }
  if (k == K_UP && ex.row > 0)
    --ex.row;
  if (k == K_DOWN && ex.row + 1 < rows())
    ++ex.row;
  if (k != K_OK)
    return 1;
  int i = ex.row;
  switch (ex.panel) {
  case EXPLORE:
    if (i == 0)
      show_panel(ASK);
    if (i == 1)
      show_panel(GROUP);
    if (i == 2)
      show_panel(MOOD);
    if (i == 3)
      apply_discovery(GEMS, 0);
    if (i == 4)
      explain(1, 0);
    if (i == 5)
      apply_discovery(0, 0);
    break;
  case MOOD:
    apply_discovery(i ? MOOD : 0, i);
    break;
  case GROUP:
    if (i < ex.count)
      ex.checked[i] = !ex.checked[i];
    else
      apply_discovery(GROUP, 0);
    break;
  case WHY:
    panel_back(0, 0);
    break;
  case ASK:
    if (i == 0) {
      if (ex.query[0])
        apply_discovery(ASK, 0);
      else {
        tonight_keyboard(1);
        toast("Dictate, type or choose an example below", 2000, NULL);
      }
    } else if (i <= 3) {
      snprintf(ex.query, sizeof ex.query, "%s", prompts[i]);
      ex.row = 0;
    } else if (i == 4) {
      ex.query[0] = 0;
      ex.row = 0;
    }
#ifdef SB_ANDROIDTV
    else {
      extern void atv_call_int(const char *, int);
      static unsigned micId;
      ex.ticket = ++micId;
      atv_call_int("discoverVoice", ex.ticket);
    }
#endif
    break;
  }
  return 1;
}
static void ask_focus(int a, int b) {
  (void)a;
  (void)b;
  ex.row = 0;
  tonight_keyboard(1);
}
static void draw_viewers(float x, float y, float width) {
  for (int i = 0; i < ex.model.viewers; i++) {
    const Profile *p = profiles_get(ex.viewers[i]);
    if (!p || p->del || (p->pin[0] && strcmp(p->id, view.profile)))
      continue;
    float py = y + 172 + 128 * i;
    if (i)
      gfx_rect(x + 48, py - 7, width - 96, 1, WHITE_A(31));
    face_draw(p->seed, p->pal, x + 85, py + 53, 74, NULL, 1);
    text_draw(*p->name ? p->name : "Current profile", x + 148, py + 2, 28, 700, ACC3, 0, width - 196,
              ALIGN_LEFT);
    text_draw_wrapped(ex.reasons[i], x + 148, py + 41, width - 196, 2, 26, 500, WHITE_A(247), 0, ALIGN_LEFT,
                      34);
  }
}
static void draw_panel(void) {
  if (!ex.panel)
    return;
  const Item *it = highlighted();
  int ask = ex.panel == ASK, root = ex.panel == EXPLORE;
  if (ask) {
    char text[512];
    if (httpd_discovery_read(text, sizeof text)) {
      snprintf(ex.query, sizeof ex.query, "%s", text);
      ex.row = 0;
    }
    if (ex.qr[0] && app_now() >= ex.qrExpires) {
      httpd_discovery_open(ex.qr, sizeof ex.qr);
      ex.qrExpires = app_now() + 295;
    }
  }
  const char *title = root                ? "Explore tonight"
                      : ask               ? "Smart Discovery"
                      : ex.panel == GROUP ? "Who’s watching together?"
                      : ex.panel == MOOD  ? "What are you in the mood for?"
                                          : "Convince Me";
  const char *note =
      ask ? (ex.qr[0] ? "Scan to dictate with your phone on the same Wi-Fi."
                      : "Type or use keyboard dictation in English.")
      : ex.panel == GROUP
          ? (ex.count < 2 ? "You’ll need at least two unlocked profiles."
                          : "Likes and Loves shape your picks. Anyone’s thumbs-down rules a title out.")
      : ex.panel == WHY && it ? it->name
                              : "";
  float step = root ? 102 : 76;
  float header = root || ex.panel == MOOD ? 110 : ask ? 278 : ex.panel == WHY ? 450 : 176;
  int together = ex.panel == WHY && ex.model.group;
  if (together)
    header = 178 + 128 * ex.model.viewers;
  float h = header + rows() * step + 65,
        w = together          ? 1296
            : ask && ex.qr[0] ? 1392
                              : 1092,
        x = (SB_W - w) / 2, y = (SB_H - h) / 2;
  float col = ask && ex.qr[0] ? w - 402 : w - 64;
  uint32_t white = WHITE_A(255), ink = RGB(23, 21, 39);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(166));
  hit_act(0, 0, SB_W, SB_H, panel_back, 0, 0);
  gfx_rrect(x, y, w, h, 32, RGB(29, 27, 44));
  gfx_ring(x, y, w, h, 32, 2, WHITE_A(45));
  hit_shield(x, y, w, h);
  text_draw(title, x + 48, y + 30, 40, 750, white, 0, w - 112, ALIGN_LEFT);
  if (together) {
    const DcFacts *f = it ? &ex.facts[it - ex.results.items] : NULL;
    char info[128] = "";
    if (f && f->stars > 0)
      snprintf(info, sizeof info, "IMDb %.1f", f->stars);
    if (it) {
      int mins = timing(it)->minutes;
      if (!mins && f)
        mins = f->minutes;
      if (mins) {
        size_t len = strlen(info);
        snprintf(info + len, sizeof info - len, "%s%d min%s", len ? "    ·    " : "", mins,
                 !strcmp(it->type, "series") ? " per episode" : "");
      }
    }
    text_draw(info, x + w - 48, y + 44, 24, 550, WHITE_A(194), 0, 550, ALIGN_RIGHT);
  }
  if (*note)
    text_draw_wrapped(note, x + 48, y + 94, col - 32, 2, 26, 550, ACC3, 0, ALIGN_LEFT, 33);
  if (ask) {
    gfx_rrect(x + 32, y + 148, col, 105, 18, BLACK_A(88));
    gfx_ring(x + 32, y + 148, col, 105, 18, 2, ACC2);
    text_draw_wrapped(ex.query[0] ? ex.query : "Ask in English or choose an example below", x + 54, y + 166,
                      col - 48, 2, 26, 500, ex.query[0] ? white : WHITE_A(165), 0, ALIGN_LEFT, 34);
    hit_act(x + 32, y + 148, col, 105, ask_focus, 0, 0);
    if (ex.qr[0]) {
      qr_draw(ex.qr, x + w - 330, y + 148, 280, 16, 16);
      text_draw_wrapped("Use your keyboard microphone. Review your words here before searching.", x + w - 330,
                        y + 457, 280, 6, 23, 500, WHITE_A(202), 0, ALIGN_LEFT, 31);
    }
  } else if (together) {
    draw_viewers(x, y, w);
  } else if (ex.panel == WHY) {
    if (!ex.why[0][0])
      text_draw("Checking title details…", x + 48, y + 223, 27, 550, white, 0, w - 120, ALIGN_LEFT);
    int n = 0;
    for (int i = 0; i < 3; i++)
      if (ex.why[i][0]) {
        float py = y + 175 + n++ * 87;
        gfx_rrect(x + 48, py + 13, 14, 14, 7, ACC2);
        text_draw_wrapped(ex.why[i], x + 89, py, w - 135, 2, 27, 500, white, 0, ALIGN_LEFT, 36);
      }
  }
  for (int i = 0; i < rows(); i++) {
    float py = y + header + i * step;
    int on = i == ex.row;
    const char *label = "Back to picks";
    char buf[128];
    if (root)
      label = options[i];
    if (ask)
      label = prompts[i];
    if (ex.panel == MOOD)
      label = dc_mood(i);
    int check = 0;
    if (ex.panel == GROUP) {
      if (i == ex.count) {
        int total = 0;
        for (int j = 0; j < ex.count; j++)
          total += ex.checked[j];
        snprintf(buf, sizeof buf, "Find picks together    ·    %d selected", total);
        label = buf;
      } else {
        const Profile *p = profiles_get(ex.people[i]);
        label = p && !p->del ? (*p->name ? p->name : "Current profile") : "Unavailable";
        check = 1;
      }
    }
    if (on)
      gfx_rrect(x + 32, py, col, step - 6, 18, white);
    else if (check && ex.checked[i])
      gfx_rrect(x + 32, py, col, step - 6, 18, col_alpha(ACC, .24f));
    if (check) {
      gfx_ring(x + 56, py + 18, 34, 34, 9, 2, on ? ink : ACC2);
      if (ex.checked[i])
        icon_draw("check", x + 57, py + 19, 32, on ? ink : white);
    }
    text_draw(label, x + (check ? 112 : 56), py + (root ? 10 : 16), 28, 650, on ? ink : white, 0, col - 100,
              ALIGN_LEFT);
    if (root)
      text_draw(hints[i], x + 56, py + 50, 23, 500, on ? ink : WHITE_A(184), 0, col - 52, ALIGN_LEFT);
    hit_add(x + 32, py, col, step - 6, panel_focus, NULL, ex.panel, i);
  }
  text_draw("Back", x + 50, y + h - 50, 23, 600, WHITE_A(185), 0, 200, ALIGN_LEFT);
  hit_act(x + 28, y + h - 60, 156, 58, panel_back, 0, 0);
}
