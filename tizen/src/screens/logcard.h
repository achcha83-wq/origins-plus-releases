#ifndef SB_LOGCARD_H
#define SB_LOGCARD_H
#include "core/app.h"
extern Screen logCard;
void logcard_show(void);   /* Settings > About > Report a problem */
void logcard_picture(int pick, int sel, const char *code, double t); /* the guide's picture of it: choosing (sel lit) or sent (its code); the card untouched */
#endif
