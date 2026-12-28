/* Automatic crash and freeze diagnostics default off and send only numeric fields. */
#ifndef SB_CRASHREP_H
#define SB_CRASHREP_H
#include <stddef.h>

void crashrep_snapshot(const char *dataDir, const char *logPath);
void crashrep_start(void);
void crashrep_tick(void);
int  crashrep_asking(void);
void crashrep_answer(int choice);
int  crashrep_available(void);
const char *crashrep_platform(void);
const char *crashrep_arch(void);
const char *crashrep_form(void);
void crashrep_stage(const char *name);
const char *crashrep_net(void);
int  crashrep_power_on(void);
void crashrep_power(const char *state);

void crashrep_ctx(const char *topic, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void crashrep_ctx_soft(const char *topic, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
int  crashrep_ctx_dump(char *out, size_t cap);
void crashrep_film_weight(int w);
void crashrep_perf_second(int fps, double targetFps, int film, const char *screen);
void crashrep_perf_mem(int rssMb, int tvFreeMb, int tvTotalMb);
void crashrep_perf_note(const char *note);
void crashrep_film_end(void);
void crashrep_set_net(const char *now);
#endif
