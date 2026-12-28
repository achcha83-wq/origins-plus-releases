/* Only advertised audio is evidence. Never inspect URLs or subtitle arrays.
   Preferences and resume data use ISO codes, not bit positions. */
#include "core/stremio.h"
#include "core/store.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define OTHER (1ull << 62)
#define UNLABELLED (1ull << 63)
static const struct {
  const char *id, *name, *iso3, *countries, *aliases;
} choices[] = {
  {"af", "Afrikaans", "afr", "za", ""},
  {"sq", "Albanian", "sqi", "al", "alb shqip"},
  {"ar", "Arabic", "ara", "sa ae eg iq ma", "عربي العربية"},
  {"hy", "Armenian", "hye", "am", "arm"},
  {"az", "Azerbaijani", "aze", "az", "azeri"},
  {"bn", "Bengali", "ben", "bd", "bangla বাংলা"},
  {"bs", "Bosnian", "bos", "ba", ""},
  {"bg", "Bulgarian", "bul", "bg", ""},
  {"yue", "Cantonese", "yue", "hk", "粵語 粤语"},
  {"ca", "Catalan", "cat", "", "català"},
  {"zh", "Chinese (Mandarin)", "zho", "cn tw", "chi chinese mandarin cmn 中文 普通话"},
  {"hr", "Croatian", "hrv", "hr", "hrvatski"},
  {"cs", "Czech", "ces", "cz", "cze cesky česky"},
  {"da", "Danish", "dan", "dk", "dansk"},
  {"nl", "Dutch", "nld", "nl be", "dut nederlands"},
  {"en", "English", "eng", "gb us au ca nz", "anglais inglés ingles englisch"},
  {"et", "Estonian", "est", "ee", ""},
  {"fi", "Finnish", "fin", "fi", "suomi"},
  {"fr", "French", "fra", "fr", "fre vf vff vfq vfi truefrench français francais"},
  {"ka", "Georgian", "kat", "ge", "geo"},
  {"de", "German", "deu", "de at ch", "ger deutsch"},
  {"el", "Greek", "ell", "gr cy", "gre grc Ελληνικά ελληνικά ΕΛΛΗΝΙΚΑ Ελληνικα ελληνικα"},
  {"gu", "Gujarati", "guj", "", "ગુજરાતી"},
  {"he", "Hebrew", "heb", "il", "עברית"},
  {"hi", "Hindi", "hin", "in", "हिन्दी हिंदी"},
  {"hu", "Hungarian", "hun", "hu", "magyar"},
  {"is", "Icelandic", "isl", "is", "ice"},
  {"id", "Indonesian", "ind", "id", ""},
  {"it", "Italian", "ita", "it", "italiano"},
  {"ja", "Japanese", "jpn", "jp", "jap 日本語"},
  {"kn", "Kannada", "kan", "", "ಕನ್ನಡ"},
  {"ko", "Korean", "kor", "kr", "한국어"},
  {"lv", "Latvian", "lav", "lv", ""},
  {"lt", "Lithuanian", "lit", "lt", ""},
  {"mk", "Macedonian", "mkd", "mk", "mac"},
  {"ms", "Malay", "msa", "my", "may"},
  {"ml", "Malayalam", "mal", "", "മലയാളം"},
  {"mr", "Marathi", "mar", "", "मराठी"},
  {"ne", "Nepali", "nep", "np", ""},
  {"no", "Norwegian", "nor", "no", "nob nno norsk"},
  {"fa", "Persian", "fas", "ir", "per farsi فارسی"},
  {"pl", "Polish", "pol", "pl", "lektor polski"},
  {"pt", "Portuguese", "por", "pt br", "dublado portugues português"},
  {"pa", "Punjabi", "pan", "", "punjabi ਪੰਜਾਬੀ"},
  {"ro", "Romanian", "ron", "ro", "rum"},
  {"ru", "Russian", "rus", "ru", "русский Русский Рус РУС рус"},
  {"sr", "Serbian", "srp", "rs", "srpski"},
  {"sk", "Slovak", "slk", "sk", "slo slovensky"},
  {"sl", "Slovenian", "slv", "si", "slovene"},
  {"es", "Spanish", "spa", "es mx ar cl co", "esp castellano latino espanol español"},
  {"sw", "Swahili", "swa", "ke tz", ""},
  {"sv", "Swedish", "swe", "se", "svenska"},
  {"tl", "Tagalog", "tgl", "ph", "fil filipino"},
  {"ta", "Tamil", "tam", "", "தமிழ்"},
  {"te", "Telugu", "tel", "", "తెలుగు"},
  {"th", "Thai", "tha", "th", "ไทย"},
  {"tr", "Turkish", "tur", "tr", "turkce türkçe"},
  {"uk", "Ukrainian", "ukr", "ua", "українська"},
  {"ur", "Urdu", "urd", "pk", "اردو"},
  {"vi", "Vietnamese", "vie", "vn", ""},
  {"cy", "Welsh", "cym", "", "wel"},
  {"zu", "Zulu", "zul", "", ""},
};
#define COUNT ((int)(sizeof choices / sizeof choices[0]))
_Static_assert(COUNT <= SB_AUDIO_MAX, "too many stream language options");

