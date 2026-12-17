void op_status(int feature, int value) { (void)feature; (void)value; }
/* Run against local fixtures only. Exercise the same parser and guide callback as the TV. */
#include <assert.h>
#include "../../src/core/xtream.c"
#include <sys/stat.h>

static char local_dir[] = "/tmp/guide-XXXXXX";
const char *store_data_dir(void) { return local_dir; }
cJSON *store_read_json(const char *file, int *bad) {
  char buf[2048];
  FILE *fp = fopen(file, "r");
  if (!fp) return NULL;
  size_t n = fread(buf, 1, sizeof buf-1, fp);
  fclose(fp);
  buf[n] = 0;
  return cJSON_Parse(buf);
}
static void device_settings(void) {
  assert(mkdtemp(local_dir));
  assert(!xc_configured() && !xc_account()->uk_gr_only);
  FILE *legacy = fopen(account_path(), "w");
  assert(legacy);
  fputs("{\"server\":\"https://example.invalid\",\"username\":\"demo\",\"password\":\"test\"}", legacy);
  fclose(legacy);
  loaded = 0;
  assert(xc_configured() && !xc_account()->uk_gr_only);
  xc_initial_guide("{\"parameters\":{\"guideCountries\":\"uk-gr\"}}");
  assert(xc_account()->uk_gr_only);
  XcAccount a = *xc_account();
  a.uk_gr_only = 1;
  assert(save(&a));
  struct stat st;
  assert(!stat(account_path(), &st) && (st.st_mode & 0777) == 0600);
  loaded = 0;
  assert(xc_account()->uk_gr_only && !strcmp(xc_account()->pass, "test"));
  a.uk_gr_only = 0;
  assert(save(&a));
  loaded = 0;
  xc_initial_guide("{\"guideCountries\":\"uk-gr\"}");
  assert(!xc_account()->uk_gr_only);
  unlink(account_path());
  assert(!rmdir(local_dir));
  release(&catalog);
}


static int reject;
unsigned char *net_fetch_sync(const char *url, size_t *len, int *status, int timeout) {
  assert(strstr(url, "/player_api.php?username=a%2Bb&password=c%2Fd"));
  const char *reply = "{\"user_info\":{\"auth\":\"1\",\"status\":\"Active\",\"allowed_output_formats\":[\"ts\"]}}";
  if (reject) reply = "{\"user_info\":{\"auth\":0}}";
  else if (strstr(url, "action=get_live_categories"))
    reply = "[{\"category_id\":1,\"category_name\":\"UK| News\"},"
             "{\"category_id\":\"2\",\"category_name\":\"GR| General\"},"
             "{\"category_id\":3,\"category_name\":\"CY| General\"},"
             "{\"category_id\":4,\"category_name\":\"IR| Ireland\"}]";
  else if (strstr(url, "action=get_live_streams"))
    reply = "[{\"stream_id\":10,\"category_id\":\"1\",\"name\":\"UK| News\",\"epg_channel_id\":\"news\"},"
             "{\"stream_id\":\"20\",\"category_id\":2,\"name\":\"GR| Αθήνα\"},"
             "{\"stream_id\":21,\"category_id\":2,\"name\":\"Local FM\"},"
             "{\"stream_id\":22,\"category_id\":2,\"name\":\"## Sports ##\"},"
             "{\"stream_id\":23,\"category_id\":1,\"name\":\"UK| NO EVENT\"},"
             "{\"stream_id\":30,\"category_id\":3,\"name\":\"GR| Outside\"},"
             "{\"stream_id\":40,\"category_id\":4,\"name\":\"Ireland\"}]";
  *status = 200;
  *len = strlen(reply);
  return (unsigned char *)strdup(reply);
}

int hproxy_live_url(const char *url, char *out, size_t cap) {
  assert(!strcmp(url, "https://example.invalid/live/a%2Bb/c%2Fd/20.ts"));
  snprintf(out, cap, "http://127.0.0.1:1234/s/1/20.ts");
  return 1;
}

cJSON *net_json(const unsigned char *data) { return cJSON_Parse((const char *)data); }
void net_json_free(cJSON *j) { cJSON_Delete(j); }

