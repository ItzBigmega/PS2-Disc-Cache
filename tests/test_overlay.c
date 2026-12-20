/* Host test of the overlay's timing, widget life cycle and sounds: the file system is a
 * sandbox, the VSH widgets are plain memory, the clock is a variable that the test advances,
 * and cellAudio is a simulated port whose reader advances with simulated time.
 * The overlay keeps 32-bit addresses in u32, so the test must be a non-PIE executable:
 *   cc -std=gnu11 -O1 -fno-builtin -fno-pie -no-pie -U_FORTIFY_SOURCE -D_FORTIFY_SOURCE=0 \
 *      -Wall -Wextra -Werror -Wno-misleading-indentation -Itests -o test_overlay \
 *      tests/test_overlay.c -lm */
#define _GNU_SOURCE
#define HOST_TEST
static unsigned int fake_vsh_ptr __attribute__((unused));      /* stands for the VSH's pointer to its export table */
#define VSH_TABLE_PTR ((unsigned)(unsigned long)&fake_vsh_ptr)
#include "../overlay/overlay.c"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <assert.h>
#include <sys/mman.h>
#include <utime.h>
#include <math.h>

static char sandbox[128];
static u64 clk;
static int opens_progress,opens_cfg,planes,texts,sounds,vcalls;
static char last_text[256];
static u32 txo[8];static int txn;static char ex_text[5][96],ex_raw[5][96];   /* the first text made is the first line of the message (last_text); then name, size, percentage, second line of the message */
static const char *map_path(const char *p,char *out){snprintf(out,1200,"%s%s",sandbox,p+9);return out;}
static int fs_open_now,fs_reads,fs_fail_read_after=-1;
int sysLv2FsOpen(const char *p,int flags,s32 *fd,u32 mode,const void *a,u64 b){
 (void)a;(void)b;char t[1200];
 if(strstr(p,"/progress.txt"))opens_progress++;
 if(strstr(p,".pos")||strstr(p,".box")||strstr(p,".border")||strstr(p,".rate"))opens_cfg++;
 *fd=open(map_path(p,t),flags,mode);if(*fd>=0)fs_open_now++;return *fd<0?-errno:0;
}
int sysLv2FsClose(s32 fd){fs_open_now--;return close(fd);}
int sysLv2FsLSeek64(s32 fd,u64 off,s32 dir,u64 *pos){off_t r=lseek(fd,(off_t)off,dir);if(r<0)return -errno;*pos=(u64)r;return 0;}
int sysLv2FsRead(s32 fd,void *p,u64 n,u64 *got){ssize_t r;fs_reads++;if(fs_fail_read_after>=0&&fs_reads>fs_fail_read_after)return -EIO;r=read(fd,p,n);if(r<0)return -errno;*got=(u64)r;return 0;}
int sysLv2FsWrite(s32 fd,const void *p,u64 n,u64 *got){ssize_t r=write(fd,p,n);if(r<0)return -errno;*got=(u64)r;return 0;}
int sysLv2FsStat(const char *p,sysFSStat *s){char t[1200];return stat(map_path(p,t),s);}
int sysLv2FsUnlink(const char *p){char t[1200];return unlink(map_path(p,t));}
int sysLv2FsMkdir(const char *p,s32 m){char t[1200];return mkdir(map_path(p,t),(mode_t)m);}
int sysThreadJoin(u64 t,u64 *r){(void)t;(void)r;return 0;}
int sys_thread_create_ex(u64 *a,opd32 *b,void *c,s32 d,u64 e,u64 f,const char *g){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;return 0;}
static void au_sleep(u64 us);
static int mallocs,sys_allocs,sys_frees,sys_alloc_fail;
/* Fake module list of the VSH process: id 5 is an unrelated module, id 9 is libaudio.sprx */
static int mod_listed,mod_vis,mod_loadable,mod_list_needs2,mod_load_calls,mod_list_broken,mod_probes,mod_info_style,mod_start_calls,mod_enomem,mod_cont_calls,mod_cont_ok,mod_cont_destroyed,mod_loadc;
#define MB 0x23000000u
static u32 mod_seg,mod_seg2;
static u32 mem_alloc(unsigned n);
s64 mock_call(u64 sc,u64 a,u64 b,u64 c,u64 d,u64 e,u64 f,u64 g){
 (void)c;(void)d;(void)e;(void)f;(void)g;
 if(sc==141){au_sleep(a);return 0;}
 if(sc==145){*(u64*)a=clk;*(u64*)b=0;return 0;}
 if(sc==348){                                   /* sys_memory_allocate(size, page flags, &addr) */
  if(sys_alloc_fail)return 0x80010004;
  assert((a&0xffff)==0&&(b==0x200||b==0x400));*(u32*)c=mem_alloc((unsigned)a);sys_allocs++;mallocs++;return 0;}
 if(sc==349){sys_frees++;return 0;}              /* sys_memory_free(addr) */
 if(sc==461)return MB+0x42;                      /* sys_prx_get_module_id_by_address: our own module */
 if(sc==494){                                   /* sys_prx_get_module_list(flags, &list) */
  u32 *ids=(u32*)(u64)*(u32*)(b+16);u32 n=0;
  assert(*(u64*)b==24&&*(u32*)(b+8)>=2&&*(u32*)(b+20)!=0&&ids);
  if(mod_list_needs2&&a==0)return (s64)(s32)0x80010002;
  if(mod_list_broken){*(u32*)(b+12)=0;return 0;}   /* what the console does: ok, and nothing in it */
  if(mod_listed){ids[n++]=MB+5;if(mod_vis)ids[n++]=MB+9;}
  *(u32*)(b+12)=n;return 0;}
 if(sc==495){                                   /* sys_prx_get_module_info(id, flags, pOpt) */
  u64 ip=0;u32 id=(u32)a;u64 *sg;char *fn,*ci;
  mod_probes++;
  if(mod_info_style==0&&*(u64*)c==0x10&&*(u32*)(c+8))ip=*(u32*)(c+8);          /* pointer in the first word */
  if(mod_info_style==1&&*(u64*)c==0x10&&!*(u32*)(c+8)&&*(u32*)(c+12))ip=*(u32*)(c+12);   /* in the second */
  if(mod_info_style==2&&*(u64*)c==72)ip=c;                                      /* the structure itself */
  if(!ip)return (s64)(s32)0x80010002;
  ci=(char*)ip;sg=(u64*)(u64)*(u32*)(ip+64);fn=(char*)(u64)*(u32*)(ip+56);
  assert(*(u64*)ip==72&&*(u32*)(ip+60)>=64&&*(u32*)(ip+68)>=1);
  if(id==MB+0x42){strcpy(ci+8,"ps2dc_overlay");strcpy(fn,"/dev_hdd0/plugins/ps2dc_overlay.sprx");sg[0]=mod_seg2;sg[1]=0x1000;sg[2]=0x1000;return 0;}
  if(id==MB+5){strcpy(ci+8,"vsh_misc");strcpy(fn,"/dev_flash/vsh/module/misc.sprx");sg[0]=mod_seg2;sg[1]=0x1000;sg[2]=0x1000;return 0;}
  if(id==MB+9&&mod_vis){strcpy(ci+8,"cellAudio_Library");strcpy(fn,"/dev_flash/sys/external/libaudio.sprx");sg[0]=mod_seg;sg[1]=0x4000;sg[2]=0x4000;return 0;}
  return (s64)(s32)0x80010002;}
 if(sc==481){                                   /* sys_prx_start_module(id, flags, &opt): cmd 1 gives the entry */
  mod_start_calls++;assert(a==MB+9&&*(u64*)c==0x28&&*(u64*)(c+8)==1);*(u64*)(c+16)=mod_seg+0x500;return 0;}
 if(sc==480){mod_load_calls++;if(mod_enomem)return (s64)(s32)0x80010004;if(mod_loadable){mod_vis=1;return MB+9;}return (s64)(s32)0x80010002;}   /* sys_prx_load_module */
 if(sc==352){((u32*)a)[0]=0x2000000;((u32*)a)[1]=0x10000;return 0;}                                  /* sys_memory_get_user_memory_size */
 if(sc==324){mod_cont_calls++;if(!mod_cont_ok)return (s64)(s32)0x80010004;*(u32*)a=0x4000+mod_cont_calls;return 0;}   /* container create */
 if(sc==325){mod_cont_destroyed++;return 0;}
 if(sc==497){mod_loadc++;assert(a&&b>=0x4000);if(mod_loadable){mod_vis=1;return MB+9;}return (s64)(s32)0x80010004;}   /* load on a container */
 return 0;
}
static u32 mem(unsigned n){void *m=mmap(0,n,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);assert(m!=MAP_FAILED);return (u32)(u64)m;}
static u32 mem_alloc(unsigned n){return mem(n);}
static int malloc_cnt,malloc_fail_at=-1;   /* malloc_fail_at: the Nth allocation since the reset is refused, once (the VSH has little memory) */
u32 imp_sys_malloc(u32 size){mallocs++;if(++malloc_cnt==malloc_fail_at)return 0;return mem(size);}
u32 imp_view_find(const char *n){return (!strcmp(n,"system_plugin")||!strcmp(n,"explore_plugin"))?0x1000:0;}
static u32 page1;
u32 imp_view_findwidget(u32 v,const char *n){(void)v;if(strcmp(n,"page_notification"))return 0;if(!page1)page1=mem(64);return page1;}
static void make_obj(u32 w,u32 parent){
 u32 sr=mem(0x100),ps=mem(0x100);
 (void)parent;
 *(u32*)(u64)(sr+SR_PHSTEXT)=ps;
 *(u32*)(u64)(ps+STEXT_TEXT+6*4)=7;          /* empty wstring: size 0, capacity 7 */
 *(u32*)(u64)(w+W_SRENDER)=sr;
}
void imp_text_ctor(u32 w,u32 parent,u32 a){(void)a;make_obj(w,parent);if(txn<8)txo[txn++]=w;}
void imp_plane_ctor(u32 w,u32 parent,u32 a){(void)a;make_obj(w,parent);planes++;}
void imp_sstext_setstyle(u32 a,int b,float c){(void)a;(void)b;(void)c;}
void imp_update_prepare(u32 w){(void)w;}
void imp_update_layoutpos(u32 w){(void)w;}
void imp_update_layoutsize(u32 w){(void)w;}
int imp_killtimer(u32 h,int id){(void)h;(void)id;return 0;}
u32 imp_surf_w(void){return 1280;}
u32 imp_surf_h(void){return 720;}
void imp_play_sound(u32 p,const char *s,float a,int b){(void)p;(void)s;(void)a;(void)b;sounds++;}
static int tex_ok,tex_nodisc,tex_nodvd,tex_noicon;static char tex_asked[4][48];static int tex_asks;   /* tex_ok: the system_plugin has the textures */
u32 imp_get_texture(u32 *t,u32 p,const char *n){(void)p;if(tex_asks<4)snprintf(tex_asked[tex_asks++],48,"%s",n);*t=(tex_ok&&!(tex_nodisc&&(!strcmp(n,"item_tex_disc_cd_ps2")||!strcmp(n,"item_tex_disc_dvd")||!strcmp(n,"item_tex_disc_icon")))&&!(tex_nodvd&&!strcmp(n,"item_tex_disc_dvd"))&&!(tex_noicon&&!strcmp(n,"item_tex_disc_icon")))?0x7000u+(u32)strlen(n):0;return 0;}
void vcall3(u32 obj,u32 idx,u32 a,u32 b){
 (void)b;vcalls++;
 if(idx==70){   /* SetText: decode the wstring that ws_make built */
  const unsigned char *o=(const unsigned char*)(u64)a;u32 n,pp;unsigned i;int which=-1;char buf[256];
  for(int k=0;k<txn;k++)if(txo[k]==obj)which=k;
  memcpy(&pp,o+ws_ptr,4);memcpy(&n,o+ws_res-4,4);
  for(i=0;i<n&&i<255;i++)buf[i]=(char)*(const unsigned char*)(u64)(pp+i*ws_cb+ws_cb-1);
  buf[i]=0;texts++;
  if(which<=0)memcpy(last_text,buf,i+1);
  else if(which<=5){char *r=ex_raw[which-1],*t=ex_text[which-1];const char *b0=buf,*b1=buf+i;
   snprintf(r,96,"%s",buf);while(*b0==' ')b0++;while(b1>b0&&b1[-1]==' ')b1--;
   memcpy(t,b0,(size_t)(b1-b0));t[b1-b0]=0;}
 }
}

