/* The formatting is rough and I'm not going to bother. Pull requests that fix it are welcome; complaints without one help neither me nor the end user. */
#include "platform/plat.h"
#include "core/keys.h"
#include "core/applog.h"
#include "core/crashrep.h"
#include <SDL2/SDL.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/resource.h>
#include <unistd.h>
#include <dlfcn.h>
#include <sys/syscall.h>
#include <fcntl.h>

static char assetDir[1024], dataDir[1024], devName[160];

static int ensure_dir(const char *d) {
  char p[1100]; snprintf(p, sizeof p, "%s", d);
  for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
  mkdir(p, 0755);
  struct stat st;
  return (stat(d, &st) == 0 && S_ISDIR(st.st_mode));
}

/* the network as the TV tells it, one line in the log when it changes ("[ctx] net wifi, online"), as webOS writes it
   from its connection manager: here from Tizen's connection API (opened by name; a TV without it writes nothing),
   asked every 10 s on a thread of its own */
#include <pthread.h>
static void *net_watch(void *a) {
  (void)a; void *lib = dlopen("libcapi-network-connection.so.1", RTLD_NOW | RTLD_LOCAL); if (!lib) return NULL;
  int (*create)(void **) = (int (*)(void **))dlsym(lib, "connection_create");
  int (*get_type)(void *, int *) = (int (*)(void *, int *))dlsym(lib, "connection_get_type");
  int (*cur_prof)(void *, void **) = (int (*)(void *, void **))dlsym(lib, "connection_get_current_profile");
  int (*inet)(void *, int *) = (int (*)(void *, int *))dlsym(lib, "connection_profile_get_internet_state");
  int (*prof_free)(void *) = (int (*)(void *))dlsym(lib, "connection_profile_destroy");
  void *h = NULL; if (!create || !get_type || create(&h) != 0 || !h) return NULL;
  char last[48] = "";
  for (;;) {
    int ty = 0; const char *kind = get_type(h, &ty) == 0 ? (ty == 3 ? "ethernet" : ty == 1 ? "wifi" : ty == 0 ? "none" : "other") : "?";
    const char *on = "?";
    if (ty == 0) on = "no internet";
    else if (cur_prof && inet) { void *pr = NULL; int st = -1; if (cur_prof(h, &pr) == 0 && pr) { if (inet(pr, &st) == 0) on = st == 1 ? "online" : "no internet"; if (prof_free) prof_free(pr); } }
    char now[48]; snprintf(now, sizeof now, "%s, %s", kind, on);
    if (strcmp(now, last)) { snprintf(last, sizeof last, "%s", now); crashrep_set_net(now); } /* (its "[ctx] net" line: crashrep_set_net writes it) */
    sleep(10);
  }
  return NULL;
}
/* the TV's screen, for the freeze watch and the reports (crashrep_power: "Active" on, anything else off): the
   display state every 2 s, where the TV's system library answers it (no answer: nothing said, the screen counts as on) */
static void *power_watch(void *a) {
  (void)a; void *lib = dlopen("libcapi-system-device.so.0", RTLD_NOW | RTLD_LOCAL); if (!lib) return NULL;
  int (*get)(int *) = (int (*)(int *))dlsym(lib, "device_display_get_state"); int st = -1; if (!get || get(&st) != 0) return NULL;
  for (;;) { if (get(&st) == 0) crashrep_power(st == 2 ? "Screen Off" : "Active"); /* (0 normal, 1 dim: on; 2 off) */ sleep(2); }
  return NULL;
}
static void net_watch_start(void) { static int on; if (on) return; on = 1; { pthread_t pw; if (pthread_create(&pw, NULL, power_watch, NULL) == 0) pthread_detach(pw); } pthread_t t; if (pthread_create(&t, NULL, net_watch, NULL) == 0) pthread_detach(t); }

void plat_pre_init(const char *appId) {
  const char *envArt = getenv("SB_ASSET_DIR");
  if (envArt && envArt[0]) {
    snprintf(assetDir, sizeof assetDir, "%s", envArt);
  } else {
    snprintf(assetDir, sizeof assetDir, "assets");
  }

  const char *envData = getenv("SB_DATA_DIR");
  if (envData && envData[0]) {
    snprintf(dataDir, sizeof dataDir, "%s", envData);
  } else {
    snprintf(dataDir, sizeof dataDir, "/tmp/%s", appId ? appId : "stremioorigin");
  }

  ensure_dir(dataDir);
  applog_start(dataDir);
  net_watch_start(); /* the network line for crash reports and Share logs ("[ctx] net …", share 38) */
  fprintf(stderr, "[store] data in %s\n", dataDir);
  fprintf(stderr, "[store] assets in %s\n", assetDir);

  snprintf(devName, sizeof devName, "Samsung Smart TV Tizen"); /* (no parentheses: the relay refuses them in a device header) */
}

void plat_post_window(SDL_Window *w) { (void)w; }

const char *plat_asset_dir(void) { return assetDir; }
const char *plat_data_dir(void) { return dataDir; }

