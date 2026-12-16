/* Origins+ diagnostic collection. */
#include "core/crashrep.h"
#include "core/app.h"
#include <stdarg.h>
#define CTX_N 12 /* context topics kept (tv, audio, storage, conv, film, playing...) */
#include "cJSON.h"
#include "core/applog.h"
#include "core/i18n.h"
#include "core/logseal.h"
#include "core/net.h"
#include "core/store.h"
#include "core/update.h"
#include "platform/plat.h"
#include <SDL2/SDL.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <sys/stat.h>
#include <dirent.h>
#include <unistd.h>

#if defined(SB_ANDROIDTV)
#define PLATFORM "androidtv"
#define FORM "tv"
#elif defined(SB_TIZEN)
#define PLATFORM "tizen"
#define FORM "tv"
#elif defined(SB_MAC) /* (before the phones: a phone's Mac preview builds with SB_PHONE and SB_MAC, and is the Mac) */
#define PLATFORM "macos"
#define FORM "desktop"
#elif defined(SB_PHONE) && defined(__APPLE__)
#define PLATFORM "ios"
extern const char *ios_form(void); /* "phone", or "tablet" on an iPad (src/phone/ios/ios_log.m) */
#define FORM ios_form()
#elif defined(SB_PHONE)
#define PLATFORM "android"
#define FORM "phone"
#elif defined(_WIN32)
#define PLATFORM "windows"
#define FORM "desktop"
#else
#define PLATFORM "webos"
#define FORM "tv"
#endif
#if defined(__aarch64__)
#define ARCH "arm64"
#elif defined(__arm__)
#define ARCH "armv7"
#elif defined(__x86_64__)
#define ARCH "x86_64"
#elif defined(__i386__)
#define ARCH "x86"
#else
#define ARCH ""
#endif
const char *crashrep_platform(void) { return PLATFORM; }
const char *crashrep_arch(void) { return ARCH; }
const char *crashrep_form(void) { return FORM; }
/* Classify the most recent session locally. No log excerpts or arbitrary strings
   are accepted by the uploader, including for native and Java exceptions. */
static unsigned fault, site;
static Uint32 startTicks;
static int consent(void) { return !strcmp(store_get("opAutoCrash","false"),"true"); }
int crashrep_available(void) { return 1; }
int crashrep_summaries_built(void) { return 0; }
int crashrep_asking(void) { return 0; }
void crashrep_answer(int c) { (void)c; }
void crashrep_stage(const char *name) { (void)name; }
static unsigned classify(const char *q) {
  if (!strncmp(q,"[crash] freeze",14)) return 1;
  if (!strncmp(q,"[crash] java ",13)) {
    if (strstr(q,"OutOfMemoryError")) return 3;
    if (strstr(q,"NullPointerException")) return 4;
    if (strstr(q,"IllegalStateException")) return 5;
    return 2;
  }
  if (!strncmp(q,"[crash] signal ",15)) {
    switch (atoi(q+15)) {
      case 4: return 6;
      case 6: return 7;
      case 7: return 8;
      case 8: return 9;
      case 11: return 10;
    }
  }
  return 0;
}
void crashrep_snapshot(const char *dataDir,const char *logPath) {
  (void)dataDir;
  FILE *f=fopen(logPath,"rb");
  if (!f) return;
  char row[2048];
  int eligible=0;
  unsigned long pc=0;
  while (fgets(row,sizeof row,f)) {
    if (strstr(row,"[op] new session ")) {
      eligible=0; fault=site=0; pc=0;
      char tag[48]; snprintf(tag,sizeof tag,"[op] new session %s\n",update_current());
      if (strstr(row,tag)) eligible=1;
      continue;
    }
    if (!eligible) continue;
    const char *p=strstr(row,"[crash] ");
    if (!p) continue;
    unsigned k=classify(p);
    if (k) { fault=k; site=0; pc=0; }
    if (!fault) continue;
    if (!strncmp(p,"[crash] version ",16)) {
      const char *q=strstr(p," pc "); if (q) pc=strtoul(q+4,NULL,16);
    }
    if (pc && !strncmp(p,"[crash] map ",12)) {
      unsigned long lo,hi,off; char file[384];
      if (sscanf(p+12,"%lx-%lx r-xp %lx %*s %*s %383s",&lo,&hi,&off,file)!=4 || pc<lo || pc>=hi) continue;
      const char *base=strrchr(file,'/'); base=base ? base+1 : file;
      /* Only the app's own relative instruction offset, never an absolute
         address, stack, arbitrary module name or exception message. */
      if ((!strcmp(base,"libmain.so") || !strcmp(base,"stremioorigin")) &&
          off<0x4000000UL && pc-lo<0x4000000UL) site=(unsigned)(pc-lo+off);
    }
  }
  fclose(f);
}
void crashrep_tick(void) {
  if (!fault || SDL_GetTicks()-startTicks<7000) return;
  unsigned f=fault; fault=0;
  if (consent()) op_report_crash(f,site);
}
void crashrep_film_weight(int w) { (void)w; }
void crashrep_perf_note(const char *n) { (void)n; }
void crashrep_perf_mem(int rss,int avail,int total) { (void)rss; (void)total; op_status(6,avail); }
void crashrep_perf_second(int fps,double t,int film,const char *scr) { (void)t; (void)film; (void)scr; op_status(7,fps); }
void crashrep_film_end(void) {}
int crashrep_film_hiccup(void) { return 0; }
void crashrep_perf_alert(void) {}
static char netNow[48] = "?"; /* (the last told: Share logs' header says it too) */
static struct { char topic[16], text[360]; } ctxT[CTX_N]; static int ctxN; static pthread_mutex_t ctxMu = PTHREAD_MUTEX_INITIALIZER;
void crashrep_ctx(const char *topic, const char *fmt, ...) { char t[360]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap);
  if (!topic || !*topic) return;
  if (!strcmp(topic,"playing") && strcmp(t,"nothing"))
    op_status(8, strcasestr(t,"hevc") || strcasestr(t,"265") ? 2 : strcasestr(t,"av1") ? 3 :
                 strcasestr(t,"264") || strcasestr(t,"avc") ? 1 : strcasestr(t,"vp9") ? 4 : 0);
   pthread_mutex_lock(&ctxMu); int i = 0; while (i < ctxN && strcmp(ctxT[i].topic, topic)) i++;
  if (i == ctxN) { if (ctxN >= CTX_N) { pthread_mutex_unlock(&ctxMu); return; } snprintf(ctxT[i].topic, sizeof ctxT[i].topic, "%s", topic); ctxT[i].text[0] = 0; ctxN++; }
  int same = !strcmp(ctxT[i].text, t); if (!same) snprintf(ctxT[i].text, sizeof ctxT[i].text, "%s", t); pthread_mutex_unlock(&ctxMu);
  if (!same) fprintf(stderr, "[ctx] %s %s\n", topic, t); }
