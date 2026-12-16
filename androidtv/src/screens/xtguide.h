#ifndef SB_XTGUIDE_H
#define SB_XTGUIDE_H

void xt_open(int setup, const char *playing);
int xt_active(void);
int xt_typing(void);
void xt_text(const char *s);
int xt_over_player(void);
void xt_close(void);
int xt_key(int k);
int xt_back(void);
void xt_draw(void);
void xt_tick(float dt);

#endif