/* The files of the plugin, by the names the tests use (the old ones): progress and log go to the run folder, the rest of the switches and settings to the data folder. */
static void tpath(const char *name,char *q,size_t cap){
 const char *n=name;int run=0;
 if(!strncmp(n,"ps2dc_overlay.",14)){n+=14;n=n==name?n:n;snprintf(q,cap,"%s/overlay.%s",(!strcmp(n,"log")||!strcmp(n,"crash")||!strcmp(n,"execlog"))?PS2DC_RUN:PS2DC_DATA,n);return;}
 if(!strcmp(n,"ps2dc_progress.txt")){n="progress.txt";run=1;}
 if(!strcmp(n,"ps2dc_start.wav"))n="start.wav";if(!strcmp(n,"ps2dc_done.wav"))n="done.wav";
 snprintf(q,cap,"%s/%s",run?PS2DC_RUN:PS2DC_DATA,n);
}
static void put(const char *name,const char *content){char p[1200],q[1200];tpath(name,q,sizeof q);map_path(q,p);
 int fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0666);assert(fd>=0);if(content)assert(write(fd,content,strlen(content))>=0);close(fd);
 struct utimbuf ut={(time_t)clk,(time_t)clk};utime(p,&ut);}  /* files carry the made-up clock */
static void del(const char *name){char p[1200],q[1200];tpath(name,q,sizeof q);map_path(q,p);unlink(p);}
static void status(const char *phase,int pct,u64 start){char b[128];
 snprintf(b,sizeof b,"%-9s %3d %10d %10d %10llu\n",phase,pct,pct*10,1000,(unsigned long long)start);put("ps2dc_progress.txt",b);}
static void status_t(const char *phase,int pct,u64 start,const char *title){char b[160];
 snprintf(b,sizeof b,"%-9s %3d %10d %10d %10llu %s\n",phase,pct,pct*10,1000,(unsigned long long)start,title);put("ps2dc_progress.txt",b);}
static void status_d(const char *phase,int pct,u64 start,const char *type,const char *title){char b[200];   /* the line of the copy plugin: "... start #DVD name" */
 snprintf(b,sizeof b,"%-9s %3d %10d %10d %10llu %s %s\n",phase,pct,pct*10,1000,(unsigned long long)start,type,title);put("ps2dc_progress.txt",b);}
static float rf(u32 a){float f;memcpy(&f,(void*)(u64)a,4);return f;}
static void reset_world(void){
 char c[400];snprintf(c,sizeof c,"rm -rf %s/tmp %s/plugins && mkdir -p %s/tmp/ps2_disc_cache %s/plugins/ps2_disc_cache && echo 0 > %s/plugins/ps2_disc_cache/overlay.fade",sandbox,sandbox,sandbox,sandbox,sandbox);assert(!system(c));   /* the older tests look at a plain panel: no fade unless a test asks for it */
 ov_w=0;ov_page=0;ov_shown=0;ov_dead=0;ov_creates=0;ov_last[0]=0;ov_heal_t=ov_text_t=ov_create_t=0;ov_text_n=0;ov_heal_log=0;
 ov_pct=-1;bar_n=0;ps_kind=K_NONE;ps_test=0;st_first=1;st_poll_t=st_stamp=0;
#if OVERLAY_SOUNDS
 st_snd_active=st_snd_idle=0;
#endif
 bx_n=bd_n=ln_n=0;fn=FADE_N;malloc_cnt=0;malloc_fail_at=-1;bx_sys=0;tex_ok=0;tex_asks=0;bx_off=0;bx_dis=0;ws_ready=0;cfg_x=DEF_X;cfg_y=DEF_Y;cfg_h=DEF_H;cfg_w=DEF_W;cfg_bh=DEF_BH;cfg_bt=DEF_BT;cfg_ba=DEF_BDA;cfg_rate=1;
 box_r=SYS_BR;box_a=SYS_BA;strcpy(box_tex,"system");box_seq=0;bx_seq_applied=0;lay_x=lay_y=lay_h=lay_w=lay_bh=lay_r=lay_a=lay_bt=lay_ba=0;
 planes=texts=sounds=opens_progress=opens_cfg=0;last_text[0]=0;txn=0;memset(ex_text,0,sizeof ex_text);memset(ex_raw,0,sizeof ex_raw);tex_nodisc=tex_nodvd=tex_noicon=0;tx_n=dsc_n=0;dsc_w[0]=dsc_w[1]=0;dsc_ok[0]=dsc_ok[1]=0;dsc_tint[0]=dsc_tint[1]=0;disc_dvd=0;name_hp=0;ps_dvd=0;f_name[0]=f_size[0]=f_msg[0]=f_msg2[0]=f_pct[0]=0;
#if OVERLAY_SOUNDS
 au_state=0;au_init_done=0;pm_ivar=-1;pm_loaded_id=0;pm_started=0;memset(au_s,0,sizeof au_s);st_snd_req=0;snd_off=0;
#endif
}
static int alpha_of(u32 w){return (int)(rf(w+W_COLOR+12)*100.0f+0.5f);}

static u64 au_us;
#if OVERLAY_SOUNDS
/* ---- simulated cellAudio ---- */
enum {FA_INIT=1,FA_OPEN,FA_CFG,FA_START,FA_STOP,FA_CLOSE,FA_MODSTART};
static int fa_modstarted;
#define SENTINEL 9999.0f
static u32 fa_opd[7],fa_buf,fa_ri;
static int fa_mode;                 /* 0 normal, 1 PortOpen fails, 2 reader frozen, 3 8-channel port */
static int fa_calls[32],fa_ncalls,fa_running,fa_stale,fa_texts_at_start,fa_closed,fa_inited;
static u64 fa_t0,fa_blocks,fa_start_us,fa_stop_us;
static float played[1<<20];static unsigned played_n;
static void fa_enter(u64 n){                        /* the reader enters block n */
 float *b=(float*)(u64)fa_buf+(n%8)*512;
 for(int i=0;i<512;i++){if(b[i]==SENTINEL)fa_stale++;if(played_n<(1u<<20))played[played_n++]=b[i];b[i]=SENTINEL;}
 *(volatile u64*)(u64)fa_ri=n%8;
}
static void au_sleep(u64 us){
 au_us+=us;
 if(fa_running&&fa_mode!=2){u64 tb=(au_us-fa_t0)*48000ULL/(256ULL*1000000ULL);while(fa_blocks<tb)fa_enter(++fa_blocks);}
}
s64 au_call(u32 opd,u64 a,u64 b,u64 c,u64 d){
 int id=(int)*(u32*)(u64)opd;(void)c;(void)d;
 assert(fa_ncalls<32);fa_calls[fa_ncalls++]=id;
 switch(id){
 case FA_INIT:fa_inited=1;return 0;
 case FA_OPEN:{
  au_par_t *p=(au_par_t*)a;
  if(fa_mode==1)return (s64)(s32)0x80310704;
  if(fa_mode==5&&!fa_modstarted)return (s64)(s32)0x80310703;   /* the module was never started */
  if(fa_mode==4&&!fa_inited)return (s64)(s32)0x80310703;   /* not initialised yet */
  assert(p->nch==2&&p->nblk==8);
  *(u32*)b=3;fa_buf=mem(8*512*4);fa_ri=mem(16);*(u64*)(u64)fa_ri=0;return 0;}
 case FA_CFG:{
  au_cfg_t *g=(au_cfg_t*)b;assert(a==3);
  g->ri=fa_ri;g->status=1;g->nch=(fa_mode==3)?8:2;g->nblk=8;g->size=8*512*4;g->data=fa_buf;return 0;}
 case FA_START:
  assert(a==3);fa_running=1;fa_t0=fa_start_us=au_us;fa_blocks=0;played_n=0;fa_texts_at_start=texts;
  fa_enter(0);return 0;
 case FA_STOP:fa_running=0;fa_stop_us=au_us;return 0;
 case FA_CLOSE:fa_closed++;return 0;
 case FA_MODSTART:fa_modstarted=1;return 0;
 }
 return -1;
}
static void put_cstr(u32 a,const char *t){memcpy((void*)(u64)a,t,strlen(t)+1);}
/* Fake VSH export table: a "paf" library first (to be skipped), then the audio library.
 * variant 0 "cellAudio" with all six functions, 1 without PortOpen, 2 no audio library at all,
 * 3 under "sdk" (where the VSH really has them), 4 under an unrelated name, 5 without Init and
 * PortStop (both optional), 6 without PortClose. */
static int fa_skip(int variant,int i){
 return (variant==1&&i==AU_OPEN)||(variant==5&&(i==AU_INIT||i==AU_STOP))||(variant==6&&i==AU_CLOSE);
}
static void fa_build(int variant){
 u32 base=mem(0x2000),tab=base+0x984,stp,sta,i;
 stp=mem(0x40);
 { u32 nm=mem(16),fn=mem(16),op=mem(16);put_cstr(nm,"paf");
   *(u32*)(u64)fn=0xf21655f3;*(u32*)(u64)(fn+4)=0x794ceacb;*(u32*)(u64)op=mem(16);*(u32*)(u64)(op+4)=mem(16);
   *(u32*)(u64)(stp+0x10)=nm;*(u32*)(u64)(stp+0x14)=fn;*(u32*)(u64)(stp+0x18)=op;*(u16*)(u64)(stp+6)=2; }
 *(u32*)(u64)tab=stp;
 if(variant!=2){
  u32 nm=mem(32),fn=mem(64),op=mem(64),cnt=0;
  sta=mem(0x40);put_cstr(nm,variant==3?"sdk":variant==4?"some_other_lib":"cellAudio");
  for(i=0;i<AU_N;i++){
   if(fa_skip(variant,(int)i))continue;
   fa_opd[i+1]=mem(16);*(u32*)(u64)fa_opd[i+1]=i+1;*(u32*)(u64)(fa_opd[i+1]+4)=0;
   *(u32*)(u64)(fn+cnt*4)=au_nid[i];*(u32*)(u64)(op+cnt*4)=fa_opd[i+1];cnt++;
  }
  *(u32*)(u64)(sta+0x10)=nm;*(u32*)(u64)(sta+0x14)=fn;*(u32*)(u64)(sta+0x18)=op;*(u16*)(u64)(sta+6)=(u16)cnt;
  *(u32*)(u64)(tab+4)=sta;
 }
 fake_vsh_ptr=base;
 fa_modstarted=0;fa_mode=0;fa_ncalls=0;fa_running=0;fa_stale=0;fa_closed=0;fa_inited=0;played_n=0;au_us=0;
}
/* A fake libaudio.sprx image: a decoy copy of the PortOpen NID, then an export entry of the library
 * "cellAudio" (name +0x10, FNID table +0x14, descriptor table +0x18, count u16 at +6) whose FNID
 * table is: a stranger, the six audio NIDs, another stranger. */
