/* Guest playback is isolated from account sync and normal paired remotes.
   The TV initiates every TLS connection to the requesting LAN peer. A
   separate single-media loopback route feeds the device's native decoder. */
#include "core/guest_cast.h"
#include "core/sbrand.h"
#include "sbcrypto.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#ifndef MSG_NOSIGNAL
#define MSG_NOSIGNAL 0
#endif

enum { LINE = 96, QUEUE = 64, MAX_READERS = 4 };
typedef struct {
  char pin[54], endpoint[128], name[24], localPath[80];
  unsigned session, media;
  int fd, used, approved;
  char line[LINE];
} Transfer;

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct {
  unsigned session, media;
  int on, first, count, readers;
  double expires;
  char events[QUEUE][LINE];
} state;
/* Only accessed by the main thread. No file or preference persistence. */
static Transfer active;
static int listener = -1, localPort;
static struct {
  char peer[INET_ADDRSTRLEN], qr[104];
  double expires;
} pending;
static double nextRequest;

static double uptime_s(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void wipe(void *data, size_t size) {
  volatile unsigned char *p = data;
  while (size--) *p++ = 0;
}

static void to_hex(const unsigned char *buf, int n, char *out) {
  for (int i = 0; i < n; ++i) snprintf(out + i * 2, 3, "%02x", buf[i]);
}

static int valid_hex(const char *s, size_t n) {
  return strspn(s, "0123456789abcdef") == n;
}

static void mac_hex(const char *purpose, const char *binding, char *out) {
  char text[160];
  uint8_t bytes[32];
  snprintf(text, sizeof text, "origins-%s/%s", purpose, binding);
  sbc_hmac_sha256((const uint8_t *)pending.qr + 38, 64, (const uint8_t *)text, strlen(text), bytes);
  to_hex(bytes, 32, out);
  wipe(bytes, sizeof bytes);
}

static void public_pin(const char *hex, char *out) {
  static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  unsigned acc = 0, bits = 0;
  memcpy(out, "sha256//", 8);
  out += 8;
  for (int i = 0; i < 64; i++) {
    acc = (acc << 4) | (unsigned)(hex[i] <= '9' ? hex[i] - '0' : hex[i] - 'a' + 10);
    bits += 4;
    if (bits >= 6) { bits -= 6; *out++ = alphabet[(acc >> bits) & 63]; }
  }
  *out++ = alphabet[(acc << 2) & 63];
  *out++ = '=';
  *out = 0;
}

const char *guest_ticket(void) {
  if (pending.qr[0] && uptime_s() >= pending.expires) wipe(&pending, sizeof pending);
  return pending.qr[0] ? pending.qr : NULL;
}

void guest_stop(void) {
  pthread_mutex_lock(&lock);
  state.session++;
  state.on = state.count = state.first = 0;
  pthread_mutex_unlock(&lock);
  if (listener >= 0) close(listener);
  listener = -1;
  wipe(&pending, sizeof pending);
  wipe(&active, sizeof active);
}

int guest_active(void) {
  pthread_mutex_lock(&lock);
  int on = state.on && uptime_s() < state.expires;
  pthread_mutex_unlock(&lock);
  if (!on && listener >= 0) guest_stop();
  return on;
}

static int cancelled(void *context) {
  Transfer *t = context;
  pthread_mutex_lock(&lock);
  int stop = !state.on || t->session != state.session || uptime_s() >= state.expires ||
             (t->fd >= 0 && t->media != state.media);
  pthread_mutex_unlock(&lock);
  return stop;
}

static int push(Transfer *t) {
  t->line[t->used] = 0;
  t->used = 0;
  if (!strcmp(t->line, "ping")) return 1;
  pthread_mutex_lock(&lock);
  int ok = state.on && t->session == state.session && state.count < QUEUE;
  if (ok) {
    int at = (state.first + state.count++) % QUEUE;
    memcpy(state.events[at], t->line, LINE);
  }
  pthread_mutex_unlock(&lock);
  return ok;
}

static int send_all(int fd, const char *p, size_t n) {
  while (n) {
    ssize_t sent = send(fd, p, n, MSG_NOSIGNAL);
    if (sent < 0 && errno == EINTR) continue;
    if (sent <= 0) return 0;
    p += sent;
    n -= (size_t)sent;
  }
  return 1;
}

/* Only accept the exact local phone relay protocol. No Location, cookie
   or provider headers ever cross into the system media player. */
static size_t headers(char *p, size_t size, size_t nmemb, void *context) {
  Transfer *t = context;
  size_t n = size * nmemb;
  if (cancelled(t) || n > 512 || n < 2) return 0;
  if (!t->approved) {
    if (n < 13 || (memcmp(p, "HTTP/1.1 200 ", 13) && (t->fd < 0 || memcmp(p, "HTTP/1.1 206 ", 13)))) return 0;
    t->approved = 1;
  } else if (n != 2) {
    static const char *const allowed[] = { "Content-Type:", "Content-Length:", "Content-Range:",
                                           "Accept-Ranges:", "Cache-Control:", "Connection:" };
    size_t i = 0;
    for (; i < sizeof allowed / sizeof *allowed; ++i) {
      size_t length = strlen(allowed[i]);
      if (n >= length && !strncasecmp(p, allowed[i], length)) break;
    }
    if (i == sizeof allowed / sizeof *allowed) return n;
  }
  return t->fd < 0 || send_all(t->fd, p, n) ? n : 0;
}

static size_t body(char *p, size_t size, size_t nmemb, void *context) {
  Transfer *t = context;
  size_t n = size * nmemb;
  if (!t->approved || cancelled(t)) return 0;
  if (t->fd >= 0) return send_all(t->fd, p, n) ? n : 0;
  for (size_t i = 0; i < n; i++) {
    if (p[i] == '\n') { if (!push(t)) return 0; }
    else if (p[i] < 32 || p[i] > 126 || t->used >= LINE - 1) return 0;
    else t->line[t->used++] = p[i];
  }
  return n;
}

static void decode_request(Transfer *t) {
  struct timeval limit = { 5, 0 };
  setsockopt(t->fd, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
  setsockopt(t->fd, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
#ifdef SO_NOSIGPIPE
  int one = 1;
  setsockopt(t->fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
  char buf[8192], range[48] = "", url[192];
  size_t used = 0;
  for (;;) {
    if (cancelled(t) || used >= sizeof buf - 1) return;
    ssize_t count = recv(t->fd, buf + used, sizeof buf - used - 1, 0);
    if (count <= 0 || memchr(buf + used, 0, count)) return;
    used += count;
    buf[used] = 0;
    if (strstr(buf, "\r\n\r\n")) break;
  }
  int head = !strncmp(buf, "HEAD ", 5);
  if (!head && strncmp(buf, "GET ", 4)) return;
  char *path = buf + (head ? 5 : 4), *end = strchr(path, ' ');
  if (!end || (strncmp(end, " HTTP/1.1\r\n", 11) && strncmp(end, " HTTP/1.0\r\n", 11))) return;
  *end = 0;
  if (strcmp(path, t->localPath)) return;
  for (char *line = end + 11; ; ) {
    char *next = strstr(line, "\r\n");
    if (!next || next == line) break;
    *next = 0;
    if (!strncasecmp(line, "Range:", 6)) {
      char *value = line + 6;
      value += strspn(value, " \t");
      if (range[0] || strncasecmp(value, "bytes=", 6)) return;
      value += 6;
      size_t len = strlen(value);
      if (len < 2 || len >= sizeof range || strspn(value,"0123456789-") != len ||
          !strchr(value, '-') || strchr(value, '-') != strrchr(value, '-')) return;
      memcpy(range, value, len + 1);
    }
    line = next + 2;
  }
  snprintf(url, sizeof url, "%s/%s", t->endpoint, t->name);
  guest_https(url, t->pin, range, head, headers, body, cancelled, t);
  wipe(url, sizeof url);
}

static void *worker(void *context) {
  Transfer *t = context;
  if (t->fd < 0) {
    char url[160];
    snprintf(url, sizeof url, "%s/events", t->endpoint);
    guest_https(url, t->pin, NULL, 0, headers, body, cancelled, t);
    wipe(url, sizeof url);
    pthread_mutex_lock(&lock);
    if (t->session == state.session) state.on = 0;
    pthread_mutex_unlock(&lock);
  } else {
    decode_request(t);
    close(t->fd);
    pthread_mutex_lock(&lock);
    state.readers--;
    pthread_mutex_unlock(&lock);
  }
  wipe(t, sizeof *t);
  free(t);
  return NULL;
}

static int launch_transfer(int fd) {
  Transfer *t = malloc(sizeof *t);
  if (!t) return 0;
  *t = active;
  t->fd = fd;
  pthread_t thread;
  if (pthread_create(&thread, NULL, worker, t)) { wipe(t, sizeof *t); free(t); return 0; }
  pthread_detach(thread);
  return 1;
}

static int listen_local(void) {
  struct sockaddr_in address = {0};
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  socklen_t size = sizeof address;
  listener = socket(AF_INET, SOCK_STREAM, 0);
  if (listener < 0 || bind(listener, (struct sockaddr *)&address, size) ||
      getsockname(listener, (struct sockaddr *)&address, &size) ||
      fcntl(listener, F_SETFL, O_NONBLOCK) || listen(listener, 4)) return 0;
  localPort = ntohs(address.sin_port);
  return 1;
}

int guest_request(const char *peer, const char *path) {
  struct in_addr addr;
  if (guest_active() || inet_pton(AF_INET, peer, &addr) != 1 || !valid_hex(path, 32)) return 0;
  const char *qr = guest_ticket();
  if (!path[32]) {
    if (qr || uptime_s() < nextRequest) return 0;
    unsigned char secret[32];
    if (!sb_random(secret, sizeof secret)) return 0;
    snprintf(pending.peer, sizeof pending.peer, "%s", peer);
    snprintf(pending.qr, sizeof pending.qr, "OPG1:%s:", path);
    to_hex(secret, 32, pending.qr + 38);
    wipe(secret, sizeof secret);
    nextRequest = uptime_s() + 5;
    pending.expires = uptime_s() + 90;
    return 1;
  }
  if (!qr || strcmp(peer, pending.peer) || path[32] != '/' || memcmp(path, qr + 5, 32)) return 0;
  const char *port = path + 33;
  size_t digits = strspn(port, "0123456789");
  if (!digits || digits > 5 || port[digits] != '/' || port[0] == '0') return 0;
  int number = atoi(port);
  const char *pin = port + digits + 1;
  if (number < 1024 || number > 65535 || !valid_hex(pin, 64) || pin[64] != '/' ||
      !valid_hex(pin + 65, 64) || pin[129]) return 0;
  char binding[110], expected[65], token[65];
  snprintf(binding, sizeof binding, "%.*s", (int)(pin + 64 - path), path);
  mac_hex("pin", binding, expected);
  unsigned mismatch = 0;
  for (int i = 0; i < 64; ++i) mismatch |= (unsigned)(expected[i] ^ pin[65 + i]);
  if (mismatch) return 0;
  mac_hex("media", binding, token);
  guest_stop();
  if (!listen_local()) { wipe(token, sizeof token); guest_stop(); return 0; }
  public_pin(pin, active.pin);
  snprintf(active.endpoint, sizeof active.endpoint, "https://%s:%d/%s", peer, number, token);
  wipe(token, sizeof token);
  pthread_mutex_lock(&lock);
  active.session = ++state.session;
  state.on = 1;
  state.expires = uptime_s() + 21600;
  pthread_mutex_unlock(&lock);
  if (!launch_transfer(-1)) { guest_stop(); return 0; }
  return 1;
}

int guest_media(const char *name, char *url, size_t cap) {
  if (!guest_active() || name[0] != 'v') return 0;
  size_t digits = strspn(name + 1, "0123456789");
  if (!digits || digits > 8) return 0;
  const char *ext = name + digits + 1;
  if (strcmp(ext, ".ts") && strcmp(ext, ".mp4") && strcmp(ext, ".mkv") && strcmp(ext, ".avi")) return 0;
  unsigned char bytes[16];
  char route[33];
  if (!sb_random(bytes, sizeof bytes)) return 0;
  to_hex(bytes, sizeof bytes, route);
  snprintf(active.name, sizeof active.name, "%s", name);
  snprintf(active.localPath, sizeof active.localPath, "/%s/%s", route, name);
  pthread_mutex_lock(&lock);
  active.media = ++state.media;
  pthread_mutex_unlock(&lock);
  int n = snprintf(url, cap, "http://127.0.0.1:%d%s", localPort, active.localPath);
  return n > 0 && (size_t)n < cap;
}

int guest_next(char *event, size_t cap) {
  if (!guest_active()) return 0;
  if (active.name[0]) {
    int fd = accept(listener, NULL, NULL);
    if (fd >= 0) {
      pthread_mutex_lock(&lock);
      int room = state.readers < MAX_READERS;
      if (room) state.readers++;
      pthread_mutex_unlock(&lock);
      if (!room || fcntl(fd, F_SETFL, 0) || !launch_transfer(fd)) {
        close(fd);
        if (room) { pthread_mutex_lock(&lock); state.readers--; pthread_mutex_unlock(&lock); }
      }
    }
  }
  pthread_mutex_lock(&lock);
  int found = state.count > 0;
  if (found) {
    snprintf(event, cap, "%s", state.events[state.first]);
    state.first = (state.first + 1) % QUEUE;
    state.count--;
  }
  pthread_mutex_unlock(&lock);
  return found;
}