static void hd_channels(void) {
  /* The guide is on the base stream, the picture on HD. Keep the country,
     +1 and region separate, even with inconsistent spacing or punctuation. */
  const char *list =
    "[{\"stream_id\":11,\"name\":\"GR|  ERT 1\",\"epg_channel_id\":\"ert.gr\",\"stream_icon\":\"https://example.invalid/logo\"},"
     "{\"stream_id\":12,\"name\":\"UK| ERT 1 SD\"},"
     "{\"stream_id\":20,\"name\":\"GR| ERT 1 HD\"},"
     "{\"stream_id\":21,\"name\":\"GR| EPT 1 QHD\"},"
     "{\"stream_id\":22,\"name\":\"GR| ERT 1 +1\"},"
     "{\"stream_id\":23,\"name\":\"GR| ERT 1 (NA)\"},"
     "{\"stream_id\":24,\"name\":\"GR| ERT 2\"},"
     "{\"stream_id\":25,\"name\":\"GR| ERT 2 ᴴᴰ\"},"
     "{\"stream_id\":26,\"name\":\"UK| BBC 1 HD\",\"epg_channel_id\":\"bbc.uk\"},"
     "{\"stream_id\":27,\"name\":\"UK| BBC1 HEVC FHD\"},"
     "{\"stream_id\":28,\"name\":\"[GB] bbc 1 (SD)\"},"
     "{\"stream_id\":29,\"name\":\"UK| BBC 1 Wales\"},"
     "{\"stream_id\":30,\"name\":\"UK| BBC 1 +1\"},"
     "{\"stream_id\":31,\"name\":\"UK| BBC 1 +1 [HD]\"},"
     "{\"stream_id\":32,\"name\":\"UK| Studio HDX\"},"
     "{\"stream_id\":33,\"name\":\"UK| Studio\"}]";
  catalog.account = (XcAccount){.host="https://example.invalid", .user="a+b", .pass="c/d"};
  strcpy(catalog.prefix, "xc:demo:");
  assert(channels(&catalog, list, strlen(list)));
  const int ids[] = {20,12,22,23,25,26,29,31,32,33};
  assert(catalog.count == (int)(sizeof ids / sizeof ids[0]) && catalog.alias_count == 6);
  for (int i = 0; i < catalog.count; ++i) assert(catalog.channels[i].id == ids[i]);
  assert(catalog.channels[0].guide && catalog.channels[0].epg_id == 11 && catalog.channels[0].logo);
  assert(catalog.channels[5].epg_id == 26 && catalog.channels[5].guide);
  assert(xc_alias_index("xc:demo:11") == 0 && xc_alias_index("xc:demo:21") == 0);
  assert(xc_alias_index("xc:demo:24") == 4 && xc_alias_index("xc:demo:28") == 5);
  assert(xc_alias_index("xc:other:11") < 0 && xc_alias_index("xc:demo:11junk") < 0);
  assert(!xc_matches("xc:demo:11") && xc_matches("xc:demo:20"));
  LiveCh row;
  Stream stream;
  xc_channel(xc_alias_index("xc:demo:11"), &row);
  assert(!strcmp(row.name, "GR| ERT 1 HD") && xc_stream(row.id, &stream));
  release(&catalog);

  /* Recount after merging across provider categories. Do not collapse
     stations that have only SD, only HD, or only unlabelled feeds. */
  catalog.group_count = 3;
  catalog.groups = calloc(3, sizeof *catalog.groups);
  for (int i = 0; i < 3; ++i) { catalog.groups[i].id = i+1; catalog.groups[i].region = 1; }
  const char *groups =
    "[{\"stream_id\":1,\"category_id\":1,\"name\":\"UK| Sport SD\"},"
     "{\"stream_id\":2,\"category_id\":2,\"name\":\"UK| Sport HD\"},"
     "{\"stream_id\":3,\"category_id\":2,\"name\":\"UK| Sport Full HD\"},"
     "{\"stream_id\":4,\"category_id\":2,\"name\":\"UK| News 1080p\"},"
     "{\"stream_id\":5,\"category_id\":3,\"name\":\"UK| News HEVC\"},"
     "{\"stream_id\":6,\"category_id\":3,\"name\":\"UK| Local SD\"},"
     "{\"stream_id\":7,\"category_id\":3,\"name\":\"UK| Local\"},"
     "{\"stream_id\":8,\"category_id\":3,\"name\":\"UK| Movies HD\"},"
     "{\"stream_id\":9,\"category_id\":3,\"name\":\"UK| Movies FHD\"}]";
  assert(channels(&catalog, groups, strlen(groups)));
  assert(catalog.count == 6 && catalog.channels[0].id == 3 && catalog.channels[1].id == 4);
  assert(catalog.group_count == 2 && catalog.groups[0].id == 2 && catalog.groups[0].count == 2);
  assert(catalog.groups[1].count == 4);
  release(&catalog);
}

