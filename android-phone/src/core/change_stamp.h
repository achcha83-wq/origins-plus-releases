#ifndef ORIGINS_CHANGE_STAMP_H
#define ORIGINS_CHANGE_STAMP_H
#include <sys/time.h>
#include <time.h>
#include <stdio.h>

/* A list can be toggled twice in one second. Each edit needs a different
   version, even when the clock returns the same millisecond twice. */
static void change_stamp(char *out, size_t cap) {
  static long long previous;
  struct timeval tv;
  gettimeofday(&tv, NULL);
  long long ms = (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
  if (ms <= previous && previous - ms < 1000) ms = previous + 1;
  previous = ms;
  time_t t = (time_t)(ms / 1000);
  struct tm tm;
  gmtime_r(&t, &tm);
  size_t n = strftime(out, cap, "%Y-%m-%dT%H:%M:%S", &tm);
  if (n && n < cap) snprintf(out + n, cap - n, ".%03dZ", (int)(ms % 1000));
}
#endif
