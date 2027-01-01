/* The cast receiver (core/cast.c) joined to this app: a phone's play goes through the player (its subtitles, the
   moment to start at), its keys through the app's own keys; the pairing code shows on a small glass pill at the top,
   and a phone connecting or going is said once. */
#include "screens/saver.h"
#include "core/castlink.h"
#include "core/guest_cast.h"
#include "ui/qr.h"
#include "core/net.h"
#include "core/seekprev.h"
#include "core/cast.h"
#include "core/app.h"
#include "core/keys.h"
#include "core/store.h"
#include "core/i18n.h"
#include "core/update.h"
#include "screens/player.h"
#include "core/live.h"
#include "screens/settings.h"
#include "screens/board.h"
#include "screens/btrailer.h"
#include "cJSON.h"
#include "core/profiles.h"
#include "core/profsync.h"
#include "core/scrobble.h"
#include "screens/whos.h"
#include <stdlib.h>
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/glass.h"
#include "platform/plat.h"
#include <stdio.h>
#include <string.h>

static char codeNow[8], castTitle[256]; static Tween codeA;

static const char *tv_name(void) { return plat_device_name(); }
/* a channel a phone started that will not play: the phone told why (its remote leaves "loading"), in this TV's words */
static void on_live_fail(const char *id, const char *code, int back) { if (!cast_phones()) return; fprintf(stderr, "[cast] channel %s did not play (%s)%s: phones told\n", id, code, back ? ", the one before plays on" : "");
  cast_error(T("This channel isn't broadcasting right now"), code, id, back); }
static void play_now(const CastPlay *p) {
  app_activity(); app_overlay_close(); /* (the guide or a card open: closed, the film is not hidden behind it) */
  snprintf(castTitle, sizeof castTitle, "%s", p->title);
  if (live_type(p->type) && *p->id) { /* a channel from a phone: started as one picked here (its own stream found, the channel player, Up / Down along its line-up) */
    Item it; memset(&it, 0, sizeof it); snprintf(it.type, sizeof it.type, "%s", p->type); snprintf(it.id, sizeof it.id, "%s", p->id); snprintf(it.name, sizeof it.name, "%s", p->title); snprintf(it.poster, sizeof it.poster, "%s", p->poster); snprintf(it.logo, sizeof it.logo, "%s", p->logo);
    char ty[16], pid[96], pv[96]; player_cast_ident(ty, sizeof ty, pid, sizeof pid, pv, sizeof pv); live_start(&it, NULL, 0, player_open() && live_type(ty)); return; } /* (a channel already on: switched in its player, as Up / Down) */
}
/* the phone names a title and this TV finds its stream (its own best-stream choice, as with best stream on here): the
   title's pictures at once, "choosing" told to the phone while it searches, then it plays from pos (0: from the start) */
static void playbest_now(const CastPlay *p) {
  app_activity(); app_overlay_close(); /* (the first start's guide open: it stayed over the film, which played unseen behind it) */
  snprintf(castTitle, sizeof castTitle, "%s", p->title);
  const char *type = *p->type ? p->type : "movie", *id = p->id; char vid[SB_VID];
  if (*p->vid) snprintf(vid, sizeof vid, "%s", p->vid); else if (!strcmp(type, "series") && p->season > 0) snprintf(vid, sizeof vid, "%s:%d:%d", id, p->season, p->episode); else snprintf(vid, sizeof vid, "%s", id);
  player_next_subs(NULL, NULL, 0); player_next_art(p->title, p->poster, p->background, p->logo);
  player_cast_best(type, id, vid, p->pos);
}
/* A cast is always local to the TV's current profile. */
int castlink_as_caster(void) { return 0; }
static int guest(void) { return !sb_signed_in() || SCR == SCR_LOGIN; }
static void on_cmd(int cmd, double pos) { static const char *N[] = { "", "pause", "resume", "seek", "stop", "playnow" }; if (cmd > 0 && cmd < 6) fprintf(stderr, "[cast] %s from the phone\n", N[cmd]); app_activity(); player_cast(cmd, pos); } /* (a phone's pause is activity: the screen saver never comes at once over it) */
static void on_track(const char *k, const char *id, int ms) { app_activity(); player_cast_track(k, id, ms); }
static int on_state(double *pos, double *dur, char *title, int cap) { int s = player_cast_state(pos, dur, title, cap); if (s && !title[0]) snprintf(title, (size_t)cap, "%s", castTitle); return s; } /* (no title known here: the phone's own) */
static void on_pairing(const char *code) { snprintf(codeNow, sizeof codeNow, "%s", code); }
/* Relative pointer events stay inside the active Origins+ player. Never
   deliver remote clicks to sign-in, settings, a PIN modal or the launcher. */
