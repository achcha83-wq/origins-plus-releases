/* Loading trivia. Accept only structured production data, never a plot summary,
   review, character, guest cast, episode title or an arbitrary piece of prose. */
#include "core/trivia.h"
#include "core/net.h"
#include "core/json.h"
#include "core/store.h"
#include "core/addons.h"
#include "core/i18n.h"
#include <stdio.h>
#include <string.h>
#include <time.h>
#include <stdarg.h>

enum { ENTRIES = 12, LIMIT = 5, KEY = 64, TEXT = 320 };
enum Source { WIKI, CINE, MAZE };
typedef struct { char text[TEXT]; int source; } Fact;
typedef struct {
  char key[KEY], imdb[16];
  int series, season, episode, greek, count, cursor;
  Fact facts[LIMIT];
  char airdate[11];
  unsigned request, stamp;
  time_t retry;
} Entry;
static Entry entries[ENTRIES];
static unsigned serial;
static struct {
  char title[KEY], episode[KEY];
  double start, until;
  int shown, episodeShown, titleShown;
  Fact current;
} display;

static int number(const char **p) {
  int n = 0;
  if (**p < '0' || **p > '9') return -1;
  while (**p >= '0' && **p <= '9') {
    n = n*10 + *(*p)++ - '0';
    if (n > 9999) return -1;
  }
  return n;
}

/* Do not pass arbitrary addon identifiers or URLs to a metadata service. */
static int target(Entry *e, const char *type, const char *id, const char *vid) {
  if (!type || !id || strncmp(id,"tt",2)) return 0;
  size_t n = strlen(id);
  if (n < 9 || n > 12 || strspn(id+2,"0123456789") != n-2) return 0;
  e->series = !strcmp(type,"series");
  if (!e->series && strcmp(type,"movie")) return 0;
  const char *lang = i18n_lang();
  e->greek = lang && !strcmp(lang,"el");
  if (lang && *lang && !e->greek && strcmp(lang,"en")) return 0;
  strcpy(e->imdb,id);
  if (e->series && vid && *vid && strcmp(vid,id)) {
    if (strncmp(vid,id,n) || vid[n] != ':') return 0;
    const char *p = vid+n+1;
    e->season = number(&p);
    if (e->season < 1 || *p++ != ':') return 0;
    e->episode = number(&p);
    if (e->episode < 1 || *p) return 0;
  }
  snprintf(e->key,KEY,"facts-v2-%s-%s-%s-%d-%d",e->greek?"el":"en",type,id,e->season,e->episode);
  return 1;
}

static Entry *lookup(const char *key) {
  if (!*key) return NULL;
  for (int i=0; i<ENTRIES; i++) if (!strcmp(entries[i].key,key)) return entries+i;
  return NULL;
}

static int clean(const char *s, size_t limit) {
  if (!s || !*s || strlen(s) > limit || strpbrk(s,"<>[]{}\\|") || strstr(s,"://")) return 0;
  for (const unsigned char *p=(const unsigned char *)s; *p; ++p) if (*p < 32 || *p == 127) return 0;
  return 1;
}

static void add(Entry *e, int source, const char *fmt, ...) {
  if (e->count >= LIMIT) return;
  Fact *f = e->facts+e->count;
  va_list args; va_start(args,fmt);
  int n = vsnprintf(f->text,TEXT,fmt,args); va_end(args);
  if (n < 1 || n >= TEXT || !clean(f->text,TEXT-1)) return;
  for (int i=0; i<e->count; ++i) if (!strcmp(e->facts[i].text,f->text)) return;
  f->source = source;
  ++e->count;
}

/* The normal, size-limited TV file cache stores only the facts and their sources.
   The cursor is separate so resuming does not keep extending the facts' age. */
static void finish(Entry *e) {
  e->request = 0;
  e->retry = time(NULL) + (e->count ? 7*86400 : 300);
  if (!e->count) return;
  cJSON *a = cJSON_CreateArray();
  for (int i=0;i<e->count;++i) {
    cJSON *obj = cJSON_CreateObject();
    cJSON_AddNumberToObject(obj,"source",e->facts[i].source);
    cJSON_AddStringToObject(obj,"fact",e->facts[i].text);
    cJSON_AddItemToArray(a,obj);
  }
  char *raw = cJSON_PrintUnformatted(a);
  if (raw) cache_write(e->key,(unsigned char *)raw,strlen(raw));
  free(raw); cJSON_Delete(a);
}