static void greek_kids(void) {
  catalog.group_count = 3;
  catalog.groups = calloc(3, sizeof *catalog.groups);
  catalog.groups[0] = (XcCategory){.id=41, .region=2, .name="GR| ΠΑΙΔΙΚΆ"};
  catalog.groups[1] = (XcCategory){.id=62, .region=2, .name="GR| Cinema"};
  catalog.groups[2] = (XcCategory){.id=83, .region=1, .name="UK| Kids"};
  const char *rows =
    "[{\"stream_id\":1,\"category_id\":41,\"name\":\"GR| Nickelodeon HD\"},"
     "{\"stream_id\":2,\"category_id\":83,\"name\":\"UK| Nickelodeon HD\"},"
     "{\"stream_id\":3,\"category_id\":62,\"name\":\"GR| Cosmote Kids 1 4K\"},"
     "{\"stream_id\":4,\"category_id\":62,\"name\":\"GR| Cosmote Drama 1 4K\"},"
     "{\"stream_id\":5,\"category_id\":41,\"name\":\"GR| Smile TV SD\"},"
     "{\"stream_id\":6,\"category_id\":62,\"name\":\"GR| Smile TV HD\"},"
     "{\"stream_id\":7,\"category_id\":41,\"name\":\"##### [GR] KIDS #####\"}]";
  assert(channels(&catalog, rows, strlen(rows)));
  assert(catalog.count == 5);
  assert(catalog.channels[0].kids_gr && !catalog.channels[1].kids_gr);
  assert(catalog.channels[2].kids_gr && !catalog.channels[3].kids_gr);
  assert(catalog.channels[4].kids_gr && catalog.channels[4].id == 6);
  release(&catalog);
}

const char *plat_asset_dir(void) { return "/assets"; }

static void greek_star_logo(void) {
  catalog.account = (XcAccount){.user="fixture-user", .pass="fixture-pass"};
  const char *rows =
    "[{\"stream_id\":1,\"name\":\"GR| STAR\",\"epg_channel_id\":\"Star.gr\"},"
     "{\"stream_id\":2,\"num\":55,\"name\":\"GR| STAR HD\",\"stream_icon\":\"https://test.invalid/GREECENEW/STAR.png?x=1\"},"
     "{\"stream_id\":3,\"name\":\"GR| START TV\",\"stream_icon\":\"https://test.invalid/GREECENEW/START.png\"},"
     "{\"stream_id\":4,\"name\":\"UK| STAR HD\",\"stream_icon\":\"https://test.invalid/GREECENEW/STAR.png\"},"
     "{\"stream_id\":5,\"name\":\"GR| STAR DRAMA\",\"stream_icon\":\"https://test.invalid/GREECENEW/STAR.png\"}]";
  assert(channels(&catalog, rows, strlen(rows)));
  assert(catalog.count == 4);
  const XcChannel *c = catalog.channels;
  assert(c->id == 2 && c->number == 55 && c->guide && c->epg_id == 1);
  assert(!strcmp(c->logo, "file:///assets/guide/star-gr.png"));
  assert(!strcmp(c[1].logo, "https://test.invalid/GREECENEW/START.png"));
  assert(!strcmp(c[2].logo, "https://test.invalid/GREECENEW/STAR.png"));
  assert(!strcmp(c[3].logo, "https://test.invalid/GREECENEW/STAR.png"));
  release(&catalog);
}

