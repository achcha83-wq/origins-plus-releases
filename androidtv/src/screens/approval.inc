/* This screen is the only place a phone can receive a grant. The comparison
   code authenticates the two screens. No user name or provider is displayed. */
#include "core/profilelink.h"
#include "core/sbx.h"
#include "core/profcarry.h"
#include "core/xtream.h"

static Screen approval;
static int phase, grantSelected, available;
static const char *approval_account(void) {
  return sb_signed_in() ? sb_user_id() : NULL;
}
static void approval_open(void) {
  grantSelected = available = 0;
  phase = profile_link_start(1, 0, approval_account(), app_now());
  app_overlay = &approval;
}
static void approval_tick(float dt) {
  (void)dt;
  if (app_overlay != &approval) {
    if (profile_link_host_active())
      profile_link_close();
    return;
  }
  phase = profile_link_tick(approval_account(), app_now());
  available =
      phase == LINK_CHECK && (profile_link_iptv() ? xc_configured() : (sbx_local() && profcarry_on()));
  if (!available)
    grantSelected = 0;
}
static void approval_action(int yes, int unused) {
  (void)unused;
  if (app_overlay != &approval)
    return;
  if (!yes) {
    profile_link_close();
    app_overlay = NULL;
    return;
  }
  approval_tick(0);
  if (!available)
    return;
  LinkPayload payload = {0};
  if (profile_link_iptv()) {
    const XcAccount *a = xc_account();
    snprintf(payload.host, sizeof payload.host, "%s", a->host);
    snprintf(payload.user, sizeof payload.user, "%s", a->user);
    snprintf(payload.pass, sizeof payload.pass, "%s", a->pass);
    snprintf(payload.label, sizeof payload.label, "%s", a->label);
  } else if (!sbx_pair_secret(approval_account(), payload.secret))
    return;
  profile_link_approve(&payload);
  volatile uint8_t *p = (volatile uint8_t *)&payload;
  for (size_t i = 0; i < sizeof payload; i++)
    p[i] = 0;
  approval_tick(0);
}
static int approval_key(int k) {
  if (k == K_LEFT || k == K_RIGHT)
    grantSelected = available && k == K_RIGHT;
  if (k == K_BACK || k == K_OK)
    approval_action(k == K_OK && grantSelected, 0);
  return 1;
}
static void approval_draw(void) {
  if (app_overlay != &approval)
    return;
  int check = phase == LINK_CHECK, iptv = profile_link_iptv();
  const char *title = "Approve Android",
             *hint = "On the phone or tablet, open Settings > Account and choose a sync option.";
  const char *detail = "Use the same account and Wi-Fi. This screen waits for two minutes.";
  if (check) {
    title = iptv ? "Share IPTV login once?" : "Approve automatic profile sync?";
    hint = iptv ? "Only the IPTV login will be sent to this device."
                : "This device will be able to read your cloud profiles and settings.";
    detail = "Only approve if this exact code appears on your device.";
    if (!available) {
      hint = iptv ? "Set up IPTV here first." : "Open this on a device already connected to profile sync.";
      detail = "Nothing was sent.";
    }
  } else if (phase != LINK_FIND) {
    title = phase == LINK_DONE      ? "Transfer received"
            : phase == LINK_SENDING ? "Sending securely…"
            : phase == LINK_TIMEOUT ? "Request expired"
            : phase == LINK_DENIED  ? "Request cancelled"
                                    : "Cannot start approval";
    hint = phase == LINK_DONE      ? "Finish on your phone or tablet."
           : phase == LINK_SENDING ? "Keep both screens open."
                                   : "Check your sign-in and local network, then retry.";
    detail = "";
  }
  hit_shield(0, 0, SB_W, SB_H);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(185));
  gfx_rrect(395, 285, 1130, 510, 36, RGB(30, 29, 44));
  text_draw(title, 960, 336, 44, 800, WHITE_A(255), 0, 1050, ALIGN_CENTER);
  text_draw(hint, 960, 418, 27, 500, WHITE_A(215), 0, 1050, ALIGN_CENTER);
  if (check && available)
    text_draw(profile_link_code(), 960, 476, 54, 700, ACC3, 4, 1040, ALIGN_CENTER);
  text_draw(detail, 960, 572, 26, 500, WHITE_A(210), 0, 1050, ALIGN_CENTER);
  for (int i = 0; i <= available; i++) {
    float x = available ? 650 + i * 320 : 815;
    gfx_rrect(x, 655, 290, 82, 41, i == grantSelected ? RGB(115, 76, 235) : WHITE_A(25));
    text_draw(i ? "Approve" : (phase == LINK_FIND || available ? "Cancel" : "Close"), x + 145,
              696 - text_line_height(28) / 2, 28, 700, WHITE_A(255), 0, 270, ALIGN_CENTER);
    hit_act(x, 655, 290, 82, approval_action, i, 0);
  }
}
static Screen approval = {.key = approval_key, .tick = approval_tick, .draw = approval_draw};
