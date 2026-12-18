#include "core/profilelink.h"
#include "core/profcarry.h"

enum {
  OFFER_CLOUD,
  CONFIRM_IPTV,
  FIND_DEVICE,
  PULL_CLOUD,
  CHECK_LOGIN,
  LOGIN_SAVED,
  LOGIN_ERROR,
  PAIR_FAILED
};
static struct {
  int state, iptv, phase, matched, nextIPTV;
  char account[80];
} syncUI;
static const PhSheet syncSheet;

static const char *sync_user(void) {
  const char *a = sb_signed_in() ? sb_user_id() : NULL;
  return a ? a : "";
}
static void sync_gone(void) {
  profile_link_close();
  if (syncUI.state == CHECK_LOGIN)
    xc_cancel();
  memset(&syncUI, 0, sizeof syncUI);
}
static void start_sync(int unused, int b) {
  (void)unused;
  (void)b;
  if (!syncUI.iptv && profcloud_paired()) {
    syncUI.state = PULL_CLOUD;
    profcloud_pull();
    return;
  }
  syncUI.matched = 0;
  syncUI.phase = profile_link_start(0, syncUI.iptv, sync_user(), app_now());
  syncUI.state = FIND_DEVICE;
}
static void sync_open(int iptv, int offer) {
  if (!*sync_user())
    return;
  sync_gone();
  snprintf(syncUI.account, sizeof syncUI.account, "%s", sync_user());
  syncUI.iptv = iptv;
  if (offer)
    syncUI.state = OFFER_CLOUD;
  else if (iptv && xc_configured())
    syncUI.state = CONFIRM_IPTV;
  else
    start_sync(0, 0);
  ph_sheet_open(&syncSheet);
}
static void sync_action(int iptv, int unused) {
  (void)unused;
  sync_open(iptv, 0);
}
/* Queue only the chosen transfers until Home can present a sheet. An
   approved account refreshes silently. IPTV always needs its own grant. */
