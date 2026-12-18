#ifndef ORIGINS_DOWNLOAD_AGE_H
#define ORIGINS_DOWNLOAD_AGE_H
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

/* Absolute UTC seconds. Playback, app updates and profile switches never
   renew a download. The same interval is used by DownloadExpiryJob. */
#define DL_DAY 86400LL
#define DL_KEEP (30 * DL_DAY)
typedef struct {
  long long finished;
  char identity[96];
} DlAge;

static inline int dl_days_left(DlAge age, long long now) {
  long long left = age.finished + DL_KEEP - now;
  if (!age.finished || left <= 0)
    return 0;
  return left >= DL_KEEP ? 30 : (int)((left + DL_DAY - 1) / DL_DAY);
}

/* Deletion is restricted to one recorded regular file. Never follow a link
   or delete a replacement that happens to have the same name. */
static inline int dl_identity(const char *file, char out[96], long long *modified) {
#ifdef __ANDROID__
  struct stat64 st;
  int status = lstat64(file, &st);
#else
  struct stat st;
  int status = lstat(file, &st);
#endif
  if (status != 0)
    return errno == ENOENT ? 0 : -1;
  if (!S_ISREG(st.st_mode))
    return 0;
  *modified = st.st_mtime;
  snprintf(out, 96, "%lld:%lld:%lld", (long long)st.st_ino, (long long)st.st_size, *modified);
  return 1;
}
static inline int dl_in_folder(const char *file, const char *dir) {
  if (!dir || dir[0] != '/' || !file || file[0] != '/' || strstr(file, "/../") || strstr(file, "/./"))
    return 0;
  size_t n = strlen(dir);
  while (n && dir[n - 1] == '/')
    n--;
  return n && !strncmp(file, dir, n) && file[n] == '/' && file[n + 1] && !strchr(file + n + 1, '/');
}
enum { DL_KEEP_FILE, DL_FORGET_FILE, DL_RETRY_FILE };
/* Legacy records predate finished timestamps. Use the last write only for
   those records. A new download can have a much older server modification date. */
static inline int dl_check_file(DlAge *age, const char *path, int trustedFolder, int legacy, long long now) {
  char id[96];
  long long modified;
  int found = dl_identity(path, id, &modified);
  if (!found)
    return DL_FORGET_FILE;
  if (found < 0)
    return DL_RETRY_FILE;
  if (!age->finished) {
    if (!trustedFolder)
      return DL_RETRY_FILE;
    age->finished = legacy && modified > 0 && modified < now ? modified : now;
    memcpy(age->identity, id, strlen(id) + 1);
  }
  if (!*age->identity || strcmp(age->identity, id))
    return DL_FORGET_FILE;
  if (dl_days_left(*age, now))
    return DL_KEEP_FILE;
  return !unlink(path) || errno == ENOENT ? DL_FORGET_FILE : DL_RETRY_FILE;
}
#endif
