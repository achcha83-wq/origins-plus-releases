#ifndef SB_XTREAM_H
#define SB_XTREAM_H

#include "core/live.h"
#include <time.h>
#include "core/net.h"

typedef struct { char host[384], user[128], pass[128], label[64]; int uk_gr_only; } XcAccount;
typedef struct { int id, number, category, region, guide, epg_id, kids_gr; char name[96]; char *logo; } XcChannel;
typedef struct { int id, region, tagged, count; char name[96]; } XcCategory;
typedef struct { int source, index; } XcAlias;
typedef struct {
  XcAccount account;
  XcChannel *channels;
  XcCategory *groups;
  XcAlias *aliases;
  int alias_count;
  int count, group_count, hls;
  char prefix[32];
} XcCatalog;

typedef struct { time_t start, stop; char title[192]; } XcShow;
typedef struct { int count, pending; XcShow shows[32]; } XcSchedule;

void xc_initial_guide(const char *launch);
int xc_configured(void);
const XcAccount *xc_account(void);
const XcCatalog *xc_catalog(void);
const char *xc_connect(XcAccount account);
const char *xc_open_saved(void);
int xc_refresh_due(void);
int xc_poll(void); /* 1 ready, -1 error, 0 waiting */
const char *xc_error(void);
void xc_cancel(void);
void xc_disconnect(void);
void xc_channel(int index, LiveCh *out);
int xc_alias_index(const char *id); /* saved lower-quality stream -> visible row, or -1 */
int xc_matches(const char *id);
unsigned xc_check_account(NetCb cb, void *ud);
int xc_stream(const char *id, Stream *out);
const XcSchedule *xc_schedule(int id);
#endif