static void read_cache(Entry *e) {
  size_t len;
  unsigned char *raw = cache_read(e->key,7*86400,&len);
  if (!raw) return;
  cJSON *a = len<4096 ? cJSON_Parse((char *)raw) : NULL;
  free(raw);
  if (cJSON_IsArray(a)) {
    const cJSON *it;
    cJSON_ArrayForEach(it,a) {
      double source=js_num(it,"source",-1);
      const char *t=js_str(it,"fact",NULL);
      if ((source==WIKI || source==CINE || source==MAZE) && clean(t,TEXT-1))
        add(e,(int)source,"%s",t);
    }
  }
  cJSON_Delete(a);
  if (e->count) e->retry=time(NULL)+7*86400;
}

static const char *name(const char *s) {
  return clean(s,76) && !strchr(s,'?') && !strchr(s,'!') ? s : NULL;
}
static const char *field(const cJSON *row, const char *key) {
  return js_str(js_obj(row,key),"value","");
}

static void wiki_facts(Entry *e, const cJSON *j) {
  const cJSON *rows = js_arr(js_obj(j,"results"),"bindings"), *r;
  const char *place=NULL, *country=NULL, *other=NULL, *actor=NULL;
  const char *score=NULL, *camera=NULL, *edit=NULL, *based=NULL, *studio=NULL, *dual=NULL;
  long budget=0;
  cJSON_ArrayForEach(r,rows) {
    const char *k=field(r,"kind"), *v=name(field(r,"label"));
    if (!v) continue;
    if (!strcmp(k,"location") && strlen(v)<=44 && !strpbrk(v,"0123456789")) {
      const char *where=field(r,"country");
      if (!place || (!*country && *where)) { place=v; country=where; }
      else if (!other && *country && *where && strcmp(where,country) && strcmp(place,v)) other=v;
    } else if (!strcmp(k,"budget") && !e->series && strlen(v)<=9 && strspn(v,"0123456789")==strlen(v)) {
      budget=strtol(v,NULL,10);
    } else if (!strcmp(k,"both")) actor=v;
    else if (!strcmp(k,"score")) score=v;
    else if (!strcmp(k,"camera")) camera=v;
    else if (!strcmp(k,"edit")) edit=v;
    else if (!strcmp(k,"based")) based=v;
    else if (!strcmp(k,"studio")) studio=v;
    else if (!strcmp(k,"director")) {
      const cJSON *w;
      cJSON_ArrayForEach(w,rows)
        if (!strcmp(field(w,"kind"),"writer") && !strcmp(field(w,"label"),v)) { dual=v; break; }
    }
  }
  int gr=e->greek;
  if (actor) add(e,WIKI,gr?"Στο καστ αλλά και στη σκηνοθεσία συναντάμε το όνομα %s.":"%s worked on both sides of the camera, acting and directing.",actor);
  if (other) add(e,WIKI,gr?"Τα γυρίσματα έγιναν σε διαφορετικές χώρες, σε τοποθεσίες όπως %s και %s.":"The crew crossed borders to film in locations including %s and %s.",place,other);
  else if (place) add(e,WIKI,gr?"Μία από τις τοποθεσίες γυρισμάτων ήταν %s.":"The crew filmed on location in %s.",place);
  if (budget>=2000000 && !(budget%1000000))
    add(e,WIKI,gr?"Ο προϋπολογισμός της ταινίας έφτασε τα %ld εκατομμύρια δολάρια.":"The film had a reported production budget of $%ld million.",budget/1000000);
  if (dual) add(e,WIKI,gr?"Στη σκηνοθεσία και στο σενάριο συναντάμε το ίδιο όνομα, %s.":"%s has both writing and directing credits on this production.",dual);
  if (based) add(e,WIKI,gr?"Η παραγωγή βασίστηκε στο έργο «%s».":"This production was adapted from “%s”.",based);
  if (score) add(e,WIKI,gr?"Στους συντελεστές της μουσικής συναντάμε το όνομα %s.":"%s composed music for this production.",score);
  if (camera && edit && !strcmp(camera,edit))
    add(e,WIKI,gr?"Στη φωτογραφία και στο μοντάζ συναντάμε το ίδιο όνομα, %s.":"%s worked on both cinematography and editing.",camera);
  else {
    if (camera) add(e,WIKI,gr?"Στους συντελεστές της διεύθυνσης φωτογραφίας περιλαμβάνεται το όνομα %s.":"%s worked as director of photography on this production.",camera);
    if (edit) add(e,WIKI,gr?"Στους συντελεστές του μοντάζ συναντάμε το όνομα %s.":"%s was among the editors who cut the footage.",edit);
  }
  if (studio) add(e,WIKI,gr?"Στην παραγωγή συμμετείχε η εταιρεία %s.":"%s was one of the production companies behind the project.",studio);
}