int sb_audio_count(void) { return COUNT; }
const char *sb_audio_code(int i) { return choices[i].id; }
const char *sb_audio_name(int i) { return choices[i].name; }
AudioMask sb_audio_all(void) { return (1ull << COUNT) - 1; }

static AudioMask id_mask(const char *id) {
  for (int i = 0; i < COUNT; ++i)
    if (!strcasecmp(id,choices[i].id)) return 1ull << i;
  return 0;
}
AudioMask sb_audio_decode(const char *s) {
  AudioMask mask = 0;
  if (!s || !*s) return 0;
  if (!strcmp(s,"all")) return sb_audio_all();
  while (*s) {
    size_t n = strcspn(s,"-");
    if (n == 2 || n == 3) {
      char id[4] = {0};
      memcpy(id,s,n);
      mask |= !strcmp(id,"oth") ? OTHER : id_mask(id);
    }
    s += n;
    if (*s) ++s;
  }
  return mask;
}
void sb_audio_encode(AudioMask mask, char out[SB_AUDIO_LEN]) {
  if (mask == sb_audio_all()) { strcpy(out,"all"); return; }
  size_t used = 0;
  out[0] = 0;
  for (int i = 0; i <= COUNT; ++i) {
    if (!(mask & (i == COUNT ? OTHER : 1ull << i))) continue;
    const char *code = i == COUNT ? "oth" : choices[i].id;
    if (used) out[used++] = '-';
    size_t n = strlen(code);
    memcpy(out+used,code,n+1);
    used += n;
  }
}
AudioMask sb_audio_selection(void) {
  AudioMask m = sb_audio_decode(store_get("streamAudio","all")) & sb_audio_all();
  return m ? m : sb_audio_all();
}
AudioMask sb_stream_filter(const char *type) {
  if (!type || (strcmp(type,"movie") && strcmp(type,"series"))) return 0;
  AudioMask mask = sb_audio_selection();
  if (mask == sb_audio_all()) return 0;
  if (strcmp(store_get("streamStrict","false"),"true")) mask |= UNLABELLED;
  return mask;
}
int sb_stream_allowed(AudioMask filter, const Stream *s) {
  return !filter || (filter & (s->audioTags ? s->audioTags : UNLABELLED)) != 0;
}

static int one_of(const char *token, const char *const *words) {
  for (int i = 0; words[i]; ++i) if (!strcasecmp(token,words[i])) return 1;
  return 0;
}
static int contains(const char *words, const char *t) {
  size_t n = strlen(t);
  while (*words) {
    size_t len = strcspn(words," ");
    if (len == n && !strncasecmp(t,words,n)) return 1;
    words += len;
    if (*words) ++words;
  }
  return 0;
}
static AudioMask country(const char *code) {
  for (int i = 0; i < COUNT; i++)
    if (contains(choices[i].countries,code)) return 1ull << i;
  return OTHER;
}
static AudioMask language(const char *t, int code, int metadata) {
  size_t n = strlen(t);
  if (n <= 1) return 0;
  if (n == 2) {
    if (!code) return 0;
    if (!metadata && !strcasecmp(t,"uk")) return id_mask("en");
    AudioMask iso = id_mask(t);
    if (iso) return iso;
    if (contains("us gb gr jp kr cn cz dk ua se br mx",t)) return country(t);
    if (!strcasecmp(t,"vf")) return id_mask("fr");
    return 0;
  }
  if (!strcasecmp(t,"gbr") || !strcasecmp(t,"usa")) return id_mask("en");
  /* Some short ISO codes are also regular words in release titles. */
  if (!metadata && !code && contains("dan fin nor ind per vie rum bul ben may cat mar est pan tel mac arm",t)) return 0;
  for (int i = 0; i < COUNT; i++) {
    if (!strcasecmp(t,choices[i].iso3) || !strcasecmp(t,choices[i].name) ||
        contains(choices[i].aliases,t)) return 1ull << i;
  }
  if (contains("eu eus basque ht haitian am amh amharic mya burmese khm khmer laotian lao pus pashto som somali",t)) return OTHER;
  return 0;
}