static void guide_cache_test(void) {
  char tmp[1300], path[1250], *dir=local_dir;
  strcpy(dir,"/tmp/guide-XXXXXX");
  assert(mkdtemp(dir));
  catalog.account=(XcAccount){.host="https://example.invalid",.user="fixture-user",.pass="fixture-pass",.uk_gr_only=1};
  make_prefix(&catalog);
  const char *entries="[{\"stream_id\":77,\"name\":\"UK| One\",\"stream_icon\":\"https://cdn.invalid/logo?token=secret\"},"
                       "{\"stream_id\":78,\"name\":\"UK| One HD\"},{\"stream_id\":79,\"name\":\"GR| Test\"}]";
  assert(channels(&catalog,entries,strlen(entries)) && catalog.count==2 && catalog.alias_count==1);
  stage_guide(tmp,&catalog);
  guide_path(path,0);
  assert(!rename(tmp,path));
  struct stat st;
  assert(!stat(path,&st) && (st.st_mode&0777)==0600);
  FILE *f=fopen(path,"r+b"); assert(f);
  char bytes[4096]={0};
  size_t size=fread(bytes,1,sizeof bytes,f);
  assert(size && !memmem(bytes,size,"fixture",7) && !memmem(bytes,size,"secret",6));
  XcCatalog clone={.account=catalog.account};
  assert(restore_guide(&clone));
  assert(clone.count==2 && clone.channels[0].id==78 && !clone.channels[0].logo &&
         clone.alias_count==1 && clone.aliases[0].source==77);
  release(&clone);
  clone.account=catalog.account;
  clone.account.uk_gr_only=0;
  assert(!restore_guide(&clone));
  clone.account=catalog.account;
  strcpy(clone.account.user,"another");
  assert(!restore_guide(&clone));
  clone.account=catalog.account;
  GuideHeader h=guide_header(&catalog);
  h.saved-=XC_GUIDE_TTL;
  rewind(f); assert(fwrite(&h,sizeof h,1,f)==1 && !fflush(f));
  assert(!restore_guide(&clone));
  h.saved=time(NULL);
  rewind(f); assert(fwrite(&h,sizeof h,1,f)==1 && !fflush(f));
  assert(!ftruncate(fileno(f),sizeof h+2) && !fclose(f));
  assert(!restore_guide(&clone) && !clone.count);
  time_t now=time(NULL);
  cache[0].id=78;
  cache[0].schedule.count=2;
  cache[0].schedule.shows[0]=(XcShow){now-200,now-10,"Finished"};
  cache[0].schedule.shows[1]=(XcShow){now-10,now+600,"Playing"};
  keep_page(cache);
  memset(cache,0,sizeof cache); restore_pages();
  assert(cache[0].id==78 && cache[0].schedule.count==1 && !strcmp(cache[0].schedule.shows[0].title,"Playing"));
  guide_path(path,1);
  f=fopen(path,"r+b"); assert(f);
  GuidePage page;
  assert(fread(&page,sizeof page,1,f)==1);
  page.saved-=XC_EPG_TTL;
  rewind(f); assert(fwrite(&page,sizeof page,1,f)==1 && !fclose(f));
  memset(cache,0,sizeof cache); restore_pages();
  assert(!cache[0].id && access(path,F_OK)!=0);
  forget_guide();
  assert(!rmdir(dir));
  release(&catalog);
  puts("Private cache round trip, filter/account isolation, expiry and corruption passed");
}
static void status_test(void) {
  assert(xc_http(429)==XC_BUSY && xc_http(403)==XC_DENIED && xc_http(503)==XC_CHANNEL);
  assert(xc_reason("maximum connections reached")==XC_LIMIT);
  assert(xc_reason("Subscription expired")==XC_EXPIRED);
  assert(!xc_reason("Forbidden"));
  cJSON *info=cJSON_Parse("{\"status\":\"Active\",\"active_cons\":\"1\",\"max_connections\":1}");
  assert(!xc_account_reason(info,XC_UNKNOWN,time(NULL)));
  assert(xc_account_reason(info,XC_DENIED,time(NULL))==XC_LIMIT);
  cJSON_AddStringToObject(info,"exp_date","1000");
  assert(xc_account_reason(info,XC_DENIED,time(NULL))==XC_EXPIRED);
  cJSON_Delete(info);
  assert(xc_retry_delay(XC_UNKNOWN,0,0)==1.5 && !xc_retry_delay(XC_UNKNOWN,0,1));
  assert(xc_retry_delay(XC_OFFLINE,0,3)==10 && xc_retry_delay(XC_CHANNEL,1,5)==24);
  assert(!xc_retry_delay(XC_CHANNEL,1,6) && !xc_retry_delay(XC_EXPIRED,1,0) && !xc_retry_delay(XC_LIMIT,0,0));
  puts("Provider evidence, startup retry and bounded recovery passed");
}