static const char *first(const cJSON *m, const char *k) {
  const cJSON *x=cJSON_GetArrayItem(js_arr(m,k),0);
  return cJSON_IsString(x) ? name(x->valuestring) : NULL;
}
static void cinema_facts(Entry *e, const cJSON *j) {
  const cJSON *m=js_obj(j,"meta");
  if (strcmp(js_str(m,"imdb_id",js_str(m,"id","")),e->imdb) ||
      strcmp(js_str(m,"type",""),e->series?"series":"movie")) return;
  const char *d=first(m,"director"), *w=first(m,"writer"), *a=first(m,"cast");
  const char *awards=js_str(m,"awards","");
  int gr=e->greek;
  if (*awards && !strncmp(awards,"Won ",4)) {
    const char *p=awards+4;
    int n=number(&p);
    if (n>0 && !(gr && n==1) && (!strncmp(p," Oscar",6) || !strncmp(p," Primetime Emmy",15)))
      add(e,CINE,gr?"Η παραγωγή κέρδισε %d βραβεία %s.":"The production won %d %s.",n,
          !strncmp(p," Oscar",6)?(n==1||gr?"Oscar":"Oscars"):(n==1||gr?"Primetime Emmy":"Primetime Emmys"));
  }
  if (d && a && !strcmp(a,d)) add(e,CINE,gr?"Στο καστ και στη σκηνοθεσία συναντάμε το ίδιο όνομα, %s.":"%s worked on both sides of the camera, directing and acting.",d);
  if (d && w && !strcmp(d,w)) add(e,CINE,gr?"Στη σκηνοθεσία και στο σενάριο συναντάμε το ίδιο όνομα, %s.":"%s has both writing and directing credits on this production.",d);
  else if (d) add(e,CINE,gr?"Τη σκηνοθεσία υπογράφει και το όνομα %s.":"The directing credits include %s.",d);
  if (w && (!d || strcmp(w,d))) add(e,CINE,gr?"Στους σεναριογράφους περιλαμβάνεται το όνομα %s.":"The writing credits include %s.",w);
}

static int date_ok(const char *s) {
  if (strlen(s)!=10 || s[4]!='-' || s[7]!='-') return 0;
  for (int i=0; i<10; ++i) if (i!=4 && i!=7 && (s[i]<'0'||s[i]>'9')) return 0;
  return atoi(s)>=1900 && atoi(s+5)>=1 && atoi(s+5)<=12 && atoi(s+8)>=1 && atoi(s+8)<=31;
}
static void crew_facts(Entry *e, const cJSON *j) {
  const cJSON *r;
  const char *d=NULL,*w=NULL;
  if (!cJSON_IsArray(j)) return;
  cJSON_ArrayForEach(r,j) {
    const char *role=js_str(r,"guestCrewType",""), *v=name(js_str(js_obj(r,"person"),"name",""));
    if (!strcmp(role,"Director")) d=v;
    if (!strcmp(role,"Writer")) w=v;
  }
  if (!d && !w) return;
  if (d && w && !strcmp(d,w)) add(e,MAZE,e->greek?"Σενάριο και σκηνοθεσία αυτού του επεισοδίου φέρουν την υπογραφή %s.":"%s both wrote and directed this episode.",d);
  else if (d && w) add(e,MAZE,e->greek?"Σκηνοθεσία επεισοδίου — %s. Σενάριο — %s.":"%s directed this episode from a script by %s.",d,w);
  else if (d) add(e,MAZE,e->greek?"Τη σκηνοθεσία του επεισοδίου υπογράφει %s.":"%s directed this episode.",d);
  else add(e,MAZE,e->greek?"Το σενάριο του επεισοδίου υπογράφει %s.":"%s wrote this episode.",w);
}

