/* PS2 Disc Cache 02. GPL-3.0-or-later. VSH user process only. */
#ifdef HOST_TEST
#include "mock_platform.h"
#else
#include <sys/file.h>
#include <sys/thread.h>
#endif
#ifndef SYS_O_TRUNC
#define SYS_O_TRUNC 001000 /* same value as lv2/sysfs.h */
#endif
#include "identity.h"
#include "paths.h"
#ifdef HOST_TEST
#define LANG_NO_DETECT 1   /* the host test has no VSH to ask */
#endif
#include "lang.h"
#define ROOT "/dev_hdd0/PS2ISO"
#define LOG PS2DC_RUN "/plugin.log"
#define DRIVE UINT64_C(0x101000000000006)
#define READ_CHUNK_SECTORS 16
/* Disc insertion latency. The loop polls the (cheap) disc-type syscall every
 * POLL_MS. When a PS2 disc shows up the drive is opened at once (READY_FIRST_MS) and,
 * if it is not ready to be read yet (the drive is still spinning up), retried every
 * READY_STEP_MS for up to READY_MAX_MS. Each failed try costs two syscalls, so the
 * short intervals are free; what is left is the time the drive needs to spin up. */
#define POLL_MS 50
#define READY_FIRST_MS 0
#define READY_STEP_MS 100
#define READY_MAX_MS 8000
static volatile int running;
static u64 worker_id;
static unsigned char transfer[READ_CHUNK_SECTORS*2048] __attribute__((aligned(128)));
/* Copy buffer: up to 512 KB allocated for the copy (sys_memory_allocate, 64 KB
 * pages), falling back to the 32 KB static buffer. */
static unsigned char *xfer=transfer;
static u32 xfer_max=READ_CHUNK_SECTORS;
static u32 xfer_alloc;
static char selected[1024];
static int (*notify_fn)(int,const char*);
static int (*mode_fn)(void);
static opd32 worker_entry_opd;
static int (*space_fn)(const char*,u32*,u64*);
static int (*socket_fn)(int,int,int);
static int (*connect_fn)(int,const void*,u32);
static int (*send_fn)(int,const void*,u32,int);
static int (*close_fn)(int);
static int (*pad_fn)(u32,void*);
__attribute__((weak)) void *memcpy(void *d,const void *s,size_t n) {unsigned char *a=d;const unsigned char *b=s;while(n--)*a++=*b++;return d;}
__attribute__((weak)) void *memset(void *d,int v,size_t n) {unsigned char *a=d;while(n--)*a++=v;return d;}
static unsigned slen(const char *s) {unsigned n=0;while(s[n])n++;return n;}
static int eq(const char *a,const char *b) {while(*a&&*a==*b)a++,b++;return *a==*b;}
static int cat(char *d,unsigned cap,const char *s) {unsigned n=slen(d),m=slen(s);if(n+m>=cap)return -1;memcpy(d+n,s,m+1);return 0;}
static void hex(char *p,u64 x,unsigned digits) {for(unsigned i=0;i<digits;i++)p[digits-1-i]="0123456789abcdef"[(x>>(i*4))&15];p[digits]=0;}
static void sleep_ms(unsigned ms) {lv2syscall1(141,(u64)ms*1000);}
/* sys_time_get_current_time (145): seconds, for copy speed in the log. */
static u64 now_s(void) {u64 sec=0,nsec=0;lv2syscall2(145,(u64)&sec,(u64)&nsec);(void)p1;return sec;}
static u64 copy_start;
/* PS2 DVD (0xFF61) or PS2 CD (0xFF60), as reported by Cobra. */
static int ps2_disc(u32 r){return r==0xff61||r==0xff60;}
static int types(u32 *r,u32 *e,u32 *f) {lv2syscall4(8,0x7020,(u64)r,(u64)e,(u64)f);return (int)p1;}
static int emu_state(void *s) {lv2syscall2(8,0x7023,(u64)s);return (int)p1;}
static int drive_open(u32 *h) {lv2syscall4(600,DRIVE,0,(u64)h,0);return (int)p1;}
/* sys_storage_get_device_info (609): sector count of the inserted disc,
 * both layers (same call webMAN's ripping code uses). 0 if unknown. */
typedef struct {char label[32];u32 unk_08,unk_0c;u64 sector_count;u32 sector_size,unk_30;u8 unk_40[8];} __attribute__((packed)) device_info;
static u64 drive_capacity(void) {
 device_info info;memset(&info,0,sizeof info);
 {lv2syscall2(609,DRIVE,(u64)&info);if(p1)return 0;}
 return info.sector_size==2048?info.sector_count:0;
}
static void drive_close(u32 h) {lv2syscall1(601,h);}
static void logmsg(const char *msg) {s32 fd;u64 w;if(!sysLv2FsOpen(LOG,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_APPEND,&fd,0666,0,0)){sysLv2FsWrite(fd,msg,slen(msg),&w);sysLv2FsWrite(fd,"\n",1,&w);sysLv2FsClose(fd);}}
static int notify_traced;
static void report(const char *msg) {logmsg(msg);if(notify_fn){if(!notify_traced)logmsg("trace: notify call");notify_fn(0,msg);if(!notify_traced){notify_traced=1;logmsg("trace: notify returned");}}}
/* 1: no notifications while copying (progress goes to the log only).
 * Errors and the final "ISO ready" message are always shown. */
#ifndef QUIET_COPY
#define QUIET_COPY 1
#endif
static void info(const char *msg) {if(QUIET_COPY)logmsg(msg);else report(msg);}
/* What the person sees is plain language; the technical reason and the error code
 * only go to the log (ps2disc_cache.log). */
static void problem(const char *friendly,const char *tech,int rc) {char b[200]="PS2 cache: ",h[9];cat(b,sizeof b,tech);cat(b,sizeof b," rc=");hex(h,(u32)rc,8);cat(b,sizeof b,h);logmsg(b);report(friendly);}
static void notice(const char *friendly,const char *tech) {if(tech&&tech[0])logmsg(tech);report(friendly);}
/* Sounds of the copy: played by webMAN together with the notification (see popup_ex), so the overlay is
 * only the picture and the plugin that knows when the copy starts and ends is the one that plays them. */
enum {SND_START,SND_DONE,SND_FAIL,SND_CANCEL};
static void popup_ex(const char *msg,int icon,int snd);   /* icon: webMAN's icon number or -1; snd: SND_* or -1 */
static void problem_snd(const char *friendly,const char *tech,int rc,int snd) {char b[200]="PS2 cache: ",h[9];cat(b,sizeof b,tech);cat(b,sizeof b," rc=");hex(h,(u32)rc,8);cat(b,sizeof b,h);logmsg(b);popup_ex(friendly,-1,snd);}
#ifndef HOST_TEST
extern int sys_thread_create_ex(u64*,opd32*,void*,s32,u64,u64,const char*);
extern int imp_vshtask_notify(int,const char*);
extern int imp_vshmain_mode(void);
extern int imp_fs_free_size(const char*,u32*,u64*);
extern int imp_socket(int,int,int);
extern int imp_connect(int,const void*,u32);
extern int imp_send(int,const void*,u32,int);
extern int imp_socketclose(int);
extern int imp_pad_get_data(u32,void*);
#endif
static int cancelled(void) {return !running || mode_fn()!=0;}
/* The cellSysutil message dialog hangs the XMB when opened from a plugin
 * thread (08c/09 traces, live and boot load). Ask with a notification and
 * accept R3 on any controller within 30 s. The XMB reads the same pad
 * buffer, so a press can be missed; the message says to press again. */
static void dec(char *o,u64 v){char r[24];unsigned n=0,i=0;do{r[n++]='0'+v%10;v/=10;}while(v);while(n){o[i++]=r[--n];}o[i]=0;}
typedef struct {s32 len;u16 button[64];} pad_data;
/* The way to cancel a copy: L3 + R3 together on any pad, while a copy or its check runs (CANCEL_HOLD_S seconds, 0 = at once).
 * The partial file is removed and the disc icon comes back in the XMB (show_disc); the disc is not ejected. L3 and R3 are
 * digital1 (button[2]) bits 1 and 2. */
#define CANCEL_MASK 0x0006
#ifndef CANCEL_HOLD_S
#define CANCEL_HOLD_S 0
#endif
static u64 cancel_since;
static int cancel_combo(void) {
 pad_data d;int held=0;
 for(u32 port=0;port<4&&!held;port++){memset(&d,0,sizeof d);if(!pad_fn(port,&d)&&d.len>2&&(d.button[2]&CANCEL_MASK)==CANCEL_MASK)held=1;}
 if(!held){cancel_since=0;return 0;}
 if(!cancel_since){cancel_since=now_s();return 0;}
 if(now_s()<cancel_since+CANCEL_HOLD_S)return 0;
 cancel_since=0;logmsg("PS2 cache: L3 + R3 pressed, copy cancelled");return 1;
}
/* Asked at every step of the copy and of its check. 0: go on. -90: cancelled (the cancel buttons, or the plugin is stopping). Outside the XMB
 * (an application or a game is open) the copy waits and goes on by itself when the XMB is back; nothing is asked. */
