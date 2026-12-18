/* Pairing runs only while its UI is open. Network operations are nonblocking.
   Both devices compare the same code before a trusted screen approves. */
#ifndef ORIGINS_PROFILE_LINK_H
#define ORIGINS_PROFILE_LINK_H
#include <stdint.h>
enum { LINK_OFF, LINK_FIND, LINK_CHECK, LINK_SENDING, LINK_DONE, LINK_DENIED, LINK_TIMEOUT, LINK_ERROR };
typedef struct {
  uint8_t secret[32];
  char host[384], user[128], pass[128], label[64];
} LinkPayload;
int profile_link_host_active(void);
int profile_link_iptv(void);
int profile_link_start(int host, int iptv, const char *account, double now);
int profile_link_tick(const char *account, double now);
const char *profile_link_code(void);
int profile_link_approve(const LinkPayload *payload);
void profile_link_close(void);
int profile_link_take(LinkPayload *payload);
#endif
