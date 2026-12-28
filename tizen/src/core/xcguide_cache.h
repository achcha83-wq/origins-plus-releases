/* Private to xtream.c. A bounded, replaceable snapshot, never an account
   dump. All the large reads and writes run on the catalogue worker. */
#ifndef SB_XCGUIDE_CACHE_H
#define SB_XCGUIDE_CACHE_H
#include <fcntl.h>
#include <stddef.h>
#include <sys/stat.h>
#define XC_GUIDE_TTL (6 * 3600)
#define XC_EPG_TTL (2 * 3600)
#define XC_REFRESH (15 * 60)
#define XC_SLOTS 48
#define XC_MAX_ROWS 100000

typedef struct {
  unsigned magic, layout;
  char prefix[32];
  int limited, count, groups, aliases, hls;
  time_t saved;
} GuideHeader;
typedef struct {
  char prefix[32];
  int limited, id, count;
  time_t saved;
  XcShow shows[32];
} GuidePage;

static void guide_path(char path[1250], int epg) {
  snprintf(path, 1250, "%s/guide-%s.bin", store_data_dir(), epg ? "shows" : "channels");
}
static void forget_guide(void) {
  char path[1250];
  for (int i = 0; i < 2; ++i) {
    guide_path(path, i);
    unlink(path);
  }
}
static int age_ok(time_t now, time_t saved, int ttl) {
  return saved > 0 && now >= saved && now - saved < ttl;
}
static void make_prefix(XcCatalog *c) {
  unsigned hash = 2166136261u;
  const char *parts[] = {c->account.host, c->account.user};
  for (int i = 0; i < 2; i++)
    for (const unsigned char *p = (const unsigned char *)parts[i]; *p; ++p)
      hash = (hash ^ *p) * 16777619u;
  snprintf(c->prefix, sizeof c->prefix, "xc:%08x:", hash);
}
static int public_icon(const char *v, const XcAccount *a) {
  return v && (!strncmp(v, "https://", 8) || !strncmp(v, "http://", 7)) && !strpbrk(v, "?#@%") &&
         strlen(v) < 300 && !strstr(v, a->user) && !strstr(v, a->pass);
}
static GuideHeader guide_header(const XcCatalog *c) {
  GuideHeader h = {.magic = 0x58434703,
                   .layout = sizeof(XcChannel) + sizeof(GuidePage),
                   .limited = c->account.uk_gr_only,
                   .count = c->count,
                   .groups = c->group_count,
                   .aliases = c->alias_count,
                   .hls = c->hls,
                   .saved = time(NULL)};
  snprintf(h.prefix, sizeof h.prefix, "%s", c->prefix);
  return h;
}
static int write_guide(FILE *f, const XcCatalog *c) {
  GuideHeader h = guide_header(c);
  if (h.count > XC_MAX_ROWS || h.aliases > XC_MAX_ROWS || fwrite(&h, sizeof h, 1, f) != 1 ||
      (h.groups && fwrite(c->groups, sizeof *c->groups, h.groups, f) != (size_t)h.groups) ||
      (h.aliases && fwrite(c->aliases, sizeof *c->aliases, h.aliases, f) != (size_t)h.aliases))
    return 0;
  for (int i = 0; i < h.count; ++i) {
    const XcChannel *ch = &c->channels[i];
    /* Never serialize a pointer, uninitialized trailing text, a file path,
       signed logo address or authentication parameters. */
    unsigned short len = public_icon(ch->logo, &c->account) ? (unsigned short)strlen(ch->logo) : 0;
    /* A single-byte marker restores the app's bundled STAR artwork. */
    if (ch->logo && !strncmp(ch->logo, "file://", 7)) len = 1;
    if (fwrite(ch, offsetof(XcChannel, name), 1, f) != 1 ||
        fwrite(ch->name, 1, strlen(ch->name) + 1, f) != strlen(ch->name) + 1 ||
        fwrite(&len, sizeof len, 1, f) != 1 || (len && fwrite(ch->logo, 1, len, f) != len))
      return 0;
  }
  return 1;
}
static void stage_guide(char tmp[1300], const XcCatalog *c) {
  char path[1250];
  guide_path(path, 0);
  snprintf(tmp, 1300, "%s.XXXXXX", path);
  int fd = mkstemp(tmp);
  if (fd < 0) {
    *tmp = 0;
    return;
  }
  FILE *f = fdopen(fd, "wb");
  int ok = f && write_guide(f, c);
  if (!f)
    close(fd);
  else if (fclose(f))
    ok = 0;
  if (!ok) {
    unlink(tmp);
    *tmp = 0;
  }
}
static time_t read_guide(FILE *f, XcCatalog *c) {
  GuideHeader h, expected = guide_header(c);
  if (fread(&h, sizeof h, 1, f) != 1 || h.magic != expected.magic || h.layout != expected.layout ||
      memcmp(h.prefix, expected.prefix, sizeof h.prefix) || h.limited != expected.limited ||
      !age_ok(time(NULL), h.saved, XC_GUIDE_TTL) || h.count < 1 || h.count > XC_MAX_ROWS || h.groups < 0 ||
      h.groups > 10000 || h.aliases < 0 || h.aliases > XC_MAX_ROWS)
    return 0;
  c->channels = calloc(h.count, sizeof *c->channels);
  c->groups = calloc(h.groups + 1, sizeof *c->groups);
  c->aliases = calloc(h.aliases + 1, sizeof *c->aliases);
  if (!c->channels || !c->groups || !c->aliases ||
      fread(c->groups, sizeof *c->groups, h.groups, f) != (size_t)h.groups ||
      fread(c->aliases, sizeof *c->aliases, h.aliases, f) != (size_t)h.aliases)
    return 0;
  c->count = h.count;
  c->group_count = h.groups;
  c->alias_count = h.aliases;
  c->hls = h.hls;
  for (int i = 0; i < h.groups; ++i)
    c->groups[i].name[sizeof c->groups[i].name - 1] = 0;
  for (int i = 0; i < h.aliases; ++i)
    if (c->aliases[i].index < 0 || c->aliases[i].index >= h.count || c->aliases[i].source <= 0) return 0;
  for (int i = 0; i < h.count; ++i) {
    XcChannel *ch = &c->channels[i];
    if (fread(ch, offsetof(XcChannel, name), 1, f) != 1 || ch->id <= 0 || ch->epg_id <= 0 ||
        (h.limited && ch->region != 1 && ch->region != 2))
      return 0;
    for (size_t j = 0; j < sizeof ch->name; ++j) {
      int v = fgetc(f);
      if (v == EOF) return 0;
      if (!v) break;
      if (j + 1 == sizeof ch->name) return 0;
      ch->name[j] = (char)v;
    }
    unsigned short len;
    char icon[300];
    if (fread(&len, sizeof len, 1, f) != 1 || len >= sizeof icon || fread(icon, 1, len, f) != len) return 0;
    icon[len] = 0;
    if (len == 1 && ch->region == 2)
      use_star_logo(ch);
    else if (len && public_icon(icon, &c->account))
      ch->logo = strdup(icon);
  }
  return fgetc(f) == EOF ? h.saved : 0;
}
static time_t restore_guide(XcCatalog *c) {
  char path[1250];
  guide_path(path, 0);
  FILE *f = fopen(path, "rb");
  if (!f) return 0;
  XcCatalog next = {.account = c->account};
  make_prefix(&next);
  time_t saved = read_guide(f, &next);
  fclose(f);
  if (!saved) {
    release(&next);
    return 0;
  }
  *c = next;
  return saved;
}
#endif
