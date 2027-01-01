/* Private structured reports, sent only after a separate confirmation. */
#include "screens/logcard.h"
#include <SDL2/SDL.h>
#include "core/app.h"
#include "core/applog.h"
#include "core/i18n.h"
#include "core/keys.h"
#include "core/hit.h"
#include "ui/gfx.h"
#include "ui/text.h"
#include "ui/glass.h"
#include "ui/qr.h"
#include "ui/icon.h"
#include "ui/widgets.h"
#include "core/update.h"
#include "platform/plat.h"
#include "ui/sound.h"
#include "core/httpd.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static struct { int open, started, state, pick, sel; double at, doneAt, outAt; char out[16], err[200], url[600], screen[20]; } C; static SGlass glass;
static const char *issues_url(void) { return "https://github.com/achcha83-wq/origins-plus-releases/issues/new"; }
static const char *plat_label(void) { return strstr(plat_device_name(), "Android") ? "Android%20TV" : "webOS"; }
#define CW 1040.0f /* the reasons' width; the region baked for the glass: CW x CH */
#define CH 820.0f
#define LP 56.0f    /* the card's padding */
#define TW 520.0f   /* sent: the words' column, the code to scan beside it */
#define QS 224.0f
static Tween wT, hT; /* the card's size: as big as what it holds, gliding when that changes */
#define NREASON 10
#define RROWS 5 /* two columns of five */
#define SEND_ROW NREASON
static const char *const RV[NREASON] = { "crash", "play", "slow", "subs", "picture", "live", "cast", "menus", "guide", "other" };
static const char *const RL[NREASON] = { "Crashes", "Won\xe2\x80\x99t play", "Buffering or slow", "Subtitles or audio", "Picture", "Live TV", "Phone or cast", "Menus or navigation", "Programme guide", "Something else" };
static int selected;
static void pick_go(int i) {
  if (!C.pick || i<0 || i>=NREASON) return;
  selected=i; C.sel=SEND_ROW; sound_play(SND_TOGGLE);
}
static void confirm(void) {
  if (!C.pick || selected<0 || selected>=NREASON) return;
  C.pick=0; applog_share_about(RV[selected], C.screen); C.at=app_now();
  sound_play(SND_TOGGLE);
}
static void close_card(void) { if (!C.open) return; C.open = 0; C.outAt = app_now(); }
static int key(int k) {
  if (!C.open) { app_overlay = NULL; app_key(app_mirror_key(k), 1, 0); return 1; } /* on its way out: the key is the page's */
  if (C.pick && C.sel==SEND_ROW) {
    if (k==K_OK) confirm();
    else if (k==K_UP) C.sel=selected>=0 ? selected : RROWS-1;
    else if (k==K_BACK) close_card();
    return 1;
  }
  if (C.pick) { int rtl = app_rtl(), col = C.sel / RROWS, row = C.sel % RROWS, n, was = C.sel;
    if (k == K_OK) pick_go(C.sel);
    else if (k == K_BACK) close_card();
    else if (k == K_UP && row > 0) C.sel--;
    else if (k == K_DOWN) { n = C.sel + 1; if (row < RROWS - 1 && n < NREASON) C.sel = n; else if (selected>=0) C.sel = SEND_ROW; }
    else if (k == (rtl ? K_LEFT : K_RIGHT) && col == 0) { n = C.sel + RROWS; C.sel = n < NREASON ? n : NREASON - 1; }
    else if (k == (rtl ? K_RIGHT : K_LEFT) && col == 1) C.sel -= RROWS;
    if (C.sel != was) sound_focus(); return 1; }
  (void)k; close_card(); return 1; /* any key (Back too) closes it */
}
static void tick(float dt) {
  sglass_tick(&glass, dt);
  if (!C.open) { if (app_now() - C.outAt >= 0.32 && app_overlay == &logCard) app_overlay = NULL; return; }
  if (C.pick) return;
  if (!C.started && app_now() - C.at >= 0.6) { C.started = 1; if (!applog_share_start()) { C.state=-1; snprintf(C.err,sizeof C.err,"Report busy. Try again."); return; } }
  if (C.started && !C.state) {
    char o[64]; int st = applog_share_state(o, sizeof o);
    if (st == 1 && strlen(o) == 12) { C.state = 1; snprintf(C.out, sizeof C.out, "%s", o); C.doneAt = app_now();
      /* the issue, prefilled: its title, the reference and the build in the text */
      snprintf(C.url, sizeof C.url, "%s?title=%s&body=Support%%20reference%%3A%%20%s%%0AVersion%%3A%%20%s%%20(%s)%%0A%%0APublic%%20issue.%%20Do%%20not%%20include%%20personal%%20details%%20or%%20credentials.", issues_url(), "Issue%20from%20the%20TV", o, update_current(), plat_label()); }
    else if (st == -1 || (st == 0 && app_now() - C.at > 40.6)) { C.state = -1; C.doneAt = app_now();
      snprintf(C.err, sizeof C.err, "%s", T(st == -1 && (!strcmp(o, "net") || !strcmp(o, "timeout")) ? "No internet connection" : "Report not accepted. Try again later.")); }
  }
}
static void on_click(int a, int b) { (void)a; (void)b; close_card(); }
static void on_pick(int a, int b) { (void)b; pick_go(a); }
static void on_send(int a,int b) { (void)a; (void)b; confirm(); }
static float ease_q(float x) { return x <= 0 ? 0 : x >= 1 ? 1 : 1 - powf(1 - x, 4); } /* ~ cubic-bezier(.23,1,.32,1) */
/* the card's size in the state it is in: the reasons (two columns, Send), or the result (its words, the
   reference, the code to scan at the top on the far side), then the key's line */
