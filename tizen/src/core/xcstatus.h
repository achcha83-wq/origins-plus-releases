#ifndef SB_XCSTATUS_H
#define SB_XCSTATUS_H
#include <string.h>
#include <strings.h>
#include <time.h>
#include "core/json.h"

/* The relay and player exchange only these classifications. Never display
   upstream text, which can contain a playlist address or account details. */
enum { XC_UNKNOWN, XC_DENIED, XC_CHANNEL, XC_BUSY, XC_LIMIT, XC_EXPIRED, XC_DISABLED, XC_OFFLINE };
static inline int xc_reason(const char *msg) {
  if (strcasestr(msg, "connection limit reached") || strcasestr(msg, "maximum connections reached") ||
      strcasestr(msg, "max connections reached") || strcasestr(msg, "too many connections") ||
      strcasestr(msg, "max_connections_reached"))
    return XC_LIMIT;
  if (strcasestr(msg, "subscription expired") || strcasestr(msg, "account expired") ||
      strcasestr(msg, "subscription has expired") || strcasestr(msg, "subscription_expired"))
    return XC_EXPIRED;
  if (strcasestr(msg, "channel temporarily unavailable") || strcasestr(msg, "channel offline") ||
      strcasestr(msg, "stream offline"))
    return XC_CHANNEL;
  return XC_UNKNOWN;
}
static inline int xc_http(int code) {
  if (code == 401 || code == 403) return XC_DENIED;
  if (code == 404 || code == 410 || code == 503) return XC_CHANNEL;
  if (code == 429) return XC_BUSY;
  return code ? XC_UNKNOWN : XC_OFFLINE;
}
static inline int xc_account_reason(const cJSON *info, int reason, time_t now) {
  const char *status = js_str(info, "status", "");
  double exp = js_numstr(info, "exp_date", 0);
  if (!strcasecmp(status, "Expired") || (exp > 0 && exp <= now)) return XC_EXPIRED;
  if (!strcasecmp(status, "Disabled") || !strcasecmp(status, "Banned")) return XC_DISABLED;
  double max = js_numstr(info, "max_connections", 0);
  /* A running stream can itself be the last allowed connection. Only use
     fresh counters after a refusal, never on a normal sign-in or a stall. */
  if ((reason == XC_DENIED || reason == XC_BUSY) && max > 0 && js_numstr(info, "active_cons", -1) >= max)
    return XC_LIMIT;
  return reason;
}
/* A busy previous decoder gets one gentle startup retry. A network outage
   or established broadcast gets a longer bounded reconnection window. */
static inline double xc_retry_delay(int reason, int played, int tries) {
  static const double delay[] = {1.5, 3, 6, 10, 16, 24};
  if (reason == XC_LIMIT || reason == XC_DISABLED || reason == XC_EXPIRED) return 0;
  int count = played || reason == XC_OFFLINE ? 6 : 1;
  if (reason == XC_DENIED || reason == XC_BUSY) count = 1;
  return tries >= 0 && tries < count ? delay[tries] : 0;
}
static inline const char *xc_message(int reason) {
  switch (reason) {
  case XC_EXPIRED:
    return "Subscription expired";
  case XC_DISABLED:
    return "Provider has disabled this account";
  case XC_LIMIT:
    return "Provider connection limit reached";
  case XC_DENIED:
    return "Provider denied access to this channel";
  case XC_BUSY:
    return "Provider is busy. Try again shortly";
  case XC_CHANNEL:
    return "Channel temporarily unavailable";
  case XC_OFFLINE:
    return "Cannot reach the provider. Check your connection";
  default:
    return "Could not play this channel. Try again shortly";
  }
}
#endif