static int pause_gate(void) {
 if(!running||cancel_combo())return -90;
 if(mode_fn()==0)return 0;
 logmsg("PS2 cache: left the XMB, copy paused");
 while(running&&mode_fn()!=0)sleep_ms(250);
 if(!running)return -90;
 logmsg("PS2 cache: back in the XMB, copy goes on");
 return 0;
}
/* 1: copy automatically when the disc is not on the HDD. 0: ask with R3. */
#ifndef AUTO_COPY
#define AUTO_COPY 1
#endif
#define CONFIRM_MS 30000
#define PAD_POLL_MS 20
__attribute__((unused)) static int r3_pressed(void) {
 pad_data d;
 for(u32 port=0;port<4;port++){memset(&d,0,sizeof d);if(!pad_fn(port,&d)&&d.len>2&&(d.button[2]&0x0004))return 1;}
 return 0;
}
__attribute__((unused)) static int confirm_copy(const char *serial) {
 char message[200]="PS2 cache: ";cat(message,sizeof message,serial);
 cat(message,sizeof message," not on HDD. Asking to copy (R3, 30 s).");
 logmsg(message);
 /* Re-send the prompt every 4 s with a countdown so it stays on screen. */
 for(unsigned t=0;t<CONFIRM_MS&&running;t+=PAD_POLL_MS) {
  if(t%4000==0&&notify_fn){
   char m[240],s[8];unsigned left=(CONFIRM_MS-t)/1000;
   (void)serial;dec(s,left);lang_fmt(m,sizeof m,L_ASK_COPY,s,0,0);
   notify_fn(0,m);
  }
  if(r3_pressed()){logmsg("PS2 cache: R3 pressed, copy confirmed");return 1;}
  if(mode_fn()!=0)return 0;
  if(t%500==0){u32 r,e,f;if(types(&r,&e,&f)||!ps2_disc(r)||f){logmsg("PS2 cache: disc removed while asking");return 0;}}
  sleep_ms(PAD_POLL_MS);
 }
 notice(LT(L_COPY_SKIPPED),"PS2 cache: copy skipped");
 return 0;
}
static int real_read(void *ctx,uint32_t lba,uint32_t count,void *buf) {
 u32 got=0;int rc=-1;
 if(!count||count>xfer_max)return -96;
 for(unsigned retry=0;retry<3;retry++) {
  if(!running)return -90;
  {lv2syscall7(602,*(u32*)ctx,0,lba,count,(u64)xfer,(u64)&got,2);rc=(int)p1;}
  if(!rc&&got==count){if(buf!=xfer)memcpy(buf,xfer,(size_t)count*2048);return 0;}
  if(!rc)rc=-91;
  sleep_ms(100);
 }
 char line[96]="DVD read failure: lba=",v[9];hex(v,lba,8);cat(line,sizeof line,v);cat(line,sizeof line," rc=");hex(v,(u32)rc,8);cat(line,sizeof line,v);logmsg(line);
 return rc;
}
static int file_read(void *ctx,uint32_t lba,uint32_t count,void *buf) {
 u64 pos,got;int rc=sysLv2FsLSeek64(*(s32*)ctx,(u64)lba*2048,0,&pos);
 if(rc)return rc;
 rc=sysLv2FsRead(*(s32*)ctx,buf,(u64)count*2048,&got);return rc?rc:(got==(u64)count*2048?0:-92);
}
static int iso_suffix(const char *s) {unsigned n=slen(s);return n>=4&&s[n-4]=='.'&&(s[n-3]=='i'||s[n-3]=='I')&&(s[n-2]=='s'||s[n-2]=='S')&&(s[n-1]=='o'||s[n-1]=='O');}
static int has(const char *s,const char *needle) {
 unsigned n=slen(needle);if(!n)return 1;
 for(;*s;s++){unsigned i=0;while(i<n&&s[i]==needle[i])i++;if(i==n)return 1;}
 return 0;
}
/* hint: only look inside images whose path contains this text (the serial, which is in
 * every name this plugin generates); 0 = look at every image. The caller tries the
 * hint first and falls back to a full scan, so images with other names are still found. */
static int scan(const char *dir,const disc_id *disc,unsigned depth,const char *hint) {
 s32 dd,fd;u64 n;sysFSDirent ent;sysFSStat st;char path[1024];disc_id found;
 if(depth>4||sysLv2FsOpenDir(dir,&dd))return 0;
 int match=0;
 while(running&&!sysLv2FsReadDir(dd,&ent,&n)&&n) {
  if(cancelled()){match=-1;break;} if(ent.d_name[0]=='.')continue;
  path[0]=0;if(cat(path,sizeof path,dir)||cat(path,sizeof path,"/")||cat(path,sizeof path,ent.d_name))continue;
  if(sysLv2FsStat(path,&st))continue;
  if((st.st_mode&0170000)==0040000) {match=scan(path,disc,depth+1,hint);if(match)break;continue;}
  if(!iso_suffix(path)||st.st_size<(u64)disc->blocks*2048)continue;
  if(hint&&!has(path,hint))continue;
  {char t[1100]="trace: checking ";cat(t,sizeof t,path);logmsg(t);}
  if(sysLv2FsOpen(path,SYS_O_RDONLY,&fd,0,0,0))continue;
  int rc=identify(file_read,&fd,(u64)st.st_size/2048,&found);sysLv2FsClose(fd);
  if(!rc&&same_disc(disc,&found)){memcpy(selected,path,slen(path)+1);match=1;break;}
 }
 sysLv2FsCloseDir(dd);return match;
}
/* Cheap "is a PS2 disc still in the drive": one syscall, no drive I/O. */
/* Hiding the disc icon during a copy: Cobra's fake storage events make the system believe the disc was taken out (events 4 and
 * 8), so the XMB icon goes and cannot be opened; the same events the other way (7 and 3) bring it back. The copy keeps
 * reading through its own open handle. The syscall 8 opcode 0x7022 is from memory (not verified) and none of this was tried on a
 * console, so it is checked as it goes: the types, the first read and every return code are logged; if the first read fails the
 * icon is brought back and the copy goes on in the open; if it is not accepted at all nothing changes. */
static int hidden;static u32 hidden_type;
/* While the icon is hidden the file F_HIDDEN holds the disc type to give back. If the XMB is closed meanwhile (a game was started) the
 * plugin never gets to show the disc again, so the next start of the plugin does it (worker). */
#define F_HIDDEN PS2DC_RUN "/hidden"
static void hidden_file(int on) {
 s32 fd;u64 w;char t[9];
 if(!on){sysLv2FsUnlink(F_HIDDEN);return;}
 if(sysLv2FsOpen(F_HIDDEN,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_TRUNC,&fd,0666,0,0))return;
 hex(t,hidden_type,8);sysLv2FsWrite(fd,t,8,&w);sysLv2FsClose(fd);
}
static int fake_event(u64 ev,u64 param) {lv2syscall4(8,0x7022,ev,param,DRIVE);return (int)p1;}
static void hide_log(const char *what,int rc) {char t[96]="PS2 cache: icon: ",h[9];cat(t,sizeof t,what);cat(t,sizeof t," rc=");hex(h,(u32)rc,8);cat(t,sizeof t,h);logmsg(t);}
static void hide_look(const char *when) {u32 r=0,e=0,f=0;int rc=types(&r,&e,&f);char t[120]="PS2 cache: icon: ",h[9];cat(t,sizeof t,when);cat(t,sizeof t," types rc=");hex(h,(u32)rc,8);cat(t,sizeof t,h);cat(t,sizeof t," real=");hex(h,r,8);cat(t,sizeof t,h);cat(t,sizeof t," eff=");hex(h,e,8);cat(t,sizeof t,h);cat(t,sizeof t," fake=");hex(h,f,8);cat(t,sizeof t,h);logmsg(t);}
static void show_disc(void) {
 if(!hidden){return;}
 hidden=0;hidden_file(0);
 hide_log("show 7",fake_event(7,0));hide_log("show 3",fake_event(3,(u64)hidden_type<<32));
 sleep_ms(500);hide_look("after show");
}
/* handle: the open drive. Returns with the icon hidden, or untouched when it did not work. */
static void hide_disc(void *handle) {
 u32 r=0,e=0,f=0;
 if(types(&r,&e,&f)||!ps2_disc(r)||f){return;}
 hidden_type=r;hidden_file(1);hide_look("before hide");
 int a=fake_event(4,0),b=fake_event(8,0);hide_log("hide 4",a);hide_log("hide 8",b);hidden=1;
 sleep_ms(500);hide_look("after hide");
 int rc=real_read(handle,16,1,xfer);hide_log("read after hide",rc);
 if(a||b||rc){logmsg("PS2 cache: icon: hiding did not work, icon brought back");show_disc();}
}
static int disc_present(void) {u32 r,e,f;if(hidden)return 1;return !types(&r,&e,&f)&&ps2_disc(r)&&!f;}
static int still_disc(u32 *h,const disc_id *id) {disc_id check;u32 r,e,f;return !types(&r,&e,&f)&&ps2_disc(r)&&!f&&!identify(real_read,h,drive_capacity(),&check)&&same_disc(id,&check);}
/* ---- hash of the copied data ----
 * It is only ever compared with itself (at copy time against the read-back of the image), so it
 * does not have to be FNV: it takes 8 bytes per step instead of 1. The PPU does a dependent 64-bit
 * multiply per step, so this is 8 times less work for every byte that is copied and checked. */
