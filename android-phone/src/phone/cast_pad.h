/* Android guest TV pointer. Start only on a touchpad request. The TV must
   approve its remote connection independently. Discard all returned keys.
   Only relative motion and a single click can reach this socket. */
#ifndef ORIGINS_CAST_PAD_H
#define ORIGINS_CAST_PAD_H

enum { PAD_OFF, PAD_ASKING, PAD_ACTIVE, PAD_FAILED };
typedef struct { unsigned generation; int kind; char ip[48]; } PadRequest;
static struct {
  pthread_mutex_t lock;
  unsigned generation;
  int state, dx, dy, clicks;
} touchpad = { .lock = PTHREAD_MUTEX_INITIALIZER };

static void pad_disconnect(void) {
  pthread_mutex_lock(&touchpad.lock);
  ++touchpad.generation;
  touchpad.state = PAD_OFF;
  touchpad.dx = touchpad.dy = touchpad.clicks = 0;
  pthread_mutex_unlock(&touchpad.lock);
}

static int pad_state(void) {
  pthread_mutex_lock(&touchpad.lock);
  int state = touchpad.state;
  pthread_mutex_unlock(&touchpad.lock);
  return state;
}

static int pad_current(const PadRequest *request, int next) {
  pthread_mutex_lock(&touchpad.lock);
  int ok = request->generation == touchpad.generation;
  if (ok && next) touchpad.state = next;
  pthread_mutex_unlock(&touchpad.lock);
  return ok;
}

static int pad_path(const char *ip, const char *path) {
  char target[96];
  for (int tls = 0; tls <= 1; ++tls) {
    snprintf(target, sizeof target, "%s://%s:%d/", tls ? "wss" : "ws", ip, tls ? 3001 : 3000);
    if (!strncmp(path, target, strlen(target)) && strlen(path) < 1024 && !strpbrk(path, " \r\n\t\\#")) return 1;
  }
  return 0;
}

static CURL *pad_socket(const PadRequest *request, CURL **registration) {
  char msg[8192];
  int samsung = request->kind == K_SAMSUNG;
  CURL *c;
  if (samsung) {
    char url[200];
    snprintf(url, sizeof url, "wss://%s:8002/api/v2/channels/samsung.remote.control?name=T3JpZ2lucys=", request->ip);
    c = ws_open(url, 3500);
  } else c = lg_open(request->ip, 2000);
  if (!c) return NULL;
  *registration = c;
  if (!pad_current(request, 0)) return NULL;
  if (!samsung && !ws_text(c, "{\"id\":\"pad\",\"type\":\"register\",\"payload\":{\"pairingType\":\"PROMPT\","
        "\"manifest\":{\"manifestVersion\":1,\"appVersion\":\"1.0\",\"permissions\":[\"CONTROL_MOUSE_AND_KEYBOARD\",\"CONTROL_INPUT_TEXT\"]}}}")) return NULL;
  double end = now_s() + 40;
  int registered = 0;
  while (pad_current(request, 0) && now_s() < end) {
    int dead;
    char *frame = ws_next(c, 180, msg, sizeof msg, &dead);
    if (dead) return NULL;
    if (!frame) continue;
    cJSON *j = cJSON_Parse(frame);
    if (!j) continue;
    const char *event = js_str(j, samsung ? "event" : "type", "");
    int denied = !strcmp(event, "error") || !strcmp(event, "ms.channel.unauthorized");
    if (samsung && !strcmp(event, "ms.channel.connect")) {
      cJSON_Delete(j);
      *registration = NULL;
      return c;
    }
    if (!samsung && !strcmp(event, "registered")) {
      registered = ws_text(c, "{\"id\":\"input\",\"type\":\"request\","
                             "\"uri\":\"ssap://com.webos.service.networkinput/getPointerInputSocket\"}");
      denied = !registered;
    } else if (!samsung && registered && !strcmp(js_str(j, "id", ""), "input")) {
      const char *path = js_str(js_obj(j, "payload"), "socketPath", "");
      CURL *pointer = pad_path(request->ip, path) && pad_current(request, 0) ? ws_open(path, 2500) : NULL;
      cJSON_Delete(j);
      return pointer;
    }
    cJSON_Delete(j);
    if (denied) return NULL;
  }
  return NULL;
}

static void pad_frame(char *msg, size_t cap, int kind, int dx, int dy, int click) {
  if (kind == K_SAMSUNG) {
    snprintf(msg, cap, "{\"method\":\"ms.remote.control\",\"params\":{\"TypeOfRemote\":\"ProcessMouseDevice\","
             "\"Cmd\":\"%s\",\"Position\":{\"x\":%d,\"y\":%d,\"Time\":\"0\"}}}",
             click ? "LeftClick" : "Move", dx, dy);
  } else if (click) snprintf(msg, cap, "type:click\n\n");
  else snprintf(msg, cap, "type:move\ndx:%d\ndy:%d\ndown:0\n\n", dx, dy);
}

static void *pad_worker(void *arg) {
  PadRequest *request = arg;
  CURL *registration = NULL, *socket = pad_socket(request, &registration);
  double last = now_s();
  while (socket && pad_current(request, PAD_ACTIVE) && now_s() - last < 180) {
    int dx, dy, click;
    pthread_mutex_lock(&touchpad.lock);
    if (touchpad.generation != request->generation) { pthread_mutex_unlock(&touchpad.lock); break; }
    dx = touchpad.dx; dy = touchpad.dy;
    touchpad.dx = touchpad.dy = 0;
    click = !dx && !dy && touchpad.clicks;
    if (click) --touchpad.clicks;
    pthread_mutex_unlock(&touchpad.lock);
    if (dx || dy || click) {
      char msg[256];
      pad_frame(msg, sizeof msg, request->kind, dx, dy, click);
      if (!pad_current(request, 0) || !ws_text(socket, msg)) break;
      last = now_s();
    }
    int dead;
    char reply[1024];
    ws_next(socket, 10, reply, sizeof reply, &dead);
    if (dead) break;
    usleep(4000);
  }
  pad_current(request, PAD_FAILED);
  if (socket) curl_easy_cleanup(socket);
  if (registration) curl_easy_cleanup(registration);
  free(request);
  return NULL;
}

static void pad_request(const Tv *tv) {
  if (tv->kind != K_LG && tv->kind != K_SAMSUNG) return;
  PadRequest *request = calloc(1, sizeof *request);
  if (!request) return;
  request->kind = tv->kind;
  snprintf(request->ip, sizeof request->ip, "%s", tv->ip);
  pad_disconnect();
  pthread_mutex_lock(&touchpad.lock);
  request->generation = touchpad.generation;
  touchpad.state = PAD_ASKING;
  pthread_mutex_unlock(&touchpad.lock);
  pthread_t worker;
  if (!pthread_create(&worker, NULL, pad_worker, request)) pthread_detach(worker);
  else { pad_current(request, PAD_FAILED); free(request); }
}
#endif
