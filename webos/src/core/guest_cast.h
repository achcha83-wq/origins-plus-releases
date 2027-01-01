/* QR Guest Cast. Main thread only. The player sees an ephemeral loopback URL. */
#ifndef ORIGINS_GUEST_CAST_H
#define ORIGINS_GUEST_CAST_H
#include <stddef.h>
int guest_request(const char *peer, const char *path);
const char *guest_ticket(void);
int guest_active(void);
void guest_stop(void);
int guest_next(char *event, size_t cap);
int guest_media(const char *name, char *url, size_t cap);

typedef size_t (*GuestWrite)(char *, size_t, size_t, void *);
int guest_https(const char *url, const char *pin, const char *range, int head,
                GuestWrite headers, GuestWrite write, int (*cancel)(void *), void *ctx);
#endif