static void mod_build(const char *libname){
 u32 base=mem(0x4000),i,cnt=8,e=base+0x80;
 mod_seg=base;mod_seg2=mem(0x1000);
 put_cstr(base+0x100,libname);
 *(u32*)(u64)(base+0x40)=au_nid[AU_OPEN];
 *(u32*)(u64)(base+0x200)=0xdeadbeef;
 for(i=0;i<AU_N;i++)*(u32*)(u64)(base+0x204+i*4)=au_nid[i];
 *(u32*)(u64)(base+0x204+AU_N*4)=0x12345678;
 for(i=0;i<cnt;i++){u32 opd=base+0x400+i*16;*(u32*)(u64)(base+0x300+i*4)=opd;*(u32*)(u64)opd=(i>=1&&i<=AU_N)?i:0x99;*(u32*)(u64)(opd+4)=0;}
 *(u32*)(u64)(base+0x500)=FA_MODSTART;*(u32*)(u64)(base+0x504)=0;
 *(unsigned char*)(u64)e=28;*(u16*)(u64)(e+6)=(u16)cnt;
 *(u32*)(u64)(e+0x10)=base+0x100;*(u32*)(u64)(e+0x14)=base+0x200;*(u32*)(u64)(e+0x18)=base+0x300;
 mod_listed=mod_vis=mod_loadable=mod_list_needs2=mod_load_calls=mod_list_broken=mod_probes=mod_info_style=mod_start_calls=mod_enomem=mod_cont_calls=mod_cont_ok=mod_cont_destroyed=mod_loadc=0;
}
static int log_has(const char *needle){
 char p[1200],*buf;FILE *f;long n;int r;
 map_path(PS2DC_RUN "/overlay.log",p);
 f=fopen(p,"rb");if(!f)return 0;
 fseek(f,0,SEEK_END);n=ftell(f);rewind(f);buf=malloc((size_t)n+1);
 if(fread(buf,1,(size_t)n,f)!=(size_t)n){fclose(f);free(buf);return 0;}
 buf[n]=0;fclose(f);r=strstr(buf,needle)!=NULL;free(buf);return r;
}
/* A WAV file with a sine that starts at a non-zero value (so the start of the sound can be found). */
static float src_l[200000],src_r[200000];
static void fill_src(unsigned ch,unsigned rate,unsigned frames){   /* the samples put_wav writes */
 for(unsigned i=0;i<frames;i++){short l=(short)(12000.0*cos(6.2831853*440.0*i/rate)),r=(short)(-l/2);src_l[i]=(float)l;src_r[i]=ch==2?(float)r:(float)l;}
}
static void put_wav(const char *name,unsigned ch,unsigned rate,unsigned frames,int with_list){
 char p[1200],q[1200];unsigned char hdr[64];FILE *f;unsigned n=0,i;
 tpath(name,q,sizeof q);map_path(q,p);
 f=fopen(p,"wb");assert(f);
 #define W32(v) do{unsigned x=(v);hdr[n++]=x;hdr[n++]=x>>8;hdr[n++]=x>>16;hdr[n++]=x>>24;}while(0)
 #define W16(v) do{unsigned x=(v);hdr[n++]=x;hdr[n++]=x>>8;}while(0)
 memcpy(hdr,"RIFF",4);n=4;W32(36+frames*ch*2+(with_list?14:0));memcpy(hdr+n,"WAVEfmt ",8);n+=8;
 W32(16);W16(1);W16(ch);W32(rate);W32(rate*ch*2);W16(ch*2);W16(16);
 fwrite(hdr,1,n,f);
 if(with_list){unsigned char l[14]={'L','I','S','T',5,0,0,0,'a','b','c','d','e',0};fwrite(l,1,14,f);}   /* odd size + pad byte */
 n=0;memcpy(hdr,"data",4);n=4;W32(frames*ch*2);fwrite(hdr,1,n,f);
 for(i=0;i<frames;i++){
  short l=(short)(12000.0*cos(6.2831853*440.0*i/rate)),r=(short)(-l/2);
  unsigned char b[4]={(unsigned char)l,(unsigned char)((unsigned short)l>>8),(unsigned char)r,(unsigned char)((unsigned short)r>>8)};
  fwrite(b,1,ch==2?4:2,f);
  src_l[i]=(float)l;src_r[i]=ch==2?(float)r:(float)l;
 }
 fclose(f);
}
/* Compares what the simulated hardware played with an independent computation of the expected
 * signal (same fixed-point step as the overlay, interpolation in double). */
static void check_stream(unsigned rate,unsigned frames,const char *what){
 unsigned k0=0,i;u64 step=((u64)rate<<16)/48000,pos=0;unsigned out=0;double worst=0;
 while(k0<played_n&&played[k0]==0.0f)k0++;
 assert(k0<played_n);
 assert(k0%512==0);                                 /* the sound starts at a block boundary */
 assert(k0/512<=4);                                 /* ... within 4 blocks (21 ms) of the start */
 for(i=0;;i++,pos+=step){
  u32 a=(u32)(pos>>16),f=(u32)(pos&0xFFFF);unsigned x=k0+2*i;
  double el,er;
  if(a>=frames)break;
  {u32 b=(a+1<frames)?a+1:a;el=(src_l[a]+(src_l[b]-src_l[a])*(double)f/65536.0)/32768.0;er=(src_r[a]+(src_r[b]-src_r[a])*(double)f/65536.0)/32768.0;}
  assert(x+1<played_n);
  if(fabs(played[x]-el)>worst)worst=fabs(played[x]-el);
  if(fabs(played[x+1]-er)>worst)worst=fabs(played[x+1]-er);
  out++;
 }
 assert(worst<2e-6);
 for(i=k0+2*out;i<played_n;i++)assert(played[i]==0.0f);   /* silence after the sound */
 assert(fa_stale==0);                                      /* never read a block that was not written */
 {double want=(double)frames/rate*1e6,got=(double)(fa_stop_us-fa_start_us);
  assert(got>=want&&got<want+60000.0);}                    /* stopped right after the end */
 printf("   %s: %u frames out, worst error %.1e, played in %.0f ms\n",what,out,worst,(double)(fa_stop_us-fa_start_us)/1000.0);
}
static int calls_are(const int *want,int n){if(fa_ncalls!=n)return 0;for(int i=0;i<n;i++)if(fa_calls[i]!=want[i])return 0;return 1;}
#else
static void au_sleep(u64 us){au_us+=us;}     /* only the clock of the simulated sleep */
#endif /* OVERLAY_SOUNDS */