#define HSEED UINT64_C(14695981039346656037)
typedef u64 __attribute__((may_alias)) u64_alias;
static u64 bulk_hash(u64 h,const unsigned char *p,size_t n) {
 const u64_alias *w=(const u64_alias*)(const void*)p;
 for(size_t i=0;i<n/8;i++){h=(h^w[i])*UINT64_C(0x9E3779B97F4A7C15);h^=h>>29;}
 return h;
}
/* The image is hashed in regions of 16 MB while it is copied (up to 640 of them: 10 GB). Checking the
 * copy then means reading regions back and comparing their hashes: all of them (full), or only the
 * first, the last and six more spread over the image (quick), which is 128 MB of reading instead of
 * the whole image. Ejecting a disc, a short write or a full disk are caught by the copy itself (every
 * read, write and fsync is checked, and the image size is compared); this part is for a disk that
 * returns other data than was written. The mode is the first letter of ps2disc_cache.verify:
 * f(ull), o(ff); anything else, or no file, is quick. */
#ifndef REGION_SECTORS
#define REGION_SECTORS 8192u
#endif
#define MAX_REGIONS 640
#ifndef RESUME_BACK
#define RESUME_BACK 4096u
#endif
#define F_VERIFY PS2DC_DATA "/verify"
enum {VERIFY_QUICK,VERIFY_FULL,VERIFY_OFF};
static u64 region_hash[MAX_REGIONS];
static u32 region_count;
static void regions_begin(u32 blocks) {
 region_count=(blocks+REGION_SECTORS-1)/REGION_SECTORS;if(region_count>MAX_REGIONS)region_count=MAX_REGIONS;
 for(u32 i=0;i<region_count;i++)region_hash[i]=HSEED;
}
/* Adds count sectors (starting at lba) to the hashes of the regions they belong to. */
static void regions_add(u32 lba,u32 count,const unsigned char *buf) {
 while(count){
  u32 reg=lba/REGION_SECTORS,left=REGION_SECTORS-lba%REGION_SECTORS,n=count<left?count:left;
  if(reg>=MAX_REGIONS)return;
  region_hash[reg]=bulk_hash(region_hash[reg],buf,(size_t)n*2048);
  lba+=n;count-=n;buf+=(size_t)n*2048;
 }
}
static int verify_mode(void) {
 char b[8];s32 fd;u64 got=0;int m=VERIFY_QUICK;
 if(sysLv2FsOpen(F_VERIFY,SYS_O_RDONLY,&fd,0,0,0))return m;
 memset(b,0,sizeof b);sysLv2FsRead(fd,b,sizeof b-1,&got);sysLv2FsClose(fd);
 if(got&&(b[0]=='f'||b[0]=='F'))m=VERIFY_FULL;else if(got&&(b[0]=='o'||b[0]=='O'))m=VERIFY_OFF;
 return m;
}
static int region_selected(u32 i,int mode) {
 if(mode==VERIFY_FULL||region_count<=8||i==0||i+1==region_count)return 1;
 for(u32 k=1;k<=6;k++)if(i==k*(region_count-1)/7)return 1;
 return 0;
}
static u32 verify_sectors(u32 blocks,int mode) {              /* how many sectors will be read back */
 u32 t=0;
 for(u32 i=0;i<region_count;i++)if(region_selected(i,mode)){u32 s=i*REGION_SECTORS,e=s+REGION_SECTORS;if(e>blocks)e=blocks;t+=e-s;}
 return t;
}
static void gb(char *out,u64 sectors) {
 u64 tenths=sectors*2048*10/1073741824;char t[24];unsigned i=0;
 u64 whole=tenths/10;char rev[20];unsigned n=0;do{rev[n++]='0'+whole%10;whole/=10;}while(whole);
 while(n){t[i++]=rev[--n];}
 t[i++]='.';t[i++]='0'+tenths%10;t[i]=0;cat(out,200,t);
}
/* Notifications fade after a few seconds, so show one at every 5% step,
 * with the amount done, so progress stays visible. */
static void progress(const char *phase,u32 done,u32 total) {
 char b[128]="PS2 cache: ",n[4];unsigned p=(u64)done*100/total;
 n[0]='0'+p/100;n[1]='0'+p/10%10;n[2]='0'+p%10;n[3]=0;
 cat(b,sizeof b,phase);cat(b,sizeof b," ");cat(b,sizeof b,n+(p>=100?0:p>=10?1:2));cat(b,sizeof b,"% (");
 gb(b,done);cat(b,sizeof b," / ");gb(b,total);cat(b,sizeof b," GB)");
 logmsg(b);
 {u64 e=now_s()-copy_start,r=e?(u64)done*2048*10/1048576/e:0;char t[96]="PS2 cache:   elapsed ",h[24];
  dec(h,e);cat(t,sizeof t,h);cat(t,sizeof t," s, ");dec(h,r/10);cat(t,sizeof t,h);cat(t,sizeof t,".");
  dec(h,r%10);cat(t,sizeof t,h);cat(t,sizeof t," MB/s");logmsg(t);}
}
#define HEARTBEAT_S 4
static u64 last_beat;
/* Progress for an external display (e.g. an overlay plugin): one line,
 * "<phase> <percent> <done_sectors> <total_sectors> <start_time> [<name of the game>]" (the name, up to 40
 * characters, is constant during a copy so the in-place rewrites keep the line length), where
 * start_time is the UNIX time (seconds) at which the copy started, so the reader
 * can count the elapsed time on its own clock without reading the file again.
 * The line has a fixed width and is rewritten in place, only when the percentage
 * or the phase changes and at least every STATUS_BEAT_S seconds (so a reader can
 * tell that the copy is still alive). When a copy ends the file becomes a single
 * word: "done" (ISO copied and verified), "failed" (error) or "idle" (cancelled
 * by ejecting the disc, or no copy running). */
#define STATUS PS2DC_RUN "/progress.txt"
#define STATUS_BEAT_S 5
static char cur_title[96];           /* the game being copied, "" when it has no name */
static int cur_is_cd;                /* the disc being copied is a PS2 CD (0xFF60) and not a DVD: the overlay draws the matching disc */
static void short_name_n(const char *t,char *out,unsigned cap,unsigned max);
static void short_name(const char *t,char *out,unsigned cap);
static u64 last_status;
static int last_pct=-1;
static char last_phase;
static void padnum(char *b,unsigned cap,u64 v,unsigned width) {
 char t[24];unsigned n;dec(t,v);n=slen(t);
 while(n++<width)cat(b,cap," ");
 cat(b,cap,t);
}
static void status_write(const char *phase,u32 done,u32 total,int force) {
 u64 t;s32 fd;u64 w;char b[160]="";int pct=total?(int)((u64)done*100/total):0;
 /* Nothing to do unless the percentage or phase changed; the clock is read only then or on a beat. */
 if(!force&&phase[0]==last_phase&&pct==last_pct&&last_status&&(t=now_s())<last_status+STATUS_BEAT_S)return;
 t=now_s();
 /* Active lines are rewritten in place (no truncation, so a reader never sees an empty file);
  * the first line of a copy and the final words truncate. */
 if(sysLv2FsOpen(STATUS,SYS_O_WRONLY|SYS_O_CREAT|((total&&last_phase)?0:SYS_O_TRUNC),&fd,0666,0,0))return;
 last_status=t;
 if(total){
  cat(b,sizeof b,phase);while(slen(b)<9)cat(b,sizeof b," ");
  cat(b,sizeof b," ");padnum(b,sizeof b,(u64)pct,3);
  cat(b,sizeof b," ");padnum(b,sizeof b,done,10);
  cat(b,sizeof b," ");padnum(b,sizeof b,total,10);
  cat(b,sizeof b," ");padnum(b,sizeof b,copy_start,10);
  cat(b,sizeof b,cur_is_cd?" #CD":" #DVD");                                       /* the overlay draws the disc of the XMB that matches */
  if(cur_title[0]){char t[81];short_name_n(cur_title,t,sizeof t,80);cat(b,sizeof b," ");cat(b,sizeof b,t);}   /* the overlay shows the whole name of the game (up to 80 characters) */
  last_phase=phase[0];last_pct=pct;
 }else{cat(b,sizeof b,phase);last_phase=0;last_pct=-1;last_status=0;}
 cat(b,sizeof b,"\n");
 sysLv2FsWrite(fd,b,slen(b),&w);sysLv2FsClose(fd);
}
static void heartbeat(const char *phase,u32 done,u32 total) {
 status_write(phase,done,total,0);
 if(QUIET_COPY)return;
 u64 t=now_s();if(t-last_beat<HEARTBEAT_S)return;last_beat=t;
 char b[240],n[4],g1[16]="",g2[16]="";unsigned p=(u64)done*100/total;
 n[0]='0'+p/100;n[1]='0'+p/10%10;n[2]='0'+p%10;n[3]=0;
 gb(g1,done);gb(g2,total);
 lang_fmt(b,sizeof b,phase[0]=='V'?L_PROGRESS_CHECK:L_PROGRESS_COPY,n+(p>=100?0:p>=10?1:2),g1,g2);
 if(notify_fn)notify_fn(0,b);
}
static void big_buffer(void) {
 static const u32 sizes[3]={512*1024,256*1024,128*1024};
 for(unsigned i=0;i<3;i++){u32 a=0;
  {lv2syscall3(348,sizes[i],0x200,(u64)&a);if(!p1&&a){xfer=(unsigned char*)(u64)a;xfer_max=sizes[i]/2048;xfer_alloc=a;break;}}}
 char t[64]="PS2 cache: read chunk ",h[24];dec(h,(u64)xfer_max*2);cat(t,sizeof t,h);cat(t,sizeof t," KB");logmsg(t);
}
static void small_buffer(void) {
 if(xfer_alloc){lv2syscall1(349,xfer_alloc);(void)p1;}
 xfer=transfer;xfer_max=READ_CHUNK_SECTORS;xfer_alloc=0;
}
/* Readable file name from the PVD volume label: "<label> [SERIAL].iso".
 * Matching is by content, so the name is cosmetic; labels that are empty,
 * generic or just the serial fall back to "SERIAL.iso". */