static void card_size(float *w, float *h) {
  float lh40 = text_line_height(40) + 14, plh = 26 * 1.4f, hint = 44 + 50;
  if (C.pick) { float fw = CW - 2 * LP; int qn = text_wrap_count(T("Choose a problem, then select Send report. Origins+ keeps encrypted app and error details for 30 days. Logs, logins and viewing history stay private."), fw, 3, 26, 400, 0);
    *w = CW; *h = LP + lh40 + qn * plh + 30 + RROWS * (58 + 12) + 6 + 58 + hint; return; }
  const char *p = T(C.state == 1 ? "Keep this code for support. Opening a public GitHub issue is optional. Never post personal details." : "Sending private diagnostics to Origins+");
  float left = lh40, right = 0;
  if (C.state != -1) left += text_wrap_count(p, TW, 4, 26, 400, 0) * plh + 26;
  if (C.state == 1) { left += text_line_height(22) + 4 + text_line_height(60); right = QS + 16 + text_wrap_count(T("Optional public issue"), QS + 20, 2, 20, 500, 0) * 26; }
  else if (C.state == -1) left += text_wrap_count(C.err, TW, 3, 26, 500, 0) * plh;
  else { left += 43; right = QS; }
  *w = 2 * LP + TW + (C.state != -1 ? LP + QS : 0); *h = LP + fmaxf(left, right) + hint; }
