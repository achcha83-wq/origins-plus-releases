/* stderr becomes a pipe; a thread reads it, passes every byte on to where stderr went before (so the terminal
   and /tmp/<appid>.log read as they always did) and keeps each line scrubbed and time-stamped in applog.log in
   the data folder (400 KB, then the newer half is kept). A crash puts stderr back
   before the crash report is written, so the report reaches the terminal / device log even though this
   thread never sees it. */
#include "core/applog.h"
#include "core/store.h"
#include "core/crashrep.h"
#include "core/logseal.h"
#include "core/net.h"
#include "core/update.h"
#include "core/stremio.h"
#include "core/scrobble.h"
#include "platform/plat.h"
#include "cJSON.h"
#if defined(SB_PHONE) && defined(__ANDROID__)
#include <sys/system_properties.h>
#endif
#include <stdio.h>
#if defined(SB_PHONE) && defined(__APPLE__)
#include <TargetConditionals.h>
#include <mach/mach.h>
#include <os/proc.h>
#endif
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <dlfcn.h>
#include <setjmp.h>
#include <stdint.h>
#if (defined(__arm__) || defined(__aarch64__)) && defined(__linux__)
#include <ucontext.h>
#if defined(__aarch64__) /* 64-bit Android TV boxes: the same registers under their arm64 names */
#define CR_PC(u) (u)->uc_mcontext.pc
#define CR_LR(u) (u)->uc_mcontext.regs[30]
#define CR_SP(u) (u)->uc_mcontext.sp
#else
#define CR_PC(u) (u)->uc_mcontext.arm_pc
#define CR_LR(u) (u)->uc_mcontext.arm_lr
#define CR_SP(u) (u)->uc_mcontext.arm_sp
#endif
#endif
#include <time.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/time.h>
#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif
#include <sys/resource.h>
#ifndef SB_APP_ID
#define SB_APP_ID "tv.stremioorigin.app"
#endif

#define APPLOG_MAX (400 * 1024)
static int teeFd = -1, fileFd = -1, pipeR = -1;
static volatile int exiting, drained, holdFd2; static int pipeW = -1; static ino_t pipeIno; static double reclaimAt; /* pipeW: the pipe stderr is kept on (another library taking stderr for itself, libVLC on Android, is undone: else nothing after it would be kept); holdFd2: crashing or ending, stderr is left where it was put */
/* this build's id: tools/elfstrip.py writes a hash of the linked binary over the dots, so a crash report names the
   exact build its addresses belong to (getlogs.js names them only from that build's symbols) */
__attribute__((used)) static const char buildId[] = "SBBUILDID:................................";
/* the build's id: stamped into the binary after linking where the build does that (the TVs: tools/build.sh); a build
   that does not (the phones: still dots) gives the source's own revision it was made from, SB_GITREV, which names its
   kept debug copy (dist/dbg/<revision>): a crash's addresses can be named either way. Signal-safe (a pointer, no copy) */
const char *applog_build_id(void) {
#ifdef SB_GITREV
  static char rev[16]; if (buildId[10] == '.') { if (!rev[0]) { int n = 0; for (const char *c = SB_GITREV; *c && n < 12 && ((*c >= '0' && *c <= '9') || (*c >= 'a' && *c <= 'f')); c++) rev[n++] = *c; rev[n] = 0; } if (rev[0]) return rev; } /* (its hex alone: "+..." of a build from changes not committed is no id the relay takes) */
#endif
  return buildId + 10; }
static char filePath[1100], crashVer[32] = "?"; /* (the version read before any crash: nothing is read in the handler) */
static long fileSize;

static void write_all(int fd, const char *p, size_t n) { while (n && fd >= 0) { ssize_t w = write(fd, p, n); if (w < 0) { if (errno == EINTR) continue; return; } p += w; n -= (size_t)w; } }
/* 2026-10-25T10:33:00.123Z, as new Date().toISOString() */
static void iso_now(char out[32]) {
  struct timeval tv; gettimeofday(&tv, NULL); time_t t = tv.tv_sec; struct tm tm; gmtime_r(&t, &tm);
  snprintf(out, 32, "%04d-%02d-%02dT%02d:%02d:%02d.%03dZ", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, (int)(tv.tv_usec / 1000));
}
static void rotate(void) {
  FILE *f = fopen(filePath, "rb"); if (!f) return;
  fseek(f, 0, SEEK_END); long n = ftell(f); long from = n - APPLOG_MAX / 2; if (from < 0) from = 0;
  char *b = malloc((size_t)(n - from) + 1); fseek(f, from, SEEK_SET); size_t g = fread(b, 1, (size_t)(n - from), f); fclose(f);
  size_t k = 0; if (from > 0) { while (k < g && b[k] != '\n') k++; if (k < g) k++; } /* from the next whole line */
  char tmp[1200]; snprintf(tmp, sizeof tmp, "%s.tmp", filePath);
  FILE *o = fopen(tmp, "wb"); if (o) { fwrite(b + k, 1, g - k, o); fclose(o); rename(tmp, filePath); }
  free(b);
  close(fileFd); fileFd = open(filePath, O_WRONLY | O_CREAT | O_APPEND, 0600); fileSize = (long)(g - k);
}
/* what the kept log (the one shared) leaves out, the terminal and the TV's own log keeping every line: the frame
   report's block once a minute (it came every 300 frames), the pictures' line every 3 minutes, the memory line every 3
   minutes or when the screen it names changes (a crash report reads the screen from it), and the sound server's warning
   about its folder once a run (it came at every sound) */
static int keep_line(const char *line) {
  static double frameAt = -1e9, imgAt = -1e9, memAt = -1e9; static int frameKeep = 1, xdgSaid; static char memScr[40];
  struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); double now = ts.tv_sec + ts.tv_nsec / 1e9;
  if (!strncmp(line, "[frame] ", 8)) { if (!strncmp(line, "[frame] pictures", 16)) { frameKeep = now - frameAt >= 60; if (frameKeep) frameAt = now; } return frameKeep; }
  if (!strncmp(line, "[img] ", 6)) { if (now - imgAt < 180) return 0; imgAt = now; return 1; }
  if (!strncmp(line, "[mem] ", 6)) { const char *d = NULL; for (const char *q = line; (q = strstr(q, "\xc2\xb7 ")); q++) d = q; char scr[40]; snprintf(scr, sizeof scr, "%s", d ? d + 3 : "");
    if (now - memAt < 180 && !strcmp(scr, memScr)) return 0; memAt = now; snprintf(memScr, sizeof memScr, "%s", scr); return 1; }
  if (strstr(line, "XDG_RUNTIME_DIR")) { if (xdgSaid) return 0; xdgSaid = 1; return 1; }
  return 1; }