static int alnum(char c){return (c>='0'&&c<='9')||(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
static void nice_label(const char *raw,const char *serial,char *out,unsigned cap) {
 unsigned n=0;int space=1;
 for(unsigned i=0;raw[i]&&n+1<cap;i++){char c=raw[i];
  if(c=='_'||c==' '){if(!space){out[n++]=' ';space=1;}continue;}
  if(alnum(c)||c=='-'||c=='.'||c=='('||c==')'||c=='!'||c=='&'||c=='+'||c==','||c=='\''){out[n++]=c;space=0;}
 }
 while(n&&out[n-1]==' '){n--;}
 out[n]=0;
 char a[40],b[40];unsigned x=0,y=0;
 for(unsigned i=0;out[i]&&x<39;i++){if(alnum(out[i]))a[x++]=(out[i]>='a'&&out[i]<='z')?out[i]-32:out[i];}
 a[x]=0;
 for(unsigned i=0;serial[i]&&y<39;i++){if(alnum(serial[i]))b[y++]=serial[i];}
 b[y]=0;
 static const char *generic[]={"CDROM","DVDROM","DVD","CD","PS2","PLAYSTATION","PLAYSTATION2","DISC","GAME",0};
 int bad=x<3||(x==y&&equal_bytes(a,b,y));
 if(x>=y&&y&&equal_bytes(a,b,y))bad=1;
 for(unsigned i=0;generic[i];i++){if(equal_bytes(a,generic[i],slen(generic[i])+1))bad=1;}
 if(bad)out[0]=0;
}
/* ---- the name of the game ----
 * The disc only carries its serial (and a volume label that is often generic), so the name comes from a
 * list: /dev_hdd0/plugins/ps2_disc_cache/ps2disc_cache.titles, one game per line, "SCES54219 Buzz! Junior - Jungle Party"
 * (the serial without the separators, one space, the title; a line that starts with # is a comment).
 * The first line that matches wins, so lines of your own go at the top. The list is built from the
 * PCSX2 game database with tools/make_titles.py. With no list, or no line for the disc, the volume
 * label is used as before, and failing that the serial. The image is saved as "<title> [<serial>].iso"
 * (the serial stays in the name: that is what finds it again) and the name is also used in the
 * notifications. */
#define F_TITLES PS2DC_DATA "/ps2disc_cache.titles"
static void clean_title(const char *raw,char *out,unsigned cap) {
 unsigned n=0;int space=1;
 for(unsigned i=0;raw[i]&&n+4<cap;i++){
  unsigned char c=(unsigned char)raw[i];
  if(c==':'){if(n&&out[n-1]!=' ')out[n++]=' ';out[n++]='-';out[n++]=' ';space=1;continue;}    /* "A: B" -> "A - B" */
  if(c=='[')c='(';else if(c==']')c=')';else if(c=='/'||c=='\\'||c=='_')c=' ';
  if(c==' '){if(!space){out[n++]=' ';space=1;}continue;}
  if(c=='.'&&n==0)continue;                                          /* no hidden files */
  if(alnum((char)c)||c=='-'||c=='.'||c=='('||c==')'||c=='!'||c=='&'||c=='+'||c==','||c=='\''){out[n++]=(char)c;space=0;}
 }
 while(n&&(out[n-1]==' '||out[n-1]=='.'))n--;
 out[n]=0;
}
static int title_line(const char *line,unsigned ln,const char *key,unsigned kn,char *out,unsigned cap) {
 if(ln<=kn+1||line[kn]!=' '||!equal_bytes(line,key,kn))return 0;
 clean_title(line+kn+1,out,cap);
 return out[0]!=0;
}
static int title_lookup(const char *serial,char *out,unsigned cap) {
 static char buf[4096];
 char key[16],line[160];unsigned kn=0,ln=0;int over=0,found=0;s32 fd;u64 got=0;
 out[0]=0;
 for(unsigned i=0;serial[i]&&kn<12;i++){char c=serial[i];if(c>='a'&&c<='z')c=(char)(c-32);if(alnum(c))key[kn++]=c;}
 if(kn<5||sysLv2FsOpen(F_TITLES,SYS_O_RDONLY,&fd,0,0,0))return 0;
 while(!found&&!sysLv2FsRead(fd,buf,sizeof buf,&got)&&got){
  for(u64 i=0;i<got&&!found;i++){
   char c=buf[i];
   if(c=='\n'||c=='\r'){line[ln]=0;if(!over)found=title_line(line,ln,key,kn,out,cap);ln=0;over=0;}
   else if(ln<sizeof line-1)line[ln++]=c;
   else over=1;
  }
 }
 line[ln]=0;
 if(!found&&ln&&!over)found=title_line(line,ln,key,kn,out,cap);    /* last line without a newline */
 sysLv2FsClose(fd);
 return found;
}
/* The name to use for a disc: the list, else the volume label, else "" (the serial is used then). */
static void disc_title(const disc_id *id,char *out,unsigned cap) {
 if(!title_lookup(id->serial,out,cap))nice_label(id->label,id->serial,out,cap);
}
/* ---- the sounds ----
 * By default the XMB sounds of the RCO that was added to system_plugin.rco (snd_ps2dc_start and
 * snd_ps2dc_done; see the README) at the start and at the end of a copy, and the XMB's error sound when
 * the copy fails, snd_ps2dc_cancel when it is interrupted. ps2disc_cache.snd can change them: four words,
 * "start done fail cancel", each one the name of
 * a sound of system_plugin (snd_...), a digit (webMAN's own sound numbers, 8 = snd_system_ok,
 * 9 = snd_system_ng) or - for silence. */
#define F_SND PS2DC_DATA "/sound"
#ifndef F_RCO
#define F_RCO "/dev_flash/vsh/resource/system_plugin.rco"
#endif
#include "rco.h"
/* The sounds of the XMB that stand in for the plugin's own ones when system_plugin.rco does not have them (the
 * failure sound is the XMB's from the start). rco_mask has one bit per own sound that the RCO has (rco_name[]);
 * -1 = not looked at, or the file could not be read: then the XMB's sounds are used, so that there is always a sound. */
static const char *const snd_fallback[4]={"snd_system_ok","snd_trophy","snd_system_ng","snd_cancel"};
static const signed char snd_bit[4]={0,1,-1,2};
static int rco_mask=-1;
static void rco_look(void) {
 unsigned m=0;char t[96]="PS2 cache: system_plugin.rco ",h[9];
 int rc=rco_probe(F_RCO,transfer,&m);      /* before any copy: the 32 KB buffer is free */
 if(rc<0){rco_mask=-1;cat(t,sizeof t,"cannot be read, XMB sounds are used");logmsg(t);return;}
 rco_mask=(int)m;
 cat(t,sizeof t,rc?"names ":"searched as it is, names ");hex(h,m,1);cat(t,sizeof t,h);cat(t,sizeof t," (1 start, 2 done, 4 cancel)");
 logmsg(t);
}
static const char *const snd_default[4]={"snd_ps2dc_start","snd_ps2dc_done","snd_system_ng","snd_ps2dc_cancel"};
static int snd_ok(const char *n) {
 unsigned l=slen(n);
 if(l==1)return n[0]>='0'&&n[0]<='9';
 if(l<5||l>40||!equal_bytes(n,"snd_",4))return 0;
 for(unsigned i=4;i<l;i++)if(!(alnum(n[i])||n[i]=='_'))return 0;     /* it goes into a URL as it is */
 return 1;
}
static void snd_name(int which,char *out,unsigned cap) {
 char b[160],w[4][48];u64 got=0;s32 fd;unsigned k=0,n=0;int in=0;
 out[0]=0;
 if(snd_bit[which]<0||(rco_mask>=0&&((rco_mask>>snd_bit[which])&1)))cat(out,cap,snd_default[which]);
 else cat(out,cap,snd_fallback[which]);       /* the RCO has no such sound of ours: the XMB's own */
 if(sysLv2FsOpen(F_SND,SYS_O_RDONLY,&fd,0,0,0))return;
 sysLv2FsRead(fd,b,sizeof b-1,&got);sysLv2FsClose(fd);
 w[0][0]=w[1][0]=w[2][0]=w[3][0]=0;
 for(u64 i=0;i<=got&&k<4;i++){
  char c=i<got?b[i]:' ';
  if(c==' '||c=='\t'||c=='\r'||c=='\n'){if(in){w[k][n]=0;k++;}in=0;n=0;}
  else{if(n<sizeof w[0]-1){w[k][n++]=c;in=1;}}
 }
 if(which>=(int)k)return;                       /* fewer words than events: the others keep their defaults */
 out[0]=0;
 if(snd_ok(w[which]))cat(out,cap,w[which]);     /* "-", "none" or something unusable: silence */
}
/* The game's name as it goes into a notification: webMAN's text is limited, so a long one is cut. */
static void short_name(const char *t,char *out,unsigned cap) {short_name_n(t,out,cap,60);}
static void short_name_n(const char *t,char *out,unsigned cap,unsigned max) {
 unsigned n=0;
 while(t[n]&&n<max&&n+1<cap){out[n]=t[n];n++;}
 if(t[n]){while(n>20&&out[n-1]!=' ')n--;}
 while(n&&out[n-1]==' ')n--;
 out[n]=0;
}
/* The picture in the notifications is the disc of the kind being copied, the same pictures that the overlay draws:
 * webMAN's icon 43 is the texture item_tex_disc_cd_ps2 (the PS2 disc logo of a CD) and 46 is item_tex_disc_dvd (the
 * gold disc of a DVD); see rco_images[] in webMAN-MOD's include/notify/vsh_notify.h. cur_is_cd is set for each disc
 * before anything is shown (handle_disc), with the same rule as the overlay: no CD is bigger than about 880 MB. */
#define ICON_DISC_CD 43
#define ICON_DISC_DVD 46
static int disc_icon(void) {return cur_is_cd?ICON_DISC_CD:ICON_DISC_DVD;}
static void copy_notice(const disc_id *id) {
 char m[200],t[64];
 short_name(cur_title[0]?cur_title:id->serial,t,sizeof t);
 lang_fmt(m,sizeof m,L_COPY_TITLE,t,0,0);
 popup_ex(m,disc_icon(),SND_START);         /* the logo of the CD or of the DVD, and the start sound */
}
static void done_notice(const disc_id *id) {
 char m[240],t[64];
 short_name(cur_title[0]?cur_title:id->serial,t,sizeof t);
 lang_fmt(m,sizeof m,L_COPY_DONE,t,0,0);
 popup_ex(m,disc_icon(),SND_DONE);
}
/* A copy that was interrupted. rc is -94 when the disc was taken out (the usual way to cancel, what the notification
 * says) and -90 when the copy was stopped for another reason (the XMB left, the plugin stopping). Three lines: what
 * happened, which game, and what became of the copy and what to do next. webMAN's text is limited, so the name is
 * cut to 40 characters here. It plays the cancel sound and has no icon. */
static void cancel_notice(int rc,const disc_id *id) {
 char m[240],t[48],b[200]="PS2 cache: ",h[9];
 short_name_n(cur_title[0]?cur_title:id->serial,t,sizeof t,40);
 lang_fmt(m,sizeof m,rc==-94?L_CANCEL_REMOVED:L_CANCEL_OTHER,t,0,0);
 cat(b,sizeof b,"copy cancelled/failed; incomplete image removed rc=");hex(h,(u32)rc,8);cat(b,sizeof b,h);logmsg(b);
 popup_ex(m,-1,SND_CANCEL);
}
static int rip(u32 *handle,const disc_id *id) {
 u32 blocksize;u64 freeblocks;int rc;char tmp[1100],h[17];s32 fd=-1;u64 wrote=0;
 if(!space_fn||space_fn("/dev_hdd0",&blocksize,&freeblocks)||!blocksize||freeblocks<((u64)id->blocks*2048+64*1024*1024)/blocksize+1){notice(LT(L_NO_SPACE),"PS2 cache: insufficient HDD space (or space query failed)");return -1;}
 sysFSStat st;char label[96];disc_title(id,label,sizeof label);cur_title[0]=0;cat(cur_title,sizeof cur_title,label);hex(h,id->fingerprint,16);
 /* Partial file keeps the identity name, so a stale one can only be this disc's. */
 tmp[0]=0;cat(tmp,sizeof tmp,ROOT "/");cat(tmp,sizeof tmp,id->serial);cat(tmp,sizeof tmp,"-");cat(tmp,sizeof tmp,h);cat(tmp,sizeof tmp,".iso.part");
 for(int attempt=0;;attempt++){
  selected[0]=0;cat(selected,sizeof selected,ROOT "/");
  if(label[0]){cat(selected,sizeof selected,label);cat(selected,sizeof selected," [");cat(selected,sizeof selected,id->serial);cat(selected,sizeof selected,"]");}
  else cat(selected,sizeof selected,id->serial);
  if(attempt){char s8[9];memcpy(s8,h,8);s8[8]=0;cat(selected,sizeof selected," ");cat(selected,sizeof selected,s8);}
  cat(selected,sizeof selected,".iso");
  if(sysLv2FsStat(selected,&st))break;
  if(attempt){notice(LT(L_NAME_EXISTS),"PS2 cache: target filename already exists but did not match; not overwritten");return -2;}
 }
 sysLv2FsMkdir(ROOT,0777);
 /* A stale partial belongs only to this exact generated identity filename. */
 /* A partial of this disc left by a copy that was interrupted without being cancelled (the XMB was closed to start a game) is
  * continued: from RESUME_BACK sectors (8 MB) before its end, which are read again because the last write may not have finished. */
 u32 start=0;
 {sysFSStat ps;if(!sysLv2FsStat(tmp,&ps)){u64 sec=(u64)ps.st_size/2048;if(sec>RESUME_BACK&&sec<=id->blocks)start=(u32)(sec-RESUME_BACK);}}
 if(start){u64 pos;rc=sysLv2FsOpen(tmp,SYS_O_WRONLY,&fd,0666,0,0);if(!rc)rc=sysLv2FsLSeek64(fd,(u64)start*2048,0,&pos);if(rc){if(!fd||fd>0)sysLv2FsClose(fd);fd=-1;start=0;}}
 if(!start){
 sysLv2FsUnlink(tmp);
 rc=sysLv2FsOpen(tmp,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_EXCL,&fd,0666,0,0);}
 if(rc){problem(LT(L_COPY_NOT_STARTED),"create partial",rc);return rc;}
 info(LT(L_INFO_COPYING));
 copy_notice(id);                                   /* system notification with the PS2 disc logo */
 unsigned next=0;copy_start=now_s();status_write("Copying",start,id->blocks,1);regions_begin(id->blocks);big_buffer();hide_disc(handle);u32 chunk=xfer_max,chunks=0;u64 last_chk=0;int read_failed=0;
 if(start){   /* the hashes of the part that is kept come from the file (what the check compares against) */
  s32 rf;int rr=sysLv2FsOpen(tmp,SYS_O_RDONLY,&rf,0,0,0);
  if(!rr){for(u32 l=0;l<start&&!rr;){u32 c=start-l;if(c>xfer_max)c=xfer_max;rr=file_read(&rf,l,c,xfer);if(!rr){regions_add(l,c,xfer);l+=c;}}sysLv2FsClose(rf);}
  if(rr){u64 pos;start=0;regions_begin(id->blocks);sysLv2FsLSeek64(fd,0,0,&pos);logmsg("PS2 cache: partial copy not readable, starting over");}
  else{char t[64]="PS2 cache: continuing a partial copy at sector ",h2[24];dec(h2,start);cat(t,sizeof t,h2);logmsg(t);}
 }
 for(u32 lba=start;lba<id->blocks;) {
  {int g=pause_gate();if(g){rc=g;break;}}
  u32 count=id->blocks-lba;if(count>chunk)count=chunk;
  rc=real_read(handle,lba,count,xfer);
  if(rc&&chunk>READ_CHUNK_SECTORS){chunk/=2;char t[64]="PS2 cache: read failed, chunk now ",h[24];dec(h,(u64)chunk*2);cat(t,sizeof t,h);cat(t,sizeof t," KB");logmsg(t);continue;}
  if(rc){read_failed=1;break;}
  rc=sysLv2FsWrite(fd,xfer,(u64)count*2048,&wrote);if(rc||wrote!=(u64)count*2048){if(!rc)rc=-93;break;}
  regions_add(lba,count,xfer);lba+=count;
  if(++chunks*(u64)chunk*2048>=8u*1024*1024){chunks=0;sleep_ms(1);}
  heartbeat("Copying",lba,id->blocks);
  unsigned pct=(u64)lba*100/id->blocks;
  if(pct>=next){progress("Copying",lba,id->blocks);next=pct+5;}
  /* "is the disc still there" once a second with one cheap syscall (a read of the drive would make it
   * seek back to the start of the disc and forward again); a disc that is taken out also fails the reads */
  {u64 t=now_s();if(t!=last_chk){last_chk=t;if(!disc_present()){rc=-94;break;}}}

 }
 /* A disc that is taken out makes the very next read fail, usually before the once-a-second check above has
  * seen it: a failed read is looked at again for up to 2 s, and if the disc is gone it was a cancel, not an error. */
 if(rc&&read_failed&&hidden){show_disc();sleep_ms(1500);}   /* the disc may be gone: look at it for real */
 if(rc&&read_failed){for(unsigned i=0;i<20&&running;i++){if(!disc_present()){rc=-94;break;}sleep_ms(100);}}
 if(!rc)rc=sysLv2FsFsync(fd);
 sysLv2FsClose(fd);fd=-1;
 if(!rc){sysFSStat ts;if(sysLv2FsStat(tmp,&ts)||(u64)ts.st_size!=(u64)id->blocks*2048)rc=-98;}   /* complete, not cut short */
 {int vm=verify_mode();
  if(!rc&&vm!=VERIFY_OFF){
   info(LT(L_INFO_CHECKING));
   rc=sysLv2FsOpen(tmp,SYS_O_RDONLY,&fd,0,0,0);
   if(!rc){
    u32 vtotal=verify_sectors(id->blocks,vm),vdone=0;next=0;
    for(u32 reg=0;reg<region_count&&!rc;reg++){
     u32 lba=reg*REGION_SECTORS,end=lba+REGION_SECTORS;u64 hv=HSEED;
     if(!region_selected(reg,vm))continue;
     if(end>id->blocks)end=id->blocks;
     while(lba<end){
      u32 count=end-lba;
      {int g=pause_gate();if(g){rc=g;break;}}
      if(count>xfer_max)count=xfer_max;
      rc=file_read(&fd,lba,count,xfer);if(rc)break;
      hv=bulk_hash(hv,xfer,(size_t)count*2048);lba+=count;vdone+=count;
      heartbeat("Verifying",vdone,vtotal);
      {unsigned pct=(u64)vdone*100/vtotal;if(pct>=next){progress("Verifying",vdone,vtotal);next=pct+5;}}
     }
     if(!rc&&hv!=region_hash[reg])rc=-95;
    }
    sysLv2FsClose(fd);
   }
  }
 }
 show_disc();   /* the copy and its check are over (done, cancelled or failed): the icon comes back */
 if(!rc&&!still_disc(handle,id))rc=-94;
 if(!rc&&!sysLv2FsStat(selected,&st))rc=-97;
 if(!rc)rc=sysLv2FsRename(tmp,selected);
 small_buffer();
 status_write(!rc?"done":(rc==-90||rc==-94)?"idle":"failed",0,0,1);
 if(rc){sysLv2FsUnlink(tmp);
  if(rc==-90||rc==-94)cancel_notice(rc,id);   /* interrupted (the disc taken out): its own text and sound */
  else problem_snd(rc==-95?LT(L_CHECK_FAILED):LT(L_COPY_FAILED),
          "copy cancelled/failed; incomplete image removed",rc,SND_FAIL);}
 return rc;
}
static int mounted_path(const char *path) {
 struct {s32 size,mode;char path[0x420];} state;memset(&state,0,sizeof state);state.size=sizeof state;
 return !emu_state(&state)&&state.mode&&eq(state.path,path);
}
/* A request to webMAN's own web server on this console: GET <cmd><arg, percent-encoded><tail>. It is
 * the way the mount is done, and the way notifications with an icon are shown: webMAN's /popup.ps3
 * with &icon=43 is the notification with the PS2 disc logo that its own mount shows (the texture
 * item_tex_disc_cd_ps2 of the explore_plugin). */
static int wm_request(const char *cmd,const char *arg,const char *tail) {
 char req[3400],h[4];
 req[0]=0;cat(req,sizeof req,"GET ");cat(req,sizeof req,cmd);
 for(const unsigned char *p=(const unsigned char*)arg;*p;p++) {
  if((*p>='A'&&*p<='Z')||(*p>='a'&&*p<='z')||(*p>='0'&&*p<='9')||*p=='/'||*p=='_'||*p=='.'||*p=='-'){h[0]=(char)*p;h[1]=0;}else{h[0]='%';hex(h+1,*p,2);}if(cat(req,sizeof req,h))return -1;
 }
 if(tail&&cat(req,sizeof req,tail))return -1;
 cat(req,sizeof req," HTTP/1.0\r\nHost: 127.0.0.1\r\nConnection: close\r\n\r\n");
 unsigned char addr[16]={16,2,0,80,127,0,0,1};int s=socket_fn(2,1,0);if(s<0)return -2;
 int rc=connect_fn(s,addr,16);unsigned off=0;
 while(!rc&&off<slen(req)){int n=send_fn(s,req+off,slen(req)-off,0);if(n<=0){rc=-3;break;}off+=n;}
 close_fn(s);return rc;
}
static int mount_request(const char *path) {
 /* Use webMAN's normal PS2 mounting path, retaining its CONFIG/fan handling. */
 return wm_request("/mount.ps3",path,0);
}
/* A system notification through webMAN, with the icon number (43 is the PS2 disc logo) and the sound
 * number snd (a SND_ id; the name comes from snd_name) when asked for; the plain notification, with no
 * icon and no sound, if webMAN does not answer. webMAN plays the sound first and then shows the
 * text, so the order of the parts is <text>&icon=<n>&snd=<name>. Its text buffer is 240 characters. */
static void popup_ex(const char *msg,int icon,int snd) {
 char m[200],tail[80],nm[48],num[16];unsigned n=0;
 for(unsigned i=0;msg[i]&&n+4<150;i++){        /* "&" would end the text in webMAN's command line */
  if(msg[i]=='&'){m[n++]='a';m[n++]='n';m[n++]='d';}else m[n++]=msg[i];
 }
 m[n]=0;
 tail[0]=0;
 if(icon>=0){dec(num,(u64)icon);cat(tail,sizeof tail,"&icon=");cat(tail,sizeof tail,num);}
 if(snd>=0){snd_name(snd,nm,sizeof nm);if(nm[0]){cat(tail,sizeof tail,"&snd=");cat(tail,sizeof tail,nm);}}
 logmsg(m);
 if(!socket_fn||wm_request("/popup.ps3?",m,tail)){if(notify_fn)notify_fn(0,msg);}
}
/* ---- the CONFIG of the game, and when a mount is really finished ----
 * webMAN mounts a PS2 image in a different way when the image has no "<image>.CONFIG" next to it (and its "Auto CONFIG"
 * setting is on): it mounts the image, waits for /dev_bdvd, copies the game's CONFIG (from PS2CONFIG or ManaGunZ) next
 * to the image, UNMOUNTS it (which also puts the real disc back for a moment) and mounts it AGAIN. That is exactly what
 * happens to an image that has just been copied (an image that was mounted before already has its CONFIG, so it takes
 * a single mount). The state of the emulator says "mounted" from the first of the two mounts, so the copy was reported
 * as finished, and the game offered, while webMAN was still taking the image away and putting it back: the game was not
 * left mounted properly. Two things fix that:
 *  - ps2_config(): the CONFIG is copied next to the image before the mount is asked for, with the same search as webMAN
 *    (include/mount/ps2_classic.h, copy_ps2config_iso), so that there is a single mount, like for any other image;
 *  - mount_image(): a mount only counts when the image stays mounted for SETTLE_MS in a row; if webMAN unmounts it
 *    (for this or another reason) the wait starts again, up to SETTLE_MAX_MS. */
#define CFG_PS2CONFIG "/dev_hdd0/game/PS2CONFIG/USRDIR"
#define CFG_MANAGUNZ "/dev_hdd0/game/MANAGUNZ0/USRDIR/sys"
#define F_WMCONFIG "/dev_hdd0/tmp/wm_config.bin"          /* webMAN's settings; byte 584 is "Auto CONFIG" off (1) or on (0) */
#define WMCONFIG_PS2CONFIG 584
#define SETTLE_MS 3000
#define SETTLE_MAX_MS 40000
#define SETTLE_STEP_MS 50
static int path_exists(const char *p) {sysFSStat st;return !sysLv2FsStat(p,&st);}
/* Copies a small file (a CONFIG is under 2 KB) through a temporary name, so that webMAN never sees half a file. */
static int copy_small(const char *src,const char *dst) {
 unsigned char buf[2048];s32 in,out;u64 got=0,w=0,total=0;char tmp[1100]="";int rc=0;
 if(cat(tmp,sizeof tmp,dst)||cat(tmp,sizeof tmp,".part"))return -1;
 if(sysLv2FsOpen(src,SYS_O_RDONLY,&in,0,0,0))return -2;
 sysLv2FsUnlink(tmp);
 if(sysLv2FsOpen(tmp,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_EXCL,&out,0666,0,0)){sysLv2FsClose(in);return -3;}
 for(;;){
  rc=sysLv2FsRead(in,buf,sizeof buf,&got);if(rc||!got)break;
  total+=got;if(total>65536){rc=-4;break;}
  rc=sysLv2FsWrite(out,buf,got,&w);if(rc||w!=got){if(!rc)rc=-5;break;}
 }
 sysLv2FsClose(in);if(!rc)rc=sysLv2FsFsync(out);sysLv2FsClose(out);
 if(!rc)rc=sysLv2FsRename(tmp,dst);
 if(rc)sysLv2FsUnlink(tmp);
 return rc;
}
/* "Auto CONFIG" of webMAN: on unless its settings say 1 (an unreadable file or an old, short one: on, the default). */
static int auto_config_on(void) {
 s32 fd;u64 pos=0,got=0;unsigned char b=0;int on=1;
 if(sysLv2FsOpen(F_WMCONFIG,SYS_O_RDONLY,&fd,0,0,0))return 1;
 if(!sysLv2FsLSeek64(fd,WMCONFIG_PS2CONFIG,0,&pos)&&!sysLv2FsRead(fd,&b,1,&got)&&got==1&&b==1)on=0;
 sysLv2FsClose(fd);return on;
}
/* The CONFIG of a game in the order of webMAN: <serial>.CONFIG in PS2CONFIG, then for CUSTOM, NET, GX and SOFT the
 * folder CONFIG/<kind> of PS2CONFIG and of ManaGunZ. 1 and the path in out when there is one. */
static int find_config(const char *serial,char *out,unsigned cap) {
 static const char *const kind[4]={"CUSTOM","NET","GX","SOFT"};
 out[0]=0;cat(out,cap,CFG_PS2CONFIG "/");cat(out,cap,serial);cat(out,cap,".CONFIG");
 if(path_exists(out))return 1;
 for(unsigned i=0;i<4;i++){
  out[0]=0;cat(out,cap,CFG_PS2CONFIG "/CONFIG/");cat(out,cap,kind[i]);cat(out,cap,"/");cat(out,cap,serial);cat(out,cap,".CONFIG");
  if(path_exists(out))return 1;
  out[0]=0;cat(out,cap,CFG_MANAGUNZ "/CONFIG/");cat(out,cap,kind[i]);cat(out,cap,"/");cat(out,cap,serial);cat(out,cap,".CONFIG");
  if(path_exists(out))return 1;
 }
 out[0]=0;return 0;
}
static void ps2_config(const char *iso,const char *serial) {
 char dst[1100]="",src[300];int rc;
 if(cat(dst,sizeof dst,iso)||cat(dst,sizeof dst,".CONFIG"))return;
 if(path_exists(dst)){logmsg("PS2 cache: the game's CONFIG is already next to the image");return;}
 if(!auto_config_on()){logmsg("PS2 cache: webMAN's Auto CONFIG is off; no CONFIG copied");return;}
 if(!find_config(serial,src,sizeof src)){logmsg("PS2 cache: no CONFIG for this game in PS2CONFIG or ManaGunZ; webMAN mounts without one");return;}
 rc=copy_small(src,dst);
 {char t[400]="PS2 cache: game CONFIG ",h[9];cat(t,sizeof t,rc?"NOT copied (rc=":"copied before the mount (");hex(h,(u32)rc,8);cat(t,sizeof t,rc?h:src);cat(t,sizeof t,")");logmsg(t);}
}
/* Asks webMAN to mount the image in "selected" and returns when it is mounted for good (0), or -4 when it never is. */
static int mount_image(void) {
 int rc=mount_request(selected),up=0;if(rc)return rc;
 for(unsigned i=0;i<600&&running&&!up;i++){if(mounted_path(selected))up=1;else sleep_ms(25);}
 if(!up)return -4;
 {unsigned stable=0,total=0,flips=0;int was=1;
  while(running&&stable<SETTLE_MS&&total<SETTLE_MAX_MS){
   int now;sleep_ms(SETTLE_STEP_MS);total+=SETTLE_STEP_MS;
   now=mounted_path(selected);
   if(now)stable+=SETTLE_STEP_MS;else{stable=0;if(was)flips++;}
   was=now;
  }
  {char t[96]="PS2 cache: mount settled after ",h[24];
   dec(h,total);cat(t,sizeof t,h);cat(t,sizeof t," ms; unmounted by webMAN ");dec(h,flips);cat(t,sizeof t,h);cat(t,sizeof t," time(s)");logmsg(t);}
  return (running&&mounted_path(selected))?0:-4;
 }
}
/* ---- taking the disc out, and watching what the system does while the image is mounted ----
 * The image is mounted while the real PS2 disc is still in the tray (Cobra's "disc mode"). The eject BUTTON of the console makes
 * the system drop the disc and the plugin then unmounts the image (see worker()). The "Remove Disc" of the XMB does not, and
 * nothing in Cobra's or webMAN's sources says what it does to a mounted image: the XMB item is native code of explore_plugin
 * ("msg_disc_eject"; the RCO only holds its text), and a plugin cannot see a click on it, only what the click changes in the
 * system. So two things are here:
 *  - eject_drive(): what webMAN's /eject.ps3 does (eject_insert(1, 0) in include/mount/eject_insert.h): open the optical drive
 *    (600), send it ATAPI START STOP UNIT with LoEj=1 through sys_storage_insert_eject (616) and close it (601). The same call
 *    that ejects with the button, so the disc going out is followed by the unmount that the button already gets.
 *  - eject_request(): that, as one action: eject, wait until the system sees the disc go, unmount the image. It runs when the
 *    file ps2dc_eject appears in /dev_hdd0/tmp (a seam for whatever detects the request, and a way to try the action by hand).
 *  - watch(): while the plugin has an image mounted, every change of the three disc types, of the emulator state and of
 *    /dev_bdvd goes to the log, with its time. Press the eject button once and "Remove Disc" in the XMB once and the log shows
 *    how the two differ, which is what a detection of the XMB's request has to be built on. */
#define F_EJECT PS2DC_RUN "/eject"
#define F_MOUNTED PS2DC_RUN "/mounted"
#define MARK_BEAT_S 2
#define SC_STORAGE_INSERT_EJECT 616
#define WATCH_MAX_LINES 120
#define WATCH_BDVD_EVERY 4
static int eject_drive(void) {
 u32 h=0;int rc;unsigned char cmd[56];
 {lv2syscall4(600,DRIVE,0,(u64)&h,0);rc=(int)p1;}
 if(rc)return rc;
 memset(cmd,0,sizeof cmd);
 cmd[0x00]=0x1b;     /* START STOP UNIT */
 cmd[0x01]=0x01;     /* IMMED */
 cmd[0x04]=0x02;     /* LoEj=1, Start=0: eject */
 cmd[0x23]=0x0c;     /* as in webMAN */
 {lv2syscall7(SC_STORAGE_INSERT_EJECT,h,1,(u64)cmd,sizeof cmd,0,0,0);rc=(int)p1;}
 drive_close(h);
 return rc;
}
/* Eject the disc and unmount the image, when asked (the file ps2dc_eject exists). Returns 1 when a request was dealt with. The
 * request is consumed at once, so one file is one try. Without an image mounted by this plugin it is ignored; if the drive
 * refuses to eject the image stays mounted (nothing is changed) and the person is told. */
static int eject_request(int *owned) {
 u32 r=0,e=0,f=0;
 if(!path_exists(F_EJECT))return 0;
 sysLv2FsUnlink(F_EJECT);
 if(!*owned||!mounted_path(selected)){logmsg("PS2 cache: eject requested, but no image of this plugin is mounted; ignored");return 1;}
 logmsg("PS2 cache: eject requested: taking the disc out and unmounting the image");
 {int rc=eject_drive();
  if(rc){problem(LT(L_EJECT_FAILED),"eject drive",rc);return 1;}
 }
 {int urc=mount_request("/unmount");
  if(urc)problem(LT(L_TIDY_FAILED),"unmount after eject request",urc);
 }
 for(unsigned i=0;i<40&&running&&mounted_path(selected);i++)sleep_ms(50);
 *owned=mounted_path(selected);
 if(*owned){logmsg("PS2 cache: the image is still mounted after the unmount request");return 1;}
 /* With the image mounted, the drive command above is answered by Cobra's emulated drive, which takes it for "unmount" and leaves
  * the real disc in the tray: a console log showed the image gone and the disc still there. While the image is mounted the system
  * does not report the real disc at all, so there is nothing to look at to tell the two cases apart: now that the image is
  * unmounted the same command is sent again, and it reaches the real drive. On an empty or already open tray it does nothing. */
 {int rc;
  rc=eject_drive();                                           /* at once; only a refusal (the system may still be taking the real drive back) is retried */
  for(unsigned i=0;rc&&i<5&&running;i++){sleep_ms(50);rc=eject_drive();}
  if(rc)problem(LT(L_EJECT_AFTER_UNMOUNT),"eject drive after unmount",rc);
  else for(unsigned i=0;i<100&&running;i++){if(!types(&r,&e,&f)&&!ps2_disc(r))break;sleep_ms(50);}
 }
 logmsg("PS2 cache: image unmounted, disc out");
 return 1;
}
/* The overlay's detour on the XMB's "Remove Disc" (overlay/overlay.c) needs to know when that item is for this plugin: while an
 * image of this plugin is mounted the file ps2dc_mounted exists and is rewritten every MARK_BEAT_S seconds (the overlay takes
 * a file older than 15 s for a leftover of a crash); then "Remove Disc" does not run the XMB's own code but creates ps2dc_eject,
 * which eject_request() above acts on. Gone as soon as nothing is mounted, at start and at stop. */
static u64 mark_t;static int mark_on;
static void mounted_marker(int owned) {
 u64 t;s32 fd;u64 w;char b[24];
 if(!owned){if(mark_on){sysLv2FsUnlink(F_MOUNTED);mark_on=0;}return;}
 t=now_s();
 if(mark_on&&t<mark_t+MARK_BEAT_S)return;
 if(sysLv2FsOpen(F_MOUNTED,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_TRUNC,&fd,0666,0,0))return;
 dec(b,t);sysLv2FsWrite(fd,b,slen(b),&w);sysLv2FsClose(fd);
 mark_t=t;mark_on=1;
}
typedef struct {u32 r,e,f;int mode,bdvd;} watch_state;
static watch_state watch_prev;static unsigned watch_lines,watch_tick;static u64 watch_t0;static int watch_on;
static void watch_reset(void) {watch_on=0;watch_lines=0;watch_tick=0;}
static int emu_mode(void) {
 struct {s32 size,mode;char path[0x420];} state;memset(&state,0,sizeof state);state.size=sizeof state;
 return emu_state(&state)?-1:state.mode;
}
static void watch(u32 r,u32 e,u32 f) {
 watch_state now;char t[160]="PS2 cache: watch +",h[24];
 if(watch_lines>=WATCH_MAX_LINES)return;
 now.r=r;now.e=e;now.f=f;now.mode=emu_mode();
 now.bdvd=(!watch_on||watch_tick++%WATCH_BDVD_EVERY==0)?path_exists("/dev_bdvd"):watch_prev.bdvd;
 if(!watch_on)watch_t0=now_s();
 if(watch_on&&now.r==watch_prev.r&&now.e==watch_prev.e&&now.f==watch_prev.f&&now.mode==watch_prev.mode&&now.bdvd==watch_prev.bdvd)return;
 dec(h,now_s()-watch_t0);cat(t,sizeof t,h);cat(t,sizeof t," s: real ");
 hex(h,r,4);cat(t,sizeof t,h);cat(t,sizeof t," effective ");hex(h,e,4);cat(t,sizeof t,h);cat(t,sizeof t," fake ");hex(h,f,4);cat(t,sizeof t,h);
 cat(t,sizeof t," emulator ");if(now.mode<0)cat(t,sizeof t,"?");else{dec(h,(u64)now.mode);cat(t,sizeof t,h);}cat(t,sizeof t,now.bdvd?" /dev_bdvd yes":" /dev_bdvd no");
 logmsg(t);watch_lines++;watch_prev=now;watch_on=1;
}
/* Everything that happens for one inserted disc, from opening the drive to the mount. */
static void handle_disc(u32 real,int *owned) {
 u32 handle=0;disc_id id;u64 cap=0;int rc=-1,stage=0,gone=0;char msg[160];
 /* Open and identify the disc as soon as it is readable. A drive that is still spinning
  * up fails here, so retry quietly (and only report once the time is up). */
 if(READY_FIRST_MS)sleep_ms(READY_FIRST_MS);
 for(unsigned waited=0;;waited+=READY_STEP_MS){
  stage=1;rc=drive_open(&handle);
  if(!rc){stage=2;cap=drive_capacity();rc=identify(real_read,&handle,cap,&id);if(rc)drive_close(handle);}
  if(!rc)break;
  if(!running||cancelled()||waited>=READY_MAX_MS)break;
  if(!disc_present()){gone=1;break;}
  sleep_ms(READY_STEP_MS);
 }
 if(gone){logmsg("PS2 cache: disc removed before it could be read");return;}
 if(rc&&stage==1){problem(LT(L_DRIVE_OPEN_FAILED),"open optical drive",rc);return;}
 if(rc){problem(LT(L_DISC_UNREADABLE),"identify/read physical DVD",rc);return;}
 msg[0]=0;cat(msg,sizeof msg,"PS2 cache: ");cat(msg,sizeof msg,id.serial);cat(msg,sizeof msg," - checking HDD images...");logmsg(msg);
 {char d[128]="PS2 cache: disc type ",n[24];cur_is_cd=(real==0xff60&&id.blocks<=450000u);   /* no CD is bigger than about 880 MB: a bigger image is a DVD, whatever the drive says */
  cat(d,sizeof d,cur_is_cd?"CD":"DVD");
  cat(d,sizeof d,", sectors ");dec(n,id.blocks);cat(d,sizeof d,n);
  cat(d,sizeof d,", drive capacity ");dec(n,cap);cat(d,sizeof d,n);
  if(id.blocks!=id.layer0){cat(d,sizeof d," (dual layer, layer 0: ");dec(n,id.layer0);cat(d,sizeof d,n);cat(d,sizeof d,")");}
  logmsg(d);}
 logmsg("trace: scan begin");
 /* Fast path: images named by this plugin (or any tool that puts the serial in the name) are
  * checked first. Only when none matches are all images read (images with other names). */
 rc=scan(ROOT,&id,0,id.serial);
 if(rc==0)rc=scan(ROOT,&id,0,0);
 int found_before=(rc>0);
 {char t[48]="trace: scan result ",h[9];hex(h,(u32)rc,8);cat(t,sizeof t,h);logmsg(t);}
 if(rc<0){drive_close(handle);notice(LT(L_SCAN_CANCELLED),"PS2 cache: scan cancelled");return;}
 if(!rc) {
#if AUTO_COPY
  {char m[200]="PS2 cache: ";cat(m,sizeof m,id.serial);cat(m,sizeof m," not on HDD. Starting copy automatically.");logmsg(m);}
#else
  if(!confirm_copy(id.serial)){drive_close(handle);return;}
#endif
  rc=disc_present()?rip(&handle,&id):-94;
 }else{rc=0;logmsg("PS2 cache: matching ISO found on HDD, mounting quietly");}
 int copied=!found_before;
 /* rip() already re-identified the disc at its end; for an existing image a syscall is enough. */
 if(!rc&&!disc_present())rc=-94;
 drive_close(handle);
 if(rc)return;
 if(cancelled())return;
 ps2_config(selected,id.serial);                    /* one mount, not mount-unmount-mount: see the comment before ps2_config */
 rc=mount_image();
 if(rc){problem_snd(LT(L_MOUNT_FAILED),"webMAN mount failed; ISO kept on HDD",rc,SND_FAIL);return;}
 sysLv2FsUnlink(F_EJECT);                           /* an eject request left from before the mount is not for this one */
 *owned=1;
 if(copied)done_notice(&id);
 else logmsg("PS2 cache: matching ISO mounted (quiet).");
}
static void worker(void *unused) {
 (void)unused;int handled=0,owned=0;u32 r,e,f;
 sysLv2FsUnlink(F_MOUNTED);                       /* a leftover of an earlier run is not this run's mount */
 sleep_ms(3000);
 /* the language: the console's, and the texts of lang.txt for it (English when anything is missing); saved for the overlay */
#ifndef HOST_TEST
 {int lid=lang_console_id();char t[120]="PS2 cache: console language id ",h[12];dec(h,(u64)(lid<0?0:lid));
  cat(t,sizeof t,lid<0?"unknown (could not be read, English)":h);
  lang_load(lang_code_of(lid));cat(t,sizeof t," -> code ");cat(t,sizeof t,lang_now);logmsg(t);
  t[0]=0;cat(t,sizeof t,"PS2 cache: " LANG_FILE " ");
  cat(t,sizeof t,lang_file_state==0?"NOT FOUND (English built in is used)":lang_file_state==2?"is too long, the end is ignored":"read");
  cat(t,sizeof t,", texts found for this code: ");dec(h,(u64)lang_n);cat(t,sizeof t,h);cat(t,sizeof t," of ");dec(h,(u64)L_COUNT);cat(t,sizeof t,h);logmsg(t);
  lang_save();}
#endif
 rco_look();             /* which of our sounds the RCO has (the XMB's sounds stand in for the missing ones) */
 {s32 hf;u64 hg=0;char ht[12];   /* the icon was left hidden by a copy that did not end (a game was started): show the disc again */
  if(!sysLv2FsOpen(F_HIDDEN,SYS_O_RDONLY,&hf,0,0,0)){memset(ht,0,sizeof ht);sysLv2FsRead(hf,ht,8,&hg);sysLv2FsClose(hf);
   u32 ty=0;for(unsigned i=0;i<hg&&i<8;i++){char c=ht[i];ty=ty*16+(c>='a'?c-'a'+10:c>='0'&&c<='9'?c-'0':0);}
   logmsg("PS2 cache: the icon was left hidden by an earlier copy, showing the disc");hidden=1;hidden_type=ty;show_disc();}}
 /* Proper PRX imports (module.S); the manual memory search crashed the XMB. */
 notify_fn=imp_vshtask_notify;mode_fn=imp_vshmain_mode;
 space_fn=imp_fs_free_size;socket_fn=imp_socket;connect_fn=imp_connect;send_fn=imp_send;close_fn=imp_socketclose;pad_fn=imp_pad_get_data;
 logmsg("imports bound");
 if(!notify_fn||!mode_fn||!pad_fn||!space_fn||!socket_fn||!connect_fn||!send_fn||!close_fn){notice(LT(L_START_FAILED),"PS2 cache: required XMB export missing; worker stopped");goto done;}
 report(LT(L_READY));
 unsigned loops=0;
 while(running) {
  sleep_ms(POLL_MS);loops++;
  mounted_marker(owned);
  if(loops==1)logmsg("trace: mode call");
  int m=mode_fn();
  if(loops==1){char t[48]="trace: mode returned ",h[9];hex(h,(u32)m,8);cat(t,sizeof t,h);logmsg(t);}
  if(m!=0)continue;
  if(loops<=2)logmsg("trace: types call");
  int tr=types(&r,&e,&f);
  if(loops<=2){char t[64]="trace: types rc ",h[9];hex(h,(u32)tr,8);cat(t,sizeof t,h);cat(t,sizeof t," real ");hex(h,r,8);cat(t,sizeof t,h);logmsg(t);}
  if(loops==20)logmsg("trace: 20 loops ok");
  if(tr){handled=0;continue;}
  if(owned){watch(r,e,f);if(eject_request(&owned)){watch_reset();continue;}}else watch_reset();
  if(!ps2_disc(r)){
   handled=0;
   if(owned&&mounted_path(selected)){
    int urc=mount_request("/unmount");
    if(urc)problem(LT(L_TIDY_FAILED),"unmount after ejection",urc);
    else {sleep_ms(1000);owned=mounted_path(selected);}
   }else owned=0;
   continue;
  }
  if(handled||f)continue;
  handled=1;
  handle_disc(r,&owned);
 }
done: show_disc();mounted_marker(0);sysLv2FsUnlink(F_MOUNTED);running=0;{lv2syscall1(41,0);}
}
/* Imported from sysPrxForUser through module.S (proper PRX import, not a lookup). */

int plugin_start(size_t argc,void *argv) {
 (void)argc;(void)argv;ps2dc_dirs();logmsg("PS2 Disc Cache v1.0 start, build eject3 (GameOS VSH, no LV1 writes)");
 opd64 *o=(opd64*)worker;
 worker_entry_opd.func=(u32)(u64)o->func;
 worker_entry_opd.rtoc=(u32)(u64)o->rtoc;
 running=1;
 int rc=sys_thread_create_ex(&worker_id,&worker_entry_opd,0,1500,0x10000,1,"ps2_disc_cache");
 if(rc){running=0;problem(LT(L_START_FAILED),"worker create",rc);return 1;}
 logmsg("worker thread started");return 0;
}
int plugin_stop(size_t argc,void *argv) {
 (void)argc;(void)argv;running=0;if(worker_id){u64 result;sysThreadJoin(worker_id,&result);worker_id=0;}
 logmsg("PS2 Disc Cache stopped");return 0;
}
