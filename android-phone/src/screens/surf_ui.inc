/* One layout for remote and touch. Player coordinates are landscape. */
static float menu_y(void) { return SB_H * (.54f - .041f * rows()); }
static float menu_x(void) { return SB_W - SB_H * .585f; }
static const char *row_text(int i, char buf[160]) {
  if (s->menu == TIME_PICK) {
    snprintf(buf, 160, "%s%s", times[i], limits[i] == s->opt.minutes ? "    •" : "");
    return buf;
  }
  if (s->menu == PEOPLE) {
    if (i >= s->count)
      return i == s->count ? "Start together" : "Just me";
    const Profile *p = profiles_get(s->people[i]);
    snprintf(buf, 160, "%s    %s", s->checked[i] ? "●" : "○", p ? p->name : "");
    return buf;
  }
  if (!s->playing)
    i += TIME;
  static const char *const labels[] = {"Watch now",      "Add to watchlist", "Like",
                                       "Love",           "More like this",   "Details",
                                       "Time available", "Watch Together",   "Undo dislike"};
  if (i == SAVE && lib_has(s->now.item.id))
    return "Saved to watchlist";
  if (i == TIME) {
    for (int k = 0; k < 7; k++)
      if (s->opt.minutes == limits[k]) {
        snprintf(buf, 160, "Time  ·  %s", times[k]);
        return buf;
      }
  }
  if ((i == LOVE && taste_mark(s->now.item.id) == TASTE_LOVE) ||
      (i == LIKE && taste_mark(s->now.item.id) == TASTE_LIKE)) {
    snprintf(buf, 160, "%s    •", labels[i]);
    return buf;
  }
  return labels[i];
}
static void draw_menu(float u) {
  float x = menu_x(), y = menu_y(), w = 540 * u;
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(120));
  gfx_rrect(x, y - 118 * u, w, (rows() * 88.56f + 151) * u, 36 * u, RGBA(20, 18, 30, 248));
  gfx_ring(x, y - 118 * u, w, (rows() * 88.56f + 151) * u, 36 * u, 2 * u, WHITE_A(35));
  const char *heading = s->menu == TIME_PICK ? "How much time?"
                        : s->menu == PEOPLE  ? "Who’s watching?"
                                             : "Trailer Surf";
  text_draw(heading, x + 52 * u, y - 89 * u, 40 * u, 800, WHITE_A(255), -.5f, w - 88 * u, ALIGN_LEFT);
  for (int i = 0; i < rows(); i++) {
    char buf[160];
    int on = i == s->row;
    float top = y + i * 88.56f * u;
    if (on)
      gfx_rrect(x + 20 * u, top, w - 40 * u, 81 * u, 24 * u, WHITE_A(255));
    text_draw(row_text(i, buf), x + 52 * u, top + (81 * u - text_line_height(34 * u)) / 2, 34 * u, on ? 750 : 550,
              on ? RGB(24, 20, 35) : WHITE_A(240), 0, w - 84 * u, ALIGN_LEFT);
  }
}
static void draw_pick(float u, float width) {
  const Item *it = &s->now.item;
  const DcFacts *f = &s->now.facts;
  char line[224], year[30] = "", runtime[40] = "", rating[40] = "";
  if (f->year)
    snprintf(year, sizeof year, "  ·  %d", f->year);
  if (f->minutes)
    snprintf(runtime, sizeof runtime, "  ·  %d min", f->minutes);
  if (f->stars > 0)
    snprintf(rating, sizeof rating, "  ·  %.1f / 10", f->stars);
  snprintf(line, sizeof line, "%s%s%s%s%s%s", !strcmp(it->type, "series") ? "Series" : "Movie", year,
           *s->now.genre ? "  ·  " : "", s->now.genre, runtime, rating);
  float x = 80 * u;
  text_draw(it->name, x, 692 * u, 68 * u, 800, WHITE_A(255), -1, width, ALIGN_LEFT);
  text_draw(line, x, 787 * u, 32 * u, 650, WHITE_A(238), 0, width, ALIGN_LEFT);
  text_draw(s->reason, x, 843 * u, 32 * u, 550, WHITE_A(215), 0, width, ALIGN_LEFT);
  if (s->menu)
    return;
  float bottom = 936 * u;
#ifdef SB_PHONE
  const char *help =
      "Swipe up for next   ·   Down for previous   ·   Left to hide   ·   Right to save   ·   Hold for options";
#else
  const char *help = s->state == 3 ? "Up / Down   Browse      Left   Not interested      Right   Watchlist      OK "
                                     "  Resume      Hold OK   Options"
                                   : "Up / Down   Browse      Left   Not interested      Right   Watchlist      OK "
                                     "  Pause      Hold OK   Options";
#endif
  text_draw(help, x, bottom, 30 * u, 600, WHITE_A(230), 0, width, ALIGN_LEFT);
  float k = s->dur > 0 ? fmaxf(0, fminf(1, s->pos / s->dur)) : 0;
  gfx_rrect(x, 1018 * u, width, 6 * u, 3 * u, WHITE_A(68));
  if (k * width >= 6 * u)
    gfx_rrect(x, 1018 * u, width * k, 6 * u, 3 * u, ACC2);
}
void surf_draw(void) {
  float u = SB_H / 1080.f, x = 80 * u;
  int visible = s->playing && s->shown && player_live();
  if (!visible)
    gfx_rect(0, 0, SB_W, SB_H, RGB(12, 10, 20));
  double now = app_now();
  float alpha = (!visible || s->menu || s->state == 3) ? 1 : fmin(1, fmax(0, (s->hint - now) * 2.4));
  if (alpha <= 0)
    return;
  gfx_opacity_push(alpha);
  float w = (s->menu ? menu_x() : SB_W) - 2 * x;
  gfx_rrect_v(0, 0, SB_W, 260 * u, 0, BLACK_A(175), BLACK_A(0));
  gfx_rrect_v(0, 485 * u, SB_W, 595 * u, 0, BLACK_A(0), BLACK_A(248));
  gfx_rrect(x, 67 * u, 54 * u, 54 * u, 16 * u, ACC);
#ifndef SB_PHONE
  icon_draw("play", x + 12 * u, 79 * u, 31 * u, WHITE_A(255));
#else
  icon_draw("ph_back", x + 10 * u, 74 * u, 40 * u, WHITE_A(255));
#endif
  text_draw("Trailer Surf", x + 78 * u, 69 * u, 36 * u, 800, WHITE_A(244), -.4f, w - 80 * u, ALIGN_LEFT);
  if (s->playing)
    draw_pick(u, w);
  if (!visible && !s->menu) {
    float cx = SB_W * .5f;
    const char *msg = s->empty[0] ? s->empty : s->playing ? "Starting trailer…" : "Finding your next trailer…";
    text_draw(msg, cx, 460 * u, 44 * u, 750, WHITE_A(245), 0, w, ALIGN_CENTER);
#ifdef SB_PHONE
    const char *retry = "Tap to retry or hold for options";
#else
    const char *retry = "OK to retry   ·   Hold OK for options   ·   Back to leave";
#endif
    if (s->empty[0])
      text_draw(retry, cx, 550 * u, 32 * u, 550, WHITE_A(190), 0, w, ALIGN_CENTER);
    else
      for (int i = 0; i < 3; i++)
        gfx_circle(cx + (i - 1) * 34 * u, 575 * u, (8 + 3 * sin(now * 6 - i)) * u, ACC2);
  } else if (s->state == 3 && !s->menu) {
    gfx_circle(SB_W * .5f, SB_H * .5f, 64 * u, BLACK_A(146));
    icon_draw("play", SB_W * .5f - 27 * u, SB_H * .5f - 30 * u, 60 * u, WHITE_A(250));
  }
  if (s->notice[0] && s->messageUntil > now) {
    float mw = fminf(w, text_width(s->notice, 31 * u, 650, 0) + 64 * u);
    gfx_rrect(x, 159 * u, mw, 74 * u, 37 * u, RGBA(39, 34, 58, 238));
    text_draw(s->notice, x + 32 * u, 175 * u, 31 * u, 650, WHITE_A(255), 0, mw - 58 * u, ALIGN_LEFT);
  }
  if (s->menu)
    draw_menu(u);
#ifdef SB_PHONE
  if (!s->menu) {
    gfx_rrect(SB_W - 294 * u, 54 * u, 214 * u, 82 * u, 41 * u, BLACK_A(148));
    text_draw("Options", SB_W - 187 * u, 74 * u, 32 * u, 700, WHITE_A(255), 0, 190 * u, ALIGN_CENTER);
  }
#endif
  gfx_opacity_pop();
}
void surf_touch(int phase, float x, float y) {
  if (!same_user())
    return;
  if (!phase) {
    s->finger = 1;
    s->x = x;
    s->y = y;
    if (!s->menu) {
      s->hold = app_now();
      s->held = 1;
    }
    return;
  }
  if (!s->finger)
    return;
  float dx = x - s->x, dy = y - s->y;
  float u = SB_H / 1080.f;
  if (hypotf(dx, dy) > 30 * u)
    s->held = 0;
  if (phase == 1)
    return;
  s->finger = s->held = 0;
  if (s->menu) {
    int i = (int)floorf((y - menu_y()) / (88.56f * u));
    if (x < menu_x())
      open_menu(BROWSE);
    else if (i >= 0 && i < rows() && fabsf(dy) < 50 * u) {
      s->row = i;
      action();
    }
  } else if (hypotf(dx, dy) > 95 * u)
    surf_key(fabsf(dy) > fabsf(dx) ? (dy < 0 ? K_DOWN : K_UP) : (dx < 0 ? K_LEFT : K_RIGHT), 1);
  else if (hypotf(dx, dy) < 35 * u) {
    if (x < 200 * u && y < 180 * u && (s->state == 3 || !s->shown || app_now() < s->hint))
      player_close();
    else if (x > SB_W - 320 * u && y < 160 * u)
      open_menu(ACTIONS);
    else if (s->empty[0])
      begin(&s->opt);
    else {
      surf_key(K_PLAYPAUSE, 1);
      s->hint = app_now() + 4;
    }
  }
}