static void take_line(const char *line) {
  if (!*line || !keep_line(line)) return;
  char *s = logscrub_line(line), ts[32]; iso_now(ts);
  size_t n = strlen(ts) + 1 + strlen(s) + 1; char *e = malloc(n + 1); snprintf(e, n + 1, "%s %s\n", ts, s); free(s);
  write_all(fileFd, e, n); fileSize += (long)n;
  if (fileSize > APPLOG_MAX) rotate();
  free(e);
}
static void *reader(void *arg) {
  (void)arg; static char buf[8192], line[4096]; size_t ln = 0;
  for (;;) {
    struct pollfd p = { pipeR, POLLIN, 0 }; int r = poll(&p, 1, exiting ? 0 : 250);
    if (r <= 0 && !exiting && !holdFd2 && pipeW >= 0) { struct timeval tv; gettimeofday(&tv, NULL); double now = tv.tv_sec + tv.tv_usec / 1e6; /* once a second: is stderr still the pipe? */
      if (now - reclaimAt > 1) { reclaimAt = now; struct stat a; if (!fstat(2, &a) && a.st_ino != pipeIno) { dup2(pipeW, 2); static int said; if (!said) { said = 1; const char *m = "[log] stderr taken back (another part of the app had taken it for itself)\n"; write_all(pipeW, m, strlen(m)); } } } }
    if (r <= 0) { if (exiting) break; continue; }
    ssize_t n = read(pipeR, buf, sizeof buf);
    if (n == 0) break; if (n < 0) { if (errno == EAGAIN || errno == EINTR) continue; break; }
    write_all(teeFd, buf, (size_t)n);
    for (ssize_t i = 0; i < n; i++) {
      if (buf[i] == '\n' || ln == sizeof line - 1) { line[ln] = 0; take_line(line); ln = 0; if (buf[i] == '\n') continue; }
      line[ln++] = buf[i];
    }
  }
  drained = 1; return NULL;
}
/* the normal end: what is still in the pipe reaches the terminal before the process goes */
static void at_exit(void) {
  if (teeFd < 0) return; holdFd2 = 1; fflush(stderr); dup2(teeFd, 2); exiting = 1;
  for (int i = 0; i < 100 && !drained; i++) usleep(5000);
}
/* ---- crashes: stderr straight to its old place, the pipe's rest after it, then the app's own handler ---- */
static const int SIGS[] = { SIGSEGV, SIGBUS, SIGILL, SIGABRT, SIGFPE, SIGALRM };
static struct sigaction oldAct[sizeof SIGS / sizeof SIGS[0]];
static void drain_now(void) {
  char b[4096]; ssize_t n;
  holdFd2 = 1; dup2(teeFd, 2);
  while ((n = read(pipeR, b, sizeof b)) > 0) write_all(teeFd, b, (size_t)n);
}
char applog_crash_flag[1100]; /* a file to leave behind if the app dies now (the torrent engine sets it while it runs) */
/* a real unwind for the crash record, where the system has one (Android's libunwind, a webOS libgcc): looked up once at
   start, never in the handler; the frames' addresses kept in static memory */
typedef int (*UwTraceFn)(void *ctx, void *arg); static int (*unwindFn)(UwTraceFn, void *); static uintptr_t (*ipFn)(void *);
__attribute__((unused)) static unsigned long uw[32]; __attribute__((unused)) static volatile int nUw, inUnwind;
__attribute__((unused)) static int uw_step(void *ctx, void *arg) { (void)arg; if (nUw >= 32) return 5; /* _URC_END_OF_STACK */ unsigned long ip = (unsigned long)ipFn(ctx); if (ip) uw[nUw++] = ip; return 0; }
static void uw_find(void) { void *h = dlopen(NULL, RTLD_NOW); if (!h) return; *(void **)&unwindFn = dlsym(h, "_Unwind_Backtrace"); *(void **)&ipFn = dlsym(h, "_Unwind_GetIP"); if (!unwindFn || !ipFn) { unwindFn = NULL; ipFn = NULL; } }
/* the record is built in static memory and written with one write(): the log's own thread writes its lines into the
   same file, and a record cut by one of them loses its end (its signature then "unknown") */
static char rb[32768]; static size_t rbn;
static void ra(const char *p, size_t n) { if (rbn + n > sizeof rb) n = sizeof rb - rbn; memcpy(rb + rbn, p, n); rbn += n; }
static void ras(const char *p) { ra(p, strlen(p)); }
static void rflush(void) { if (rbn) write_all(fileFd, rb, rbn); rbn = 0; }
/* /proc/self/maps read a piece at a time, line by line (it is hundreds of KB on Android: never whole in memory) */
typedef struct { unsigned long lo, hi; unsigned char used; } XRange;
#define XR_MAX 4096
static XRange xr[XR_MAX]; static int nx; static unsigned long spLo, spHi, spAt;
static unsigned long hexv(const char **c) { unsigned long v = 0; while (**c && **c != '-' && **c != ' ') { char h = **c; v = v * 16 + (unsigned long)(h <= '9' ? h - '0' : (h | 32) - 'a' + 10); (*c)++; } return v; }
static int own_lib(const char *q, int len) { return memmem(q, (size_t)len, "stremioorigin", 13) || memmem(q, (size_t)len, "libsbengine", 11) || memmem(q, (size_t)len, "libsbdts", 8) || memmem(q, (size_t)len, "libmain", 7); }
static int xIdx;
static void maps_pass1(const char *q, int len) { /* the code ranges (the app's own marked), and the readable range the stack pointer is in */
  const char *c = q; unsigned long lo = hexv(&c); if (*c == '-') c++; unsigned long hi = hexv(&c); if (*c == ' ') c++;
  if (spAt >= lo && spAt < hi && *c == 'r') { spLo = lo; spHi = hi; }
  if (memmem(q, (size_t)len, " r-xp ", 6) && nx < XR_MAX) { xr[nx].lo = lo; xr[nx].hi = hi; xr[nx].used = (unsigned char)own_lib(q, len); nx++; } }