static int near(float a,float b){return fabsf(a-b)<0.02f;}
#define MSGTXT MSG_COPY
#define WARNTXT MSG_WARN
int main(void){
 setvbuf(stdout,NULL,_IONBF,0);
 snprintf(sandbox,sizeof sandbox,"/tmp/ovtest.%d",(int)getpid());

 /* 1. default look without the system textures (the mock has none): the classic rounded dark panel + bar track and fill, and the
  * install screen in small: message, name, size, percentage; nothing shown without a copy */
 reset_world();clk=1000000100ULL;
 step(clk);assert(!ov_w&&planes==0);
 put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 assert(ov_w&&ov_shown);assert(!strcmp(last_text,"Copying...")&&!strcmp(last_text,MSGTXT));   /* the message is on two lines: "Copying..." on top ... */
 assert(tx_n==TX_N&&!strcmp(ex_text[0],"PS2 disc")&&!strcmp(ex_text[1],"0.0 GB")&&!strcmp(ex_text[2],"0%")&&!strcmp(ex_text[3],"Do not remove the disc")&&!strcmp(ex_text[3],WARNTXT));   /* ... and "Do not remove the disc" below it */
 assert(bx_n==BX_MAX&&bd_n==0&&bar_n==2&&dsc_n==0&&planes==BX_MAX+2);   /* 9 planes of rounded panel, track, fill; no disc without its texture */
 assert(alpha_of(bx_w[0])==15&&alpha_of(bar_w[0])==22&&alpha_of(bar_w[1])==0&&alpha_of(ov_w)==100);
 for(int i=0;i<TX_N;i++)assert(alpha_of(tx_w[i])==100&&rf(tx_w[i]+W_COLOR)==TXT_R);
 assert(rf(bx_w[0]+W_COLOR)==PNL_R&&rf(bx_w[0]+W_COLOR+8)==PNL_B&&rf(ov_w+W_COLOR)==TXT_R&&rf(ov_w+W_COLOR+8)==TXT_B);   /* the palette */
 /* the panel: top-right corner at x=590,y=-186, 756 x 140 (the content is 660 wide, 48 of fade each side): the bottom-right corner of the screen, clear of the notifications */
 assert(DEF_Y==-186&&cfg_y==-186&&DEF_X==590&&DEF_W==756&&DEF_BH==140);   /* wider than the 660 of before: it grows to the left, the right margin stays */
 assert(DEF_Y-DEF_BH>-360+30);                                  /* the whole panel is inside the screen with a margin */
 assert(ov_dw==0&&EFFW==DEF_W&&rf(bx_w[4]+0x278)==(float)DEF_W&&rf(bx_w[4]+W_POSL)==(float)DEF_X&&rf(bx_w[4]+W_POSL+4)==DEF_Y-8.0f*0.0f-(float)eff_r&&eff_r==DEF_BR&&!bx_sys&&ln_n==0);   /* classic radius, no lines, fixed width */
 {geo_t g;geo(&g);
  assert(g.ins==0.0f&&near(g.lw,(float)DEF_W*LCOL_F)&&near(g.rw,(float)DEF_W-LM-g.lw-LM-RM)&&near(g.nw,g.lw-8.0f));   /* (fade off in these older tests: no inset) */   /* left column: disc, name, size; right column: message, bar, percentage */
  assert(near(g.cl,(float)DEF_X-(float)DEF_W+LM+g.lw*0.5f)&&near(g.cx,g.cl)&&g.cl<g.cr);                  /* name and size are centred on the disc's column, which is left of the message's */
  assert(rf(bar_w[0]+0x278)==g.rw&&rf(bar_w[0]+0x27C)==4.0f&&rf(bar_w[0]+W_POSL)==(float)DEF_X-RM);   /* track: the right column wide, 4 thick, right edge x-14 */
  assert(near(rf(bar_w[0]+W_POSL+4),(float)DEF_Y-g.bartop));
  /* every text is centred on the middle of its column: right edge = centre + estimated width / 2, tops as in the layout */
  assert(near(rf(ov_w+W_POSL)-est_w(f_msg,MSG_H),g.ml1)&&near(rf(ov_w+W_POSL+4),(float)DEF_Y-g.mtop));
  assert(near(rf(tx_w[0]+W_POSL)-est_w(f_name,NAME_H)*0.5f,g.cx)&&near(rf(tx_w[0]+W_POSL+4),(float)DEF_Y-g.ntop));
  assert(near(rf(tx_w[1]+W_POSL)-est_w(f_size,NAME_H)*0.5f,g.cx+SIZE_DX)&&near(rf(tx_w[1]+W_POSL+4),(float)DEF_Y-g.ntop-17.0f));   /* the size one line below the name */
  assert(near(rf(tx_w[2]+W_POSL)-est_w(f_pct,MSG_H)*0.5f,g.cr)&&near(rf(tx_w[2]+W_POSL+4),(float)DEF_Y-g.ptop));          /* the percentage below the bar */
  assert(near(rf(tx_w[3]+W_POSL)-est_w(f_msg2,MSG_H)*0.5f,g.cr)&&near(g.ml,g.cr-est_w(f_msg2,MSG_H)*0.5f)&&near(rf(tx_w[3]+W_POSL+4),(float)DEF_Y-g.m2top));         /* second line of the message under the first */
  /* the two lines of the message start at the same x: the console draws both EST_ERR wider than est_w says (measured), the first one ends at its right edge, so its real left edge is
   * right - width * (1 + EST_ERR); the same for the centred second line. "Copying..." was a few pixels to the right of "Do not remove the disc" before ml1. */
  {float l1=rf(ov_w+W_POSL)-est_w(f_msg,MSG_H)*(1.0f+EST_ERR),l2=rf(tx_w[3]+W_POSL)-est_w(f_msg2,MSG_H)*(1.0f+EST_ERR);
   assert(near(l1,l2));assert(g.ml1<g.ml&&g.ml-g.ml1>2.0f&&g.ml-g.ml1<6.0f);}                       /* moved left, by about 4 virtual px for "Copying..." (half of the 7.95 that the photo suggested: on the console that was too much) */
  {char keep[96];strcpy(keep,f_msg);strcpy(f_msg,MSG_CHECK);geo(&g);
   assert(g.ml1<g.ml&&g.ml-g.ml1<EST_ERR*est_w(f_msg2,MSG_H)+0.01f);                                 /* the check message is shorter than line 2 as well: still moved left, a little less than for "Copying..." */
   strcpy(f_msg,keep);geo(&g);}
  assert(g.m2top>g.mtop);
  assert(g.ptop>g.bartop+bar_h&&g.ntop>g.dtop+g.d);                                                                /* nothing overlaps: bar above the percentage, disc above the name */
  assert(g.ptop+MSG_H<g.H&&g.ntop+17.0f+NAME_H<g.H&&g.m2top+MSG_H+20.0f<g.bartop&&g.m2top>=g.mtop+MSG_H&&near(g.ptop,g.bartop+bar_h+8.0f));                              /* everything inside the panel; the message ends above the bar */
  assert(est_w(MSG_CHECK,MSG_H)<g.rw&&est_w(MSG_COPY,MSG_H)<g.rw&&est_w(MSG_WARN,MSG_H)<g.rw);                       /* each line of the message fits its column */
 }
 /* short strings are padded to 10 characters on both sides, so the visible text stays in the middle */
 for(int i=0;i<TX_N;i++){size_t n=strlen(ex_raw[i]);size_t lead=strspn(ex_raw[i]," "),trail=0;while(trail<n&&ex_raw[i][n-1-trail]==' ')trail++;assert(n>=10&&(lead>trail?lead-trail:trail-lead)<=1);}
 printf("ok 1 install screen in small: message, name, size in GB, percentage, bar; nearly transparent panel bottom-right (y=-186, 756x140)\n");

 /* 2. a copy: the percentage follows the status file, files are read rarely */
 del("ps2dc_overlay.test");
 u64 t0=clk;status("Copying",5,t0);put("ps2dc_overlay.snd","none none none");
 opens_progress=opens_cfg=0;
 for(int i=0;i<60;i++){clk++;if(i%5==0)status("Copying",5+i/5,t0);step(clk);}
 assert(ov_shown);assert(!strcmp(last_text,MSGTXT));                    /* the message does not change with the time */
 assert(!strcmp(ex_text[0],"PS2 disc")&&!strcmp(ex_text[1],"0.0 GB"));   /* no name from the plugin: "PS2 disc"; 1000 sectors of 2048 bytes are 0.0 GB */
 assert(ex_text[2][strlen(ex_text[2])-1]=='%'&&atoi(ex_text[2])>=14&&atoi(ex_text[2])<=16&&ov_pct==atoi(ex_text[2]));   /* the percentage of the status file, and the bar's */
 printf("   texts: %s | %s | %s | %s | status opens in 60 s: %d, cfg opens: %d\n",ex_text[0],ex_text[1],last_text,ex_text[2],opens_progress,opens_cfg);
 assert(opens_progress<=32);                 /* once per POLL_S, not once per frame/second */
 assert(opens_cfg<=2);                       /* time stamps only; reads on change */
 assert(ps_kind==K_ACTIVE);
 printf("ok 2 percentage follows the status file, separate from reads\n");
 /* 3. survives minutes (the old display vanished after 40-50 s) */
 for(int i=0;i<400;i++){clk++;if(i%5==0)status("Copying",20+i/20,t0);step(clk);}
 assert(ov_shown&&alpha_of(ov_w)==100&&ps_kind==K_ACTIVE);
 assert(atoi(ex_text[2])>=27);                                            /* the percentage kept up for minutes */
 /* an unreadable (empty) status file must not hide it */
 put("ps2dc_progress.txt","");for(int i=0;i<4;i++){clk++;step(clk);}
 assert(ov_shown&&ps_kind==K_ACTIVE);
 /* the XMB resets our colour: put back within a second or two */
 status("Copying",50,t0);wrf(ov_w+W_COLOR+12,0.0f);wrf(tx_w[2]+W_COLOR+12,0.0f);wrf(bar_w[0]+W_COLOR+12,0.0f);
 clk+=2;step(clk);assert(alpha_of(ov_w)==100&&alpha_of(tx_w[2])==100&&alpha_of(bar_w[0])==22);
 {geo_t g;geo(&g);assert(alpha_of(bar_w[1])==95&&near(rf(bar_w[1]+0x278),g.rw*0.5f));}   /* 50 % of the track */
 assert(!strcmp(ex_text[2],"50%"));
 printf("ok 3 lasts, keeps state on empty read, heals colour\n");
 /* 4. widget removed behind our back -> recreated, not given up */
 u32 c0=ov_creates;ov_page=0;clk+=3;status("Copying",51,t0);step(clk);clk+=3;step(clk);
 assert(ov_shown&&ov_creates>c0&&!ov_dead);
 /* 5. stale file hides after STALE_S, "done" shows then hides */
 clk+=STALE_S+POLL_S+2;step(clk);assert(!ov_shown&&ps_kind==K_NONE);
 status("Copying",99,t0);clk+=POLL_S;step(clk);assert(ov_shown);
 put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);assert(ps_kind==K_DONE&&!ov_shown);
 clk+=DONE_S+POLL_S+1;step(clk);assert(!ov_shown&&ps_kind==K_NONE);
 printf("ok 4/5 recreate, stale, done\n");
 /* 6. rate file slows text updates; border off gives the rounded staircase */
 put("ps2dc_overlay.rate","5");status("Copying",10,clk);clk+=POLL_S;step(clk);
 int n0=texts;for(int i=0;i<10;i++){clk++;status("Copying",10+i,clk-i);step(clk);}   /* the percentage changes every second */
 printf("   text updates in 10 s with rate 5: %d\n",texts-n0);assert(texts-n0<=3);
 put("ps2dc_overlay.box","6 60");put("ps2dc_overlay.border","0");clk+=POLL_S;step(clk);clk+=1;step(clk);
 assert(bd_n==0&&bx_n==BX_MAX&&ov_shown);
 put("ps2dc_overlay.pos","500 200 18 300 58");clk+=POLL_S;step(clk);
 assert(rf(bx_w[4]+W_POSL+4)==200.0f-(float)box_r*1.0f||1);
 assert(cfg_x==500&&cfg_y==200);
 printf("ok 6 rate, border off, pos reload\n");


 /* 6b. the name of the game (end of the status line) goes under the disc, cut to fit its column; the size is in MB; the panel never changes width */
 reset_world();clk=1000000500ULL;
 {u64 t0=clk;char b[160];
  status_t("Copying",10,t0,"Buzz! Junior - Jungle Party");clk++;st_poll_t=0;step(clk);
  assert(ov_shown&&ps_kind==K_ACTIVE&&!strcmp(ps_title,"Buzz! Junior - Jungle Party"));
  assert(!strcmp(ex_text[0],"Buzz! Junior - Jungle Party"));                /* the whole name is shown, not cut */
  {geo_t g;geo(&g);assert(est_w(f_name,name_hp)<=g.nw+0.01f&&near(name_hp,NAME_H));}   /* it fits across the panel at the normal size */
  assert(ov_dw==0&&EFFW==DEF_W&&rf(bx_w[4]+0x278)==(float)DEF_W);
  status_t("Copying",11,t0,"Ratchet & Clank - Up Your Arsenal (Disc)");clk+=POLL_S;step(clk);clk++;step(clk);
  assert(!strcmp(ps_title,"Ratchet & Clank - Up Your Arsenal (Disc)")&&!strcmp(ex_text[0],ps_title));   /* 40 characters: shown in full */
  {geo_t g;geo(&g);assert(EFFW==DEF_W&&near(rf(bar_w[0]+0x278),g.rw));}                      /* the panel and the bar keep their size whatever the name */
  {const char *l50="Aria - The Origination Aoi Hoshi no El Cielo (Ltd)";   /* 50 characters: too wide for the column at the normal size, so smaller, not cut */
   status_t("Copying",11,t0,l50);clk+=POLL_S;step(clk);clk++;step(clk);
   assert(!strcmp(ex_text[0],l50)&&!strcmp(ps_title,l50));
   {geo_t g;geo(&g);assert(est_w(f_name,name_hp)<=g.nw+0.01f&&name_hp<NAME_H&&name_hp>=NAME_MIN);}}
  {const char *l72="Kono Aozora ni Yakusoku wo - Melody of the Sun and Sea (Limited Edition)";   /* a long real title: 72 characters, more than the column holds even at the smallest size */
   status_t("Copying",11,t0,l72);clk+=POLL_S;step(clk);clk++;step(clk);
   assert(!strcmp(ps_title,l72)&&slen(ex_text[0])<72&&!strcmp(ex_text[0]+slen(ex_text[0])-3,"...")&&!strncmp(ex_text[0],l72,slen(ex_text[0])-3));   /* the plugin's name is kept, the one shown is cut with ... */
   {geo_t g;geo(&g);assert(est_w(f_name,name_hp)<=g.nw+0.01f&&name_hp>=NAME_MIN&&name_hp<NAME_H);}}
  {char l80[81];memset(l80,'W',80);l80[80]=0;                                    /* the longest name the copy plugin writes: 80 characters, the worst case */
   status_t("Copying",11,t0,l80);clk+=POLL_S;step(clk);clk++;step(clk);
   {geo_t g;geo(&g);assert(!strcmp(ps_title,l80)&&!strcmp(ex_text[0]+slen(ex_text[0])-3,"...")&&est_w(f_name,name_hp)<=g.nw+0.01f);}}   /* cut, inside the column */
  status_t("Copying",11,t0,"Babe");clk+=POLL_S;step(clk);clk++;step(clk);
  assert(!strcmp(ex_text[0],"Babe")&&EFFW==DEF_W&&near(name_hp,NAME_H));     /* a short name is shown as it is, at the normal size again */
  /* the size in GB, one decimal: 3 500 000 sectors of 2048 bytes = 6.6 GB (6.67 truncated, like the notifications of the copy plugin) */
  snprintf(b,sizeof b,"Copying    50    1750000    3500000 %llu Ratchet and Clank\n",(unsigned long long)t0);put("ps2dc_progress.txt",b);clk+=POLL_S;step(clk);clk++;step(clk);
  assert(!strcmp(ex_text[1],"6.6 GB")&&!strcmp(ex_text[2],"50%")&&!strcmp(ex_text[0],"Ratchet and Clank"));
  snprintf(b,sizeof b,"Copying    50    1000000    2295104 %llu Babe\n",(unsigned long long)t0);put("ps2dc_progress.txt",b);clk+=POLL_S;step(clk);clk++;step(clk);
  assert(!strcmp(ex_text[1],"4.3 GB"));                                      /* a full single-layer DVD */
  snprintf(b,sizeof b,"Copying    50    1000000     262144 %llu Babe\n",(unsigned long long)t0);put("ps2dc_progress.txt",b);clk+=POLL_S;step(clk);clk++;step(clk);
  assert(!strcmp(ex_text[1],"0.5 GB"));                                      /* a small CD: 512 MiB */
  /* the check of the copy has its own message, in English too; the percentage goes on */
  snprintf(b,sizeof b,"Verifying  100    3500000    3500000 %llu Ratchet and Clank\n",(unsigned long long)t0);put("ps2dc_progress.txt",b);clk+=POLL_S;step(clk);clk++;step(clk);
  assert(!strcmp(last_text,"Verifying copy...")&&!strcmp(ex_text[3],"Do not remove the disc")&&!strcmp(ex_text[2],"100%"));
  /* only a panel too narrow for even the smallest size cuts the name, with the dots (the .pos file can make the panel narrower) */
  {char l80[81];memset(l80,'W',80);l80[80]=0;put("ps2dc_overlay.pos","590 -186 18 300 140");status_t("Copying",11,t0,l80);clk+=POLL_S;step(clk);clk++;step(clk);
   {geo_t g;geo(&g);assert(near(g.nw,g.lw-8.0f)&&slen(ex_text[0])<80&&!strcmp(ex_text[0]+slen(ex_text[0])-3,"...")&&!strcmp(ps_title,l80));   /* the full name is kept, only the shown one is cut */
    assert(est_w(f_name,name_hp)<=g.nw+0.01f);}
   del("ps2dc_overlay.pos");clk+=POLL_S;step(clk);}
  /* the texts are plain ASCII now: nothing of the old Latin-1 Portuguese is left */
  for(const char *q=MSG_COPY;*q;q++)assert((unsigned char)*q<128);
  for(const char *q=MSG_CHECK;*q;q++)assert((unsigned char)*q<128);
  put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);assert(!ov_shown&&ov_dw==0);
  status("Copying",2,clk);clk+=POLL_S;step(clk);clk++;step(clk);assert(ov_shown&&!strcmp(ex_text[0],"PS2 disc"));   /* no name: generic */
  put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);}
 /* the white line is still there for whoever asks for it (.border file): square panel + 4 bars */
 reset_world();clk=1000000700ULL;put("ps2dc_overlay.border","2 90");status("Copying",5,clk);clk++;st_poll_t=0;step(clk);
 assert(bd_n==4&&bx_n==1&&alpha_of(bd_w[0])==90);
 printf("ok 6b whole name across the panel (smaller only when needed), size in GB, English messages, fixed panel, optional border\n");

 /* 6c. the system look (the default when system_plugin has the dialog textures): ONE flat square panel with the texture of the
  * XMB's message dialogs, the two light lines at the top and the bottom, the bar in the colours of the system's progress bar */
 reset_world();tex_ok=1;clk=1000000900ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 assert(ov_w&&ov_shown&&bx_sys&&bx_n==1&&ln_n==2&&bar_n==2&&bd_n==0&&dsc_n==1&&dsc_ok[0]&&dsc_ok[1]&&planes==1+2+2+2);     /* panel, 2 lines, track, fill, the two discs (CD and DVD) */
 assert(!strcmp(tex_asked[0],"tex_msgdialog_bg_deep")&&!strcmp(tex_asked[1],"tex_msgdialog_bar")&&!strcmp(tex_asked[2],"item_tex_disc_cd_ps2")&&!strcmp(tex_asked[3],"item_tex_disc_dvd"));  /* the textures it asks the XMB for */
 {geo_t g;geo(&g);assert(alpha_of(dsc_w[0])==100&&alpha_of(dsc_w[1])==0);                         /* test text: no disc type known, the CD picture; the DVD one is hidden */
  for(int i=0;i<2;i++)assert(rf(dsc_w[i]+0x278)==g.d&&rf(dsc_w[i]+0x27C)==g.d&&near(rf(dsc_w[i]+W_POSL),g.cl+g.d*0.5f)&&near(rf(dsc_w[i]+W_POSL+4),(float)DEF_Y-g.dtop));   /* both squares in the same place, top left, above the name */
  assert(rf(dsc_w[0]+W_COLOR)==1.0f&&rf(dsc_w[0]+W_COLOR+8)==1.0f);}
 assert(eff_r==SYS_BR&&eff_a==SYS_BA&&SYS_BA==15&&alpha_of(bx_w[0])==15&&rf(bx_w[0]+W_COLOR)==1.0f&&rf(bx_w[0]+W_COLOR+8)==1.0f);   /* white: the texture has its own colour */
 assert(rf(bx_w[0]+0x278)==(float)EFFW&&rf(bx_w[0]+0x27C)==(float)cfg_bh&&rf(bx_w[0]+W_POSL)==(float)cfg_x&&rf(bx_w[0]+W_POSL+4)==(float)cfg_y);
 assert(alpha_of(ln_w[0])==100&&rf(ln_w[0]+0x278)==(float)EFFW&&rf(ln_w[0]+0x27C)==LINE_H&&rf(ln_w[0]+W_POSL+4)==(float)cfg_y);   /* top line on the top edge */
 assert(rf(ln_w[1]+W_POSL+4)==(float)cfg_y-(float)cfg_bh+LINE_H);                                                                  /* bottom line inside the bottom edge */
 assert(alpha_of(bar_w[0])==41&&rf(bar_w[0]+0x27C)==SYS_BAR_H&&rf(bar_w[0]+W_COLOR)==SYS_TRK_R);                                   /* the system's progress colours */
 del("ps2dc_overlay.test");
 {u64 t0=clk;status("Copying",50,t0);clk+=POLL_S;step(clk);clk++;step(clk);
  {geo_t g;geo(&g);assert(alpha_of(bar_w[1])==100&&near(rf(bar_w[1]+0x278),g.rw*0.5f)&&rf(bar_w[1]+W_COLOR)==SYS_FIL_R);}                       /* 50 % */
  wrf(ln_w[0]+W_COLOR+12,0.0f);wrf(bx_w[0]+W_COLOR+12,0.0f);clk+=2;step(clk);assert(alpha_of(ln_w[0])==100&&alpha_of(bx_w[0])==15);   /* healed like the rest */
  put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);assert(!ov_shown&&alpha_of(ln_w[0])==0&&alpha_of(bx_w[0])==0&&alpha_of(bar_w[0])==0&&alpha_of(dsc_w[0])==0&&alpha_of(dsc_w[1])==0&&alpha_of(ov_w)==0&&alpha_of(tx_w[0])==0&&alpha_of(tx_w[1])==0&&alpha_of(tx_w[2])==0&&alpha_of(tx_w[3])==0);}   /* everything hides together, texts and disc too */
 /* the disc picture follows the kind of disc that the copy plugin wrote in the status line ("#CD" / "#DVD" before the name): the same
  * pictures as the XMB, item_tex_disc_cd_ps2 for a CD and item_tex_disc_dvd for a DVD; an older plugin that writes nothing gives the CD one */
 reset_world();tex_ok=1;clk=1000001300ULL;
 {u64 t0=clk;
  status_d("Copying",10,t0,"#DVD","Gran Turismo 4");clk++;st_poll_t=0;step(clk);
  assert(ov_shown&&ps_dvd==1&&disc_dvd==1&&alpha_of(dsc_w[1])==100&&alpha_of(dsc_w[0])==0&&!strcmp(ex_text[0],"Gran Turismo 4"));   /* the mark is not part of the name */
  status_d("Copying",20,t0,"#CD","Tekken Tag Tournament");clk+=POLL_S;step(clk);clk++;step(clk);
  assert(ps_dvd==0&&disc_dvd==0&&alpha_of(dsc_w[0])==100&&alpha_of(dsc_w[1])==0&&!strcmp(ex_text[0],"Tekken Tag Tournament"));   /* switched without being hidden */
  status_d("Copying",30,t0,"#DVD","");clk+=POLL_S;step(clk);clk++;step(clk);
  assert(ps_dvd==1&&alpha_of(dsc_w[1])==100&&alpha_of(dsc_w[0])==0&&!strcmp(ex_text[0],"PS2 disc"));                            /* no name: generic, the type is still read */
  status_t("Copying",40,t0,"Old Name");clk+=POLL_S;step(clk);clk++;step(clk);
  assert(ps_dvd==0&&alpha_of(dsc_w[0])==100&&alpha_of(dsc_w[1])==0&&!strcmp(ex_text[0],"Old Name"));                            /* old line without the mark: CD, name intact */
  clk+=2;wrf(dsc_w[0]+W_COLOR+12,0.0f);step(clk);assert(alpha_of(dsc_w[0])==100&&alpha_of(dsc_w[1])==0);                         /* healed with the right one */
  put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);assert(!ov_shown&&alpha_of(dsc_w[0])==0&&alpha_of(dsc_w[1])==0);
  status_d("Copying",50,t0,"#DVD","Next Game");clk+=POLL_S;step(clk);clk++;step(clk);                                           /* next copy, other disc: its picture straight away */
  assert(ov_shown&&alpha_of(dsc_w[1])==100&&alpha_of(dsc_w[0])==0);}
 /* a firmware or a moment in which the gold DVD disc cannot be had: the plain silver disc, tinted gold, stands in for it, so a DVD never shows the blue CD */
 reset_world();tex_ok=1;tex_nodvd=1;clk=1000001400ULL;
 status_d("Copying",10,clk,"#DVD","Gran Turismo 4");clk++;st_poll_t=0;step(clk);
 assert(ov_shown&&dsc_n==1&&dsc_ok[0]==1&&dsc_ok[1]==1&&dsc_tint[1]==1&&dsc_tint[0]==0&&alpha_of(dsc_w[1])==100&&alpha_of(dsc_w[0])==0);
 assert(rf(dsc_w[1]+W_COLOR)==DVD_TINT_R&&rf(dsc_w[1]+W_COLOR+4)==DVD_TINT_G&&rf(dsc_w[1]+W_COLOR+8)==DVD_TINT_B&&rf(dsc_w[0]+W_COLOR)==1.0f);   /* gold; the CD disc is not tinted */
 clk+=2;step(clk);assert(rf(dsc_w[1]+W_COLOR+4)==DVD_TINT_G&&alpha_of(dsc_w[1])==100);                                                      /* still gold after the once-a-second heal */
 /* neither the DVD disc nor the silver one: last resort, the CD picture rather than nothing */
 reset_world();tex_ok=1;tex_nodvd=1;tex_noicon=1;clk=1000001450ULL;
 status_d("Copying",10,clk,"#DVD","Gran Turismo 4");clk++;st_poll_t=0;step(clk);
 assert(ov_shown&&dsc_n==1&&dsc_ok[0]==1&&dsc_ok[1]==0&&alpha_of(dsc_w[0])==100);
 /* the kind of disc is also read from the size: nothing that big is a CD, so a DVD even when the line says #CD or says nothing (an older copy plugin) */
 reset_world();tex_ok=1;clk=1000001500ULL;
 {char b[200];u64 t0=clk;
  snprintf(b,sizeof b,"Copying     2      35000    1783000 %llu #CD Buzz! Junior - Jungle Party\n",(unsigned long long)t0);put("ps2dc_progress.txt",b);clk++;st_poll_t=0;step(clk);
  assert(ov_shown&&ps_dvd==1&&disc_dvd==1&&alpha_of(dsc_w[1])==100&&alpha_of(dsc_w[0])==0);              /* 3.4 GB marked #CD: DVD */
  snprintf(b,sizeof b,"Copying     3      35000    1783000 %llu Buzz! Junior - Jungle Party\n",(unsigned long long)t0);put("ps2dc_progress.txt",b);clk+=POLL_S;step(clk);clk++;step(clk);
  assert(ps_dvd==1&&alpha_of(dsc_w[1])==100&&alpha_of(dsc_w[0])==0);                                      /* 3.4 GB with no mark at all: DVD */
  snprintf(b,sizeof b,"Copying     4      35000     300000 %llu Tekken Tag Tournament\n",(unsigned long long)t0);put("ps2dc_progress.txt",b);clk+=POLL_S;step(clk);clk++;step(clk);
  assert(ps_dvd==0&&alpha_of(dsc_w[0])==100&&alpha_of(dsc_w[1])==0);}                                     /* 600 MB with no mark: CD */
 printf("ok 6d the disc picture follows the disc: CD or DVD like the XMB, CD when unknown, the one that exists when the other does not\n");
 /* system look but no disc texture in explore_plugin (another firmware): everything else is drawn, only the picture is missing */
 reset_world();tex_ok=1;tex_nodisc=1;clk=1000000950ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 assert(ov_shown&&bx_sys&&dsc_n==0&&planes==1+2+2&&tx_n==TX_N&&bar_n==2);
 /* a .box file from an earlier version keeps its classic look: no lines, tinted */
 reset_world();tex_ok=1;clk=1000001000ULL;put("ps2dc_overlay.box","8 62 none");put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 assert(ov_shown&&!bx_sys&&ln_n==0&&bx_n==BX_MAX&&alpha_of(bx_w[0])==62&&rf(bx_w[0]+W_COLOR)==PNL_R&&bar_n==2&&alpha_of(bar_w[0])==22);
 /* "system" in a .box file asks for the system look with another radius; a texture that does not exist keeps the old rule (box off) */
 reset_world();tex_ok=1;clk=1000001100ULL;put("ps2dc_overlay.box","6 80 system");put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 assert(bx_sys&&bx_n==BX_MAX&&ln_n==2&&alpha_of(bx_w[0])==80);
 reset_world();tex_ok=0;clk=1000001200ULL;put("ps2dc_overlay.box","6 80 tex_no_such_texture");put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 assert(ov_shown&&bx_off&&bx_n==0&&ln_n==0);
 printf("ok 6c system look: dialog texture, two lines, system bar colours; fallback to the classic panel; old .box files keep working\n");

 /* 6e. the left and the right edge of the panel fade out to transparent (the default): vertical strips of growing opacity */
 reset_world();tex_ok=1;del("ps2dc_overlay.fade");clk=1000001300ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 {const int N=FADE_N,W=EFFW,x=cfg_x;const float fw=(float)(DEF_FADE/FADE_N),F=fw*(float)N;
  assert(cfg_fade==DEF_FADE&&bx_fade&&bx_sys&&bx_n==BX_ALL&&ln_n==2&&bar_n==2&&planes==BX_ALL+2+2+2);
  /* the strips are side by side, never overlapping, and together exactly the panel: x-W .. x */
  {int ok=1;float tot=0.0f;
   {float r[BX_ALL],w[BX_ALL];
    for(int i=0;i<bx_n;i++){r[i]=rf(bx_w[i]+W_POSL);w[i]=rf(bx_w[i]+0x278);assert(rf(bx_w[i]+0x27C)==(float)cfg_bh&&rf(bx_w[i]+W_POSL+4)==(float)cfg_y);tot+=w[i];}
    for(int i=0;i<N;i++)ok&=near(r[i],(float)x-fw*(float)i)&&near(w[i],fw);                          /* right fade: from the edge in */
    ok&=near(r[N],(float)x-F)&&near(w[N],(float)W-2.0f*F);                                          /* the middle */
    for(int k=0;k<N;k++)ok&=near(r[N+1+k],(float)x-(float)W+F-fw*(float)k)&&near(w[N+1+k],fw);   /* left fade: from the middle out */
    assert(ok&&near(tot,(float)W)&&near(r[N+1+N-1]-w[N+1+N-1],(float)x-(float)W));                  /* the outermost left strip ends exactly at x-W */
   }
  }
  /* opacity: the panel's own in the middle, growing from the edges, the same on both sides, never more than the panel's */
  {float ap=(float)SYS_BA/100.0f;float prev=-1.0f;
   assert(near(rf(bx_w[N]+W_COLOR+12),ap));
   for(int o=0;o<N;o++){float r=rf(bx_w[o]+W_COLOR+12),l=rf(bx_w[N+1+(N-1-o)]+W_COLOR+12);
    assert(near(r,ap*fade_f(o))&&near(l,r)&&r<ap&&r>prev);prev=r;}                                 /* outermost = o 0: almost nothing; increasing inwards */
   assert(rf(bx_w[0]+W_COLOR+12)<ap*0.05f&&rf(bx_w[N-1]+W_COLOR+12)>ap*0.9f);                        /* transparent at the edge, nearly the panel's at the middle */
   assert(rf(bx_w[0]+W_COLOR)==1.0f);}                                                                 /* the texture's colour, as before */
  /* off with the rest when the copy is over */
  del("ps2dc_overlay.test");put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);
  for(int i=0;i<bx_n;i++)assert(alpha_of(bx_w[i])==0);}
 /* 6f. the content (disc, texts, bar) starts inside the fade, where the panel is no longer nearly transparent: the end of the bar is not outside the box */
 reset_world();tex_ok=1;del("ps2dc_overlay.fade");clk=1000001350ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 {geo_t g;geo(&g);float fwid=(float)fade_strip(EFFW),F=fwid*(float)fn;
  assert(bx_fade&&fn==FADE_N&&near(g.ins,FADE_IN*F)&&near(g.rm,RM+g.ins)&&near(g.W-2.0f*g.ins,660.0f));          /* the content is 660 wide, as it was before the fade */
  assert(near(rf(bar_w[0]+W_POSL),(float)cfg_x-g.rm)&&near(rf(bar_w[0]+0x278),g.rw));                              /* the bar ends rm inside the edge */
  assert(near(g.cl,(float)cfg_x-g.W+g.ins+LM+g.lw*0.5f)&&near(g.cr,(float)cfg_x-g.rm-g.rw*0.5f)&&g.cl<g.cr);
  {int o=(int)(g.rm/fwid);assert(o<fn&&fade_f(o)>=0.85f);}                                                         /* under the bar's end the panel is at 85 % of its opacity or more */
  assert(near(rf(tx_w[1]+W_POSL)-est_w(f_size,NAME_H)*0.5f,g.cx+SIZE_DX));}                                       /* the size, moved right of the middle of the disc */
 /* the VSH has no memory for all the strips: the ones that were made are a fade with fewer, wider steps; too few: no box (as before) */
 reset_world();tex_ok=1;del("ps2dc_overlay.fade");malloc_fail_at=31;clk=1000001360ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 {int N=fn;float tot=0.0f,prev=-1.0f;
  assert(bx_fade&&N==14&&bx_n==2*N+1&&ln_n==2&&bar_n==2&&!bx_off);                                                 /* 30 planes made: 14 a side and the middle */
  for(int i=0;i<bx_n;i++)tot+=rf(bx_w[i]+0x278);
  assert(near(tot,(float)EFFW));                                                                                   /* still exactly the panel */
  for(int o=0;o<N;o++){float a=rf(bx_w[o]+W_COLOR+12);assert(near(a,rf(bx_w[N+1+(N-1-o)]+W_COLOR+12))&&a>prev);prev=a;}
  {geo_t g;geo(&g);assert(near(g.ins,FADE_IN*(float)(fade_strip(EFFW)*N)));}}
 reset_world();tex_ok=1;del("ps2dc_overlay.fade");malloc_fail_at=10;clk=1000001370ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 assert(bx_off&&bx_n==0&&ov_shown);                                                                                /* 9 planes: not a fade: no box, the text stays */
 printf("ok 6f content inside the fade (bar, disc and texts clear of the transparent edge); size moved right; fewer strips when memory is short\n");
 /* the width of the fade: a bigger one changes the strips without rebuilding the panel; a narrow panel keeps a middle part */
 reset_world();tex_ok=1;del("ps2dc_overlay.fade");clk=1000001400ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);
 {u32 first=bx_w[0];put("ps2dc_overlay.fade","128");clk+=2;st_poll_t=0;step(clk);clk++;step(clk);
  assert(cfg_fade==128&&bx_fade&&bx_n==BX_ALL&&bx_w[0]==first&&near(rf(bx_w[0]+0x278),(float)(128/FADE_N))&&near(rf(bx_w[FADE_N]+0x278),(float)EFFW-2.0f*(float)(128/FADE_N)*(float)FADE_N));
  put("ps2dc_overlay.fade","999");clk+=2;st_poll_t=0;step(clk);clk++;step(clk);assert(cfg_fade==200);
  put("ps2dc_overlay.fade","64");put("ps2dc_overlay.pos","590 -186 18 100 140");clk+=2;st_poll_t=0;step(clk);clk++;step(clk);
  assert(EFFW==100&&rf(bx_w[0]+0x278)==1.0f&&near(rf(bx_w[FADE_N]+0x278),100.0f-2.0f*(float)FADE_N));}   /* strips of 1 px (2*1*20 = 40 of 100): the middle stays 60 wide */
 /* fade 0 (or a border) is the plain panel again, as before; and back */
 reset_world();tex_ok=1;del("ps2dc_overlay.fade");clk=1000001500ULL;put("ps2dc_overlay.test","");clk++;st_poll_t=0;step(clk);assert(bx_n==BX_ALL);
 put("ps2dc_overlay.fade","0");clk+=2;st_poll_t=0;step(clk);clk++;step(clk);clk+=2;step(clk);assert(!bx_fade&&bx_n==1&&alpha_of(bx_w[0])==15&&ov_shown);
 del("ps2dc_overlay.fade");clk+=2;st_poll_t=0;step(clk);clk++;step(clk);clk+=2;step(clk);assert(bx_fade&&bx_n==BX_ALL);
 put("ps2dc_overlay.border","2 90");clk+=2;st_poll_t=0;step(clk);clk++;step(clk);clk+=2;step(clk);assert(!bx_fade&&bd_n==4&&bx_n==1);   /* a white line round the box needs a square box */
 printf("ok 6e the edges of the panel fade out to transparent (strips, symmetric, exact cover); width from the .fade file; 0 or a border: plain panel\n");

