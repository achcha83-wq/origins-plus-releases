#include "core/profilelink.h"
static Screen cloudPanel;
static int restoreIPTV;
static void cloud_panel_open(int iptv) {
  restoreIPTV = iptv;
  cloud_start(iptv);
  app_overlay = &cloudPanel;
}
static void cloud_panel_tick(float dt) {
  (void)dt;
  if (app_overlay == &cloudPanel)
    cloud_tick();
  else
    cloud_close();
}
static void cloud_panel_close(int a, int b) {
  (void)a;
  (void)b;
  if (app_overlay == &cloudPanel) {
    cloud_close();
    app_overlay = NULL;
  }
}
static int cloud_panel_key(int k) {
  if (k == K_BACK || k == K_OK)
    cloud_panel_close(0, 0);
  return 1;
}
static void cloud_panel_draw(void) {
  if (app_overlay != &cloudPanel)
    return;
  hit_shield(0, 0, SB_W, SB_H);
  gfx_rect(0, 0, SB_W, SB_H, BLACK_A(185));
  gfx_rrect(395, 310, 1130, 460, 36, RGB(30, 29, 44));
  text_draw(T(restoreIPTV ? "Sync IPTV" : "Sync account with the cloud"), 960, 368, 44, 800, WHITE_A(255), 0,
            1050, ALIGN_CENTER);
  text_draw_wrapped(T(cloud_message()), 960, 475, 960, 3, 29, 500, WHITE_A(215), 0, ALIGN_CENTER, 39);
  gfx_rrect(815, 627, 290, 82, 41, RGB(115, 76, 235));
  text_draw(T(cloud_busy()      ? "Cancel"
              : cloud_success() ? "Done"
                                : "Close"),
            960, 668 - text_line_height(28) / 2, 28, 700, WHITE_A(255), 0, 270, ALIGN_CENTER);
  hit_act(815, 627, 290, 82, cloud_panel_close, 0, 0);
}
static Screen cloudPanel = {.key = cloud_panel_key, .tick = cloud_panel_tick, .draw = cloud_panel_draw};
