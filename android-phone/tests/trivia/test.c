/* Exercise the actual selection, async callbacks, and cache with no provider account. */
#include <assert.h>
#include "../../src/core/trivia.c"

static const char *language="en";
const char *i18n_lang(void) { return language; }
cJSON *net_json(const unsigned char *b) { return cJSON_Parse((const char *)b); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }

static struct { char url[3600]; NetCb done; void *arg; int cancelled; } queue[128];
static int n;
unsigned net_get_timeout(const char *url, int ms, NetCb cb, void *ud) {
  assert(ms>0 && ms<5000 && n<127 && !strncmp(url,"https://",8));
  ++n;
  snprintf(queue[n].url,sizeof queue[n].url,"%s",url);
  queue[n].done=cb; queue[n].arg=ud;
  return (unsigned)n;
}
void net_cancel(unsigned id) { queue[id].cancelled=1; }
static void reply(int id, int status, const char *json) {
  assert(id<=n && queue[id].done);
  queue[id].done(status,(const unsigned char *)json,strlen(json),queue[id].arg);
  queue[id].done=NULL;
}

static struct { char key[96]; unsigned char data[4096]; size_t len; } disk[64];
static int files;
unsigned char *cache_read(const char *key, long age, size_t *len) {
  for (int i=0;i<files;i++) if (!strcmp(key,disk[i].key)) {
    *len=disk[i].len;
    unsigned char *value=calloc(*len+1,1);
    memcpy(value,disk[i].data,*len); return value;
  }
  return NULL;
}
void cache_write(const char *key,const unsigned char *data,size_t len) {
  int i=0; while (i<files && strcmp(key,disk[i].key)) i++;
  if (i==files) ++files;
  assert(files<=64 && strlen(key)<sizeof disk[i].key && len<4096);
  strcpy(disk[i].key,key); memcpy(disk[i].data,data,len); disk[i].len=len;
}
#define BIND(k,v) "{\"kind\":{\"value\":\"" k "\"},\"label\":{\"value\":\"" v "\"}}"
static const char good[]="{\"results\":{\"bindings\":["
 BIND("location","Street 442") "," BIND("location","Rome") ","
 BIND("budget","20000000") "," BIND("director","Director A") ","
 BIND("writer","Director A") "," BIND("score","Composer A") ","
 BIND("cast","Plot spoiler") "," BIND("studio","https://invalid") "]}}";

int main(void) {
  trivia_prefetch("channel","tt1234567",NULL);
  trivia_prefetch("tv","xc:1:2",NULL);
  trivia_prefetch("other","tt1234567",NULL);
  trivia_prefetch("movie","tt1234567?password=private",NULL);
  trivia_start("movie","local",NULL,0);
  assert(!n && !trivia_line(8,1));
  trivia_prefetch("movie","tt1234567",NULL);
  trivia_start("movie","tt1234567","tt1234567",1);
  assert(n==1 && strstr(queue[1].url,"tt1234567") && !trivia_line(10,1));
  reply(1,200,good);
  assert(!trivia_line(1.5,1) && !trivia_line(2,0));
  assert(strstr(trivia_line(2,1),"Rome"));
  assert(strstr(trivia_line(9.4,1),"Rome") && !trivia_line(9.4,0));
  assert(strstr(trivia_line(9.5,1),"$20 million"));
  assert(strstr(trivia_line(17,1),"writing and directing"));
  assert(strstr(trivia_line(24.5,1),"Composer A"));
  assert(!trivia_line(32,1)); /* exhausted returns control to waitlines */
  trivia_start("movie","tt1234567",NULL,33); assert(strstr(trivia_line(34,1),"Rome"));
  memset(entries,0,sizeof entries); /* warm disk cache after relaunch */
  trivia_start("movie","tt1234567",NULL,35);
  assert(n==1 && strstr(trivia_line(36,1),"$20 million"));

  const char *show="tt0903747", *s5="tt0903747:3:5", *s6="tt0903747:3:6";
  trivia_start("series",show,s5,40);
  assert(n==3 && strstr(queue[2].url,"lookup/shows"));
  reply(2,200,"{\"id\":169,\"externals\":{\"imdb\":\"tt0903747\"}}");
  assert(strstr(queue[4].url,"season=3&number=5"));
  reply(3,200,good);
  reply(4,200,"{\"id\":12216,\"season\":3,\"number\":5,\"airdate\":\"2010-04-18\",\"summary\":\"Plot spoiler\"}");
  assert(strstr(queue[5].url,"12216/guestcrew"));
  assert(!trivia_line(41,1)); /* still awaiting the episode credits */
  reply(5,200,"[{\"guestCrewType\":\"Director\",\"person\":{\"name\":\"Alice\"}},{\"guestCrewType\":\"Writer\",\"person\":{\"name\":\"Anne\"}}]");
  assert(strstr(trivia_line(42,1),"Alice directed this episode from a script by Anne."));
  assert(display.current.source == MAZE);
  trivia_next("series",show,s6,79,100,1);
  trivia_next("series",show,s6,95,100,0);
  trivia_next("series",show,s6,0,0,1);
  assert(n==5);
  trivia_next("series",show,s6,80,100,1);
  trivia_next("series",show,s6,90,100,1);
  assert(n==6 && strstr(queue[6].url,"season=3&number=6"));
  assert(strstr(trivia_line(50,1),"18/04/2010"));
  trivia_start("series",show,s6,60);
  reply(6,200,"{\"id\":123,\"season\":3,\"number\":5,\"airdate\":\"2010-04-18\"}");
  assert(strstr(trivia_line(63,1),"Rome")); /* mismatched episode, series fallback */
  trivia_prefetch("series",show,"tt0903747:1:1&secret");
  assert(n==6);

  trivia_start("movie","tt1111111",NULL,70);
  trivia_start("movie","tt2222222",NULL,71);
  reply(7,200,good); /* late result from a different film */
  assert(!trivia_line(74,1));
  reply(8,503,"");
  assert(n==9 && strstr(queue[9].url,"tt2222222.json"));
  reply(9,200,"{\"meta\":{\"id\":\"tt2222222\",\"type\":\"movie\",\"description\":\"Plot spoiler\",\"awards\":\"Won 3 Oscars.\"}}");
  assert(strstr(trivia_line(75,1),"3 Oscars"));
  trivia_start("movie","tt3333333",NULL,89);
  reply(10,200,"bad json");
  reply(11,0,"");
  trivia_prefetch("movie","tt3333333",NULL);
  assert(n==11 && !trivia_line(95,1));
  language="el";
  trivia_start("movie","tt1234567",NULL,100);
  reply(12,200,good);
  assert(strstr(trivia_line(102,1),"γυρισμάτων"));
  language="fr";
  trivia_start("movie","tt1234567",NULL,110);
  assert(n==12 && !trivia_line(115,1));

  /* A delayed callback cannot poison a slot after an eviction. */
  language="en";
  for(int i=0;i<ENTRIES+3;i++) {
    char id[20]; snprintf(id,sizeof id,"tt%d",5000000+i);
    trivia_start("movie",id,NULL,120+i);
  }
  assert(queue[13].cancelled);
  for(int i=13;i<n;i++) reply(i,200,good);
  assert(!trivia_line(145,1));
  reply(n,200,good); assert(strstr(trivia_line(146,1),"Rome"));
  puts("Trivia checks passed");
  return 0;
}