static int audio_marker(const char *t) {
  static const char *const words[] = {"audio","languages","language","lang","langs","dub","dubbed","dubs",NULL};
  return one_of(t, words);
}
static int sub_marker(const char *t) {
  static const char *const words[] = {"sub","subs","subtitles","subtitle","subbed","subtitulos","vostfr","hardsub","subtitlesonly",NULL};
  return one_of(t, words);
}

/* Regional indicator pairs can be adjacent, with no space between flags. */
static int regional(const unsigned char *s) {
  return s[0] == 0xf0 && s[1] == 0x9f && s[2] == 0x87 && s[3] >= 0xa6 && s[3] <= 0xbf;
}
static AudioMask flag(const char *s) {
  const unsigned char *p = (const unsigned char *)s;
  if (!regional(p) || !regional(p+4)) return 0;
  char code[3] = {(char)('a' + p[3] - 0xa6), (char)('a' + p[7] - 0xa6), 0};
  return country(code);
}

typedef struct { AudioMask explicitAudio, inferred; } Evidence;
static int letter(unsigned char c) { return isalnum(c) || c >= 0x80; }

/* A language word in the title before the release year / episode number
   (e.g. "The French Dispatch") doesn't describe a track. Keep tags set
   apart with brackets or written as release codes. */
static int title_word(const char *start, const char *end, const char *text) {
  if (start > text && strchr("[(/+|,", start[-1])) return 0;
  if (end-start < 4 || isupper((unsigned char)start[1])) return 0;
  const char *next = end;
  while (*next && strchr(" ._-", *next)) ++next;
  if (!isalpha((unsigned char)next[0]) || !islower((unsigned char)next[1])) return 0;
  for (const char *p = next; *p && !strchr("|;\n", *p); ++p) {
    if ((!strncmp(p, "19", 2) || !strncmp(p, "20", 2)) &&
        isdigit((unsigned char)p[2]) && isdigit((unsigned char)p[3])) return 1;
    if ((*p == 'S' || *p == 's') && isdigit((unsigned char)p[1]) &&
        isdigit((unsigned char)p[2]) && (p[3] == 'E' || p[3] == 'e')) return 1;
  }
  return 0;
}

static void commit_tags(Evidence *out, int section, AudioMask tags) {
  if (section > 0) out->explicitAudio |= tags;
  else if (!section) out->inferred |= tags;
}