enum Stage { PRODUCTION, BACKUP, SHOW, EPISODE, CREW };
typedef struct { Entry *entry; unsigned stamp; enum Stage stage; } Request;
static void received(int status, const unsigned char *body, size_t len, void *ud);
static void fetch(Entry *e, enum Stage stage, const char *url) {
  Request *r=malloc(sizeof *r);
  if (!r) { finish(e); return; }
  *r=(Request){e,e->stamp,stage};
  e->request=net_get_timeout(url,4500,received,r);
  if (!e->request) { free(r); finish(e); }
}

static void production(Entry *e) {
  char query[1100], url[3500]="https://query.wikidata.org/sparql?format=json&query=";
  snprintf(query,sizeof query,
    "SELECT ?kind ?label ?country WHERE { ?film wdt:P345 \"%s\". { VALUES (?p ?kind) { "
    "(wdt:P86 \"score\") (wdt:P344 \"camera\") "
    "(wdt:P1040 \"edit\") (wdt:P57 \"director\") (wdt:P58 \"writer\") "
    "(wdt:P144 \"based\") (wdt:P272 \"studio\") } "
    "?film ?p ?v. ?v rdfs:label ?label. FILTER(LANG(?label)=\"en\") } "
    "UNION { ?film wdt:P915 ?v. ?v rdfs:label ?label. FILTER(LANG(?label)=\"en\") "
    "OPTIONAL { ?v wdt:P17 ?country } BIND(\"location\" AS ?kind) } "
    "UNION { ?film wdt:P57 ?v; wdt:P161 ?v. ?v rdfs:label ?label. "
    "FILTER(LANG(?label)=\"en\") BIND(\"both\" AS ?kind) } "
    "UNION { ?film p:P2130/psv:P2130 ?b. ?b wikibase:quantityAmount ?label; "
    "wikibase:quantityUnit wd:Q4917. BIND(\"budget\" AS ?kind) } } LIMIT 96",e->imdb);
  size_t n=strlen(url);
  addon_urlenc(query,url+n,sizeof url-n);
  fetch(e,PRODUCTION,url);
}

static int ident(const cJSON *j) {
  double v=js_num(j,"id",0);
  return v>0 && v<100000000 && v==(int)v ? (int)v : 0;
}
static void episode(Entry *e, int show) {
  char url[192];
  snprintf(url,sizeof url,"https://api.tvmaze.com/shows/%d/episodebynumber?season=%d&number=%d",
           show,e->season,e->episode);
  fetch(e,EPISODE,url);
}

static void received(int status, const unsigned char *body, size_t len, void *ud) {
  Request r=*(Request *)ud;
  free(ud);
  Entry *e=r.entry;
  if (e->stamp!=r.stamp) return;
  e->request=0;
  cJSON *j=status==200 && body && len && len<=2*1024*1024 ? net_json(body) : NULL;
  char url[192];
  switch (r.stage) {
    case PRODUCTION:
      wiki_facts(e,j);
      if (e->count<3) {
        snprintf(url,sizeof url,"https://v3-cinemeta.strem.io/meta/%s/%s.json",
                 e->series?"series":"movie",e->imdb);
        fetch(e,BACKUP,url);
      }
      break;
    case BACKUP: cinema_facts(e,j); break;
    case SHOW:
      if (ident(j) && !strcmp(js_str(js_obj(j,"externals"),"imdb",""),e->imdb)) {
        char key[64], value[24];
        snprintf(key,sizeof key,"maze-v1-%s",e->imdb);
        snprintf(value,sizeof value,"%d",ident(j));
        cache_write(key,(unsigned char *)value,strlen(value));
        episode(e,ident(j));
      }
      break;
    case EPISODE:
      if (ident(j) && js_num(j,"season",-1)==e->season && js_num(j,"number",-1)==e->episode) {
        const char *date=js_str(j,"airdate","");
        if (date_ok(date)) {
          char today[16]; time_t t=time(NULL); struct tm tm;
          gmtime_r(&t,&tm); strftime(today,sizeof today,"%Y-%m-%d",&tm);
          /* Hold the date until the crew lookup completes. Never reorder an
             already displayed fact when another response lands. */
          if (strcmp(date,today)<0) strcpy(e->airdate,date);
        }
        snprintf(url,sizeof url,"https://api.tvmaze.com/episodes/%d/guestcrew",ident(j));
        fetch(e,CREW,url);
      }
      break;
    case CREW:
      crew_facts(e,j);
      if (*e->airdate) {
        const char *date=e->airdate;
        add(e,MAZE,e->greek?"Η πρώτη προβολή του επεισοδίου έγινε στις %02d/%02d/%d.":"This episode first aired on %02d/%02d/%d.",
            atoi(date+8),atoi(date+5),atoi(date));
      }
      break;
  }
  if (j) net_json_free(j);
  if (!e->request) finish(e);
}

