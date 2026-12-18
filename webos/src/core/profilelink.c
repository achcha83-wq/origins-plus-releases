/* A short-lived local connection, independent of Cast. Never broadcast a
   login, account ID or device name. Only the ephemeral public key leaves
   the phone before both peers have demonstrated the same account context.
   The user authenticates this particular exchange by comparing 48 bits
   on the two screens. Never send the comparison value on the wire. */
#include "core/profilelink.h"
#include "core/sbx.h"
#include "core/sbrand.h"
#include "sbcrypto.h"
#include "uecc/uECC.h"
#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#ifndef PROFILE_LINK_PORT
#define PROFILE_LINK_PORT 8767
#endif
#ifndef PROFILE_LINK_ADDRESS
#define PROFILE_LINK_ADDRESS INADDR_BROADCAST
#endif
enum { HELLO = 1, CHALLENGE, CONFIRM, GRANT, RECEIPT, REFUSE };
typedef struct {
  uint8_t version[4], type, iptv, publicKey[64], iv[12], data[sizeof(LinkPayload)], tag[16];
} Packet;
static struct {
  int host, iptv, phase, fd, bound;
  double expires, next, throttle;
  struct sockaddr_in peer;
  uint8_t account[32], priv[32], pub[64], remote[64], session[32], auth[32];
  LinkPayload payload;
  Packet out;
  char code[15];
} linkState = {.fd = -1};
#define L linkState

static void erase(void *v, size_t size) {
  volatile uint8_t *p = v;
  while (size--)
    *p++ = 0;
}
static int equal(const uint8_t *a, const uint8_t *b, size_t n) {
  unsigned diff = 0;
  for (size_t i = 0; i < n; ++i)
    diff |= a[i] ^ b[i];
  return diff == 0;
}
static int random_bytes(uint8_t *out, unsigned n) {
  return sb_random(out, n);
}

static void message(int type) {
  memset(&L.out, 0, sizeof L.out);
  memcpy(L.out.version, "OPL1", 4);
  L.out.type = type;
  L.out.iptv = L.iptv;
  memcpy(L.out.publicKey, L.pub, 64);
  if (type != HELLO && type != GRANT) {
    uint8_t mac[32];
    sbc_hmac_sha256(L.auth, 32, &L.out.type, 1, mac);
    memcpy(L.out.tag, mac, 16);
    erase(mac, sizeof mac);
  }
  L.next = 0;
}
static void send_packet(void) {
  if (L.fd >= 0 && L.out.type)
    sendto(L.fd, &L.out, sizeof L.out, 0, (struct sockaddr *)&L.peer, sizeof L.peer);
}
static int finish(int phase) {
  if (L.fd >= 0)
    close(L.fd);
  erase(&L, sizeof L);
  L.fd = -1;
  return L.phase = phase;
}
void profile_link_close(void) {
  if (L.phase == LINK_CHECK && L.bound) {
    message(REFUSE);
    send_packet();
  }
  finish(LINK_OFF);
}
const char *profile_link_code(void) {
  return L.code;
}
int profile_link_host_active(void) {
  return L.host && L.fd >= 0;
}
int profile_link_iptv(void) {
  return L.iptv;
}
int profile_link_start(int host, int iptv, const char *account, double now) {
  profile_link_close();
  if (!account || !*account)
    return finish(LINK_ERROR);
  sbc_sha256(account, strlen(account), L.account);
  uECC_set_rng(random_bytes);
  if (!uECC_make_key(L.pub, L.priv, uECC_secp256r1()))
    return finish(LINK_ERROR);
  L.host = host;
  L.iptv = !!iptv;
  L.fd = socket(AF_INET, SOCK_DGRAM, 0);
  if (L.fd < 0 || fcntl(L.fd, F_SETFL, O_NONBLOCK) < 0 || fcntl(L.fd, F_SETFD, FD_CLOEXEC) < 0)
    return finish(LINK_ERROR);
  L.peer.sin_family = AF_INET;
  L.peer.sin_port = htons(PROFILE_LINK_PORT);
  if (host) {
    if (bind(L.fd, (struct sockaddr *)&L.peer, sizeof L.peer) < 0)
      return finish(LINK_ERROR);
  } else {
    int yes = 1;
    if (setsockopt(L.fd, SOL_SOCKET, SO_BROADCAST, &yes, sizeof yes) < 0)
      return finish(LINK_ERROR);
    L.peer.sin_addr.s_addr = htonl(PROFILE_LINK_ADDRESS);
    message(HELLO);
  }
  L.expires = now + 120;
  return L.phase = LINK_FIND;
}