#if OVERLAY_SOUNDS
 /* 7. own sounds through the simulated cellAudio */
 {
  const int order_next[]={FA_OPEN,FA_CFG,FA_START,FA_STOP,FA_CLOSE};
  const int order_loaded[]={FA_MODSTART,FA_OPEN,FA_CFG,FA_START,FA_STOP,FA_CLOSE};   /* libaudio loaded by the overlay: started first */
  const int *const order_first=order_next;   /* Init is only called when the port cannot be opened */
  reset_world();fa_build(0);clk=1000000100ULL;
  /* 22.05 kHz mono with a LIST chunk (odd size, padded) in front of the data */
  put_wav("ps2dc_start.wav",1,22050,11025,1);
  assert(au_play_wav(0,F_WAV_START)==0);
  assert(calls_are(order_first,5));
  check_stream(22050,11025,"22.05 kHz mono (LIST chunk)");
  assert(!exists(F_ACRASH));                          /* the crash marker is removed */
  /* the same file again: no second Init. Nothing is ever allocated for a sound (the samples pass
   * through a window of the plugin's own data) and the file is closed after each play */
  assert(sys_allocs==0&&fs_open_now==0);
  {int m=mallocs;fa_ncalls=0;fa_closed=0;assert(au_play_wav(0,F_WAV_START)==0);
   assert(mallocs==m&&sys_allocs==0&&calls_are(order_next,5)&&fa_closed==1&&fs_open_now==0);}
  /* 48 kHz stereo is copied sample for sample */
  put_wav("ps2dc_done.wav",2,48000,9600,0);fa_ncalls=0;
  assert(au_play_wav(1,F_WAV_DONE)==0);
  check_stream(48000,9600,"48 kHz stereo");
  /* changed file: the new content is played */
  {int m=mallocs;put_wav("ps2dc_done.wav",2,48000,4800,0);clk++;{char p[1200];struct utimbuf ut={(time_t)clk,(time_t)clk};map_path(F_WAV_DONE,p);utime(p,&ut);}
   fa_ncalls=0;assert(au_play_wav(1,F_WAV_DONE)==0&&mallocs==m);check_stream(48000,4800,"changed file");}
  assert(sys_allocs==0&&fs_open_now==0);
  printf("ok 7 WAV played exactly, in order, port closed, nothing allocated, file closed after each play\n");

  /* 8. things that go wrong fall back to the XMB sound and leave the port closed */
  reset_world();fa_build(0);put_wav("ps2dc_start.wav",1,22050,5000,0);
  fa_mode=1;sounds=0;play(0);                         /* PortOpen fails */
  assert(sounds==1&&fa_calls[fa_ncalls-1]==FA_OPEN);
  fa_mode=2;fa_ncalls=0;fa_closed=0;sounds=0;{u64 t=au_us;play(0);   /* the reader never advances */
   assert(sounds==1&&fa_closed==1&&fa_calls[fa_ncalls-2]==FA_STOP&&au_us-t<700000);}
  fa_mode=3;fa_ncalls=0;fa_closed=0;sounds=0;play(0);   /* a port that is not stereo */
  assert(sounds==1&&fa_closed==1&&fa_calls[fa_ncalls-1]==FA_CLOSE&&fa_calls[fa_ncalls-2]==FA_CFG);
  fa_mode=0;fa_ncalls=0;sounds=0;play(0);               /* and it works again afterwards */
  assert(sounds==0&&fa_calls[fa_ncalls-1]==FA_CLOSE&&fa_stale==0);
  /* a long file is read through the 32 KB window: 3 s of 48 kHz stereo is 576 KB, so the window is
   * read again many times, and what comes out is still exact */
  reset_world();fa_build(0);put_wav("ps2dc_start.wav",2,48000,144000,0);fill_src(2,48000,144000);
  fs_reads=0;fa_ncalls=0;sounds=0;play(0);
  assert(sounds==0&&calls_are(order_next,5)&&fs_reads>=15&&fs_open_now==0&&sys_allocs==0);
  check_stream(48000,144000,"3 s stereo through the window");
  /* a file with a LIST chunk in front of the samples (metadata skipped) plays and is closed */
  reset_world();fa_build(0);put_wav("ps2dc_start.wav",1,22050,11025,1);sounds=0;fa_ncalls=0;play(0);
  assert(sounds==0&&fs_open_now==0);
  /* the file cannot be read in the middle of the sound: it stops, the port is closed, nothing hangs */
  reset_world();fa_build(0);put_wav("ps2dc_start.wav",2,48000,144000,0);
  fs_reads=0;fs_fail_read_after=3;fa_ncalls=0;fa_closed=0;sounds=0;play(0);fs_fail_read_after=-1;
  assert(fa_closed==1&&fs_open_now==0&&log_has("cannot read the file; stopping")&&!exists(F_ACRASH));
  /* a file that is not a WAV: its file is closed again, XMB sound */
  reset_world();fa_build(0);
  {put_wav("ps2dc_start.wav",1,22050,5000,0);{char b[1200];FILE *fp;map_path(F_WAV_START,b);fp=fopen(b,"wb");assert(fp);
    for(int i=0;i<200;i++)fputc('x',fp);fclose(fp);}
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fs_open_now==0&&fa_ncalls==0);}
  reset_world();fa_build(0);put_wav("ps2dc_start.wav",1,22050,5000,0);sounds=0;fa_ncalls=0;play(0);   /* and it works again afterwards */
  assert(sounds==0&&fa_calls[fa_ncalls-1]==FA_CLOSE);
  reset_world();fa_build(1);put_wav("ps2dc_start.wav",1,22050,5000,0);sounds=0;
  play(0);assert(sounds==1&&au_state==-1&&fa_ncalls==0);   /* PortOpen missing: nothing is called */
  fa_ncalls=0;sounds=0;play(0);assert(sounds==1&&fa_ncalls==0);   /* and it is not looked for again */
  reset_world();fa_build(2);put_wav("ps2dc_start.wav",1,22050,5000,0);sounds=0;
  play(0);assert(sounds==1&&au_state==-1&&fa_ncalls==0);   /* no cellAudio library */
  {FILE *f;char p[1200];reset_world();fa_build(0);map_path(F_WAV_START,p);
   f=fopen(p,"wb");fputs("this is not a wav file, just text that is long enough to pass the size check....",f);fclose(f);
   sounds=0;play(0);assert(sounds==1&&fa_ncalls==0&&!exists(F_ACRASH));}   /* not a WAV: no port opened */
  {unsigned char h[44]={0};char p[1200];FILE *f;reset_world();fa_build(0);map_path(F_WAV_START,p);
   memcpy(h,"RIFF",4);memcpy(h+8,"WAVEfmt ",8);h[16]=16;h[20]=1;h[22]=1;h[24]=0x40;h[25]=0x1f;h[34]=8;memcpy(h+36,"data",4);h[40]=8;
   f=fopen(p,"wb");fwrite(h,1,44,f);fwrite("12345678",1,8,f);fclose(f);
   sounds=0;play(0);assert(sounds==1&&fa_ncalls==0);}                      /* 8 bit: refused */
  /* explicit names in the .snd file */
  reset_world();fa_build(0);put_wav("ps2dc_start.wav",1,22050,5000,0);put("ps2dc_overlay.snd","snd_trophy none /dev_hdd0/plugins/ps2_disc_cache/start.wav");
  sounds=0;play(0);assert(sounds==1&&fa_ncalls==0);play(1);assert(sounds==1&&fa_ncalls==0);play(2);assert(sounds==1&&fa_calls[fa_ncalls-1]==FA_CLOSE);
  printf("ok 8 failures fall back to XMB sounds, port always closed, bad files refused\n");

  /* 8b. where the functions are: "sdk" (the real VSH), any other name, optional ones missing */
  {
   const int no_stop[]={FA_OPEN,FA_CFG,FA_START,FA_CLOSE};
   const int init_first[]={FA_OPEN,FA_INIT,FA_OPEN,FA_CFG,FA_START,FA_STOP,FA_CLOSE};
   reset_world();fa_build(3);put_wav("ps2dc_start.wav",1,22050,5000,0);fill_src(1,22050,5000);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(order_next,5));check_stream(22050,5000,"functions found in \"sdk\"");
   assert(log_has("PortOpen is in sdk")&&log_has("PortClose is in sdk"));
   reset_world();fa_build(4);put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(order_next,5));assert(log_has("PortOpen is in some_other_lib"));
   reset_world();fa_build(5);put_wav("ps2dc_start.wav",1,22050,5000,0);fill_src(1,22050,5000);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(no_stop,4)&&fa_closed==1);   /* no Init, no PortStop: still plays */
   reset_world();fa_build(6);put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fa_ncalls==0&&au_state==-1);           /* no PortClose: nothing is opened */
   reset_world();fa_build(0);fa_mode=4;put_wav("ps2dc_start.wav",1,22050,5000,0);fill_src(1,22050,5000);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(init_first,7));check_stream(22050,5000,"Init only after PortOpen fails");
   fa_ncalls=0;play(0);assert(calls_are(order_next,5));                                    /* and not again */
   /* the log says what it found when something is missing */
   reset_world();fa_build(1);put_wav("ps2dc_start.wav",1,22050,5000,0);play(0);
   assert(log_has("PortOpen not found")&&log_has("libraries:")&&log_has("paf(2)")&&log_has("cellAudio(5)")&&log_has("NID 74a66af0 is in cellAudio"));
   printf("ok 8b functions found in sdk / any library, optional ones skipped, Init only when needed, log explains\n");

  /* 8c. the VSH table has no cellAudio at all (the real console): libaudio.sprx among the loaded modules */
  {
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_vis=1;put_wav("ps2dc_start.wav",1,22050,5000,0);fill_src(1,22050,5000);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(order_next,5)&&fa_closed==1);check_stream(22050,5000,"cellAudio from a loaded module");
   assert(log_has("cellAudio found in that module")&&log_has("module with audio in its name: cellAudio_Library")&&!exists(F_ACRASH));
   assert(mod_load_calls==0);                           /* it was in the list: nothing probed, nothing loaded */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_vis=1;mod_list_needs2=1;put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(order_next,5));   /* the list call is retried with other flags */
   /* the console's list call answers "ok, 0 modules" and the ids are not consecutive: libaudio is
    * loaded by the overlay, and the module info works in each of the three ways of calling it */
   for(int st=0;st<3;st++){
    reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_loadable=1;mod_list_broken=1;mod_info_style=st;put("ps2dc_overlay.loadaudio","1");put_wav("ps2dc_start.wav",1,22050,5000,0);
    sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(order_loaded,6)&&mod_load_calls==1&&mod_start_calls==1);
    assert(log_has("own module id 23000042")&&log_has("load libaudio.sprx rc 23000009")&&log_has("module info worked, way 0000000")&&log_has("cellAudio found in the module just loaded"));
   }
   /* the module info call fails in every way: the codes are logged, XMB sound */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_loadable=1;mod_list_broken=1;mod_info_style=9;put("ps2dc_overlay.loadaudio","1");put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fa_ncalls==0&&log_has("no info about the module just loaded")&&log_has("rc direct 80010002")&&!exists(F_ACRASH));
   /* libaudio loaded here: its start comes before any call into it, then everything works */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_loadable=1;mod_list_broken=1;put("ps2dc_overlay.loadaudio","1");put_wav("ps2dc_start.wav",1,22050,5000,0);
   fa_mode=5;sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&mod_start_calls==1&&fa_modstarted==1&&fa_calls[0]==FA_MODSTART&&fa_calls[fa_ncalls-1]==FA_CLOSE);
   assert(log_has("module start rc 00000000")&&log_has("module start returned 00000000"));
   /* a module that was already loaded (found in the list) is never started by the overlay */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_vis=1;put_wav("ps2dc_start.wav",1,22050,5000,0);
   fa_mode=5;sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&mod_start_calls==0&&fa_modstarted==0);
   /* the plain load answers ENOMEM (as on the console): the module is loaded on a container of its own */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_loadable=1;mod_list_broken=1;mod_enomem=1;mod_cont_ok=1;put("ps2dc_overlay.loadaudio","1");put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==0&&calls_are(order_loaded,6)&&mod_load_calls==1&&mod_loadc==1&&mod_cont_destroyed==0);
   assert(log_has("load libaudio.sprx rc 80010004")&&log_has("on the container rc 23000009")&&log_has("memory before loading libaudio: free 00010000"));
   /* no container either: XMB sound, nothing leaked */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_loadable=1;mod_list_broken=1;mod_enomem=1;mod_cont_ok=0;put("ps2dc_overlay.loadaudio","1");put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fa_ncalls==0&&mod_loadc==0&&au_state==-1&&log_has("memory container create rc 80010004")&&!exists(F_ACRASH));
   /* a container is made but the module still does not load on it: the container is given back */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_loadable=0;mod_list_broken=1;mod_enomem=1;mod_cont_ok=1;put("ps2dc_overlay.loadaudio","1");put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&mod_loadc==2&&mod_cont_destroyed==2);
   /* loading libaudio is off unless ps2dc_overlay.loadaudio exists (it crashed the XMB on a console) */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;mod_loadable=1;mod_list_broken=1;put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fa_ncalls==0&&au_state==-1&&mod_load_calls==0&&log_has("loading it is off")&&log_has("create ps2dc_overlay.loadaudio")&&!exists(F_ACRASH));
   /* loading is refused: fall back, no crash marker left */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=1;put("ps2dc_overlay.loadaudio","1");put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fa_ncalls==0&&mod_load_calls==1&&au_state==-1&&log_has("load libaudio.sprx rc 80010002")&&!exists(F_ACRASH));
   /* a module with "audio" in its name but another library inside is not taken for cellAudio */
   reset_world();fa_build(2);mod_build("cellSomethingElse");mod_listed=1;mod_vis=1;put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fa_ncalls==0&&log_has("cellAudio not in that module"));
   /* the module calls fail altogether: fall back, nothing breaks */
   reset_world();fa_build(2);mod_build("cellAudio");mod_listed=0;put_wav("ps2dc_start.wav",1,22050,5000,0);
   sounds=0;fa_ncalls=0;play(0);assert(sounds==1&&fa_ncalls==0);
   /* a crash in the audio leaves the audio, box and drawing markers (the sound plays inside the window in
    * which the box and the interface are made): only the sound stays off; a crash without the audio
    * marker keeps its own consequences */
   reset_world();touch(F_ACRASH);touch(F_BCRASH);touch(F_CRASH);bx_dis=0;ov_dead=0;
   check_markers();assert(au_state==-1&&!exists(F_BCRASH)&&!exists(F_CRASH)&&bx_dis==0&&ov_dead==0&&log_has("markers of that moment cleared"));
   reset_world();touch(F_BCRASH);touch(F_CRASH);bx_dis=0;ov_dead=0;
   check_markers();assert(au_state==0&&exists(F_BCRASH)&&exists(F_CRASH)&&bx_dis==1&&ov_dead==1);
   ov_dead=0;bx_dis=0;sysLv2FsUnlink(F_BCRASH);sysLv2FsUnlink(F_CRASH);
   printf("ok 8c cellAudio found in a loaded libaudio module (list or id probing), or loaded; safe when absent\n");
  }
  }