void plat_window_size(int *w, int *h, Uint32 *flags) {
  *w = 1920;
  *h = 1080;
  *flags = 0; /* SDL dummy driver under TPK */
}

int plat_map_key(const SDL_KeyboardEvent *e) {
  switch (e->keysym.sym) {
    case SDLK_LEFT: return K_LEFT;
    case SDLK_RIGHT: return K_RIGHT;
    case SDLK_UP: return K_UP;
    case SDLK_DOWN: return K_DOWN;
    case SDLK_RETURN:
    case SDLK_KP_ENTER: return K_OK;
    case SDLK_ESCAPE:
    case SDLK_AC_BACK: return K_BACK;
    case SDLK_AUDIOPLAY: return K_PLAY;
    case SDLK_F5: return K_PLAYPAUSE; /* (tpk.c: a smart remote's single play/pause key) */
    case SDLK_PAUSE: return K_PAUSE;
    case SDLK_AUDIOSTOP: return K_STOP;
    case SDLK_AUDIOREWIND: return K_REW;
    case SDLK_AUDIOFASTFORWARD: return K_FF;
    case SDLK_F1: return K_RED;
    case SDLK_F2: return K_GREEN;
    case SDLK_F3: return K_YELLOW;
    case SDLK_F4: return K_BLUE;
    case SDLK_PAGEUP: return K_CH_UP;
    case SDLK_PAGEDOWN: return K_CH_DOWN;
    default: break;
  }
  return K_NONE;
}

int plat_text_input(void) { return 0; }

const char *plat_device_name(void) { return devName; }

int plat_mem_total_mb(void) {
  FILE *f = fopen("/proc/meminfo", "r");
  if (!f) return 1024;
  char line[128];
  long kb = -1;
  while (fgets(line, sizeof line, f)) {
    if (sscanf(line, "MemTotal: %ld kB", &kb) == 1) break;
  }
  fclose(f);
  return kb > 0 ? (int)(kb / 1024) : 1024;
}

void plat_thread_background(int nice) { setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), nice); } /* per thread on Linux: the drawing thread keeps the one core first */

/* sent to the back / brought in front (the host's OnPause / OnResume as SDL's app events, see tpk.c): as on webOS */
int plat_lifecycle(const SDL_Event *e) {
  static int away; int in = 0, out = 0;
  if (e->type == SDL_APP_WILLENTERBACKGROUND || e->type == SDL_APP_DIDENTERBACKGROUND) out = 1;
  else if (e->type == SDL_APP_WILLENTERFOREGROUND || e->type == SDL_APP_DIDENTERFOREGROUND) in = 1;
  if (out) { if (!away) fprintf(stderr, "[life] to the back\n"); away = 1; return -1; }
  if (in && away) { away = 0; fprintf(stderr, "[life] back in front\n"); return 1; }
  return 0;
}

/* the TV's menu language (Settings > General > Language): "fr_FR.UTF8" in vconf, given as "fr-FR" */
const char *plat_ui_locale(void) {
  static char loc[32]; if (loc[0]) return loc;
  char *v = NULL; void *h = dlopen("libvconf.so.0", RTLD_NOW); if (!h) h = dlopen("libvconf.so", RTLD_NOW);
  char *(*get)(const char *) = h ? (char *(*)(const char *))dlsym(h, "vconf_get_str") : NULL;
  if (get) v = get("db/menu_widget/language");
  const char *src = v && *v ? v : getenv("LANG");
  if (src && *src) { snprintf(loc, sizeof loc, "%s", src); loc[strcspn(loc, ".@")] = 0; for (char *c = loc; *c; c++) if (*c == '_') *c = '-'; }
  free(v); if (!loc[0]) snprintf(loc, sizeof loc, "en-US");
  fprintf(stderr, "[start] TV language %s\n", loc); return loc;
}

char *plat_luna_call(const char *uri, const char *payload, int timeoutMs) {
  (void)uri; (void)payload; (void)timeoutMs;
  return NULL;
}

unsigned long plat_luna_subscribe(const char *uri, const char *payload, PlatLunaCb cb, void *ud) {
  (void)uri; (void)payload; (void)cb; (void)ud;
  return 0;
}

unsigned long plat_luna_subscribe_app(const char *uri, const char *payload, PlatLunaCb cb, void *ud) {
  (void)uri; (void)payload; (void)cb; (void)ud;
  return 0;
}

int plat_luna_send_app(const char *uri, const char *payload) {
  (void)uri; (void)payload;
  return 0;
}

void plat_luna_cancel(unsigned long handle) {
  (void)handle;
}

void plat_luna_pump(void) {}

int plat_luna_send(const char *uri, const char *payload) {
  (void)uri; (void)payload;
  return 0;
}

void plat_pointer_visible(int on) {
  (void)on;
}

int plat_panel_lines(void) {
  return 1080;
}

/* Home's editor on Samsung: the whole Customise Home, as on LG (board.c's home_rows_only() stays 0; Settings opens it, so a remote without yellow reaches it too) */