static void draw(void) {
  float op, dy, sc;
  if (C.open) { float k = ease_q((float)(app_now() - C.at) / 0.3f); op = k; dy = 18 * (1 - k); sc = 0.97f + 0.03f * k; }
  else { float t = (float)(app_now() - C.outAt), k = ease_q(t / 0.22f), o = t / 0.18f; o = o > 1 ? 1 : o; op = 1 - (o < 0.5f ? 2 * o * o : 1 - powf(-2 * o + 2, 2) / 2); dy = 14 * k; sc = 1 - 0.03f * k; }
  if (op <= 0.001f) return;
  if (C.open && !C.pick) hit_act(0, 0, SB_W, SB_H, on_click, 0, 0); /* a click anywhere closes it (choosing: only the choices answer) */
  int rtl = app_rtl(); int al = rtl ? ALIGN_RIGHT : ALIGN_LEFT;
  { float w, h; card_size(&w, &h); if (wT.v < 1) { tween_set(&wT, w); tween_set(&hT, h); } if (wT.to != w) tween_to(&wT, w, 0.26f, EASE_SNAP); if (hT.to != h) tween_to(&hT, h, 0.26f, EASE_SNAP); tween_tick(&wT, app_dt()); tween_tick(&hT, app_dt()); }
  float W = wT.v, H = hT.v, x = SB_W / 2 - W / 2, y = SB_H / 2 - H / 2, P = LP, cx = SB_W / 2; /* (the code to scan: a quiet extra at the top of the far side, its line under it) */
  float tx = rtl ? x + W - P : x + P, tw = TW, qx = rtl ? x + P : x + W - P - QS, qy = y + P;
  gfx_opacity_push(op); gfx_offset_push(0, dy); gfx_scale_push(sc, sc, cx, y + H / 2);
  { float bx = SB_W / 2 - CW / 2, by = SB_H / 2 - CH / 2;
    if (glass.ok && glass.a.v >= 0.999f) gfx_shadow_under(x, y + 30, W, H, 32, 80, BLACK_A(150), x, y, W, H, 32); else gfx_shadow(x, y + 30, W, H, 32, 80, BLACK_A(150)); sglass_draw_in(&glass, bx, by, CW, CH, x, y, W, H, 32); gfx_ring(x, y, W, H, 32, 1, WHITE_A(22)); }
  float ty = y + P;
  if (C.pick) { float fw = W - 2 * P; /* what went wrong: the title identifies the action */
    text_draw(T("Report a problem"), tx, ty, 40, 700, WHITE_A(255), -0.5f, fw, al); ty += text_line_height(40) + 14;
    const char *q = T("Choose a problem, then select Send report. Origins+ keeps encrypted app and error details for 30 days. Logs, logins and viewing history stay private."); int qn = text_wrap_count(q, fw, 3, 26, 400, 0);
    text_draw_wrapped(q, tx, ty, fw, 3, 26, 400, WHITE_A(210), 0, al, 26 * 1.4f); ty += qn * 26 * 1.4f + 30;
    float gw = (fw - 24) / 2, gh = 58, gp = 12;
    for (int i = 0; i < NREASON; i++) { int col = i / RROWS, row = i % RROWS, on = i == C.sel; float bx = rtl ? x + W - P - gw - col * (gw + 24) : x + P + col * (gw + 24), by = ty + row * (gh + gp);
      gfx_rrect(bx, by, gw, gh, gh / 2, on ? WHITE_A(240) : WHITE_A(22)); hit_act(bx, by, gw, gh, on_pick, i, 0);
      text_draw(T(RL[i]), rtl ? bx + gw - 28 : bx + 28, by + gh / 2 - text_line_height(26) / 2.0f, 26, on ? 700 : 500, on ? RGBA(18, 17, 26, 255) : WHITE_A(230), 0, gw - 56, al); }
    float ny=ty+RROWS*(gh+gp)+6;
    int on=C.sel==SEND_ROW && selected>=0;
    gfx_rrect(x+P, ny, fw, gh, gh/2, on ? WHITE_A(245) : WHITE_A(30));
    char label[196];
    if (selected>=0) {
      char incident[144];
      if (!strcmp(RV[selected],"live") && op_live_summary(incident,sizeof incident))
        snprintf(label,sizeof label,"%s  ·  %s",T("Send report"),incident);
      else
      snprintf(label,sizeof label,"%s  ·  %s",T("Send report"),T(RL[selected]));
      hit_act(x+P,ny,fw,gh,on_send,0,0);
    } else snprintf(label,sizeof label,"%s",T("Choose a problem first"));
    text_draw(label,cx,ny+gh/2-text_line_height(26)/2,26,700,on ? RGBA(20,16,35,255) : WHITE_A(165),0,fw-40,ALIGN_CENTER);
    key_hint(rtl ? x+W-P : x+P,y+H-50,K_OK,T(on ? "Send" : "Select"),WHITE_A(200),rtl);
    gfx_scale_pop(); gfx_offset_pop(); gfx_opacity_pop(); return; }
  text_draw(T(C.state == 1 ? "Report received" : "Private report"), tx, ty, 40, 700, WHITE_A(255), -0.5f, tw, al); ty += text_line_height(40) + 14; /* (sent: that is the news; the reference is only for a conversation) */
  const char *p = T(C.state == 1 ? "Keep this code for support. Opening a public GitHub issue is optional. Never post personal details." : "Sending private diagnostics to Origins+");
  float plh = 26 * 1.4f; if (C.state != -1) { int pn = text_wrap_count(p, tw, 4, 26, 400, 0); text_draw_wrapped(p, tx, ty, tw, 4, 26, 400, WHITE_A(210), 0, al, plh); ty += pn * plh + 26; } /* (failed: there is no code to scan, only the reason) */
  if (C.state == 1) { /* the code rises in; its letters stand apart, always left to right */
    float t = (float)(app_now() - C.doneAt), k = ease_q(t / 0.3f), w = text_width(C.out, 48, 700, 2);
    text_draw(T("Reference"), tx, ty, 22, 600, WHITE_A(150), 0.6f, tw, al);
    gfx_opacity_push(k); text_draw(C.out, rtl ? tx - w : tx, ty + text_line_height(22) + 4 + 8 * (1 - k), 48, 700, WHITE_A(255), 2, 0, ALIGN_LEFT); gfx_opacity_pop();
    gfx_opacity_push(k); qr_draw(C.url, qx, qy + 10 * (1 - k), QS, 24, 22); /* (to describe it on GitHub: there for who wants it, never the point) */
      text_draw_wrapped(T("Optional public issue"), qx + QS / 2, qy + QS + 16, QS + 20, 2, 20, 500, WHITE_A(160), 0, ALIGN_CENTER, 26); gfx_opacity_pop();
  } else if (C.state == -1) {
    text_draw_wrapped(C.err, tx, ty, tw, 3, 26, 500, WHITE_A(220), 0, al, plh);
  } else { /* the running line: a light that crosses a thin track; the code's place waits, quiet */
    float sx = tx - (rtl ? 220 : 0), sy = ty + 40; gfx_rrect(sx, sy, 220, 3, 1.5f, WHITE_A(31));
    float ph = (float)(app_now() - C.at) / 1.1f; ph -= (int)ph; ph = ph < 0.5f ? 2 * ph * ph : 1 - powf(-2 * ph + 2, 2) / 2;
    float lx = sx - 88 + ph * (88 + 220); gfx_clip_push(sx, sy, 220, 3);
    gfx_rrect_h(lx, sy, 44, 3, 0, col_alpha(ACC2, 0), ACC2); gfx_rrect_h(lx + 44, sy, 44, 3, 0, ACC2, col_alpha(ACC2, 0)); gfx_clip_pop();
    gfx_rrect(qx, qy, QS, QS, 28, WHITE_A(18)); gfx_ring(qx, qy, QS, QS, 28, 1, WHITE_A(26));
  }
  key_hint(rtl ? x + W - P : x + P, y + H - 50, K_OK, T("Close"), WHITE_A(200), rtl); /* the way out: the remote's key */
  gfx_scale_pop(); gfx_offset_pop(); gfx_opacity_pop();
}
Screen logCard = { NULL, NULL, key, tick, draw, NULL, NULL, NULL };
/* the guide's picture of it, as it draws it: choosing what went wrong (pick: sel the reason lit), or sent (the reference
   code and the code to scan, rising in t s after); its size glides between the two as the card's does. The card itself
   is left as it was */
