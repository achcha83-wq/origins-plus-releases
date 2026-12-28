#ifndef SB_TONIGHT_H
#define SB_TONIGHT_H
void tonight_open(void);
void tonight_close(void);
void tonight_keyboard(int on);
void tonight_voice(const char *reply);
int tonight_active(void);
#endif