static void maps_pass2(const char *q, int len) { /* the map line of every code range one of the addresses fell in */
  if (!memmem(q, (size_t)len, " r-xp ", 6)) return; int i = xIdx++; if (i >= nx || !xr[i].used) return; xr[i].used = 2; /* (2: written) */
  ras("[crash] map "); ra(q, (size_t)len); ra("\n", 1); }
static void maps_new(const char *q, int len) { if (!memmem(q, (size_t)len, " r-xp ", 6)) return; int i = xIdx++; if (i >= nx || xr[i].used != 1) return; xr[i].used = 2; ras("[crash] map "); ra(q, (size_t)len); ra("\n", 1); } /* (after the unwind: the ones it added) */
static void maps_each(const char *path, void (*fn)(const char *, int)) {
  static char ch[4096], ln[1024]; int ll = 0; int fd = open(path, O_RDONLY); if (fd < 0) return; ssize_t r;
  while ((r = read(fd, ch, sizeof ch)) > 0) for (ssize_t i = 0; i < r; i++) { if (ch[i] == '\n') { fn(ln, ll); ll = 0; } else if (ll < (int)sizeof ln - 1) ln[ll++] = ch[i]; }
  if (ll) fn(ln, ll); close(fd); }
static int in_x(unsigned long v) { int a = 0, z = nx - 1; while (a <= z) { int m = (a + z) / 2; if (v < xr[m].lo) z = m - 1; else if (v >= xr[m].hi) a = m + 1; else return m; } return -1; } /* (the maps are in address order) */
static int code_addr(unsigned long v) {
#if defined(__aarch64__)
  return (v & 3) == 0; /* (arm64: every instruction on 4 bytes) */
#else
  return (v & 1) || (v & 3) == 0; /* (32-bit ARM: a Thumb return address is odd, an ARM one 4-aligned: both) */
#endif
}
int applog_ext_crash; /* set by a platform whose own handler writes the whole crash record (src/phone/ios/ios_crash.m) */
/* the record of a crash or a freeze: head (its first line, "[crash] signal N" or "[crash] freeze main"), the version,
   the address, pc and lr, the code addresses on the stack (within the stack's own mapping) and the map line of every
   library they fall in; written at once. Then, for a crash where the system has one, a real unwind and the maps it
   added, in a second write: a fault inside the unwind still leaves the first part whole. "[crash] end" closes it */
static void write_record(const char *head, siginfo_t *si, void *uc, int unwind) {
  rbn = 0; ras(head);
#if (defined(__arm__) || defined(__aarch64__)) && defined(__linux__)
  { ucontext_t *u = uc; char b[600]; int n = snprintf(b, sizeof b, "[crash] version %s build %.12s addr %p pc %p lr %p\n", crashVer, applog_build_id(), si ? si->si_addr : NULL, (void *)CR_PC(u), (void *)CR_LR(u)); if (n > 0) ra(b, (size_t)n);
    nx = 0; spLo = spHi = 0; spAt = (unsigned long)CR_SP(u); maps_each("/proc/self/maps", maps_pass1);
    { unsigned long pc = (unsigned long)CR_PC(u), lr = (unsigned long)CR_LR(u); int f; if ((f = in_x(pc)) >= 0) xr[f].used = 1; if ((f = in_x(lr)) >= 0) xr[f].used = 1; }
    int k2 = snprintf(b, sizeof b, "[crash] stack"), got = 0;
    if (spHi) { const unsigned long *sp = (const unsigned long *)spAt; for (int w = 0; w < 256 && got < 24 && k2 < (int)sizeof b - 20 && (unsigned long)(sp + w + 1) <= spHi; w++) { unsigned long v = sp[w]; int f = in_x(v); if (f >= 0 && code_addr(v)) { k2 += snprintf(b + k2, sizeof b - (size_t)k2, " %lx", v); if (!xr[f].used) xr[f].used = 1; got++; } } }
    else k2 += snprintf(b + k2, sizeof b - (size_t)k2, " (its pointer is outside a readable mapping)");
    b[k2++] = '\n'; ra(b, (size_t)k2);
#if defined(SB_TPK)
    { extern char __executable_start[], etext[]; int k = snprintf(b, sizeof b, "[crash] map %08lx-%08lx r-xp 00000000 00:00 0 libstremioorigin.so\n", (unsigned long)__executable_start, (unsigned long)etext); if (k > 0) ra(b, (size_t)k); } /* (Samsung 4a173867: our library, laid out by our own loader, has no name in the maps: its own range, named) */
#endif
    xIdx = 0; maps_each("/proc/self/maps", maps_pass2);
    if (!(unwind && unwindFn && ipFn && !inUnwind)) { ras("[crash] end\n"); rflush(); return; }
    rflush(); /* (the stack and maps kept: now the unwind, which can fault in a system library) */
    inUnwind = 1; nUw = 0; unwindFn(uw_step, NULL); inUnwind = 0;
    if (nUw > 1) { int k3 = snprintf(b, sizeof b, "[crash] unwind"); for (int i = 0; i < nUw && k3 < (int)sizeof b - 20; i++) { k3 += snprintf(b + k3, sizeof b - (size_t)k3, " %lx", uw[i]); int f = in_x(uw[i]); if (f >= 0 && !xr[f].used) xr[f].used = 1; }
      b[k3++] = '\n'; ra(b, (size_t)k3); xIdx = 0; maps_each("/proc/self/maps", maps_new); }
    ras("[crash] end\n"); rflush(); return; }
#else
  (void)si; (void)uc; (void)unwind; (void)maps_each; (void)in_x; (void)code_addr; (void)maps_pass1; (void)maps_pass2; (void)maps_new;
  ras("[crash] end\n"); rflush();
#endif
}
/* ---- a freeze: the main loop beats each frame (applog_heartbeat) while in front; a watchdog thread finds 15 one-second
   looks in a row with no beat and signals the main thread, whose handler writes where it is stuck, the same record as
   a crash ("[crash] freeze main" first, never an unwind): the next start reports it as a hang. If it comes back, a line
   says after how long, and the app goes on. A look that came more than 3 s after the one before (the app frozen by
   the system, suspended, stopped) starts the count again ---- */
