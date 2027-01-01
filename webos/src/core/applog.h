/* Origins+ local log and separate numeric diagnostics. */
#ifndef SB_APPLOG_H
#define SB_APPLOG_H
#include <stddef.h>
#include "core/crashrep.h"

void op_live_begin(unsigned source, int format);
void op_live_forget(void);
unsigned op_live_request(unsigned source, int retry);
int op_live_current(unsigned generation);
int op_live_retry(unsigned generation);
void op_live_response(unsigned generation, int status);
void op_live_event(unsigned generation, LiveEvent event, int status);
void op_live_player(VidState state, int64_t position);
int op_live_summary(char *out, size_t cap);

/* the platform calls this once, as early as it knows the data folder */
void  applog_start(const char *dataDir);
/* Structured diagnostics. No interface accepts arbitrary report text. */
void op_status(int feature, int value);
int op_report_crash(unsigned fault, unsigned site);
int applog_share_start(void);
void applog_share_about(const char *reason, const char *screen);
int applog_share_state(char *out, size_t cap);
void  applog_heartbeat(int front); /* every pass of the main loop (front: drawing in front, not behind): 15 s without one while in front writes a freeze record */
void  applog_line(const char *line); /* a line into the log whatever holds stderr now (the Java side's, a library's thread) */
#endif