void logcard_picture(int pick, int sel, const char *code, double t) {
  static __typeof__(C) keep; static Tween pw, ph; int keepSelected=selected; keep = C; Tween kw = wT, kh = hT; SGlass kg = glass;  int hn = hit_count();
  double now = app_now(); memset(&C, 0, sizeof C); C.open = 1; C.at = now - 1; C.pick = pick; C.sel = sel; C.started = 1; selected=-1; glass.ok = 0; wT = pw; hT = ph;
  if (!pick) { C.state = 1; snprintf(C.out, sizeof C.out, "%s", code); C.doneAt = now - t; snprintf(C.url, sizeof C.url, "%s?title=Issue%%20from%%20the%%20TV&body=Support%%20reference%%3A%%20%s", issues_url(), code); }
  draw(); hit_trim(hn); pw = wT; ph = hT; C = keep; wT = kw; hT = kh; glass = kg; selected=keepSelected; }
void logcard_show(void) { tween_set(&wT, 0); tween_set(&hT, 0); /* (it opens at its own size) */
  C.out[0] = 0; C.err[0] = 0; C.url[0] = 0; C.state = 0; C.started = 0; C.at = app_now(); C.open = 1; C.pick = 1; C.sel = 0; selected=-1; snprintf(C.screen, sizeof C.screen, "%s", app_share_screen()); /* (the screen it is about: before the card) */
  sglass_bake(&glass, SB_W / 2 - CW / 2, SB_H / 2 - CH / 2, CW, CH);
  app_overlay = &logCard;
}