void crashrep_ctx_soft(const char *topic, const char *fmt, ...) { int has = 0; pthread_mutex_lock(&ctxMu); for (int i = 0; i < ctxN; i++) if (!strcmp(ctxT[i].topic, topic)) has = 1; pthread_mutex_unlock(&ctxMu);
  if (has) return; char t[360]; va_list ap; va_start(ap, fmt); vsnprintf(t, sizeof t, fmt, ap); va_end(ap); crashrep_ctx(topic, "%s", t); } /* (only while the topic has no line: a film's own stays) */
__attribute__((weak)) void best_ctx(void) {} /* (core/best.c: the TV's lines; none in a test without it) */
int crashrep_ctx_dump(char *out, size_t cap) { size_t k = 0; if (!cap) return 0; out[0] = 0;
  pthread_mutex_lock(&ctxMu); for (int i = 0; i < ctxN && k + 1 < cap; i++) { int w = snprintf(out + k, cap - k, "%s %s\n", ctxT[i].topic, ctxT[i].text); if (w < 0) break; k += (size_t)w; if (k >= cap) { k = cap - 1; break; } } pthread_mutex_unlock(&ctxMu);
  if (k + 1 < cap) { int w = snprintf(out + k, cap - k, "net %s\n", netNow); if (w > 0) k += (size_t)w; if (k >= cap) k = cap - 1; } return (int)k; }
const char *crashrep_net(void) { return netNow; }
/* the network as the platform tells it ("ethernet, online", "wifi, no internet", "none, ?"): webOS's answer below; a
   platform watching its own (Samsung's net_watch) calls it too. One "[ctx] net" line when it changes */
void crashrep_set_net(const char *now) { if (!now || !*now || !strcmp(now, netNow)) return; op_status(9, strstr(now,"no internet") ? 4 : !strncmp(now,"wifi",4) ? 1 : !strncmp(now,"ethernet",8) ? 2 : !strncmp(now,"mobile",6) ? 3 : 0); snprintf(netNow, sizeof netNow, "%s", now); fprintf(stderr, "[ctx] net %s\n", now); }
static void on_net(const char *payload, void *ud) { (void)ud; static char last[48];
  cJSON *j = cJSON_Parse(payload); if (!j) return;
  const cJSON *w = cJSON_GetObjectItemCaseSensitive(j, "wired"), *f = cJSON_GetObjectItemCaseSensitive(j, "wifi"), *on = cJSON_GetObjectItemCaseSensitive(j, "isInternetConnectionAvailable");
  const cJSON *ws = cJSON_GetObjectItemCaseSensitive(w, "state"), *fs = cJSON_GetObjectItemCaseSensitive(f, "state");
  int wired = cJSON_IsString(ws) && !strcmp(ws->valuestring, "connected"), wifi = cJSON_IsString(fs) && !strcmp(fs->valuestring, "connected");
  char now[48]; snprintf(now, sizeof now, "%s, %s", wired ? "ethernet" : wifi ? "wifi" : "none", cJSON_IsBool(on) ? (cJSON_IsTrue(on) ? "online" : "no internet") : "?");
  crashrep_set_net(now); (void)last; cJSON_Delete(j); }