static void ensure(Entry *spec) {
  Entry *e=lookup(spec->key);
  if (e && (e->request || time(NULL)<e->retry)) return;
  if (!e) {
    for (int i=0;i<ENTRIES;++i) {
      Entry *candidate=entries+i;
      if (!strcmp(candidate->key,display.title) && *display.title) continue;
      if (!strcmp(candidate->key,display.episode) && *display.episode) continue;
      if (!e || candidate->stamp<e->stamp) e=candidate;
    }
  }
  if (!e) return;
  if (e->request) net_cancel(e->request);
  *e=*spec; e->stamp=++serial;
  read_cache(e);
  char key[96];
  snprintf(key,sizeof key,"%s-cursor",e->key);
  size_t len;
  unsigned char *cursor=cache_read(key,30*86400,&len);
  if (cursor && len==1 && *cursor<LIMIT) e->cursor=*cursor;
  free(cursor);
  if (e->count) return;
  if (!e->episode) { production(e); return; }
  snprintf(key,sizeof key,"maze-v1-%s",e->imdb);
  unsigned char *saved=cache_read(key,30*86400,&len);
  int show=saved && len>0 && len<9 && strspn((char *)saved,"0123456789")==len ? atoi((char *)saved) : 0;
  free(saved);
  if (show) episode(e,show);
  else {
    char url[112];
    snprintf(url,sizeof url,"https://api.tvmaze.com/lookup/shows?imdb=%s",e->imdb);
    fetch(e,SHOW,url);
  }
}

static void plan(const char *type, const char *id, const char *vid, int playing) {
  Entry title={0}, ep={0};
  if (!target(&title,type,id,NULL)) return;
  int has=title.series && target(&ep,type,id,vid) && ep.episode;
  if (playing) {
    strcpy(display.title,title.key);
    if (has) strcpy(display.episode,ep.key);
  }
  if (has) ensure(&ep);
  ensure(&title);
}
void trivia_prefetch(const char *type, const char *id, const char *vid) {
  plan(type,id,vid,0);
}
void trivia_start(const char *type, const char *id, const char *vid, double now) {
  memset(&display,0,sizeof display);
  display.start=now;
  plan(type,id,vid,1);
}
void trivia_next(const char *type, const char *id, const char *vid, double position,
                 double duration, int autoplay) {
  if (!autoplay || !(duration>0 && position>=duration*0.8) || !vid || !*vid) return;
  trivia_prefetch(type,id,vid);
}

static int pick(Entry *e, int *used) {
  if (!e || !e->count || *used>=e->count) return 0;
  display.current=e->facts[e->cursor%e->count];
  ++*used;
  e->cursor=(e->cursor+1)%e->count;
  char key[96]; snprintf(key,sizeof key,"%s-cursor",e->key);
  unsigned char next=(unsigned char)e->cursor;
  cache_write(key,&next,1);
  return 1;
}
const char *trivia_line(double now, int eligible) {
  if (!eligible || !*display.title || now-display.start<0.65) return NULL;
  if (display.current.text[0] && now<display.until) return display.current.text;
  if (display.shown>=LIMIT) return NULL;
  Entry *episodeEntry=lookup(display.episode);
  /* Allow a short head start for the episode before showing a series fact. */
  if (!display.shown && episodeEntry && episodeEntry->request && now-display.start<2.25) return NULL;
  if (!pick(episodeEntry,&display.episodeShown) && !pick(lookup(display.title),&display.titleShown)) return NULL;
  ++display.shown;
  display.until=now+7.5;
  return display.current.text;
}