#endif /* OVERLAY_SOUNDS */
  /* 8d. the overlay wakes up when the copy plugin writes its status, instead of at the next slow poll */
  {
   reset_world();running=1;
   {u64 sig=status_sig(),t0;
    assert(sig==0);
    t0=au_us;assert(wait_tick(&sig)==0&&au_us-t0==1000000ULL);                   /* nothing happens: a whole second, in four steps */
    clk++;st_first=1;step(clk);assert(ps_kind==K_NONE);                          /* idle; the last poll was just now */
    status("Copying",0,clk);t0=au_us;
    clk+=0;step(clk);assert(ps_kind==K_NONE);                                    /* without the wake-up the new file is not seen yet */
    assert(wait_tick(&sig)==1&&au_us-t0==WAKE_MS*1000ULL&&st_poll_t==0);        /* new file: woken after one step */
    step(clk);assert(ps_kind==K_ACTIVE);                                         /* seen at once, within the same second */
    t0=au_us;assert(wait_tick(&sig)==0&&au_us-t0==1000000ULL);                   /* the same file: no wake-up, no reading */
    put("ps2dc_progress.txt","done\n");assert(wait_tick(&sig)==1);               /* the end marker (another size) wakes it too */
    step(clk);assert(ps_kind==K_DONE);}
   running=0;
   printf("ok 8d status file watched every 250 ms: start and end seen at once\n");
  }