static struct {
  char account[80];
  int cloud, iptv;
} signInSync;
void ph_sync_signed_in(int cloud, int iptv) {
  profcloud_signin(cloud);
  snprintf(signInSync.account, sizeof signInSync.account, "%s", sync_user());
  signInSync.cloud = cloud && !profcloud_paired();
  signInSync.iptv = iptv;
}
void ph_cloud_offer(void) {
  if (signInSync.account[0]) {
    int ours = !strcmp(signInSync.account, sync_user());
    signInSync.account[0] = 0;
    if (ours) {
      if (signInSync.cloud) {
        sync_open(0, 0);
        syncUI.nextIPTV = signInSync.iptv;
      } else if (signInSync.iptv)
        sync_open(1, 0);
      return;
    }
  }
  if (profcloud_offer())
    sync_open(0, 1);
}
static void sync_next_iptv(int unused, int b) {
  (void)unused;
  (void)b;
  if (!strcmp(syncUI.account, sync_user()))
    sync_open(1, 0);
}
static void confirm_code(int a, int b) {
  (void)a;
  (void)b;
  if (syncUI.phase == LINK_CHECK || syncUI.phase == LINK_DONE)
    syncUI.matched = 1;
}
static void consume_grant(void) {
  LinkPayload p = {0};
  if (!profile_link_take(&p)) {
    syncUI.state = PAIR_FAILED;
    return;
  }
  if (syncUI.iptv) {
    syncUI.state = LOGIN_ERROR;
    if (memchr(p.host, 0, sizeof p.host) && memchr(p.user, 0, sizeof p.user) &&
        memchr(p.pass, 0, sizeof p.pass) && memchr(p.label, 0, sizeof p.label)) {
      XcAccount a = {.uk_gr_only = xc_account()->uk_gr_only};
      snprintf(a.host, sizeof a.host, "%s", p.host);
      snprintf(a.user, sizeof a.user, "%s", p.user);
      snprintf(a.pass, sizeof a.pass, "%s", p.pass);
      snprintf(a.label, sizeof a.label, "%s", p.label);
      /* The normal provider check saves only a working login, atomically. */
      if (!xc_connect(a))
        syncUI.state = CHECK_LOGIN;
      volatile unsigned char *q = (volatile unsigned char *)&a;
      for (size_t i = 0; i < sizeof a; i++)
        q[i] = 0;
    }
  } else {
    profcloud_adopt(p.secret);
    syncUI.state = PULL_CLOUD;
  }
  volatile unsigned char *q = (volatile unsigned char *)&p;
  for (size_t i = 0; i < sizeof p; i++)
    q[i] = 0;
}
static void sync_update(void) {
  if (!ph_sheet_on())
    return;
  if (!*sync_user() || strcmp(syncUI.account, sync_user())) {
    sync_gone();
    ph_sheet_close();
    return;
  }
  if (syncUI.state == FIND_DEVICE) {
    int phase = syncUI.phase = profile_link_tick(sync_user(), app_now());
    if (phase == LINK_DONE && syncUI.matched)
      consume_grant();
    else if (phase != LINK_DONE && phase != LINK_CHECK && phase != LINK_FIND)
      syncUI.state = PAIR_FAILED;
  } else if (syncUI.state == CHECK_LOGIN) {
    int result = xc_poll();
    if (result)
      syncUI.state = result > 0 ? LOGIN_SAVED : LOGIN_ERROR;
  }
}
static void sync_dismiss(int a, int b) {
  (void)a;
  (void)b;
  ph_sheet_close();
}
static void sync_draw(float alpha) {
  sync_update();
  const char *title = syncUI.iptv ? "Sync IPTV login" : "Sync from cloud", *hint = "", *action = NULL,
             *cancel = "Cancel", *code = NULL;
  HitFn next = start_sync;
  int busy = 0;
  switch (syncUI.state) {
  case OFFER_CLOUD:
    title = "Restore your profiles?";
    hint = "Approve this device once on your Mac or TV. Profiles and settings will refresh automatically "
           "from the cloud. Your IPTV login stays separate.";
    action = "Sync from cloud";
    cancel = "Not now";
    break;
  case CONFIRM_IPTV:
    title = "Replace IPTV login?";
    hint = "Request a new login from your Mac or TV over Wi-Fi. Your current login stays in place until the "
           "new one works. Your profiles and channel filter stay the same.";
    action = "Continue";
    break;
  case FIND_DEVICE:
    if (syncUI.phase == LINK_CHECK || syncUI.phase == LINK_DONE) {
      code = profile_link_code();
      if (syncUI.matched) {
        hint = "Choose Approve on your Mac or TV to finish.";
        busy = 1;
      } else {
        hint =
            "Compare the code on your Mac or TV. Continue only if both codes match and the request is yours.";
        next = confirm_code;
        action = "Codes match";
      }
    } else {
      hint = "On your Mac or TV, open Settings > Profiles > Approve Android. Use Origins+ 1.2.23 or later, "
             "the same account and the same Wi-Fi.";
      busy = 1;
    }
    break;
  case PULL_CLOUD:
    cancel = "Close";
    switch (profcloud_status()) {
    case CLOUD_BUSY:
      hint = "Refreshing profiles and settings…";
      busy = 1;
      break;
    case CLOUD_OK:
      title = "Profiles synced";
      hint = profcloud_auto()
                 ? "Profiles and settings will refresh automatically. Your IPTV login is unchanged."
                 : "Profiles and settings were refreshed once. Automatic sync is off.";
      cancel = "Done";
      break;
    case CLOUD_STORAGE:
      hint = "Could not save the approval. Check device storage and try again.";
      break;
    case CLOUD_INCOMPLETE:
      hint = "Could not verify the full profile backup. Check cloud sync on your Mac or TV, then try again.";
      break;
    default:
      hint = "Could not reach your cloud profiles. Check your connection and try again.";
      break;
    }
    break;
  case CHECK_LOGIN:
    hint = "Checking the login with your IPTV provider…";
    busy = 1;
    break;
  case LOGIN_SAVED:
    title = "IPTV login synced";
    hint = "Live TV is ready. The login is saved on this device. Use this button again if it changes.";
    cancel = "Done";
    break;
  case LOGIN_ERROR:
    title = "Login not saved";
    hint = "Could not verify the new login. Check your provider and connection. Your existing login is "
           "unchanged.";
    cancel = "Close";
    break;
  case PAIR_FAILED:
    title = syncUI.phase == LINK_DENIED ? "Request cancelled" : "Could not pair";
    hint = "Check the account, Wi-Fi and local network access on both devices. Reopen Approve Android to try "
           "again.";
    cancel = "Close";
    break;
  }
  if (syncUI.nextIPTV) {
    if (syncUI.state == FIND_DEVICE)
      cancel = "Skip to IPTV login";
    else if (!busy) {
      action = "Continue to IPTV login";
      next = sync_next_iptv;
      cancel = "Finish";
    }
  }
  float y = sheet_panel(646 + INS_B, alpha), cw = SB_W - 2 * PAD;
  text_draw(T(title), SB_W / 2, y + 42, F_H2, 800, TXT, -0.2f, cw, ALIGN_CENTER);
  text_draw_wrapped(T(hint), SB_W / 2, y + 128, cw - 20, 7, F_SMALL + 1, 500, TXT2, 0, ALIGN_CENTER, 34);
  if (code)
    text_draw(code, SB_W / 2, y + 300, 48, 800, ACC2, 1, cw, ALIGN_CENTER);
  if (busy)
    spinner(SB_W / 2, y + 434, 21);
  if (action)
    button(PAD, y + 404, cw, 80, NULL, T(action), 1, next, 0, 0);
  button(PAD, y + 504, cw, 80, NULL, T(cancel), 0,
         syncUI.nextIPTV && syncUI.state == FIND_DEVICE ? sync_next_iptv : sync_dismiss, 0, 0);
}
static const PhSheet syncSheet = {sync_draw, NULL, sync_gone};