__attribute__((weak)) int app_breadcrumbs(char *out, size_t cap) { (void)cap; out[0] = 0; return 0; } /* (core/app.c: the last inputs; none in the tests) */
static volatile Uint32 hbAt; static volatile int hbFront, hbHung, hangDone, inHang; static Uint32 hungAt; static pthread_t mainTid; static sigjmp_buf hangJmp;
void applog_heartbeat(int front) { hbAt = SDL_GetTicks(); hbFront = front; if (hbHung && front) { hbHung = 0; fprintf(stderr, "[hang] the main thread came back after %u s\n", (unsigned)((SDL_GetTicks() - hungAt) / 1000)); } }
void (*applog_ext_hang)(void *uc); /* a platform that writes the record itself (iOS: its stack walked from the frame pointers, the map with the build's uuid) */
static void on_hang(int sig, siginfo_t *si, void *uc) { (void)sig; if (fileFd < 0) { hangDone = 1; return; }
  if (applog_ext_crash && applog_ext_hang) { inHang = 1; applog_ext_hang(uc); inHang = 0; hangDone = 1; return; }
  if (!sigsetjmp(hangJmp, 1)) { inHang = 1; write_record("[crash] freeze main\n", si, uc, 0); }
  else { static const char m[] = "[crash] freeze main\n[crash] note: its place could not be read\n[crash] end\n"; write_all(fileFd, m, sizeof m - 1); } /* (a fault while reading it: the app goes on) */
  inHang = 0; hangDone = 1; }
static void *watchdog(void *arg) { (void)arg; Uint32 seen = 0, lastLook = 0; int still = 0;
  for (;;) { sleep(1); Uint32 now = SDL_GetTicks(), at = hbAt; int gap = lastLook && now - lastLook > 3000; lastLook = now;
    if (!at || !hbFront || hbHung || gap || at != seen) { seen = at; still = 0; continue; }
    if (++still < 15) continue;
    still = 0; hbHung = 1; hungAt = at; hangDone = 0; fprintf(stderr, "[hang] no frame for %u s while in front: where the main thread is, written\n", (unsigned)((now - at) / 1000));
    pthread_kill(mainTid, SIGUSR2);
    for (int i = 0; i < 30 && !hangDone; i++) usleep(100000); /* (its record written first: the inputs after it, never inside it) */
    { static char cr[3200]; if (app_breadcrumbs(cr, sizeof cr) > 0) fputs(cr, stderr); } } /* (the inputs before it: the main thread is stuck, the ring holds still) */
  return NULL; }
/* the system asked the app to end (the TV going off, the launcher closing it): an orderly end, said in the kept log
   as an exit, so the next start never takes it for a kill */
static void on_term(int sig) { if (fileFd >= 0) { char m[64] = "[exit] ended by the system (signal "; size_t k = strlen(m); if (sig >= 10) m[k++] = (char)('0' + sig / 10); m[k++] = (char)('0' + sig % 10); m[k++] = ')'; m[k++] = '\n'; write_all(fileFd, m, k); }
  signal(sig, SIG_DFL); raise(sig); }