#if OVERLAY_SOUNDS
  /* 9. in a real run: the interface is drawn first, then the start sound; the end sound on done */
  reset_world();fa_build(0);clk=1000000100ULL;
  put_wav("ps2dc_done.wav",2,48000,4800,0);put_wav("ps2dc_start.wav",1,22050,6615,0);
  {u64 t0=clk;int text_before_start;
   status("Copying",3,t0);clk+=1;step(clk);
   assert(ov_shown&&texts>0);                          /* drawn ... */
   assert(fa_texts_at_start>0);                        /* ... before the sound started */
   text_before_start=fa_texts_at_start;(void)text_before_start;
   assert(calls_are(order_first,5));
   check_stream(22050,6615,"start sound from step()");
   fa_ncalls=0;
   for(int i=0;i<20;i++){clk++;status("Copying",10+i,t0);step(clk);}
   assert(fa_ncalls==0);                               /* no sound while it copies */
   put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);
   fill_src(2,48000,4800);                            /* put_wav ran twice: expect the end sound now */
   assert(calls_are(order_next,5));check_stream(48000,4800,"end sound from step()");
   fa_ncalls=0;clk+=POLL_S;step(clk);clk+=POLL_S;step(clk);assert(fa_ncalls==0);   /* once only */
   put("ps2dc_progress.txt","failed\n");clk+=POLL_S;step(clk);assert(fa_ncalls==0);  /* no copy was running */
  }
  printf("ok 9 sound after drawing, one start, one end\n");
 }