static float padX, padY;
static double padUntil;
static void on_pointer(int dx, int dy, int click) {
  extern void player_ptr(int type, float x, float y);
  if (!player_open() || app_overlay || saver_on()) { padUntil = 0; return; }
  if (app_now() > padUntil) {
    if (click) return;
    padX = SB_W / 2;
    padY = SB_H / 2;
  }
  app_activity();
  padUntil = app_now() + 4;
  padX = clampf(padX + dx, 0, SB_W - 1);
  padY = clampf(padY + dy, 0, SB_H - 1);
  player_ptr(0, padX, padY);
  if (click) {
    player_ptr(1, padX, padY);
    player_ptr(2, padX, padY);
  }
}

static void on_connected(int n) { if (!n) padUntil = 0; static int was; if (n > was) app_activity(); /* (a phone connecting, nothing more: the screensaver goes, its toast says why) */ if (n > was && !player_open()) btr_cast_hold(20); /* a phone just connected: its play comes next, no trailer flashes before it */ if (!player_open()) { if (n > was) toast(T("Phone connected"), 2500, NULL); else if (n < was && !n) toast(T("Phone disconnected"), 2500, NULL); } /* (during a film, nothing: a phone put away or locked closes its connection, and that is normal use) */ was = n; }

void castlink_start(void) {
  static CastHooks h; const char *dn = plat_device_name();
  h.plat = strstr(dn, "webOS") ? "webos" : strstr(dn, "Android") ? "androidtv" : strstr(dn, "Tizen") ? "tizen" : "mac"; h.ver = update_current(); h.name = tv_name;
  h.get = store_get; h.set = store_set; h.play = play_now; h.playbest = playbest_now;
  h.cmd = on_cmd; h.pointer = on_pointer; h.state = on_state; h.ident = player_cast_ident;
  h.pairing = on_pairing; h.connected = on_connected; h.guest = guest;
  h.tracks = player_cast_tracks; h.track = on_track; h.previews = player_cast_previews;
  live_fail_hook = on_live_fail;
  cast_start(&h);
}
static int guestPlaying;

static int playing_guest(void) {
  char type[16], id[32], vid[32];
  player_cast_ident(type, sizeof type, id, sizeof id, vid, sizeof vid);
  return !strcmp(id, "cast") && !strcmp(vid, "guest");
}

/* Only the guest stream responds to this controller. Closing it, choosing a
   different title or losing the control socket revokes the entire session. */
