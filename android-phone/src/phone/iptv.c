/* Touch guide. Channel names stay fixed while the timeline scrolls horizontally. */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "phone/phone.h"
#include "core/keys.h"
#include "core/xtream.h"
#include "ui/text.h"
#include "ui/icon.h"
#include "ui/img.h"
#include "ui/widgets.h"
#include "screens/player.h"

enum { FORM, LOADING, GUIDE, FORGET };
enum { ALL, UK, GREECE, KIDS_GR, FAV, GROUP };
static struct {
  int mode, field, tab, count, *rows;
  Scroll list, time, tabs, form;
  XcAccount draft;
  TEd edit[3];
  const char *message;
} X;

static void blur(void) {
  if (X.field >= 0) phone_keyboard(0);
  X.field = -1;
}
/* A saved password must never be reused on a different provider. */
static void server_changed(void) {
  if (strcmp(X.draft.host, xc_account()->host)) {
    memset(X.draft.pass, 0, sizeof X.draft.pass);
    ted_reset(&X.edit[2]);
  }
}
static void setup(int a, int b) {
  X.mode = FORM;
  X.draft = *xc_account();
  X.edit[0] = (TEd){ .s=X.draft.host, .cap=sizeof X.draft.host, .changed=server_changed };
  X.edit[1] = (TEd){ .s=X.draft.user, .cap=sizeof X.draft.user };
  X.edit[2] = (TEd){ .s=X.draft.pass, .cap=sizeof X.draft.pass, .kind=TED_PASS };
  for (int i=0; i<3; i++) ted_reset(&X.edit[i]);
  X.form = (Scroll){0};
  X.message = NULL;
}
static void connect_account(int a, int b) {
  blur();
  X.message = xc_connect(X.draft);
  if (!X.message) X.mode = LOADING;
}
static void choose(int tab, int b) {
  const XcCatalog *c = xc_catalog();
  if (!X.rows || tab < 0 || tab >= GROUP + c->group_count) return;
  X.count = 0;
  X.tab = tab;
  X.list = (Scroll){0};
  /* Put channels with guide identifiers first without dropping the others. */
  for (int pass=1; pass>=0; pass--) {
    for (int i=0; i<c->count; i++) {
      const XcChannel *ch = &c->channels[i];
      if (ch->guide != pass) continue;
      if ((tab == UK || tab == GREECE) && ch->region != tab) continue;
      if (tab == KIDS_GR && !ch->kids_gr) continue;
      if (tab >= GROUP && ch->category != c->groups[tab-GROUP].id) continue;
      if (tab == FAV) {
        LiveCh row;
        xc_channel(i, &row);
        if (!live_pinned(row.id)) continue;
      }
      X.rows[X.count++] = i;
    }
  }
}
static void ready(void) {
  free(X.rows);
  X.rows = calloc(xc_catalog()->count, sizeof(int));
  if (!X.rows) { setup(0,0); X.message = "Insufficient memory"; return; }
  memset(&X.draft, 0, sizeof X.draft);
  X.mode = GUIDE;
  X.tabs = X.time = (Scroll){0};
  choose(ALL,0);
}
static void enter(const void *p) {
  bg_clear();
  X.field = -1;
  setup(0,0);
  if (xc_catalog()->count) ready();
  else if (xc_configured()) connect_account(0,0);
}
static void leave(void) {
  blur();
  xc_cancel();
  free(X.rows);
  memset(&X,0,sizeof X);
}
static void tick(float dt) {
  if (X.mode == LOADING) {
    int result = xc_poll();
    if (result > 0) ready();
    if (result < 0) { X.mode = FORM; X.message = xc_error(); }
  } else if (X.mode == GUIDE && !xc_catalog()->count) setup(0,0);
}
static void forget(int confirmed, int b) {
  blur();
  if (!confirmed) { X.mode = FORGET; return; }
  xc_disconnect();
  free(X.rows);
  X.rows = NULL;
  setup(0,0);
}
static void play(int i, int b) {
  if (X.mode == GUIDE && i >= 0 && i < X.count)
    live_xtream_list(X.rows, X.count, i, 0);
}
static void favorite(int i, int b) {
  if (X.mode != GUIDE || i < 0 || i >= X.count) return;
  LiveCh ch; Item item;
  xc_channel(X.rows[i], &ch);
  live_item(&ch, &item);
  live_pin(&item, !live_pinned(ch.id));
  if (X.tab == FAV) choose(FAV,0);
}
static void edit(int i, int b) {
  X.field = i;
  X.message = NULL;
  phone_keyboard(1);
}
static void typed(const char *text) {
  if (X.field >= 0) ted_insert(&X.edit[X.field], text);
}
void iptv_backspace(void) {
  if (X.field >= 0) ted_backspace(&X.edit[X.field]);
}
static int key(int k) {
  if (X.field >= 0) {
    if (k == K_BACK) { blur(); return 1; }
    if (k == K_OK) {
      if (X.field < 2) edit(X.field+1,0); else connect_account(0,0);
      return 1;
    }
    return ted_key(&X.edit[X.field], k);
  }
  if (k != K_BACK) return 0;
  if (X.mode == LOADING) { xc_cancel(); X.mode = FORM; return 1; }
  if (X.mode == FORGET) { setup(0,0); return 1; }
  if (X.mode == FORM && xc_catalog()->count) { ready(); return 1; }
  return 0;
}
static void cancel(int a, int b) { if (!key(K_BACK)) app_back(); }
static void now_act(int a, int b) { scroll_top(&X.time); }
static void countries(int a, int b) {
  blur();
  X.draft.uk_gr_only = !X.draft.uk_gr_only;
  X.message = NULL;
}
static void form(void) {
  float w = fminf(720, SB_W - PAD*2), x = (SB_W-w)/2;
  float top = INS_T+108, bottom = fmaxf(95, SB_H - fmaxf(INS_B+BAR_H, KB_H));
  if (bottom < top+95) top = fmaxf(0,bottom-95);
  float h = bottom-top;
  X.form.max = fmaxf(0, (xc_configured() ? 750 : 660)-h);
  if (X.field >= 0 && KB_H > 0 && !X.form.drag)
    X.form.pos = fminf(X.form.max, fmaxf(0, 72+X.field*108+100-h));
  ph_drag(x,top,w,h,&X.form,1);
  scroll_tick(&X.form);
  float y = top-X.form.pos;
  gfx_clip_push(x,top,w,h);
  text_draw("Connect your IPTV provider",x,y+6,F_BODY,600,TXT2,0,w,ALIGN_START);
  y += 72;
  const char *hint[] = { "Server URL (https://…)", "Username", "Password" };
  for (int i=0; i<3; i++,y+=108) {
    gfx_rrect(x,y,w,88,22,X.field==i ? SURF2 : SURF);
    if (xc_configured() && X.field != i && i != 2) {
      text_draw(i ? "Username  ••••••••" : "Server URL  ••••••••",x+20,y+24,F_BODY,500,TXT,0,w-40,ALIGN_START);
      hit_act(x,y,w,88,edit,i,0);
    } else if (ted_field(&X.edit[i],x+20,y,w-40,88,F_BODY,500,TXT,hint[i],TXT3,X.field==i,i==2))
      edit(i,0);
  }
  button(x,y,w,76,NULL,X.draft.uk_gr_only ? "Channels · UK + Greece" : "Channels · All countries",0,countries,0,0);
  y += 94;
  if (X.message) text_draw_wrapped(X.message,x,y,w,2,F_SMALL,600,RGB(255,158,158),0,ALIGN_START,27);
  y += 64;
  button(x,y,w,78,NULL,"Connect",1,connect_account,0,0);
  if (xc_configured()) button(x,y+94,w,76,NULL,"Forget account",0,forget,0,0);
  gfx_clip_pop();
}
static void clock_label(time_t t, char *s, size_t cap) {
  struct tm local;
  localtime_r(&t,&local);
  strftime(s,cap,"%H:%M",&local);
}
static void addons(int a, int b) { app_go(SCR_LIVE, NULL, 0); }
static void filters(float y) {
  const XcCatalog *c = xc_catalog();
  const char *names[] = { "All", "UK", "Greece", "Kids GR", "Favorites" };
  ph_drag(0,y,SB_W,70,&X.tabs,0);
  scroll_tick(&X.tabs);
  float x = PAD - X.tabs.pos;
  for (int i=0; i<GROUP+c->group_count; i++) {
    if (i == FAV && live_catalogs()) x += chip(x,y,"Stremio add-ons",0,addons,0,0)+12;
    const char *label = i < GROUP ? names[i] : c->groups[i-GROUP].name;
    if (x < SB_W) x += chip(x,y,label,i==X.tab,choose,i,0)+12;
    else x += text_width(label,F_SMALL+1,700,0)+56;
  }
  X.tabs.max = fmaxf(0,x+X.tabs.pos+PAD-SB_W);
}