/* the TV's power state (webOS: Active, Active Standby, Screen Off, Suspend...), one line when it changes. Anything but
   Active: the screen is off or going off, so nothing is watched for a freeze (crashrep_power_on), and a session that
   ends after it ended with the TV (never a kill, a start or a freeze report: light_report) */
static volatile int powerOff;
int crashrep_power_on(void) { return !powerOff; }
void crashrep_power(const char *state) { static char last[32]; /* (one caller per platform: webOS's answer below, Android TV's screen on/off) */
  if (!state || !strcmp(state, last)) return; snprintf(last, sizeof last, "%.31s", state); powerOff = strcmp(last, "Active") != 0; fprintf(stderr, "[life] power: %s\n", last); }
static void on_power(const char *payload, void *ud) { (void)ud; cJSON *j = cJSON_Parse(payload); if (!j) return;
  const cJSON *st = cJSON_GetObjectItemCaseSensitive(j, "state");
  if (cJSON_IsString(st)) crashrep_power(st->valuestring);
  cJSON_Delete(j); }
/* where the sound goes, as the TV tells it (webOS: its sound settings, answering again on a change): one line when it
   changes, "[audio] out: ARC, passthrough yes"; nothing where the platform does not say */
static void on_sound(const char *payload, void *ud) { (void)ud; static char last[96]; cJSON *j = cJSON_Parse(payload); if (!j) return;
  const cJSON *st = cJSON_GetObjectItemCaseSensitive(j, "settings"); if (!st) st = j;
  const cJSON *o = cJSON_GetObjectItemCaseSensitive(st, "soundOutput"), *d = cJSON_GetObjectItemCaseSensitive(st, "digitalSoundOutput");
  if (!cJSON_IsString(d)) d = cJSON_GetObjectItemCaseSensitive(st, "soundOutputDigital"); /* (the name older sets use: a 2018 LG answers only to this one) */
  if (cJSON_IsString(o)) { const char *v = o->valuestring, *nm = !strcmp(v, "tv_speaker") ? "TV speakers" : strstr(v, "arc") ? "ARC/eARC" : strstr(v, "optical") ? "optical" : strstr(v, "bt_") ? "Bluetooth" : strstr(v, "headphone") ? "headphones" : v;
    const char *pt = cJSON_IsString(d) ? (!strcasecmp(d->valuestring, "passThrough") ? "yes" : !strcasecmp(d->valuestring, "pcm") ? "no" : d->valuestring) : "?";
    char now[96]; snprintf(now, sizeof now, "%s, passthrough %s", nm, pt); if (strcmp(now, last)) { snprintf(last, sizeof last, "%s", now); fprintf(stderr, "[audio] out: %s\n", now); }
    crashrep_ctx("audio", "out %s (%s), digital %s, passthrough %s", nm, v, cJSON_IsString(d) ? d->valuestring : "?", pt); }
  cJSON_Delete(j); }
void crashrep_start(void) {
  startTicks = SDL_GetTicks();
  { int has = 0; pthread_mutex_lock(&ctxMu); for (int i = 0; i < ctxN; i++) if (!strcmp(ctxT[i].topic, "audio")) has = 1; pthread_mutex_unlock(&ctxMu);
    if (!has) crashrep_ctx("audio", "out ?, digital ?, passthrough ?"); } /* (always an audio line: the platform's own answer replaces it) */
  best_ctx(); /* (the TV's lines from the start, from what the last probe kept: a summary from the menus has them too) */
  { static int sndOn; if (!sndOn) { sndOn = 1; plat_luna_subscribe("luna://com.webos.settingsservice/getSystemSettings", "{\"category\":\"sound\",\"keys\":[\"soundOutput\",\"digitalSoundOutput\",\"soundOutputDigital\"],\"subscribe\":true}", on_sound, NULL); } }
  { static int pwOn; if (!pwOn) { pwOn = 1; plat_luna_subscribe("luna://com.webos.service.tvpower/power/getPowerState", "{\"subscribe\":true}", on_power, NULL); } }
  { static int netOn; if (!netOn) { netOn = 1; plat_luna_subscribe("luna://com.webos.service.connectionmanager/getStatus", "{\"subscribe\":true}", on_net, NULL); } }
  if (!consent()) fault=0;
  fprintf(stderr,"[op] new session %s\n",update_current());
}
