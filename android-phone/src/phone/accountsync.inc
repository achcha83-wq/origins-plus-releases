#include "core/profilelink.h"
#include "core/profcarry.h"

static struct {
  int iptv, nextIPTV;
  char account[80];
  const char *accountResult;
} syncUI;
static const PhSheet syncSheet;
static const char *sync_user(void) {
  const char *a = sb_signed_in() ? sb_user_id() : NULL;
  return a ? a : "";
}
static void sync_gone(void) {
  cloud_close();
  memset(&syncUI, 0, sizeof syncUI);
}
static void sync_open(int iptv, int next) {
  if (!*sync_user())
    return;
  sync_gone();
  snprintf(syncUI.account, sizeof syncUI.account, "%s", sync_user());
  syncUI.iptv = iptv;
  syncUI.nextIPTV = next;
  cloud_start(iptv);
  ph_sheet_open(&syncSheet);
}
static void sync_action(int iptv, int unused) {
  (void)unused;
  if (!iptv) profcloud_enable();
  sync_open(iptv, 0);
}
/* Sign-in preferences are independent. IPTV never runs as part of an
   ordinary account refresh. Wait for Home before presenting progress. */
static struct {
  char account[80];
  int cloud, iptv;
} signInSync;
void ph_sync_signed_in(int cloud, int iptv) {
  profcloud_signin(cloud);
  snprintf(signInSync.account, sizeof signInSync.account, "%s", sync_user());
  signInSync.cloud = cloud && (!profcloud_paired() || iptv);
  signInSync.iptv = iptv;
}
void ph_cloud_offer(void) {
  if (signInSync.account[0]) {
    int ours = !strcmp(signInSync.account, sync_user());
    signInSync.account[0] = 0;
    if (ours) {
      if (signInSync.cloud)
        sync_open(0, signInSync.iptv);
      else if (signInSync.iptv)
        sync_open(1, 0);
      return;
    }
  }
  if (profcloud_offer())
    sync_open(0, 0);
}
static void sync_dismiss(int a, int b) {
  (void)a;
  (void)b;
  ph_sheet_close();
}
static void sync_draw(float alpha) {
  if (ph_sheet_on()) {
    if (!*sync_user() || strcmp(syncUI.account, sync_user())) {
      sync_gone();
      ph_sheet_close();
      return;
    }
    cloud_tick();
    if (!cloud_busy() && syncUI.nextIPTV) {
      syncUI.accountResult = cloud_message();
      syncUI.iptv = 1;
      syncUI.nextIPTV = 0;
      cloud_start(1);
    }
  }
  float y = sheet_panel(526 + INS_B, alpha), cw = SB_W - 2 * PAD;
  const char *title = syncUI.iptv ? "Sync IPTV" : "Sync account with the cloud";
  text_draw(T(title), SB_W / 2, y + 42, F_H2, 800, TXT, -0.2f, cw, ALIGN_CENTER);
  char hint[384];
  snprintf(hint, sizeof hint, "%s%s%s", syncUI.accountResult ? T(syncUI.accountResult) : "",
           syncUI.accountResult ? "\n" : "", T(cloud_message()));
  text_draw_wrapped(hint, SB_W / 2, y + 128, cw - 20, 6, F_SMALL + 1, 500, TXT2, 0, ALIGN_CENTER, 34);
  if (cloud_busy())
    spinner(SB_W / 2, y + 350, 21);
  button(PAD, y + 399, cw, 80, NULL, T(cloud_busy() ? "Cancel" : "Done"), 0, sync_dismiss, 0, 0);
}
static const PhSheet syncSheet = {sync_draw, NULL, sync_gone};