static void programmes(const XcChannel *ch, float left, float y, float h,
                       time_t now, time_t origin, float scale) {
  const XcSchedule *epg = xc_schedule(ch->epg_id);
  float base = left-X.time.pos;
  int visible = 0;
  for (int i=0; i<epg->count; i++) {
    const XcShow *p = &epg->shows[i];
    float x = fmaxf(left, base+difftime(p->start,origin)*scale);
    float end = fminf(SB_W-PAD, base+difftime(p->stop,origin)*scale);
    if (end-x <= 6) continue;
    visible++;
    int current = p->start <= now && now < p->stop;
    gfx_rrect(x,y,end-x-5,h,13,current ? RGB(68,51,123) : SURF2);
    if (end-x < 60) continue;
    char start[16], stop[16], range[40];
    clock_label(p->start,start,sizeof start);
    clock_label(p->stop,stop,sizeof stop);
    snprintf(range,sizeof range,"%s – %s",start,stop);
    text_draw(range,x+12,y+10,F_TINY,600,TXT2,0,end-x-27,ALIGN_START);
    text_draw_wrapped(p->title,x+12,y+38,end-x-27,2,F_SMALL,700,TXT,0,ALIGN_START,26);
  }
  if (!visible) {
    gfx_rrect(left,y,SB_W-PAD-left,h,13,SURF);
    text_draw(epg->pending ? "Loading guide…" : "No listings",left+16,y+34,
              F_SMALL,500,TXT2,0,SB_W-PAD-left-24,ALIGN_START);
  }
}
static void guide(void) {
  const XcCatalog *c = xc_catalog();
  if (!c->count || !X.rows) return;
  float top = INS_T + 102;
  filters(top);
  top += 70;
  float left = fminf(SB_W*0.36f,330), width = SB_W-left-PAD;
  float bottom = SB_H-INS_B-BAR_H;
  float step = fminf(256,width/2), scale = step/1800;
  float row = 114;
  time_t now = time(NULL), origin = now-now%1800;
  X.time.max = fmaxf(0,16*step-width);
  ph_drag(left,top,width,bottom-top,&X.time,0);
  scroll_tick(&X.time);
  char summary[64];
  snprintf(summary,sizeof summary,"%d channel%s",X.count,X.count==1 ? "" : "s");
  text_draw(summary,PAD,top+9,F_SMALL,600,TXT2,0,left-PAD-12,ALIGN_START);
  gfx_clip_push(left,top,width,46);
  for (int n=0; n<=16; n++) {
    char label[16];
    clock_label(origin+n*1800,label,sizeof label);
    text_draw(label,left+n*step-X.time.pos+8,top+9,F_SMALL,700,TXT2,0,0,ALIGN_START);
  }
  gfx_clip_pop();
  top += 46;
  if (bottom <= top) return;
  X.list.max = fmaxf(0,row*X.count-(bottom-top));
  ph_drag(0,top,SB_W,bottom-top,&X.list,1);
  scroll_tick(&X.list);
  gfx_clip_push(0,top,SB_W,bottom-top);
  if (!X.count) text_draw(X.tab == FAV ? "Tap a star to add a channel" : "No channels in this group",
                         SB_W/2,top+52,F_BODY,600,TXT2,0,SB_W-60,ALIGN_CENTER);
  for (int i=(int)fmaxf(0,X.list.pos/row); i<X.count; i++) {
    float y = top+i*row-X.list.pos;
    if (y >= bottom) break;
    const XcChannel *ch = &c->channels[X.rows[i]];
    LiveCh channel;
    xc_channel(X.rows[i], &channel);
    int pinned = live_pinned(channel.id);
    gfx_rrect(PAD,y,left-PAD-6,row-6,13,SURF);
    icon_draw("star",PAD+10,y+12,30,pinned ? RGB(251,193,70) : TXT3);
    float asp=1;
    GLuint logo = ch->logo ? img_get(ch->logo,100,44,&asp) : 0;
    if (logo && asp>0) {
      float w=fminf(88,asp*38);
      gfx_image(logo,left-w-22,y+8,w,w/asp,0,WHITE_A(255),0,0,1,1);
    } else {
      text_draw(ch->region==1 ? "UK" : ch->region==2 ? "GR" : "",left-22,y+12,F_TINY,700,TXT2,0,0,ALIGN_RIGHT);
    }
    text_draw_wrapped(ch->name,PAD+10,y+49,left-PAD-24,2,F_SMALL,700,TXT,0,ALIGN_START,25);
    programmes(ch,left,y,row-6,now,origin,scale);
    float y0=fmaxf(y,top), y1=fminf(y+row,bottom);
    hit_act(PAD,y0,SB_W-2*PAD,y1-y0,play,i,0);
    if (y0 < y+56) hit_act(PAD,y0,62,fminf(y1,y+56)-y0,favorite,i,0);
  }
  float x = left+difftime(now,origin)*scale-X.time.pos;
  if (X.count && x>=left && x<SB_W-PAD) {
    gfx_circle(x,top+4,4,RGB(255,98,122));
    gfx_rect(x,top+4,2,fmaxf(0,fminf(bottom-top,X.count*row-X.list.pos)-4),RGBA(255,98,122,120));
  }
  gfx_clip_pop();
}
static void draw(void) {
  gfx_rect(0,0,SB_W,SB_H,RGB(17,15,26));
  if (X.mode == GUIDE) {
    guide();
    chip(SB_W-PAD-268,INS_T+18,"Now",0,now_act,0,0);
    chip(SB_W-PAD-148,INS_T+18,"Account",0,setup,0,0);
  } else if (X.mode == FORM) form();
  else {
    float w = fminf(620,SB_W-PAD*2), x = (SB_W-w)/2;
    float y = (SB_H+INS_T-INS_B-BAR_H)/2-45;
    if (X.mode == LOADING) {
      spinner(SB_W/2,y-40,25);
      text_draw(X.draft.uk_gr_only ? "Loading UK and Greek channels…" : "Loading live channels…",SB_W/2,y+15,F_BODY,600,TXT,0,w,ALIGN_CENTER);
      button(x,y+88,w,76,NULL,"Cancel",0,cancel,0,0);
    } else {
      text_draw("Forget this IPTV account?",SB_W/2,y,F_H2,700,TXT,0,w,ALIGN_CENTER);
      button(x,y+85,w/2-8,80,NULL,"Cancel",0,cancel,0,0);
      button(x+w/2+8,y+85,w/2-8,80,NULL,"Forget",1,forget,1,0);
    }
  }
  if (X.mode != FORM || SB_H-KB_H >= INS_T+205)
    top_bar(X.mode==GUIDE ? "Live TV" : "Xtream Codes",1,0);
}

Screen phIptv = { .enter=enter, .leave=leave, .tick=tick, .draw=draw, .text=typed, .key=key };
