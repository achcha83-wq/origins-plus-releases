#ifndef SB_SURF_CLIP_H
#define SB_SURF_CLIP_H
#include <ctype.h>
#include <string.h>

/* A series' primary video is often its most recent season. For a returning
   show require a series or first-season label. Never guess from the order. */
static int surf_clip(const char *name, int series) {
  char label[192] = " ";
  int n = 1;
  if (!name || strlen(name) > sizeof label - 3)
    return 0;
  for (const unsigned char *p = (const unsigned char *)name; *p; ++p) {
    if (isalnum(*p))
      label[n++] = (char)tolower(*p);
    else if (label[n - 1] != ' ')
      label[n++] = ' ';
  }
  label[n++] = ' ';
  label[n] = 0;
  if (!strstr(label, " trailer ") && !strstr(label, " teaser "))
    return 0;
  if (!series)
    return 1;
  if (strstr(label, " episode") || strstr(label, " finale") || strstr(label, " final season") ||
      strstr(label, " recap") || strstr(label, " part ") || strstr(label, " chapter ") ||
      strstr(label, " volume ") || strstr(label, " returning "))
    return 0;
  int first = 0;
  for (const char *p = label; *p; ++p) {
    if (*p != ' ')
      continue;
    if (!strncmp(p, " season ", 8)) {
      if (strncmp(p + 8, "1 ", 2) && strncmp(p + 8, "one ", 4) && strncmp(p + 8, "01 ", 3))
        return 0;
      first = 1;
    }
    if (p[1] == 's' && isdigit((unsigned char)p[2])) {
      if (strncmp(p + 2, "1 ", 2) && strncmp(p + 2, "01 ", 3))
        return 0;
      first = 1;
    }
  }
  return first || strstr(label, " series trailer ") || strstr(label, " series teaser ") ||
         strstr(label, " limited series ") || strstr(label, " miniseries ") ||
         (series == 2 && (!strcmp(label, " official trailer ") || !strcmp(label, " trailer ")));
}
#endif