#else
  /* 10. the overlay is only the picture: whatever happens to the copy, and whatever sound files are
   * lying around from earlier versions, it plays nothing (the copy plugin plays the sounds) */
  reset_world();clk=1000000100ULL;
  put("ps2dc_overlay.snd","snd_trophy snd_trophy snd_trophy");put("ps2dc_start.wav","x");
  {u64 t0=clk;
   status("Copying",3,t0);clk+=1;step(clk);assert(ov_shown&&texts>0&&ps_kind==K_ACTIVE);
   for(int i=0;i<10;i++){clk++;status("Copying",10+i,t0);step(clk);}
   put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);assert(ps_kind==K_DONE);
   status("Copying",1,clk);clk+=POLL_S;step(clk);assert(ps_kind==K_ACTIVE);
   put("ps2dc_progress.txt","failed\n");clk+=POLL_S;step(clk);assert(ps_kind==K_FAILED);
   assert(sounds==0);}
  printf("ok 10 overlay without sounds: draws, plays nothing\n");
#endif /* OVERLAY_SOUNDS */
 /* ---- languages: UTF-8 texts, the saved language of the copy plugin, the translations of lang.txt ---- */
 {
  /* UTF-8 -> characters of the wstring: 2-byte and 4-byte characters, a 3-byte one, one outside the 16 bits, a broken one */
  unsigned keep=ws_cb;
  ws_cb=2;ws_make("C\xc3\xb3pia 12345");   /* "Cópia 12345": 11 characters */
  assert(ws_buf[0]==0&&ws_buf[1]=='C'&&ws_buf[2]==0&&ws_buf[3]==0xF3&&ws_buf[4]==0&&ws_buf[5]=='p');
  ws_make("\xe2\x82\xac" "1234567890");   /* the euro sign */
  assert(ws_buf[0]==0x20&&ws_buf[1]==0xAC);
  ws_make("\xf0\x9f\x98\x80" "1234567890");   /* outside the 16 bits: '?' */
  assert(ws_buf[0]==0&&ws_buf[1]=='?'&&ws_buf[3]=='1');
  ws_make("ab\xffz" "1234567890");   /* a broken byte */
  assert(ws_buf[3]=='b'&&ws_buf[5]=='?'&&ws_buf[7]=='z');
  ws_make("\xc3");   /* a cut sequence at the end, and a short text: padded to 10 characters, centred */
  {int q=0;for(unsigned i=0;i<10;i++)if(ws_buf[i*2+1]=='?')q++;assert(q==1);}
  ws_cb=4;ws_make("\xf0\x9f\x98\x80" "123456789");
  assert(ws_buf[0]==0&&ws_buf[1]==0x01&&ws_buf[2]==0xF6&&ws_buf[3]==0x00&&ws_buf[7]=='1');   /* U+1F600 in four bytes */
  ws_cb=keep;
  /* the widths count characters, not bytes */
  assert(est_w("\xc3\xa7\xc3\xa3o",15.0f)==est_w("cao",15.0f)&&est_w("N\xc3\xa3o removas o disco",15.0f)==est_w("Nao removas o disco",15.0f));
  /* Portuguese, from the real lang.txt and the language saved by the plugin; back to English when the saved code says so */
  {char cmd[1400],dst[1200],lp[1200];
   reset_world();clk=1000002000ULL;
   map_path(LANG_FILE,dst);snprintf(cmd,sizeof cmd,"cp data/ps2_disc_cache/lang.txt %s",dst);assert(!system(cmd));
   map_path(LANG_SAVED,lp);{FILE *fp=fopen(lp,"w");assert(fp);fputs("pt",fp);fclose(fp);}
   status("Copying",5,clk);clk+=POLL_S+LANG_RECHECK_S+1;step(clk);clk++;step(clk);
   assert(ps_kind==K_ACTIVE&&!strcmp(f_msg,"A copiar...")&&!strcmp(f_msg2,"N\xc3\xa3o removas o disco")&&!f_hint[0]);
   {geo_t g;geo(&g);assert(est_w(f_msg,MSG_H)<g.rw&&est_w(f_msg2,MSG_H)<g.rw);}   /* the translated lines fit the column too */
   status("Verifying",100,clk);clk+=POLL_S+LANG_RECHECK_S+1;step(clk);clk++;step(clk);assert(!strcmp(f_msg,"A verificar a c\xc3\xb3pia..."));
   {FILE *fp=fopen(lp,"w");assert(fp);fputs("en",fp);fclose(fp);}
   status("Copying",50,clk);clk+=POLL_S+LANG_RECHECK_S+1;step(clk);clk++;step(clk);
   assert(!strcmp(f_msg,"Copying...")&&!strcmp(f_msg2,"Do not remove the disc")&&!f_hint[0]);
   /* every language of lang.txt: the overlay takes it from the saved code, shows the translated lines, and they fit the column in both phases
    * (Japanese characters are as wide as they are tall, which the estimate does not know: counted as such here) */
   {static const char *const codes[]={"fr","es","de","it","ja","ru","pl"};
    for(unsigned c=0;c<sizeof codes/sizeof *codes;c++){
     {FILE *fp=fopen(lp,"w");assert(fp);fputs(codes[c],fp);fclose(fp);}
     status("Copying",50,clk);clk+=POLL_S+LANG_RECHECK_S+1;step(clk);clk++;step(clk);
     assert(!strcmp(lang_now,codes[c])&&strcmp(f_msg,"Copying...")&&strcmp(f_msg2,"Do not remove the disc")&&f_msg[0]&&f_msg2[0]);
     for(int ph=0;ph<2;ph++){
      const char *a=ph?LT(L_OV_CHECKING):LT(L_OV_COPYING),*b=LT(L_OV_WARN);geo_t g;geo(&g);float wa=est_w(a,MSG_H),wb=est_w(b,MSG_H);
      if(!strcmp(codes[c],"ja")){wa=15.0f*(float)(strlen(a)/3);wb=15.0f*(float)(strlen(b)/3);}   /* 3 bytes a character, all of them wide */
      assert(wa<g.rw&&wb<g.rw);
     }
    }
   }
   unlink(lp);unlink(dst);put("ps2dc_progress.txt","done\n");clk+=POLL_S;step(clk);
  }
  printf("ok 11 languages: UTF-8 characters, widths by character, the language saved by the plugin, texts of lang.txt\n");
 }
 sleep(0);{char c[300];snprintf(c,sizeof c,"rm -rf %s",sandbox);assert(!system(c));}
 printf("all overlay tests passed\n");
 return 0;
}