static int valid_mac(const Packet *in, const uint8_t auth[32]) {
  uint8_t h[32];
  sbc_hmac_sha256(auth, 32, &in->type, 1, h);
  int ok = equal(h, in->tag, 16);
  erase(h, sizeof h);
  return ok;
}
static void handshake(const Packet *in, struct sockaddr_in from) {
  const struct uECC_Curve_t *curve = uECC_secp256r1();
  uint8_t shared[32] = {0}, keys[70] = {0}, context[133];
  context[132] = in->iptv;
  if (!uECC_valid_public_key(in->publicKey, curve) ||
      !uECC_shared_secret(in->publicKey, L.priv, shared, curve))
    goto done;
  memcpy(context, "OPL1", 4);
  memcpy(context + 4, L.host ? in->publicKey : L.pub, 64);
  memcpy(context + 68, L.host ? L.pub : in->publicKey, 64);
  sbx_hkdf(L.account, 32, shared, 32, context, sizeof context, keys, sizeof keys);
  if (!L.host && !valid_mac(in, keys + 32))
    goto done;
  memcpy(L.session, keys, 32);
  memcpy(L.auth, keys + 32, 32);
  snprintf(L.code, sizeof L.code, "%02X%02X %02X%02X %02X%02X", keys[64], keys[65], keys[66], keys[67],
           keys[68], keys[69]);
  L.iptv = in->iptv;
  L.bound = 1;
  L.peer = from;
  memcpy(L.remote, in->publicKey, 64);
  message(L.host ? CHALLENGE : CONFIRM);
  if (!L.host)
    L.phase = LINK_CHECK;
done:
  erase(shared, sizeof shared);
  erase(keys, sizeof keys);
}
int profile_link_approve(const LinkPayload *payload) {
  if (!L.host || L.phase != LINK_CHECK || !payload)
    return 0;
  message(GRANT);
  if (!sb_random(L.out.iv, 12)) {
    finish(LINK_ERROR);
    return 0;
  }
  /* Enforce mutually exclusive grants, even if a caller passes both. */
  LinkPayload scope = {0};
  if (L.iptv) {
    scope = *payload;
    erase(scope.secret, sizeof scope.secret);
  } else
    memcpy(scope.secret, payload->secret, sizeof scope.secret);
  sbc_gcm_encrypt(L.session, 256, L.out.iv, L.account, 32, (const uint8_t *)&scope, sizeof scope, L.out.data,
                  L.out.tag);
  erase(&scope, sizeof scope);
  L.phase = LINK_SENDING;
  send_packet();
  return 1;
}
static void receive(const Packet *in, struct sockaddr_in from, double now) {
  if (in->iptv > 1 || ((!L.host || L.phase != LINK_FIND) && in->iptv != L.iptv) ||
      memcmp(in->version, "OPL1", 4))
    return;
  if (L.phase == LINK_FIND && in->type == (L.host ? HELLO : CHALLENGE)) {
    if (now < L.throttle)
      return;
    L.throttle = now + .25;
    if (L.bound && L.iptv == in->iptv && equal(L.remote, in->publicKey, 64)) {
      send_packet();
      return;
    }
    handshake(in, from);
    return;
  }
  if (!L.bound || from.sin_addr.s_addr != L.peer.sin_addr.s_addr || from.sin_port != L.peer.sin_port ||
      !equal(in->publicKey, L.remote, 64))
    return;
  if (!L.host && in->type == GRANT && L.phase == LINK_CHECK) {
    if (!sbc_gcm_decrypt(L.session, 256, in->iv, L.account, 32, in->data, sizeof L.payload, in->tag,
                         (uint8_t *)&L.payload))
      return;
    message(RECEIPT);
    send_packet();
    send_packet();
    send_packet();
    L.phase = LINK_DONE;
    return;
  }
  if (!valid_mac(in, L.auth))
    return;
  if (in->type == REFUSE)
    finish(LINK_DENIED);
  else if (L.host && L.phase == LINK_FIND && in->type == CONFIRM) {
    L.phase = LINK_CHECK;
    L.out.type = 0;
  } else if (L.host && L.phase == LINK_SENDING && in->type == RECEIPT)
    finish(LINK_DONE);
}
int profile_link_tick(const char *account, double now) {
  if (L.fd < 0)
    return L.phase;
  uint8_t digest[32];
  if (!account || !*account)
    return finish(LINK_ERROR);
  sbc_sha256(account, strlen(account), digest);
  if (!equal(digest, L.account, 32))
    return finish(LINK_ERROR);
  if (now >= L.expires)
    return finish(LINK_TIMEOUT);
  for (int i = 0; i < 6 && L.fd >= 0 && L.phase != LINK_DONE; i++) {
    struct sockaddr_in from;
    socklen_t len = sizeof from;
    uint8_t bytes[sizeof(Packet) + 1];
    ssize_t n = recvfrom(L.fd, bytes, sizeof bytes, 0, (struct sockaddr *)&from, &len);
    if (n < 0)
      break;
    if (n == (ssize_t)sizeof(Packet)) {
      Packet in;
      memcpy(&in, bytes, sizeof in);
      receive(&in, from, now);
    }
  }
  if (L.fd >= 0 && now >= L.next && L.phase != LINK_DONE) {
    send_packet();
    L.next = now + 1;
  }
  return L.phase;
}
int profile_link_take(LinkPayload *payload) {
  if (L.phase != LINK_DONE || L.host || L.fd < 0)
    return 0;
  *payload = L.payload;
  finish(LINK_OFF);
  return 1;
}