int main(void) {
  status_test();
  guide_cache_test();
  strcpy(local_dir,"/tmp/guide-XXXXXX");
  greek_star_logo();
  device_settings();
  hd_channels();
  greek_kids();
  catalog.account = (XcAccount){.host="https://example.invalid", .user="a+b", .pass="c/d"};
  reject = 1;
  assert(download(&catalog) && !catalog.count);
  reject = 0;
  assert(!download(&catalog));
  /* All countries is the default, even for providers without UK/GR channels. */
  assert(catalog.count == 5 && catalog.group_count == 4 && !catalog.hls);
  assert(!catalog.channels[3].region && catalog.channels[3].id == 30);
  assert(!catalog.channels[4].region && catalog.channels[4].id == 40);
  release(&catalog);
  catalog.account = (XcAccount){.host="https://example.invalid", .user="a+b", .pass="c/d", .uk_gr_only=1};
  assert(!download(&catalog));
  assert(catalog.count == 2 && catalog.group_count == 2 && !catalog.hls);
  assert(catalog.channels[0].region == 1 && catalog.channels[0].guide);
  assert(catalog.channels[1].region == 2 && catalog.channels[1].id == 20);
  assert(!region("Great Britainish") && !region("UKRAINE") && !region("Cyprus"));
  assert(region("[GB] Local") == 1 && region("Greece / Local") == 2);
  LiveCh item;
  Stream st;
  xc_channel(1, &item);
  assert(xc_stream(item.id, &st) && !strstr(st.url, "c%2Fd"));
  snprintf(item.id, sizeof item.id, "%s30", catalog.prefix);
  assert(!xc_stream(item.id, &st));
  assert(!xc_stream("xc:another:20", &st));
  release(&catalog);
  const char *fallback = "[{\"stream_id\":7,\"name\":\"GR| News\"},{\"stream_id\":8,\"name\":\"US| News\"}]";
  assert(channels(&catalog, fallback, strlen(fallback)) && catalog.count == 2);
  release(&catalog);
  const char *world = "[{\"stream_id\":7,\"name\":\"Local News\"},"
      "{\"stream_id\":8,\"name\":\"Local News HD\",\"category_id\":92},"
      "{\"stream_id\":9,\"name\":\"Radio\",\"is_radio\":1}]";
  assert(channels(&catalog, world, strlen(world)) && catalog.count == 2);
  release(&catalog);
  catalog.account.uk_gr_only = 1;
  assert(channels(&catalog, fallback, strlen(fallback)) && catalog.count == 1);
  release(&catalog);
  assert(!channels(&catalog, "[{}", 3));
  release(&catalog);
  Slot slot = {0};
  const char *data = "{\"epg_listings\":[{\"start_timestamp\":1,\"stop_timestamp\":2},"
    "{\"start_timestamp\":\"3\",\"stop_timestamp\":\"2147483600\",\"title\":\"TmV3cw==\"},"
    "{\"start_timestamp\":4,\"stop_timestamp\":2147483600,\"title\":\"Ειδήσεις\"}]}";
  epg_ready(200, (const unsigned char *)data, strlen(data), &slot);
  assert(slot.schedule.count == 2);
  assert(!strcmp(slot.schedule.shows[0].title, "News"));
  assert(!strcmp(slot.schedule.shows[1].title, "Ειδήσεις"));
  puts("Xtream authentication, HD filtering, saved IDs, playback addresses and guide passed");
}