static void scan(Evidence *out, const char *text, int metadata) {
  if (!text) return;
  int section = metadata;
  AudioMask pending = 0, previous = 0;
  const char *p = text;
  while (*p) {
    int speech = !strncmp(p,"🔊",4) || !strncmp(p,"🎧",4);
    int subtitles = !strncmp(p,"💬",4);
    if (*p == '\n' || *p == '|' || *p == ';' || speech || subtitles ||
        !strncmp(p,"•",3) || !strncmp(p,"·",2)) {
      commit_tags(out,section,previous | pending);
      previous = pending = 0;
      section = subtitles ? -1 : speech ? 1 : metadata;
      p += speech || subtitles ? 4 : !strncmp(p,"•",3) ? 3 : !strncmp(p,"·",2) ? 2 : 1;
      continue;
    }
    if (!letter(*p)) { ++p; continue; }
    AudioMask tag = flag(p);
    if (tag) p += 8;
    else {
      if ((unsigned char)*p == 0xf0) { /* skip emoji, not the following language tag */
        ++p;
        while (((unsigned char)*p & 0xc0) == 0x80) ++p;
        continue;
      }
      const char *start = p;
      while (letter(*p) && (unsigned char)*p != 0xf0) ++p;
      size_t n = p-start;
      if (n >= 48) continue;
      char word[48];
      memcpy(word,start,n);
      word[n] = 0;
      if (sub_marker(word)) {
        /* "ENG subs" is not English audio. A delimited subtitle field
           starts a new section after a completed language list. */
        commit_tags(out,section,previous | ((*p == ':' || *p == '=') ? pending : 0));
        previous = pending = 0;
        section = -1;
        continue;
      }
      if (audio_marker(word)) {
        if (*p != ':' && *p != '=' && section >= 0) out->explicitAudio |= previous | pending;
        previous = pending = 0;
        section = 1;
        continue;
      }
      if (section < 0) continue;
      int shortCode = section || start == text || strchr("[(/+|,", start[-1]) ||
                      (n < 4 && isupper((unsigned char)start[0]) && isupper((unsigned char)start[1]));
      if (!section && n <= 3 && (!strcasecmp(word,"us") || !strcasecmp(word,"it") ||
          !strcasecmp(word,"is") || !strcasecmp(word,"no") || !strcasecmp(word,"hi") ||
          !strcasecmp(word,"id") || !strcasecmp(word,"he") || !strcasecmp(word,"se")))
        shortCode = (start == text && !*p) || (start > text && strchr("[(/+|,",start[-1]));
      tag = language(word, shortCode, metadata);
      if (tag && !section && title_word(start,p,text)) tag = 0;
      /* In en-US and el-GR the second part is a region, not another track. */
      if (tag && n == 2 && (*p == '-' || *p == '_') && isalpha((unsigned char)p[1]) &&
          isalpha((unsigned char)p[2]) && !letter(p[3]) &&
          (!strncasecmp(p+1,"US",2) || !strncasecmp(p+1,"GB",2) || !strncasecmp(p+1,"GR",2) ||
           !strncasecmp(p+1,"BR",2) || !strncasecmp(p+1,"CA",2))) p += 3;
    }
    if (section >= 0 && tag) {
      previous |= pending;
      pending = tag;
    }
  }
  commit_tags(out,section,previous | pending);
}

static void field(Evidence *e, const cJSON *v) {
  if (cJSON_IsString(v)) scan(e,v->valuestring,1);
  else if (cJSON_IsObject(v)) {
    const cJSON *s = cJSON_GetObjectItemCaseSensitive(v, "language");
    if (!s) s = cJSON_GetObjectItemCaseSensitive(v, "lang");
    if (!s) s = cJSON_GetObjectItemCaseSensitive(v, "code");
    if (cJSON_IsString(s)) scan(e,s->valuestring,1);
  }
}
static AudioMask fields(const cJSON *obj, const cJSON *hints, const char *const *keys) {
  Evidence e = {0};
  for (int i = 0; keys[i]; ++i) {
    for (int h = 0; h < 2; ++h) {
      const cJSON *value = cJSON_GetObjectItemCaseSensitive(h ? hints : obj, keys[i]), *item;
      if (cJSON_IsArray(value)) {
        cJSON_ArrayForEach(item, value) field(&e,item);
      } else field(&e,value);
    }
  }
  return e.explicitAudio;
}
AudioMask sb_stream_audio(const cJSON *raw, const Stream *s) {
  if (raw) {
    static const char *const audio[] = {"audioLanguages","audioLanguage","audioTracks","audio",NULL};
    static const char *const langs[] = {"languages","language","lang",NULL};
    const cJSON *hints = cJSON_GetObjectItemCaseSensitive(raw,"behaviorHints");
    AudioMask tags = fields(raw,hints,audio);
    if (!tags) tags = fields(raw,hints,langs);
    if (tags) return tags;
  }
  Evidence e = {0};
  scan(&e,s->name,0);
  scan(&e,s->title,0);
  if (raw) {
    const cJSON *title = cJSON_GetObjectItemCaseSensitive(raw, "title");
    if (cJSON_IsString(title) && strcmp(title->valuestring, s->title)) scan(&e,title->valuestring,0);
  }
  scan(&e,s->filename,0);
  return e.explicitAudio ? e.explicitAudio : e.inferred;
}