static void guest_player_tick(void) {
  if (guestPlaying && !playing_guest()) {
    guestPlaying = 0;
    padUntil = 0;
    guest_stop();
    return;
  }
  if (!guestPlaying && player_open() && (guest_ticket() || guest_active())) {
    guest_stop();
    return;
  }
  char line[96];
  for (int i = 0; i < 16 && guest_next(line, sizeof line); ++i) {
    char name[24], extra;
    int start, live, dx, dy;
    if (sscanf(line, "open %23s %6d %1d%c", name, &start, &live, &extra) == 3 &&
        start >= 0 && start <= 86400 && (live == 0 || live == 1)) {
      Stream stream = {0};
      if (!guest_media(name, stream.url, sizeof stream.url)) { guest_stop(); break; }
      app_activity();
      player_next_art(T("Private cast"), "", "", "");
      player_next_subs(NULL, NULL, 0);
      player_play_at(&stream, live ? "tv" : "movie", "cast", "guest", start);
      guestPlaying = 1;
    } else if (!guestPlaying || !playing_guest()) break;
    else if (!strcmp(line, "click")) on_pointer(0, 0, 1);
    else if (sscanf(line, "pointer %5d %5d%c", &dx, &dy, &extra) == 2 &&
             abs(dx) <= 512 && abs(dy) <= 512) on_pointer(dx, dy, 0);
    else if (!strcmp(line, "pause")) on_cmd(1, 0);
    else if (!strcmp(line, "play")) on_cmd(2, 0);
    else if (!strcmp(line, "back") || !strcmp(line, "forward")) {
      double pos, duration;
      player_cast_state(&pos, &duration, NULL, 0);
      if (duration > 0) on_cmd(3, clampf(pos + (line[0] == 'b' ? -10 : 10), 0, duration));
    } else { guest_stop(); break; }
  }
  if (guestPlaying && !guest_active()) {
    guestPlaying = 0;
    padUntil = 0;
    if (playing_guest()) player_cast(4, 0);
  }
}

void castlink_tick(float dt) {
  cast_tick();
  guest_player_tick();
  tween_to(&codeA, codeNow[0] ? 1 : 0, 0.3f, EASE_CSS_EASE); tween_tick(&codeA, dt); }
/* the code to type on the phone: a glass pill at the top middle, over everything, while it is asked for */
void castlink_draw(void) {
  static int hasTicket;
  const char *qr = guest_ticket();
  if (qr) {
    if (!hasTicket) app_activity();
    hasTicket = 1;
    float cx = SB_W / 2, cy = SB_H / 2;
    gfx_rrect(cx - 355, cy - 306, 710, 612, 36, RGBA(18, 16, 29, 253));
    text_draw(T("Private cast"), cx, cy - 275, 36, 800, WHITE_A(255), 0, 660, ALIGN_CENTER);
    text_draw(T("Scan with Origins+ on your phone"), cx, cy - 219, 24, 500, WHITE_A(217), 0, 660, ALIGN_CENTER);
    qr_draw(qr, cx - 185, cy - 164, 370, 16, 32);
    text_draw(T("One session only  ·  Back to cancel"), cx, cy + 236, 22, 600, WHITE_A(207), 0, 660, ALIGN_CENTER);
    return;
  }
  if (hasTicket) { qr_forget_guest(); hasTicket = 0; }
  if (!player_open() || app_overlay || saver_on()) padUntil = 0;
  if (app_now() < padUntil) {
    gfx_circle(padX, padY, 15, WHITE_A(245));
    gfx_circle(padX, padY, 11, ACC2 | 0xff000000u);
    gfx_circle(padX, padY, 4, WHITE_A(255));
  }
  float a = codeA.v; if (a <= 0.004f) return; static char shown[8]; if (codeNow[0]) snprintf(shown, sizeof shown, "%s", codeNow);
  const char *msg = T("A phone wants to connect"), *sub = T("Enter this code in Origins+ on your phone. Use trusted Wi-Fi only."); /* (plain WebSocket on the LAN: the code is what protects it) */
  float tw = text_width(msg, 26, 600, 0), cw = text_width(shown, 40, 800, 8), w = 44 + tw + 30 + cw + 44, h = 84, x = SB_W / 2 - w / 2, y = 120 - 16 * (1 - a);
  gfx_opacity_push(a); lglass_light(0); lglass_shell(x, y, w, h, h / 2, RGBA(14, 12, 22, 200), 1);
  text_draw(msg, x + 44, y + h / 2 - text_line_height(26) / 2.0f, 26, 600, WHITE_A(220), 0, 0, ALIGN_LEFT);
  text_draw(shown, x + 44 + tw + 30, y + h / 2 - text_line_height(40) / 2.0f, 40, 800, ACC2 | 0xff000000u, 8, 0, ALIGN_LEFT);
  text_draw(sub, SB_W / 2, y + h + 14, 21, 500, WHITE_A(190), 0, 0, ALIGN_CENTER);
  gfx_opacity_pop();
}
