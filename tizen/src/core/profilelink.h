#ifndef SB_PROFILELINK_H
#define SB_PROFILELINK_H
/* One user-initiated restore. Called on the main thread only. */
void cloud_start(int iptv);
void cloud_tick(void);
void cloud_close(void);
int cloud_busy(void);
int cloud_success(void);
const char *cloud_message(void);
#endif
