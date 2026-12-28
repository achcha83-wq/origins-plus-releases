/* Reads on sign-in, startup, foreground return and explicit requests.
   Local edits drive uploads. Leaving the app open never schedules a poll. */
#ifndef SB_SYNC_H
#define SB_SYNC_H
void sync_init(void);   /* at start, before the first screen */
void sync_tick(void);   /* once a frame */
#endif