static void on_signal(int sig, siginfo_t *si, void *uc) {
  if (inHang && pthread_equal(pthread_self(), mainTid)) siglongjmp(hangJmp, 1); /* (a fault while a freeze's record was read: back to it, the app goes on) */
  { static volatile int inSig; static pthread_t owner; /* a fault while writing the record: the default end, never a loop; another thread's crash at the same moment waits for this record */
    if (__sync_lock_test_and_set(&inSig, 1)) { if (!pthread_equal(owner, pthread_self())) { struct timespec ts = { 0, 10000000 }; for (int i = 0; i < 300; i++) nanosleep(&ts, NULL); } signal(sig, SIG_DFL); raise(sig); return; }
    owner = pthread_self(); }
  drain_now();
  if (applog_crash_flag[0]) { int cf = open(applog_crash_flag, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (cf >= 0) close(cf); } /* (signal-safe: open and close only) */
  if (fileFd >= 0 && !applog_ext_crash) { /* a mark in the kept log: the next share shows that the app died here (a platform that writes the whole record itself, iOS: left to it, one writer, never interleaved) */
    char m[64] = "[crash] signal "; size_t k = strlen(m); char d[8]; int nd = 0, v = sig; do { d[nd++] = (char)('0' + v % 10); v /= 10; } while (v && nd < 8);
    while (nd) m[k++] = d[--nd]; m[k++] = '\n'; m[k] = 0;
    write_record(m, si, uc, 1);
  }
  for (size_t i = 0; i < sizeof SIGS / sizeof SIGS[0]; i++) if (SIGS[i] == sig) {
    struct sigaction *o = &oldAct[i];
    if (o->sa_flags & SA_SIGINFO) { if (o->sa_sigaction) o->sa_sigaction(sig, si, uc); }
    else if (o->sa_handler != SIG_DFL && o->sa_handler != SIG_IGN) o->sa_handler(sig);
    signal(sig, SIG_DFL); raise(sig); /* the app's handler came back (or there was none): the default end */
  }
}
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define SB_ASAN_ON 1
#endif
#endif
#if defined(__SANITIZE_ADDRESS__) || defined(SB_ASAN_ON)
void __sanitizer_set_death_callback(void (*cb)(void));
static void on_asan_death(void) { drain_now(); } /* its report went into the pipe: hand it on before the exit */
#endif

#if defined(__ANDROID__)
/* (the phone's own freeze watch, applog_beat, gave way to the one watchdog above, applog_heartbeat: SHARE 42) */
volatile unsigned applog_beat; volatile int applog_away; /* (still set by main.c: nothing reads them now) */
/* what the Java side left for the log while nothing native ran: an uncaught Java exception (java_crash.txt) and why
   Android ended the app's earlier runs (exit_info.txt, Android 11 on: not responding, out of memory, a crash, with
   Android's own report for a freeze); folded in once, at the start */
static void fold_in(const char *dataDir, const char *name) {
  char pth[1200]; snprintf(pth, sizeof pth, "%s/%s", dataDir, name); FILE *f = fopen(pth, "rb"); if (!f) return;
  char ln[1024]; int n = 0; while (fgets(ln, sizeof ln, f) && n < 400) { size_t l = strlen(ln); while (l && (ln[l - 1] == '\n' || ln[l - 1] == '\r')) ln[--l] = 0; if (l) { fprintf(stderr, "%s\n", ln); n++; } }
  fclose(f); unlink(pth);
}
/* the last session's own end, put in its log before the crash reports look at it (crashrep_snapshot): its uncaught
   Java exception as written (java_crash.txt, "[crash] java <class>: ..."), or, when Android ended it for not
   responding (the newest exit_info.txt entry: an ANR), a freeze record naming the side that stood still (the last
   "[freeze]" note: the app's loop, or the Android side) with Android's own stack of its main thread */
static void raw_line(const char *s) { size_t n = strlen(s); if (fileFd >= 0 && n) { write_all(fileFd, s, n); fileSize += (long)n; } }
static void end_records(const char *dataDir) {
  if (fileFd < 0) return; char pth[1200]; int wrote = 0;
  snprintf(pth, sizeof pth, "%s/java_crash.txt", dataDir); FILE *f = fopen(pth, "rb");
  if (f) { char ln[1100]; int n = 0; while (fgets(ln, sizeof ln, f) && n < 200) { size_t l = strlen(ln); if (!l) continue; if (ln[l - 1] != '\n' && l + 1 < sizeof ln) { ln[l] = '\n'; ln[l + 1] = 0; } raw_line(ln); n++; }
    fclose(f); unlink(pth); wrote = n > 0; }
  if (wrote) return;
  snprintf(pth, sizeof pth, "%s/exit_info.txt", dataDir); long n = 0; f = fopen(pth, "rb"); if (!f) return;
  char *t = malloc(65537); if (!t) { fclose(f); return; } n = (long)fread(t, 1, 65536, f); fclose(f); t[n] = 0;
  const char *e = NULL; for (const char *q = t; (q = strstr(q, ": ended by ")); q++) e = q; /* (the newest entry: the last session's) */
  if (!e || strncmp(e, ": ended by not responding", 25)) { free(t); return; }
  const char *side = "unknown"; { int fd = open(filePath, O_RDONLY); if (fd >= 0) { static char g[16385]; off_t z = lseek(fd, 0, SEEK_END), from = z > 16384 ? z - 16384 : 0; lseek(fd, from, SEEK_SET); ssize_t r = read(fd, g, 16384); close(fd);
      if (r > 0) { g[r] = 0; const char *ss = g; for (const char *q = g; (q = strstr(q, "[start] ")); q++) ss = q; /* (the ended session's own notes only: an older session's freeze is not this one's) */
        const char *a = NULL, *b = NULL; for (const char *q = ss; (q = strstr(q, "[freeze] java: the Android side")); q++) a = q; for (const char *q = ss; (q = strstr(q, "[hang] no frame")); q++) b = q;
        side = a && (!b || a > b) ? "android" : b ? "app" : "unknown"; } } }
  char l[400]; snprintf(l, sizeof l, "[crash] freeze anr_%s: Android ended the app for not responding\n", side); raw_line(l);
  const char *s = strchr(e, '\n'); int k = 0;
  while (s && s[1] && k < 60) { s++; const char *nl = strchr(s, '\n'); size_t len = nl ? (size_t)(nl - s) : strlen(s); if (strncmp(s, "[exit-info] ", 12) || memmem(s, len, ": ended by ", 11)) break;
    snprintf(l, sizeof l, "[crash] trace %.*s\n", (int)(len - 12 < 380 ? len - 12 : 380), s + 12); raw_line(l); k++; s = nl; }
  raw_line("[crash] end\n"); free(t);
}
#endif
/* a line straight into the log, past whatever stderr is now: another library can hold stderr for a moment (libVLC on
   Android, as it opens a film), and a line written then went to that library alone. One write of the whole line (under
   the pipe's atomic size): it never mixes with another (phone-android 2baa3857) */
void applog_line(const char *s) {
  if (!s || !*s) return; char b[4000]; size_t n = strlen(s); if (n > sizeof b - 2) n = sizeof b - 2; memcpy(b, s, n); b[n++] = '\n';
  if (pipeW >= 0 && !exiting) { ssize_t w = write(pipeW, b, n); (void)w; } else fprintf(stderr, "%.*s", (int)n, b); }
void applog_start(const char *dataDir) {
  uw_find(); /* (the unwinder looked up now: never in a signal handler) */
  static int wdOn; if (!wdOn) { wdOn = 1; mainTid = pthread_self(); struct sigaction ha; memset(&ha, 0, sizeof ha); ha.sa_sigaction = on_hang; ha.sa_flags = SA_SIGINFO | SA_RESTART; sigemptyset(&ha.sa_mask); sigaction(SIGUSR2, &ha, NULL);
    pthread_t wt; if (!pthread_create(&wt, NULL, watchdog, NULL)) pthread_detach(wt); /* (the freeze watchdog, one: quiet until the main loop beats) */
    static char alt[65536]; stack_t ss; memset(&ss, 0, sizeof ss); ss.ss_sp = alt; ss.ss_size = sizeof alt; sigaltstack(&ss, NULL); } /* (the main thread's crash handler on a stack of its own: a stack overflow still leaves its record; Android's threads have theirs) */
  if (teeFd >= 0) return;
  snprintf(crashVer, sizeof crashVer, "%s", update_current());
  snprintf(filePath, sizeof filePath, "%s/applog.log", dataDir);
  fileFd = open(filePath, O_WRONLY | O_CREAT | O_APPEND, 0600);
  if (fileFd < 0 && (errno == EACCES || errno == EPERM)) { unlink(filePath); fileFd = open(filePath, O_WRONLY | O_CREAT | O_APPEND, 0600); } /* left by another user (a development run as root): a new one, or nothing would be kept, a crash's mark included */
  if (fileFd >= 0) { struct stat st; if (!fstat(fileFd, &st)) fileSize = (long)st.st_size; if (fileSize > APPLOG_MAX) rotate(); }
  if (fileFd >= 0 && fileSize > 0) { int rf = open(filePath, O_RDONLY); char last = '\n'; if (rf >= 0) { if (lseek(rf, -1, SEEK_END) >= 0 && read(rf, &last, 1) != 1) last = '\n'; close(rf); }
    if (last != '\n') { write_all(fileFd, "\n", 1); fileSize++; } } /* the last session ended inside a line (ended by the system): its start is not glued onto it */
  int unclean = 0; /* did the last session end with its own exit line? (the TV ends an app for memory without a word to it) */
  { int fd = open(filePath, O_RDONLY); if (fd >= 0) { static char t[16385]; off_t n = lseek(fd, 0, SEEK_END), from = n > 16384 ? n - 16384 : 0; lseek(fd, from, SEEK_SET); ssize_t g = read(fd, t, 16384); close(fd);
      if (g > 0) { t[g] = 0; for (ssize_t i = 0; i < g; i++) if (!t[i]) t[i] = '\n'; /* (zeros a power cut left: line ends, the rest still read) */ char *st = NULL; for (char *q = t; (q = strstr(q, "[start] ")); q++) st = q; if (st && !strstr(st, "[exit]") && !strstr(st, "[crash]")) unclean = 1; } } }
  int p[2]; fflush(stderr);
  if (pipe(p)) return;
  teeFd = dup(2); if (teeFd < 0) { close(p[0]); close(p[1]); return; }
  fcntl(teeFd, F_SETFD, FD_CLOEXEC); fcntl(p[0], F_SETFD, FD_CLOEXEC); if (fileFd >= 0) fcntl(fileFd, F_SETFD, FD_CLOEXEC);
  fcntl(p[0], F_SETFL, fcntl(p[0], F_GETFL) | O_NONBLOCK);
#ifdef F_SETPIPE_SZ
  fcntl(p[1], F_SETPIPE_SZ, 1 << 20); /* room for bursts while the thread writes the file: the main thread must never wait on a log line */
#endif
  pipeR = p[0]; dup2(p[1], 2); pipeW = dup(p[1]); if (pipeW >= 0) { struct stat ps; fcntl(pipeW, F_SETFD, FD_CLOEXEC); if (!fstat(pipeW, &ps)) pipeIno = ps.st_ino; else { close(pipeW); pipeW = -1; } } close(p[1]);
  setvbuf(stderr, NULL, _IOLBF, 0);
  pthread_t t; if (pthread_create(&t, NULL, reader, NULL)) { dup2(teeFd, 2); return; } pthread_detach(t);
  { static const int TS[] = { SIGTERM, SIGHUP }; for (size_t i = 0; i < 2; i++) { struct sigaction o; sigaction(TS[i], NULL, &o); if (!(o.sa_flags & SA_SIGINFO) && o.sa_handler == SIG_DFL) signal(TS[i], on_term); } } /* (only where nobody else listens for them) */
  for (size_t i = 0; i < sizeof SIGS / sizeof SIGS[0]; i++) {
    struct sigaction o; sigaction(SIGS[i], NULL, &o); oldAct[i] = o;
    if (SIGS[i] == SIGALRM && !(o.sa_flags & SA_SIGINFO) && (o.sa_handler == SIG_DFL || o.sa_handler == SIG_IGN)) continue; /* nobody listens for it */
    struct sigaction a; memset(&a, 0, sizeof a); a.sa_sigaction = on_signal; a.sa_flags = SA_SIGINFO | SA_ONSTACK; sigemptyset(&a.sa_mask); sigaction(SIGS[i], &a, NULL);
  }
#if defined(__SANITIZE_ADDRESS__) || defined(SB_ASAN_ON)
  __sanitizer_set_death_callback(on_asan_death);
#endif
  atexit(at_exit);
#if defined(__ANDROID__)
  end_records(dataDir); /* (a Java crash or Android's "not responding": in the last session's log, before it is read for a report) */
#endif
  { extern void crashrep_snapshot(const char *, const char *); crashrep_snapshot(dataDir, filePath); } /* (a crash in the last session copied aside before this one writes) */
#if defined(__ANDROID__)
  if (unclean) fprintf(stderr, "[start] the last session ended without its exit line: Android ended it (in the back, memory) or it stopped answering ([exit-info] below says which, Android 11 on)\n");
  fold_in(dataDir, "java_crash.txt"); fold_in(dataDir, "exit_info.txt");
#elif defined(SB_PHONE) && defined(__APPLE__)
  if (unclean) fprintf(stderr, "[start] the last session ended without its exit line or a crash record: iOS ended it (in the back, or for memory) or it stopped answering\n");
#else
  if (unclean) fprintf(stderr, "[start] the last session ended without its exit line: the TV ended it (memory) or it stopped answering (its last [mem] lines above say how big it was)\n");
#endif
}

__attribute__((weak)) const char *plat_log_header(void) { return ""; }
/* Only this fixed numeric schema can leave the device. Keep the rotating device log,
   user text, request addresses, accounts and all server responses out of the encoder. */
#include "sbcrypto.h"
static const char reportKey[] = "BCJ+dsSDzgkpNrLsNgAjnniR1cIClgckVhx6NavCvwPDRhp+N6uJSdPFEtKP47H5pvezLoaqroIzZRzjUXQr3kk=";
static const char reportEndpoint[] = "https://origins-plus-support.ach-cha83.workers.dev/v1/report";
enum { R_VERSION, R_PLATFORM, R_REASON, R_SCREEN, R_AUTO, R_NETWORK, R_MEMORY,
       R_LIVE, R_GUIDE, R_ACCOUNT, R_FORMAT, R_TRIES, R_FAULT, R_SITE, R_FPS, R_CODEC, R_COUNT };
typedef struct { unsigned v[R_COUNT]; LiveIncident incident; } Snapshot;
static Snapshot current;
static pthread_mutex_t reportLock = PTHREAD_MUTEX_INITIALIZER;
static int sending, state, background;
static char result[16];
static unsigned reason, screen;
static const char *const reasons[] = {"other","crash","play","slow","subs","picture","live","cast","menus","guide","freeze",NULL};
static const char *const screens[] = {"other","home","discover","library","detail","search","settings","player","live",NULL};
static unsigned choice(const char *const *list, const char *value) {
  for (int i=0; value && list[i]; i++) if (!strcmp(value,list[i])) return i;
  return 0;
}
static unsigned status_group(int s) {
  if (s>=200 && s<300) return 1;
  if (s==401 || s==403 || s==404 || s==408 || s==429) return (unsigned)s;
  return s>=500 ? 500 : s>=400 ? 400 : 2;
}
static LiveTrace trace;
static const char *const liveEvents[] = {
  "None", "HTTP refusal", "Network timeout", "DNS failure", "Connection failed",
  "TLS failure", "Transfer interrupted", "Stream ended upstream", "Playback stalled",
  "Player reached end", "Player error", "Player reopened stream"
};

/* Snapshot under reportLock, log outside it. These fields are bounded codes
   and relative seconds only, never the stream, channel or local proxy ID. */
static void log_incident(LiveIncident d) {
  if (!d.cause) return;
  char text[172];
  snprintf(text,sizeof text,"[live] %s at %us http=%u net=%u change=%u player=%u retries=%u resumed=%u",
    liveEvents[d.cause],d.seconds,d.http,d.network,d.change,d.player,d.retries,d.resumed);
  applog_line(text);
}
void op_live_begin(unsigned source, int format) {
  pthread_mutex_lock(&reportLock);
  ld_begin(&trace,source,format,SDL_GetTicks());
  if (source) {
    current.v[R_FORMAT] = format;
    current.v[R_LIVE] = current.v[R_TRIES] = 0;
  }
  pthread_mutex_unlock(&reportLock);
}
void op_live_forget(void) {
  pthread_mutex_lock(&reportLock);
  ld_begin(&trace,0,0,SDL_GetTicks());
  trace.last = (LiveIncident){0};
  trace.incidentGeneration = trace.incidentSource = 0;
  current.v[R_LIVE] = current.v[R_TRIES] = current.v[R_FORMAT] = 0;
  pthread_mutex_unlock(&reportLock);
}
unsigned op_live_request(unsigned source, int retry) {
  pthread_mutex_lock(&reportLock);
  LiveIncident d = {0};
  if (retry && source && trace.source == source && trace.format == 2 && trace.playing &&
      trace.connected && (!ld_current(&trace,trace.incidentGeneration) || trace.last.resumed) &&
      ld_event(&trace,trace.generation,LD_REOPEN,trace.http,SDL_GetTicks())) d = trace.last;
  unsigned generation = ld_request(&trace,source,retry);
  if (generation && retry && trace.incidentGeneration == generation && !trace.last.resumed) {
    d = trace.last;
    current.v[R_TRIES] = d.retries;
  }
  pthread_mutex_unlock(&reportLock);
  log_incident(d);
  return generation;
}
int op_live_current(unsigned generation) {
  pthread_mutex_lock(&reportLock);
  int active = ld_current(&trace,generation);
  pthread_mutex_unlock(&reportLock);
  return active;
}
int op_live_retry(unsigned generation) {
  LiveIncident d = {0};
  pthread_mutex_lock(&reportLock);
  int active = ld_current(&trace,generation);
  if (active) {
    ld_request(&trace,trace.source,1);
    d = trace.last;
    current.v[R_TRIES] = d.retries;
  }
  pthread_mutex_unlock(&reportLock);
  log_incident(d);
  return active;
}
static unsigned live_http(int status) {
  return status < 200 || (status >= 300 && status < 400) ? 0 : status_group(status);
}
void op_live_response(unsigned generation, int status) {
  LiveIncident d = {0};
  pthread_mutex_lock(&reportLock);
  if (ld_current(&trace,generation)) {
    current.v[R_LIVE] = trace.http = live_http(status);
    if (trace.http == 1) ld_connected(&trace,generation);
    if (status >= 400 && ld_event(&trace,generation,LD_HTTP,trace.http,SDL_GetTicks()))
      d = trace.last;
  }
  pthread_mutex_unlock(&reportLock);
  log_incident(d);
}
void op_live_event(unsigned generation, LiveEvent event, int status) {
  LiveIncident d = {0};
  pthread_mutex_lock(&reportLock);
  if (ld_current(&trace,generation)) {
    current.v[R_LIVE] = event == LD_EOF ? live_http(status) : 2;
    if (ld_event(&trace,generation,event,live_http(status),SDL_GetTicks())) d = trace.last;
  }
  pthread_mutex_unlock(&reportLock);
  log_incident(d);
}
void op_live_player(VidState state, int64_t position) {
  LiveIncident d = {0};
  pthread_mutex_lock(&reportLock);
  if (ld_player(&trace,state,position,SDL_GetTicks())) d = trace.last;
  pthread_mutex_unlock(&reportLock);
  log_incident(d);
}
int op_live_summary(char *out, size_t cap) {
  pthread_mutex_lock(&reportLock);
  LiveIncident d = ld_recent(&trace,SDL_GetTicks()) ? trace.last : (LiveIncident){0};
  pthread_mutex_unlock(&reportLock);
  if (!d.cause) return 0;
  char response[28] = "";
  if (d.http >= 400) {
    if (d.http == 400 || d.http == 500) snprintf(response,sizeof response," %uxx",d.http/100);
    else snprintf(response,sizeof response," %u",d.http);
  }
  const char *network = d.network == 4 || d.change == 2 ? "Android reported offline" :
    d.change ? "Network changed" : "No network change recorded";
  snprintf(out,cap,"%s%s at %u:%02u · %s · %u%s %s%s",liveEvents[d.cause],response,
    d.seconds/60,d.seconds%60,network,d.retries,d.retries == 3 ? "+" : "",
    d.retries == 1 ? "retry" : "retries",d.resumed ? " · Clock resumed" : "");
  return 1;
}

void op_status(int feature, int status) {
  pthread_mutex_lock(&reportLock);
  switch (feature) {
    case 1: current.v[R_ACCOUNT]=status_group(status); break;
    case 2: current.v[R_GUIDE]=status<0 ? 3 : status_group(status); break;
    case 3: current.v[R_LIVE]=status_group(status); break;
    case 4: current.v[R_FORMAT]=status ? 1 : 2; current.v[R_LIVE]=current.v[R_TRIES]=0; break;
    case 5: if (current.v[R_TRIES]<3) current.v[R_TRIES]++; break;
    case 6: current.v[R_MEMORY]=status<=0 ? 0 : status<100 ? 1 : status<300 ? 2 : status<700 ? 3 : 4; break;
    case 7: current.v[R_FPS]=status<=0 ? 0 : status<20 ? 1 : status<35 ? 2 : status<50 ? 3 : 4; break;
    case 8: current.v[R_CODEC]=status>=1 && status<=4 ? status : 0; break;
    case 9: current.v[R_NETWORK]=status>=1 && status<=4 ? status : 0;
            ld_network(&trace,current.v[R_NETWORK],SDL_GetTicks()); break;
    case 10: current.v[R_ACCOUNT]=3; break;
  }
  pthread_mutex_unlock(&reportLock);
}
static unsigned version_number(void) {
  unsigned a,b,c; char extra;
  if (sscanf(update_current(),"%2u.%2u.%2u%c",&a,&b,&c,&extra)!=3 || a>99 || b>99 || c>99) return 0;
  return a*10000+b*100+c;
}
static unsigned platform_id(void) {
#if defined(SB_ANDROIDTV)
  return 2;
#elif defined(SB_PHONE)
  return 3;
#else
  return 1;
#endif
}
static void set_result(int success,const char *s) {
  pthread_mutex_lock(&reportLock);
  if (!background) {
    state=success ? 1 : -1;
    snprintf(result,sizeof result,"%s",s);
  }
  sending=0;
  pthread_mutex_unlock(&reportLock);
}
static int encode_report(const Snapshot *snap,char out[720],char code[9]) {
  if (!logseal_code(code) || !logseal_code(code+4)) return 0;
  unsigned char pub[65], hash[32];
  if (logseal_unb64(reportKey,pub,sizeof pub)!=65) return 0;
  const unsigned *v=snap->v;
  char text[256]="[1", group[90];
  size_t n=2;
  for (int i=0;i<R_COUNT;i++) {
    int w=snprintf(text+n,sizeof text-n,",%u",v[i]);
    if (w<0 || (size_t)w>=sizeof text-n-1) return 0;
    n+=w;
  }
  const LiveIncident *d=&snap->incident;
  if (d->cause) {
    text[1]='2';
    int w=snprintf(text+n,sizeof text-n,",%u,%u,%u,%u,%u",d->cause,d->seconds,d->change,d->resumed,d->player);
    if (w<0 || (size_t)w>=sizeof text-n-1) return 0;
    n+=w;
  }
  text[n++]=']'; text[n]=0;
  int len=snprintf(group,sizeof group,"op1/%u/%u/%u/%u/%u",v[R_VERSION],v[R_PLATFORM],v[R_REASON],v[R_FAULT],v[R_SITE]);
  sbc_sha256((const unsigned char*)group,len,hash);
  char *sealed=logseal_seal(code,pub,text,n);
  if (!sealed) return 0;
  int written=snprintf(out,720,"{\"code\":\"%s\",\"cluster\":\"%02x%02x%02x%02x%02x%02x%02x%02x\",\"sealed\":\"%s\"}",
    code,hash[0],hash[1],hash[2],hash[3],hash[4],hash[5],hash[6],hash[7],sealed);
  free(sealed);
  return written>0 && written<720;
}
static void *deliver(void *data) {
  Snapshot s=*(Snapshot *)data;
  free(data);
  char code[9], body[720], shown[16];
  const char *const headers[]={"Content-Type: application/json","User-Agent: OriginsPlus-Diagnostics/1",NULL};
  if (!s.v[R_VERSION] || !encode_report(&s,body,code)) { set_result(0,"seal"); return NULL; }
  int status=net_post_sync(reportEndpoint,headers,body,strlen(body),12000);
  if (status!=201) { set_result(0,status==429 ? "full" : status ? "unavailable" : "net"); return NULL; }
  snprintf(shown,sizeof shown,"OP-%.4s-%.4s",code,code+4);
  set_result(1,shown);
  return NULL;
}
static int begin_report(int automatic,unsigned fault,unsigned site) {
  pthread_mutex_lock(&reportLock);
  if (sending) { pthread_mutex_unlock(&reportLock); return 0; }
  Snapshot *snap=calloc(1,sizeof *snap);
  if (!snap) { if (!automatic) { state=-1; result[0]=0; } pthread_mutex_unlock(&reportLock); return 0; }
  sending=1; background=automatic;
  if (!automatic) { state=0; result[0]=0; }
  if (!automatic) *snap=current;
  snap->v[R_PLATFORM]=platform_id();
  snap->v[R_VERSION]=version_number();
  snap->v[R_REASON]=automatic ? (fault==1 ? 10 : 1) : reason;
  snap->v[R_SCREEN]=automatic ? 0 : screen;
  snap->v[R_AUTO]=automatic!=0;
  snap->v[R_FAULT]=fault;
  snap->v[R_SITE]=site;
  /* Only an explicit Live TV report can carry the incident. All automatic
     reports and other problem categories keep the original wire format. */
  if (!automatic && reason == 6 && ld_recent(&trace,SDL_GetTicks())) {
    snap->incident = trace.last;
    snap->v[R_NETWORK] = trace.last.network;
    snap->v[R_LIVE] = trace.last.http;
    snap->v[R_FORMAT] = trace.last.format;
    snap->v[R_TRIES] = trace.last.retries;
  }
  pthread_mutex_unlock(&reportLock);
  pthread_t worker;
  if (pthread_create(&worker,NULL,deliver,snap)) { free(snap); set_result(0,"unavailable"); return 0; }
  pthread_detach(worker);
  return 1;
}
int op_report_crash(unsigned fault,unsigned site) { return fault>=1 && fault<=10 && site<0x8000000u && begin_report(1,fault,site); }
void applog_share_about(const char *why,const char *where) { reason=choice(reasons,why); screen=choice(screens,where); }
int applog_share_start(void) { return begin_report(0,0,0); }
int applog_share_state(char *out,size_t cap) {
  pthread_mutex_lock(&reportLock);
  if (out && cap) snprintf(out,cap,"%s",result);
  int st=state;
  pthread_mutex_unlock(&reportLock);
  return st;
}
