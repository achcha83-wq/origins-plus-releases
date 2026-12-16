#ifndef SB_TRIVIA_H
#define SB_TRIVIA_H

/* Main thread only. All requests are optional. None of these calls starts playback. */
void trivia_prefetch(const char *type, const char *id, const char *vid);
void trivia_start(const char *type, const char *id, const char *vid, double now);
void trivia_next(const char *type, const char *id, const char *vid, double position,
                 double duration, int autoplay);
/* NULL hands the original display back to the player. A status change wins immediately. */
const char *trivia_line(double now, int eligible);

#endif
