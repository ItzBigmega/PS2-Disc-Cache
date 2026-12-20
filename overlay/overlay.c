/* PS2 Disc Cache progress overlay. GPL-3.0-or-later. EXPERIMENTAL.
 *
 * A separate VSH plugin that reads the one-line status file written by the
 * copy plugin (/dev_hdd0/tmp/ps2dc_progress.txt) and shows it as text drawn by
 * the XMB itself (a paf PhText widget on "page_notification", the same page
 * the webMAN FPS counter overlay uses).
 *
 * Written from the headers of the VshFpsCounter project (webMAN-MOD/_Projects_).
 * Structure offsets are those of the 32-bit VSH ABI. Two builds:
 *   default        the worker thread draws the widget itself (once per second)
 *   -DOVERLAY_HOOK a detour on paf's pafFrameworkBegin (like VshFpsCounter) makes
 *                  the XMB framework thread draw the widget (when something changed
 *                  and for upkeep about once per second); the worker thread only
 *                  reads the file
 * Timing: the worker wakes once per second. The elapsed time is counted on its own
 * clock (the status file carries the start time), the status file is read only every
 * POLL_S seconds, and the config files are re-read only when their time stamp changes.
 * Safety nets:
 *   - /dev_hdd0/tmp/ps2dc_overlay.off        exists -> the plugin does nothing
 *   - /dev_hdd0/tmp/ps2dc_overlay.crash      exists -> the last drawing attempt did
 *     not finish, so the plugin does nothing (delete it to try again)
 *   - /dev_hdd0/tmp/ps2dc_overlay.hookcrash  same, for installing the detour
 *   - /dev_hdd0/tmp/ps2dc_overlay.test       exists -> draws a fixed test text
 *   - /dev_hdd0/tmp/ps2dc_overlay.pos        "x y size [width height]": position, text size and
 *     box size (see below)
 *   - /dev_hdd0/tmp/ps2dc_overlay.border     "thickness [alpha]": white line round the box
 *   - /dev_hdd0/tmp/ps2dc_overlay.fade       "width": the left and the right edge of the panel fade out to
 *     transparent over this many virtual px (default 80, 0 = no fade; a border switches it off)
 *   - /dev_hdd0/tmp/ps2dc_overlay.rate       "seconds": minimum time between text updates (1-10)
 *   - /dev_hdd0/tmp/ps2dc_overlay.box        "radius alpha texture [plugin]": box look (experimental)
 *   - /dev_hdd0/tmp/ps2dc_overlay.nobox      exists -> no box behind the text
 *   - /dev_hdd0/tmp/ps2dc_overlay.boxcrash   left behind if creating the box did not finish;
 *     the box stays off (text and sounds keep working) until it is deleted
 *   - /dev_hdd0/tmp/ps2dc_overlay.snd        "start done fail": sound names or WAV paths (see play())
 *   - /dev_hdd0/tmp/ps2dc_start.wav, ps2dc_done.wav   own sounds for the start and the end of a copy
 *   - /dev_hdd0/tmp/ps2dc_overlay.audiocrash left behind if playing a WAV did not finish;
 *     own sounds stay off (XMB sounds are used) until it is deleted
 *   - /dev_hdd0/tmp/ps2dc_overlay.nosound    exists -> no sounds
 *   - /dev_hdd0/tmp/ps2dc_overlay.soundcrash left behind if a sound call did not return;
 *     sounds stay off until it is deleted
 *   - every step is traced in /dev_hdd0/tmp/ps2dc_overlay.log */
#ifdef HOST_TEST
#include "ovmock.h"
#else
#include <sys/file.h>
#include <sys/thread.h>
#endif
#include "detour.h"
#include "../src/paths.h"
#define LANG_NO_DETECT 1   /* the language is decided by the copy plugin, which saves it for this module */
#include "../src/lang.h"
/* Sounds are the job of the copy plugin now: it knows when a copy starts and ends (it shows the
 * notifications) and plays the sounds with them. The overlay is only the picture, and works with or
 * without the copy plugin's sounds. Its own sound code (XMB sounds by name, and the experimental WAV
 * through cellAudio) is only built with -DOVERLAY_SOUNDS=1, so that nothing plays twice. */
#ifndef OVERLAY_SOUNDS
#define OVERLAY_SOUNDS 0
#endif
#if OVERLAY_SOUNDS
#include "audio.h"
#endif

#define LOGF PS2DC_RUN "/overlay.log"
#define PROGRESS PS2DC_RUN "/progress.txt"
#define F_OFF PS2DC_DATA "/overlay.off"
#define F_CRASH PS2DC_RUN "/overlay.crash"
#define F_TEST PS2DC_DATA "/overlay.test"
#define F_HCRASH PS2DC_RUN "/overlay.hookcrash"
/* "Remove Disc" of the XMB (see the section after hook_remove): the copy plugin keeps F_MOUNTED fresh while it has an
 * image mounted, the hook creates F_EJECT (which the copy plugin acts on); F_ECRASH is left behind if a call of the
 * hook did not return, F_NOEJECT turns the hook off. */
#define F_MOUNTED PS2DC_RUN "/mounted"
#define F_EJECT PS2DC_RUN "/eject"
#define F_ECRASH PS2DC_RUN "/overlay.ejectcrash"
#define F_NOEJECT PS2DC_DATA "/overlay.noeject"
/* Blocking the start of a game while a copy runs (see the section after eject_hook_remove): F_XCRASH is left behind if
 * a call of that hook did not return, F_NOEXEC turns it off, F_XLOG makes it log every call. */
#define F_XCRASH PS2DC_RUN "/overlay.execcrash"
#define F_NOEXEC PS2DC_DATA "/overlay.noexec"
#define F_XLOG PS2DC_RUN "/overlay.execlog"
#define MOUNT_FRESH_S 15      /* the copy plugin rewrites F_MOUNTED every 2 s; older than this is a leftover */
#define OVNAME "ps2dcov"
#define F_POS PS2DC_DATA "/overlay.pos"
#define F_NOSND PS2DC_DATA "/overlay.nosound"
#define F_SCRASH PS2DC_RUN "/overlay.soundcrash"
#define F_BOX PS2DC_DATA "/overlay.box"
#define F_NOBOX PS2DC_DATA "/overlay.nobox"
#define F_BCRASH PS2DC_RUN "/overlay.boxcrash"
#define F_SND PS2DC_DATA "/overlay.snd"
#define F_ACRASH PS2DC_RUN "/overlay.audiocrash"
#define F_WAV_START PS2DC_DATA "/start.wav"
#define F_WAV_DONE PS2DC_DATA "/done.wav"
#define F_BORDER PS2DC_DATA "/overlay.border"
#define F_RATE PS2DC_DATA "/overlay.rate"
#define F_FADE PS2DC_DATA "/overlay.fade"
/* Position, in the XMB's virtual 1280x720 screen: the origin is the screen centre,
 * x grows to the right and y grows upwards. (x, y) is the TOP-RIGHT corner of the
 * panel, which has a fixed size (width x height): the install screen of the XMB in small (the disc on the left, the
 * message, bar and percentage on the right and, across the whole width under them, the full name of the game and
 * its size in GB; see geo()). size is the base text height that the sizes scale with. The defaults put it in the
 * bottom-right corner, 50 px from the right edge and 34 px above the bottom one, so it never sits on the system
 * notifications (top-right); ps2dc_overlay.pos ("590 -186 18 660 140") overrides them and is re-read when its
 * time stamp changes (within POLL_S seconds). */
#define DEF_X 590      /* right edge of the panel, 50 px from the right edge of the screen; the panel grows to the left (it used to be 660 wide) */
#define DEF_Y -186
#define DEF_H 18
#define DEF_W 756      /* 660 for the content plus FADE_IN of a fade (48) on each side */
#define DEF_BH 140
#define PAD_R 16
#define PAD_T 10
/* Look: a rounded panel of dark blue-grey glass, soft white text and a thin light-blue progress bar, like the
 * XMB's own panels (the classic look; the system look is below). */
#define PNL_R 0.05f      /* panel tint */
#define PNL_G 0.08f
#define PNL_B 0.14f
#define TXT_R 0.96f      /* text */
#define TXT_G 0.97f
#define TXT_B 1.00f
#define TRK_A 0.22f      /* progress track: white at this opacity */
#define FIL_R 0.36f      /* progress fill: XMB light blue */
#define FIL_G 0.66f
#define FIL_B 1.00f
#define FIL_A 0.95f
#define BAR_H 4.0f       /* thickness of the bar, virtual px */
/* The install screen of the XMB, in small: on the left the picture of the PS2 disc (CD or DVD, as the XMB draws
 * it), on the right the message, the progress bar and the percentage below the bar and, under both, centred across
 * the whole panel, the full name of the game and its size in GB. Every position is a fraction of the panel
 * (cfg_w x cfg_bh) and every text size is scaled with cfg_h / 18. Texts are centred on the middle of their column;
 * their width is estimated (EST_CW text heights per character, EST_SP for a space), which is why the centring is
 * approximate. A name too long for the panel at NAME_H is written a little smaller (down to NAME_MIN) before it is
 * ever cut. */
#define EST_CW 0.55f      /* width of an average character, in text heights */
#define EST_SP 0.28f      /* width of a space */
#define EST_ERR 0.0425f   /* the console draws a line of the message this much wider (as a fraction of est_w) than est_w says. The second line is centred, so its left edge moves by half of
                           * that error and the first line (placed by its right edge) by all of it: "Copying..." ended up a little to the right of "Do not remove the disc" (estimated on a
                           * photo of the console: about 8 virtual px with the default size). The first line is moved left by EST_ERR * (width of line 2 - width of line 1) to line them up. */
#define NAME_H 14.0f      /* text height of the name and the size */
#define SIZE_DX 7.0f      /* the size ("3.3 GB") is moved this far to the right, virtual px: on a photo (v31, with 2.0) its middle was about 22 photo px, 6 virtual px, left of the middle of the disc; moved 5 more */
#define NAME_DX 0.0f      /* the same for the name of the game (on the photo its middle was about 4 px right of the disc's: the console draws a long text wider than estimated) */
#define NAME_MIN 9.0f     /* the name is never written smaller than this (it is cut with ... instead) */
#define MSG_H 15.0f       /* text height of the message and the percentage */
#define RM 14.0f          /* margin on the right of the panel, virtual px */
#define LM 16.0f          /* margin on the left of the panel, and the gap between the disc and the message */
#define DISC_TEX_CD "item_tex_disc_cd_ps2"   /* explore_plugin.rco: the disc of a PS2 CD, 132x132, transparent */
#define DISC_TEX_DVD "item_tex_disc_dvd"     /* explore_plugin.rco: the disc of a DVD, the one the XMB draws for a PS2 DVD */
#define DISC_PLUG "explore_plugin"
#define MSG_COPY LT(L_OV_COPYING)                /* line 1 of the message while copying */
#define MSG_CHECK LT(L_OV_CHECKING)        /* line 1 while the copy is checked */
#define MSG_WARN LT(L_OV_WARN)    /* line 2, the same for both */
#define LANG_RECHECK_S 5  /* seconds between two looks at the saved language */
#define HINT_H 11.0f      /* its text height */
#define LCOL_F 0.44f      /* the left column (disc, then name and size under it) is this fraction of the panel wide */
#define MSG_LS 1.3f       /* distance between the two message lines, in text heights */
#define DISC_TEX_ICON "item_tex_disc_icon"   /* explore_plugin.rco: the plain silver disc; tinted gold it stands in for the DVD disc when that texture is not available */
#define DVD_MIN_SECTORS 450000u   /* no CD is bigger than this (about 880 MB): a bigger image is a DVD whatever the copy plugin said */
#define DVD_TINT_R 1.00f          /* the gold of the DVD disc, for the tinted silver stand-in */
#define DVD_TINT_G 0.80f
#define DVD_TINT_B 0.36f
/* Optional white line round the box (.border file): thickness in virtual px (0 = none) and opacity in %. With a
 * border the box is square: one plane for the tint plus four bars for the line. */
#define DEF_BT 0       /* no white line by default: the rounded panel is the frame; the .border file adds one */
#define DEF_BDA 90
#define BD_N 4
/* Progress bar under the three text lines: a track (white, translucent) and a light-blue fill. */
#define BAR_M PAD_R       /* side margin: the bar is as wide as the text block */
#define TXT_ALIGN 1       /* text alignment style value: centred */
/* Timing, in seconds. */
#define POLL_S 3          /* status file and config time stamps */
#define STALE_S 45        /* a progress line older than this belongs to a copy that is gone */
#define DONE_S 15         /* "done" / "failed" count for this long */
#define HEAL_S 1          /* put colour and visibility back this often */
#define OV_MAX_CREATES 60 /* re-creations of the widget before giving up */
#define OV_CREATE_GAP_S 2 /* ... and the least time between two of them */
/* Box look: corner radius (virtual pixels, 0 = square), opacity in %, optional
 * texture of a paf plugin ("none" = plain tinted plane). */
#define DEF_BR 8
#define DEF_BA 15    /* % opacity of the tinted panel: nearly transparent; the .box file changes it (0 = none) */
/* The system look, which is the default: the panel is made with the textures of the XMB's own message dialogs
 * (system_plugin.rco: tex_msgdialog_bg_deep is a flat dark blue-grey at 87 %, tex_msgdialog_bar the thin light
 * line with faded ends that the dialogs have at the top and the bottom), and the progress bar has the colours
 * of tex_default_progress_base (light grey, 41 %) and of the slider. Those two bar textures have round ends
 * that cannot be stretched without a nine-slice, which a plane does not have, so the bar uses plain planes of
 * the same colour. Without those textures in system_plugin the classic tinted panel is used (DEF_BR, DEF_BA). */
#define SYS_TEX_BG "tex_msgdialog_bg_deep"
#define SYS_TEX_LINE "tex_msgdialog_bar"
#define SYS_BR 0         /* the dialogs are square */
#define SYS_BA 15        /* % of the texture's own opacity: nearly transparent (100 would be the dialog's own 87 %) */
#define LINE_H 2.0f      /* the line at the top and at the bottom of the panel, virtual px */
#define LINE_A 1.0f
#define SYS_TRK_R 0.75f  /* track: tex_default_progress_base */
#define SYS_TRK_G 0.75f
#define SYS_TRK_B 0.75f
#define SYS_TRK_A 0.41f
#define SYS_FIL_R 0.92f  /* fill: light, a little blue */
#define SYS_FIL_G 0.95f
#define SYS_FIL_B 1.00f
#define SYS_FIL_A 1.00f
#define SYS_BAR_H 5.0f
#define PLANE_SIZE 0x400
#define SND_START "snd_system_ok"
#define SND_DONE "snd_trophy"
#define SND_FAIL "snd_system_ng"

/* Reserve 32 KB of .bss: build_prx.py needs the TOC base (.toc + 0x8000) to fall
 * inside the data segment, which a small module like this one would not. */
static unsigned char toc_pad[0x8000] __attribute__((used));

static volatile int running;
static u64 worker_id;
static opd32 worker_entry_opd;

__attribute__((weak)) void *memcpy(void *d,const void *s,size_t n) {unsigned char *a=d;const unsigned char *b=s;while(n--)*a++=*b++;return d;}
__attribute__((weak)) void *memset(void *d,int v,size_t n) {unsigned char *a=d;while(n--)*a++=v;return d;}
static unsigned slen(const char *s) {unsigned n=0;while(s[n])n++;return n;}
static int eq(const char *a,const char *b) {while(*a&&*a==*b)a++,b++;return *a==*b;}
static void strcpy_n(char *d,unsigned cap,const char *src){unsigned n=0;while(src[n]&&n+1<cap){d[n]=src[n];n++;}d[n]=0;}
static int cat(char *d,unsigned cap,const char *s) {unsigned n=slen(d),m=slen(s);if(n+m>=cap)return -1;memcpy(d+n,s,m+1);return 0;}
static void dec(char *o,u64 v){char r[24];unsigned n=0,i=0;do{r[n++]='0'+v%10;v/=10;}while(v);while(n){o[i++]=r[--n];}o[i]=0;}
static void hex(char *p,u64 x,unsigned digits) {for(unsigned i=0;i<digits;i++)p[digits-1-i]="0123456789abcdef"[(x>>(i*4))&15];p[digits]=0;}
static void sleep_ms(unsigned ms) {lv2syscall1(141,(u64)ms*1000);}
#if OVERLAY_SOUNDS
static void sleep_us(unsigned us) {lv2syscall1(141,(u64)us);}
#endif
static u64 now_s(void) {u64 sec=0,nsec=0;lv2syscall2(145,(u64)&sec,(u64)&nsec);(void)p1;return sec;}

static void logmsg(const char *msg) {s32 fd;u64 w;if(!sysLv2FsOpen(LOGF,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_APPEND,&fd,0666,0,0)){sysLv2FsWrite(fd,"overlay: ",9,&w);sysLv2FsWrite(fd,msg,slen(msg),&w);sysLv2FsWrite(fd,"\n",1,&w);sysLv2FsClose(fd);}}
static void logx(const char *label,u32 v) {char m[64]="";char h[9];cat(m,sizeof m,label);hex(h,v,8);cat(m,sizeof m,h);logmsg(m);}
static int exists(const char *path) {sysFSStat st;return !sysLv2FsStat(path,&st);}
static void touch(const char *path) {s32 fd;if(!sysLv2FsOpen(path,SYS_O_WRONLY|SYS_O_CREAT,&fd,0666,0,0))sysLv2FsClose(fd);}

/* ---- imports (module_overlay.S) ---- */
extern int sys_thread_create_ex(u64*,opd32*,void*,s32,u64,u64,const char*);
extern u32 imp_sys_malloc(u32 size);
extern u32 imp_view_find(const char *name);
extern u32 imp_view_findwidget(u32 view,const char *name);
extern void imp_text_ctor(u32 mem,u32 parent,u32 appear);
extern void imp_sstext_setstyle(u32 sstext,int style,float value);
extern void imp_update_prepare(u32 widget);
extern void imp_update_layoutpos(u32 widget);
extern int imp_killtimer(u32 handler,int id);
extern u32 imp_surf_w(void);
extern u32 imp_surf_h(void);
extern void imp_play_sound(u32 plugin,const char *sound,float a,int b);   /* paf PlayRCOSound */
extern void imp_plane_ctor(u32 plane,u32 parent,u32 appear);              /* paf PhPlane::PhPlane */
extern void imp_update_layoutsize(u32 widget);                            /* paf PhWidget::UpdateLayoutSize */
extern u32 imp_get_texture(u32 *texture,u32 plugin,const char *name);     /* paf View::GetTexture */
#ifdef OVERLAY_HOOK
extern u32 imp_findchild(u32 parent,const char *name,int r5);
extern u32 slot_imp_framework_begin;   /* filled by the loader with paf's export descriptor */
extern unsigned char hook_stub_code[],hook_tramp[];   /* hook_stub.S */
extern u32 slot_imp_eject;             /* the same for paf's 0x55f2c2a6, the VSH function behind "Remove Disc" */
extern unsigned char hook_stub_eject_code[],hook_tramp_eject[];   /* hook_stub_eject.S */
extern unsigned char hook_stub_exec_code[],hook_tramp_exec[];     /* hook_stub_exec.S */
extern u32 slot_imp_view_find;         /* the same for paf's 0xf21655f3, the plugin lookup by name */
#endif

/* ---- raw access to VSH (32-bit ABI) objects ---- */
static u32 rd32(u32 a) {return *(volatile u32*)(u64)a;}
static void wr32(u32 a,u32 v) {*(volatile u32*)(u64)a=v;}
static void wrf(u32 a,float f) {union{float f;u32 u;}x;x.f=f;wr32(a,x.u);}

/* Virtual call: vtable entries are 32-bit pointers to 32-bit {func,toc}
 * descriptors; build a local 64-bit descriptor for them.
 * DT_FENCE is essential: without it GCC deletes the stores that fill the
 * descriptor (it cannot see that the call reads them) and the call goes
 * through uninitialised stack memory. */
typedef struct {u64 func,rtoc,env;} vopd;
#ifdef HOST_TEST
extern void vcall3(u32 obj,u32 idx,u32 a,u32 b);   /* a descriptor cannot be called on the host: test double */
#else
static void vcall3(u32 obj,u32 idx,u32 a,u32 b) {
 u32 vt=rd32(obj),od=rd32(vt+idx*4);
 vopd o;o.func=rd32(od);o.rtoc=rd32(od+4);o.env=0;
 DT_FENCE(&o);
 ((void(*)(u32,u32,u32))&o)(obj,a,b);
}
#endif

/* PhWidget / PhText offsets (VirtualShell headers) */
#define W_SRENDER 0x0F0
#define W_COLOR 0x120
#define W_POSFX 0x250
#define W_POSL 0x25C
#define W_SIZE 0x2B0
#define SR_PHSTEXT 0x28
#define STEXT_TEXT 0x2C

static void vp_scale(float *x,float *y) {
 float sw=(float)imp_surf_w(),sh=(float)imp_surf_h();
 if(sw<1.0f||sh<1.0f||sw/sh<1.2f)return;
 *x*=sw/1280.0f;*y*=sh/720.0f;
}
static void w_color(u32 w,float r,float g,float b,float a) {
 wrf(w+W_COLOR,r);wrf(w+W_COLOR+4,g);wrf(w+W_COLOR+8,b);wrf(w+W_COLOR+12,a);
 imp_killtimer(w,0x1000002);
}
static void w_style(u32 w,int style,int value) {
 u32 sr=rd32(w+W_SRENDER);if(!sr)return;
 vcall3(sr,12,(u32)style,(u32)value);
 imp_update_prepare(w);
}
static void w_height(u32 w,float h) {
 float hx=0.0f;u32 sr=rd32(w+W_SRENDER),ps;
 vp_scale(&hx,&h);
 if(!sr)return;ps=rd32(sr+SR_PHSTEXT);if(!ps)return;
 imp_sstext_setstyle(ps,0x28,h);
}
static void w_pos(u32 w,float x,float y) {
 vp_scale(&x,&y);
 wr32(w+W_POSFX,6);wr32(w+W_POSFX+4,5);wr32(w+W_POSFX+8,0);
 wrf(w+W_POSL,x);wrf(w+W_POSL+4,y);wrf(w+W_POSL+8,0.0f);wrf(w+W_POSL+12,0.0f);
 imp_update_layoutpos(w);
}

static void w_size(u32 w,float x,float y) {
 vp_scale(&x,&y);
 wr32(w+0x26C,6);wr32(w+0x270,5);wr32(w+0x274,0);
 wrf(w+0x278,x);wrf(w+0x27C,y);wrf(w+0x280,0.0f);wrf(w+0x284,0.0f);
 imp_update_layoutsize(w);
}
/* PhWidget::SetTexture(Surface*): sRender vtable slot 40 takes the address of the pointer. */
static void w_texture(u32 w,u32 tex) {
 volatile u32 t=tex;u32 sr=rd32(w+W_SRENDER);
 if(!sr)return;
 vcall3(sr,40,(u32)(u64)&t,0);
 imp_update_prepare(w);
}

/* ---- std::wstring of the firmware (Dinkumware layout: 28 bytes) ----
 * The layout is read from an empty wstring inside the new widget instead of
 * being assumed: _Myres of an empty string is BUF_SIZE-1 (7 for 2-byte
 * characters, 3 for 4-byte ones) and _Mysize (0) is the word before it. */
static int ws_ready;
static u32 ws_res,ws_ptr,ws_cb;
static unsigned char ws_obj[32] __attribute__((aligned(16)));
static unsigned char ws_buf[1024] __attribute__((aligned(16)));

static int ws_detect(u32 w) {
 u32 sr=rd32(w+W_SRENDER),ps,base;char t[160]="wstring words:",h[9];
 if(!sr)return 0;ps=rd32(sr+SR_PHSTEXT);if(!ps)return 0;
 base=ps+STEXT_TEXT;
 for(unsigned i=0;i<7;i++){hex(h,rd32(base+i*4),8);cat(t,sizeof t," ");cat(t,sizeof t,h);}
 logmsg(t);
 for(unsigned i=6;i>=5;i--){
  u32 v=rd32(base+i*4),p=rd32(base+i*4-4);
  if(p==0&&(v==7||v==3)){ws_res=i*4;ws_ptr=(i==6)?4:0;ws_cb=(v==7)?2:4;ws_ready=1;
   {char m[80]="wstring: res offset ";dec(h,ws_res);cat(m,sizeof m,h);cat(m,sizeof m,", char bytes ");dec(h,ws_cb);cat(m,sizeof m,h);logmsg(m);}
   return 1;}
 }
 return 0;
}
/* ASCII -> firmware wstring (heap mode: capacity >= BUF_SIZE, so >= 10 chars) */
static u32 ws_make(const char *s) {
 /* UTF-8 -> one code per character (an invalid or cut sequence gives '?'); the characters are written big-endian, ws_cb bytes each */
 static unsigned cp[208];
 unsigned n=0,i;
 for(const unsigned char *u=(const unsigned char*)s;*u&&n<200;){
  unsigned c=*u,len=1,v=c;
  if(c>=0xF0){len=4;v=c&7;}else if(c>=0xE0){len=3;v=c&15;}else if(c>=0xC0){len=2;v=c&31;}else if(c>=0x80){v=0xFFFFFFFFu;}
  for(unsigned k=1;k<len&&v!=0xFFFFFFFFu;k++){if((u[k]&0xC0)!=0x80){v=0xFFFFFFFFu;len=k;break;}v=(v<<6)|(u[k]&0x3F);}
  u+=len;
  if(v==0xFFFFFFFFu||v>0x10FFFF||(ws_cb==2&&v>0xFFFF))v='?';
  cp[n++]=v;
 }
 memset(ws_buf,0,sizeof ws_buf);memset(ws_obj,0,sizeof ws_obj);
 if(n<10){                                  /* heap mode needs 10 characters: pad on both sides, the text stays centred */
  unsigned pad=10-n,lead=pad/2;
  for(i=n;i>0;i--)cp[i-1+lead]=cp[i-1];
  for(i=0;i<lead;i++)cp[i]=' ';
  for(i=n+lead;i<10;i++)cp[i]=' ';
  n=10;
 }
 for(i=0;i<n;i++){for(unsigned b=0;b<ws_cb;b++)ws_buf[i*ws_cb+b]=(unsigned char)(cp[i]>>(8*(ws_cb-1-b)));}
 *(u32*)(ws_obj+ws_ptr)=(u32)(u64)ws_buf;
 *(u32*)(ws_obj+ws_res-4)=n;
 *(u32*)(ws_obj+ws_res)=n;
 return (u32)(u64)ws_obj;
}

static void w_text(u32 w,const char *s) {
 vcall3(w,70,ws_make(s),0);
 imp_update_prepare(w);
}
/* Config values (see DEF_X) and what is currently applied to the widgets. */
/* The left and the right edge of the panel fade out to transparent: the panel is cut into vertical strips, FADE_N on each side
 * and one in the middle, which do not overlap (so the tint is never doubled); the opacity of the strips on the sides grows from
 * almost nothing at the edge to the panel's own opacity where the middle strip starts (smoothstep). DEF_FADE is the width of
 * each fade in virtual px. */
#define FADE_N 20        /* strips on each side: the opacity steps of a fade are too small to see (each is under 2 levels of 255 at the default panel opacity) */
#define FADE_MIN 8       /* if the VSH has no memory for all of them, as few as this many per side are used */
#define DEF_FADE 80      /* virtual px, FADE_N strips of 4 */
#define FADE_IN 0.6f     /* the text, the disc and the bar start this fraction of a fade inside the panel's edge, where it is no longer almost transparent */
static volatile int cfg_x=DEF_X,cfg_y=DEF_Y,cfg_h=DEF_H,cfg_w=DEF_W,cfg_bh=DEF_BH,cfg_fade=DEF_FADE;
static volatile int cfg_bt=DEF_BT,cfg_ba=DEF_BDA,cfg_rate=1;
static volatile int ov_dw;                      /* width the text asks for; reset when nothing is shown */
#define EFFW (cfg_w>ov_dw?cfg_w:ov_dw)          /* the panel is as wide as this */
static volatile int box_r=SYS_BR,box_a=SYS_BA;
static char box_tex[48]="system",box_plug[24]="system_plugin";   /* "system" = the dialog textures, "none" = the classic tinted panel */
static volatile u32 box_seq;                   /* bumped when the box must be rebuilt */
static int lay_x,lay_y,lay_h,lay_w,lay_bh,lay_r,lay_a,lay_bt,lay_ba,lay_dw,lay_fade;

/* ---- progress file ---- */
static const char *num(const char *p,u64 *v) {
 while(*p==' ')p++;
 *v=0;while(*p>='0'&&*p<='9'){*v=*v*10+(u64)(*p-'0');p++;}
 return p;
}
static const char *snum(const char *p,int *v) {
 int neg=0,n=0;
 while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n')p++;
 if(*p=='-'){neg=1;p++;}else if(*p=='+')p++;
 if(*p<'0'||*p>'9')return 0;
 while(*p>='0'&&*p<='9'){if(n<100000)n=n*10+(*p-'0');p++;}
 *v=neg?-n:n;return p;
}
static int clampi(int v,int lo,int hi){return v<lo?lo:v>hi?hi:v;}
/* Next whitespace-separated token; returns the position after it, or 0 at the end. */
static const char *stok(const char *p,char *out,unsigned cap) {
 unsigned n=0;
 while(*p==' '||*p=='\t'||*p=='\r'||*p=='\n')p++;
 if(!*p)return 0;
 while(*p&&*p!=' '&&*p!='\t'&&*p!='\r'&&*p!='\n'){if(n+1<cap)out[n++]=*p;p++;}
 out[n]=0;return p;
}
static int read_small(const char *path,char *b,unsigned cap) {
 s32 fd;u64 got=0;
 memset(b,0,cap);
 if(sysLv2FsOpen(path,SYS_O_RDONLY,&fd,0,0,0))return 0;
 sysLv2FsRead(fd,b,cap-1,&got);sysLv2FsClose(fd);
 return got>0;
}
/* ps2dc_overlay.pos: "x y size [width height]"; ps2dc_overlay.box: "radius alpha texture [plugin]";
 * ps2dc_overlay.border: "thickness [alpha]"; ps2dc_overlay.rate: "seconds".
 * Absent: defaults. Half-written or invalid: keep what we have. */
static void read_cfg(void) {
 char b[96],t1[48],t2[24];const char *p;
 int x=DEF_X,y=DEF_Y,h=DEF_H,w=DEF_W,bh=DEF_BH,r=SYS_BR,a=SYS_BA,changed=0,bt=DEF_BT,ba=DEF_BDA,rt=1,fd=DEF_FADE;
 if(read_small(F_POS,b,sizeof b)){
  p=snum(b,&x);if(p)p=snum(p,&y);if(p)p=snum(p,&h);
  if(!p){x=cfg_x;y=cfg_y;h=cfg_h;w=cfg_w;bh=cfg_bh;}
  else{const char *q=snum(p,&w);if(q)q=snum(q,&bh);if(!q){w=DEF_W;bh=DEF_BH;}}
 }
 cfg_x=clampi(x,-700,700);cfg_y=clampi(y,-400,400);cfg_h=clampi(h,8,60);
 cfg_w=clampi(w,40,900);cfg_bh=clampi(bh,20,300);
 strcpy_n(t1,sizeof t1,"system");strcpy_n(t2,sizeof t2,"system_plugin");
 if(read_small(F_BOX,b,sizeof b)){
  strcpy_n(t1,sizeof t1,"none");     /* a .box file without a texture word is the classic tinted panel, as before */
  r=DEF_BR;a=DEF_BA;
  p=snum(b,&r);if(p)p=snum(p,&a);
  if(!p){r=box_r;a=box_a;strcpy_n(t1,sizeof t1,box_tex);strcpy_n(t2,sizeof t2,box_plug);}
  else{char tk[48];const char *q=stok(p,tk,sizeof tk);if(q){strcpy_n(t1,sizeof t1,tk);if(stok(q,tk,24))strcpy_n(t2,sizeof t2,tk);}}
 }
 r=clampi(r,0,20);a=clampi(a,0,100);
 if(read_small(F_BORDER,b,sizeof b)){
  p=snum(b,&bt);
  if(!p){bt=cfg_bt;ba=cfg_ba;}
  else{const char *q=snum(p,&ba);if(!q)ba=DEF_BDA;}
 }
 bt=clampi(bt,0,8);ba=clampi(ba,0,100);
 if(read_small(F_FADE,b,sizeof b)){if(!snum(b,&fd))fd=cfg_fade;}
 fd=clampi(fd,0,200);
 if(read_small(F_RATE,b,sizeof b)){if(!snum(b,&rt))rt=cfg_rate;}
 cfg_rate=clampi(rt,1,10);
 if(r!=box_r||!eq(t1,box_tex)||!eq(t2,box_plug)||(bt>0)!=(cfg_bt>0)||(a>0)!=(box_a>0)||(fd>0)!=(cfg_fade>0))changed=1;   /* border or fade on/off rebuilds the box */
 box_a=a;cfg_ba=ba;cfg_bt=bt;cfg_fade=fd;
 if(changed){box_r=r;strcpy_n(box_tex,sizeof box_tex,t1);strcpy_n(box_plug,sizeof box_plug,t2);box_seq++;}
}

/* What the status file says. */
#define K_NONE 0
#define K_ACTIVE 1
#define K_DONE 2
#define K_FAILED 3
/* State read from the status file by poll_status() and shown by build_text(). Between two
 * polls nothing touches the file system: the elapsed time is "now - ps_start". */
static int ps_kind,ps_test,ps_verify,ps_dvd;     /* ps_dvd: the disc is a DVD (1) or a CD (0, also when the copy plugin does not say) */
static char ps_title[96];                        /* the name of the game, from the end of the status line ("" if none) */
static u64 ps_pct,ps_done,ps_total,ps_start;
static const char *kind_name(int k) {return k==K_ACTIVE?"active":k==K_DONE?"done":k==K_FAILED?"failed":"none";}

/* Reads the status file (called every POLL_S seconds). A missing, stale or "idle" file means
 * no copy. A file that cannot be read right now (being rewritten, empty, half written) keeps
 * the last known state instead of hiding the display. Every change of state is logged with
 * its reason, so a display that goes away can be explained from the log. */
static void poll_status(u64 now) {
 char b[192],phase[16];s32 fd;u64 got=0,pct,done,total,start,mt;sysFSStat st;unsigned i;const char *p;int dvd=0;
 int nk=K_NONE;const char *why="no file";
 if(sysLv2FsStat(PROGRESS,&st))goto out;
 mt=(u64)st.st_mtime;
 if(now>mt+STALE_S){why="stale file";goto out;}
 if(sysLv2FsOpen(PROGRESS,SYS_O_RDONLY,&fd,0,0,0))return;
 memset(b,0,sizeof b);
 sysLv2FsRead(fd,b,sizeof b-1,&got);sysLv2FsClose(fd);
 if(!got)return;
 if(b[0]=='i'){why="idle";goto out;}
 if(b[0]=='d'||b[0]=='f'){
  if(now>mt+DONE_S){why="old end marker";goto out;}
  nk=(b[0]=='d')?K_DONE:K_FAILED;why="end marker";goto out;
 }
 for(i=0;i<15&&b[i]>='A'&&b[i]<='z';i++)phase[i]=b[i];
 phase[i]=0;if(!i)return;
 p=num(b+i,&pct);p=num(p,&done);p=num(p,&total);p=num(p,&start);
 if(!total||pct>100)return;
 while(*p==' ')p++;
 if(p[0]=='#'){                                   /* disc type written by the copy plugin: "#CD" or "#DVD" before the name */
  dvd=(p[1]=='D');
  while(*p&&*p!=' '&&*p!='\n'&&*p!='\r')p++;
  while(*p==' ')p++;
 }
 {unsigned k=0;for(;*p&&*p!='\n'&&*p!='\r'&&k<sizeof ps_title-1;p++)if(*p>=32&&*p<127)ps_title[k++]=*p;ps_title[k]=0;}   /* old copy plugin: no name */
 if(start<1000000000ULL)start=now>start?now-start:0;   /* older copy plugin: elapsed seconds instead of a start time */
 ps_pct=pct;ps_done=done;ps_total=total;ps_start=start;ps_verify=eq(phase,"Verifying");
 if(total>DVD_MIN_SECTORS)dvd=1;                  /* too big for a CD: a DVD, even if the line says #CD or says nothing (older copy plugin) */
 ps_dvd=dvd;
 nk=K_ACTIVE;why="progress line";
out:
 ps_test=(nk==K_NONE)&&exists(F_TEST);
 if(nk!=ps_kind){
  char m[120]="status: ",h[24];
  cat(m,sizeof m,kind_name(ps_kind));cat(m,sizeof m," -> ");cat(m,sizeof m,kind_name(nk));cat(m,sizeof m," (");cat(m,sizeof m,why);
  if(!sysLv2FsStat(PROGRESS,&st)&&now>=(u64)st.st_mtime){cat(m,sizeof m,", file age ");dec(h,now-(u64)st.st_mtime);cat(m,sizeof m,h);cat(m,sizeof m," s");}
  cat(m,sizeof m,")");logmsg(m);
 }
 ps_kind=nk;
}
/* Size of a disc in GB with one decimal ("6.6"), truncated like the copy plugin's notifications: 2048-byte sectors,
 * 524288 of them to the GiB. */
static void gb_str(char *o,u64 sectors) {
 u64 tenths=sectors*10/524288;char h[24];
 dec(h,tenths/10);o[0]=0;cat(o,24,h);cat(o,24,".");
 h[0]=(char)('0'+tenths%10);h[1]=0;cat(o,24,h);
}
/* Text for the current state; returns 0 when there is nothing to show. Six lines, one per thing on the screen:
 * the name of the game, its size in GB, the two lines of the message, the percentage and the kind of disc ("cd" or "dvd"). */
static int build_text(u64 now,char *text,unsigned cap,int *kind) {
 *kind=ps_kind;text[0]=0;
 {static u64 lang_t;if(!lang_t||now>=lang_t+LANG_RECHECK_S){lang_t=now?now:1;lang_load_saved();}}   /* the copy plugin saves the console's language; it may start after this module */
 if(ps_kind==K_ACTIVE||ps_test){
  char h[24];u64 pct=ps_kind==K_ACTIVE?ps_pct:0;
  cat(text,cap,ps_kind==K_ACTIVE&&ps_title[0]?ps_title:"PS2 disc");cat(text,cap,"\n");
  gb_str(h,ps_kind==K_ACTIVE?ps_total:0);cat(text,cap,h);cat(text,cap," GB\n");
  cat(text,cap,ps_kind==K_ACTIVE&&ps_verify?MSG_CHECK:MSG_COPY);cat(text,cap,"\n");
  cat(text,cap,MSG_WARN);cat(text,cap,"\n");
  dec(h,pct);cat(text,cap,h);cat(text,cap,"%\n");
  cat(text,cap,ps_kind==K_ACTIVE&&ps_dvd?"dvd":"cd");
  return 1;
 }
 return 0;
}

/* ---- widget life cycle: runs in the worker thread (default build) or in the
 * framework thread through the detour (-DOVERLAY_HOOK) ---- */
static u32 ov_w,ov_page,ov_creates;
static int ov_shown,ov_dead;
#ifdef OVERLAY_HOOK
static int ov_chk;
#endif
static u64 ov_t0;
static char ov_last[200];

#ifdef OVERLAY_HOOK
/* Name the widget so that FindChild() can tell whether it is still attached
 * (the reference does the same). The name is written straight into the SSO
 * buffer of the widget's std::string, after checking that the string is the
 * empty Dinkumware string we expect (size 0 at +0x18, capacity 15 at +0x1C). */
static int ov_setname(u32 w) {
 const char *n=OVNAME;unsigned i,len=slen(n);
 if(rd32(w+0x18)!=0||rd32(w+0x1C)!=15){logmsg("name: unexpected string layout; attach check disabled");return 0;}
 for(i=0;i<=len;i++)*(volatile unsigned char*)(u64)(w+8+i)=(unsigned char)n[i];
 wr32(w+0x18,len);
 return 1;
}
#endif
static int ov_attached(u32 page) {
 if(page!=ov_page)return 0;
#ifdef OVERLAY_HOOK
 if(ov_chk&&imp_findchild(page,OVNAME,0)!=ov_w)return 0;
#endif
 return 1;
}
/* ---- box behind the text (experimental) ----
 * A PhPlane is an image widget, and nobody has published a working use of one
 * from a plugin, so this is built to be tuned on the console: the "rounded"
 * corners are made of stacked, non-overlapping planes (a staircase), the plane
 * is tinted black with box_a % opacity, and ps2dc_overlay.box can name a system
 * texture to put on them. All of it is switched off by ps2dc_overlay.nobox, and
 * by ps2dc_overlay.boxcrash if creating it ever did not finish. */
#define BX_MAX 9                               /* planes of the rounded panel */
#define BX_ALL (2*FADE_N+1)                    /* planes of the faded panel: the most there can be */
static const int bx_ins[4]={52,22,7,0};        /* corner row insets, % of the radius */
static u32 bx_w[BX_ALL],bd_w[BD_N],bar_w[2];
static int fn=FADE_N;                         /* strips per side now (FADE_N unless memory was short) */
static float bx_f[BX_ALL];                     /* opacity of each panel plane as a fraction of the panel's (1 except in the fade) */
static int bx_fade;                            /* the panel is the strips of the fade */
static volatile int ov_pct=-1;                 /* percentage for the bar, -1 = none */
static int bar_n;
static u32 ln_w[2];                            /* the lines at the top and the bottom of the system look */
static int ln_n,bx_sys,eff_r,eff_a;            /* lines made, system look on, radius and opacity actually used */
static float bar_h=BAR_H,k_trk[4]={1.0f,1.0f,1.0f,TRK_A},k_fil[4]={FIL_R,FIL_G,FIL_B,FIL_A};   /* bar thickness, track and fill colours */
static int bx_n,bd_n,bx_off,bx_dis;            /* tint planes, border bars, off after a failure, off by file */
static u64 bx_t0;
static u32 bx_seq_applied;

/* ---- the install screen in small: geometry of everything, from the panel and the text size ---- */
#define TX_N 5
static u32 tx_w[TX_N];                        /* name, size, percentage, second line of the message, the hint (the first line is ov_w) */
static int tx_n;
static u32 dsc_w[2];                           /* the picture of the PS2 disc: [0] the CD one, [1] the DVD one; only the one that fits the disc is visible */
static int dsc_n,dsc_ok[2],dsc_tint[2];        /* any disc picture made; which of the two exist; which one is the silver disc tinted gold (the DVD texture was missing) */
static volatile int disc_dvd;                  /* the disc being copied is a DVD (1) or a CD (0) */
static float name_hp;                          /* text height the name is written at now (0 = not set yet) */
static char f_name[96],f_size[24],f_msg[96],f_msg2[96],f_pct[8],f_hint[96];   /* what the widgets show now */
/* The picture to show: the one of the disc type, or the other one when only that exists; -1 = none. */
static int disc_pick(void) {int w=disc_dvd?1:0;return dsc_ok[w]?w:dsc_ok[w^1]?(w^1):-1;}
static float est_w(const char *s,float hp);
static int fade_strip(int W);
typedef struct {float k,W,H,x,y,ins,rm,rw,nw,cx,cl,cr,ml,ml1,lw,d,dtop,ntop,mtop,m2top,bartop,ptop;} geo_t;
/* Two columns, like the install screen of the XMB: on the left the disc with the name of the game and its size
 * centred under it (cl = the middle of that column); on the right the two lines of the message, the bar and
 * the percentage under the bar (cr = the middle of that column). */
static void geo(geo_t *g) {
 g->k=(float)cfg_h/18.0f;g->W=(float)EFFW;g->H=(float)cfg_bh;g->x=(float)cfg_x;g->y=(float)cfg_y;
 /* The panel's edges fade out, so the content starts a little inside them (FADE_IN of a fade): there the panel is no longer nearly transparent. */
 g->ins=(cfg_fade>0&&cfg_bt<=0&&box_a>0)?FADE_IN*(float)(fade_strip(EFFW)*fn):0.0f;g->rm=RM+g->ins;
 g->lw=(g->W-2.0f*g->ins)*LCOL_F;                             /* width of the left column */
 g->d=(float)(int)(g->H*0.52f);g->dtop=g->H*0.09f;           /* the disc, top of the left column */
 g->cl=g->x-g->W+g->ins+LM+g->lw*0.5f;                       /* middle of the left column: disc, name and size */
 g->cx=g->cl;                                                 /* (the name and the size are centred on it) */
 g->nw=g->lw-8.0f;                                            /* the name has to fit the column under the disc */
 g->rw=g->W-2.0f*g->ins-LM-g->lw-LM-RM;                       /* the right column: message, bar, percentage */
 g->cr=g->x-g->rm-g->rw*0.5f;                                    /* its middle (bar, percentage) */
 g->mtop=g->H*0.11f;g->m2top=g->mtop+MSG_H*MSG_LS*g->k;      /* the two lines of the message */
 g->ntop=g->dtop+g->d+8.0f*g->k;                              /* name under the disc; the size is one line lower */
 g->bartop=g->ntop+17.0f*g->k-bar_h-22.0f*g->k;               /* bar, well apart from the message */
 g->ptop=g->bartop+bar_h+8.0f*g->k;                           /* percentage close under the bar */
 g->ml=g->cr-est_w(f_msg2,MSG_H*g->k)*0.5f;                   /* left edge of the second line of the message, as estimated (centred on cr) */
 /* The first line is placed by its right edge, so the error of the estimate lands on its left edge in full, while the centred second line only
  * gets half of it: move the first line left by the difference so that both start at the same x (EST_ERR). */
 g->ml1=g->ml-EST_ERR*(est_w(f_msg2,MSG_H*g->k)-est_w(f_msg,MSG_H*g->k));
}
/* Estimated width of the longest line, a space counting less than a letter and a short string padded as ws_make does. */
static float est_w(const char *s,float hp) {
 float best=0.0f,w=0.0f;unsigned n=0,tot=0;
 for(;;s++){
  if(*s=='\n'||!*s){if(w>best)best=w;w=0.0f;tot+=n;n=0;if(!*s)break;}
  else if(((unsigned char)*s&0xC0)==0x80){}   /* the continuation bytes of a UTF-8 character are not characters */
  else{w+=((*s==' '||*s=='.'||*s==','||*s==':'||*s==';'||*s=='!')?EST_SP:EST_CW)*hp;n++;}   /* a space and the narrow marks count less than a letter: "Copying..." is 136 px on a console, not 165 */
 }
 if(tot<10&&tot){float pad=(float)(10-tot)*EST_SP*hp;best+=pad;}
 return best;
}
/* A text centred on cx (it is anchored right|top, so its right edge goes to cx + width / 2), top at y - topoff. */
static void txt1(u32 w,const char *s,float cx,float topoff,float hp,int full) {
 float wd=est_w(s,hp);
 if(full){w_height(w,hp);w_style(w,0x12,0x12);w_style(w,0x31,TXT_ALIGN);}
 w_pos(w,cx+wd*0.5f,(float)cfg_y-topoff);
}
/* A text whose left edge is at lx: centred text, so its right edge goes to lx + estimated width. */
static void txt_left(u32 w,const char *s,float lx,float topoff,float hp,int full) {
 float wd=est_w(s,hp);
 if(full){w_height(w,hp);w_style(w,0x12,0x12);w_style(w,0x31,TXT_ALIGN);}
 w_pos(w,lx+wd,(float)cfg_y-topoff);
}
/* Height for the name: NAME_H, or smaller when the estimate says that it would not fit across the panel. */
static float name_height(const char *s,const geo_t *g) {
 float hp=NAME_H*g->k,ew=est_w(s,hp);
 if(ew>g->nw){hp*=g->nw/ew;if(hp<NAME_MIN*g->k)hp=NAME_MIN*g->k;}
 return hp;
}
/* full: also size and styles (when the settings changed); otherwise only the positions (the text changed), and the
 * height of the name when the new name needs another one. */
static void txt_layout(int full) {
 geo_t g;geo(&g);
 if(ov_w)txt_left(ov_w,f_msg,g.ml1,g.mtop,MSG_H*g.k,full);  /* "Copying..." starts where the line below it starts (ml1: ml corrected for the width error); that one is centred */
 if(tx_n==TX_N){
  float hp=name_height(f_name,&g);
  txt1(tx_w[0],f_name,g.cx+NAME_DX,g.ntop,hp,full||hp!=name_hp);name_hp=hp;
  txt1(tx_w[1],f_size,g.cx+SIZE_DX,g.ntop+17.0f*g.k,NAME_H*g.k,full);
  txt1(tx_w[2],f_pct,g.cr,g.ptop,MSG_H*g.k,full);
  txt1(tx_w[3],f_msg2,g.cr,g.m2top,MSG_H*g.k,full);
  txt1(tx_w[4],f_hint,g.cr,g.ptop+MSG_H*g.k+3.0f*g.k,HINT_H*g.k,full);   /* under the percentage, inside the panel (ptop + 18 of 140 px) */
 }
}
static void txt_show(int on) {
 float a=on?1.0f:0.0f;
 if(ov_w){if(on)w_color(ov_w,TXT_R,TXT_G,TXT_B,1.0f);else w_color(ov_w,0.0f,0.0f,0.0f,0.0f);}
 for(int i=0;i<tx_n;i++){if(on)w_color(tx_w[i],TXT_R,TXT_G,TXT_B,a);else w_color(tx_w[i],0.0f,0.0f,0.0f,0.0f);}
}
/* The whole name is shown: it is only cut with "..." when even NAME_MIN would not fit across the panel. */
static void fit_name(char *out,unsigned cap,const char *in) {
 geo_t g;unsigned maxc,n=slen(in);
 geo(&g);
 maxc=(unsigned)(g.nw/(EST_CW*NAME_MIN*g.k));
 if(maxc<6)maxc=6;
 if(n<=maxc){strcpy_n(out,cap,in);return;}
 {unsigned i;for(i=0;i<maxc-3&&i+1<cap;i++)out[i]=in[i];out[i]=0;cat(out,cap,"...");}
}
/* The six lines of the text into what each widget shows, and whether the disc is a DVD. */
static void split_text(const char *t,char *name,unsigned ncap,char *size,char *msg,char *msg2,char *pct,int *dvd,char *hint) {
 char l[7][96];unsigned n=0,k=0;
 memset(l,0,sizeof l);
 for(;*t&&n<7;t++){
  if(*t=='\n'){n++;k=0;}
  else if(k<95)l[n][k++]=*t;
 }
 fit_name(name,ncap,l[0]);
 strcpy_n(size,24,l[1]);
 strcpy_n(msg,96,l[2]);
 strcpy_n(msg2,96,l[3]);
 strcpy_n(pct,8,l[4]);
 *dvd=(l[5][0]=='d');
 strcpy_n(hint,96,l[6]);
}

/* Plane i: how far it is inset from the box sides, where its top is, how tall it is. */
static void box_geom(int i,int r,int H,float *inset,float *top,float *hgt) {
 float rf=(float)r,rh=rf/4.0f;
 if(bx_n==1){*inset=0.0f;*top=0.0f;*hgt=(float)H;return;}
 if(i<4){*inset=rf*(float)bx_ins[i]/100.0f;*top=rh*(float)i;*hgt=rh;}
 else if(i==4){*inset=0.0f;*top=rf;*hgt=(float)H-2.0f*rf;}
 else{int j=i-5;*inset=rf*(float)bx_ins[3-j]/100.0f;*top=(float)H-rf+rh*(float)j;*hgt=rh;}
}
static void box_drop(void) {bx_n=0;bx_fade=0;bd_n=0;bar_n=0;ln_n=0;dsc_n=0;dsc_ok[0]=dsc_ok[1]=0;dsc_tint[0]=dsc_tint[1]=0;tx_n=0;}   /* forget the planes (they stay allocated) */
static void box_alpha(int on) {
 float a=on?(float)eff_a/100.0f:0.0f,ba=on?(float)cfg_ba/100.0f:0.0f;
 for(int i=0;i<bx_n;i++){if(bx_sys)w_color(bx_w[i],1.0f,1.0f,1.0f,a*bx_f[i]);else w_color(bx_w[i],PNL_R,PNL_G,PNL_B,a*bx_f[i]);}   /* the texture has its own colour */
 for(int i=0;i<ln_n;i++)w_color(ln_w[i],1.0f,1.0f,1.0f,on?LINE_A:0.0f);
 for(int i=0;i<bd_n;i++)w_color(bd_w[i],1.0f,1.0f,1.0f,ba);
 if(dsc_n){int pk=disc_pick();for(int i=0;i<2;i++)if(dsc_ok[i])w_color(dsc_w[i],dsc_tint[i]?DVD_TINT_R:1.0f,dsc_tint[i]?DVD_TINT_G:1.0f,dsc_tint[i]?DVD_TINT_B:1.0f,(on&&i==pk)?1.0f:0.0f);}
 if(bar_n==2){
  w_color(bar_w[0],k_trk[0],k_trk[1],k_trk[2],on?k_trk[3]:0.0f);
  w_color(bar_w[1],k_fil[0],k_fil[1],k_fil[2],(on&&ov_pct>0)?k_fil[3]:0.0f);
 }
}
/* Bar: track across the text block, fill as wide as the percentage (anchored right, so the
 * right edge of the fill is the left edge of the track plus its width). */
static void bar_apply(void) {
 geo_t g;float bw,bh,fw;int p=ov_pct;
 if(bar_n!=2)return;
 geo(&g);bw=g.rw;bh=bar_h;
 if(bw<8.0f)bw=8.0f;
 fw=p>0?bw*(float)(p>100?100:p)/100.0f:0.0f;
 w_size(bar_w[0],bw,bh);w_pos(bar_w[0],g.x-g.rm,g.y-g.bartop);
 if(fw>=1.0f){w_size(bar_w[1],fw,bh);w_pos(bar_w[1],g.x-g.rm-bw+fw,g.y-g.bartop);}
 w_color(bar_w[1],k_fil[0],k_fil[1],k_fil[2],(fw>=1.0f&&ov_shown)?k_fil[3]:0.0f);
}
/* Width of one strip of the fade, in whole px so that the strips meet exactly: cfg_fade / FADE_N, and the two fades together
 * leave at least a quarter of the panel in the middle. */
static float fade_f(int o) {                    /* opacity of the strip o strips from the edge (0 = the outermost; fn = full) */
 float t=((float)o+0.5f)/(float)fn;
 if(o>=fn)return 1.0f;
 return t*t*(3.0f-2.0f*t);
}
static int fade_strip(int W) {
 int f=cfg_fade/fn;
 while(f>1&&2*f*fn>W*3/4)f--;
 return f<1?1:f;
}
static void box_layout(void) {
 int x=cfg_x,y=cfg_y,W=EFFW,H=cfg_bh,r=eff_r;
 if(r>H/2-1)r=H/2-1;if(r<0)r=0;
 if(bx_fade){
  /* planes 0..fn-1: the right fade, from the edge in; fn: the middle; then the left fade, from the middle out */
  float fw=(float)fade_strip(W),F=fw*(float)fn;
  for(int i=0;i<bx_n;i++){
   if(i<fn){w_size(bx_w[i],fw,(float)H);w_pos(bx_w[i],(float)x-fw*(float)i,(float)y);}
   else if(i==fn){w_size(bx_w[i],(float)W-2.0f*F,(float)H);w_pos(bx_w[i],(float)x-F,(float)y);}
   else{int k=i-fn-1;w_size(bx_w[i],fw,(float)H);w_pos(bx_w[i],(float)x-(float)W+F-fw*(float)k,(float)y);}
  }
 }
 else for(int i=0;i<bx_n;i++){
  float inset,top,hgt;
  box_geom(i,r,H,&inset,&top,&hgt);
  w_size(bx_w[i],(float)W-2.0f*inset,hgt);
  w_pos(bx_w[i],(float)x-inset,(float)y-top);
 }
 bar_apply();
 if(dsc_n){geo_t g;geo(&g);for(int i=0;i<2;i++)if(dsc_ok[i]){w_size(dsc_w[i],g.d,g.d);w_pos(dsc_w[i],g.cl+g.d*0.5f,g.y-g.dtop);}}
 if(ln_n==2){                              /* just inside the top and the bottom edge, across the panel */
  w_size(ln_w[0],(float)W,LINE_H);w_pos(ln_w[0],(float)x,(float)y);
  w_size(ln_w[1],(float)W,LINE_H);w_pos(ln_w[1],(float)x,(float)y-(float)H+LINE_H);
 }
 if(bd_n==BD_N){
  /* Four bars just outside the box. They touch it and each other but never overlap, so the
   * translucent tint is not doubled anywhere: top and bottom span the width plus both sides. */
  float b=(float)cfg_bt,fx=(float)x,fy=(float)y,fW=(float)W,fH=(float)H;
  w_size(bd_w[0],fW+2.0f*b,b);w_pos(bd_w[0],fx+b,fy+b);   /* top */
  w_size(bd_w[1],fW+2.0f*b,b);w_pos(bd_w[1],fx+b,fy-fH);  /* bottom */
  w_size(bd_w[2],b,fH);w_pos(bd_w[2],fx+b,fy);            /* right */
  w_size(bd_w[3],b,fH);w_pos(bd_w[3],fx-fW,fy);           /* left */
 }
}
/* One plane, hidden (alpha 0), anchored right|top like the text. log: trace the first one. */
static u32 plane_new(u32 page,u32 tex,float r,float g,float b,int log) {
 u32 w=imp_sys_malloc(PLANE_SIZE);
 if(!w)return 0;
 memset((void*)(u64)w,0,PLANE_SIZE);
 imp_plane_ctor(w,page,0);
 if(log)logmsg("box: first plane constructed");
 w_color(w,r,g,b,0.0f);
 w_style(w,0x12,0x12);
 if(tex)w_texture(w,tex);
 if(log)logmsg("box: first plane set up");
 return w;
}
static void box_make(u32 page) {
 u32 tex=0,ltex=0,n;int sys=eq(box_tex,"system");
 box_drop();bx_seq_applied=box_seq;
 if(bx_dis||bx_off||cfg_bh<=0)return;
 eff_r=box_r;eff_a=box_a;bx_sys=0;
 if(!eq(box_tex,"none")){
  u32 plug=imp_view_find(box_plug);
  if(plug)imp_get_texture(&tex,plug,sys?SYS_TEX_BG:box_tex);
  logx("box: texture handle ",tex);
  if(!tex){
   if(!sys){logmsg("box: texture not found; box off until the .box file changes");bx_off=1;return;}
   logmsg("box: the system dialog texture was not found; classic panel");eff_r=DEF_BR;eff_a=DEF_BA;sys=0;   /* not an error: another firmware */
  }
  else if(sys){
   bx_sys=1;
   if(plug)imp_get_texture(&ltex,plug,SYS_TEX_LINE);
   logx("box: line texture handle ",ltex);
  }
 }
 if(bx_sys){bar_h=SYS_BAR_H;k_trk[0]=SYS_TRK_R;k_trk[1]=SYS_TRK_G;k_trk[2]=SYS_TRK_B;k_trk[3]=SYS_TRK_A;k_fil[0]=SYS_FIL_R;k_fil[1]=SYS_FIL_G;k_fil[2]=SYS_FIL_B;k_fil[3]=SYS_FIL_A;}
 else{bar_h=BAR_H;k_trk[0]=k_trk[1]=k_trk[2]=1.0f;k_trk[3]=TRK_A;k_fil[0]=FIL_R;k_fil[1]=FIL_G;k_fil[2]=FIL_B;k_fil[3]=FIL_A;}
 n=(eff_a<=0)?0:(cfg_fade>0&&cfg_bt<=0)?BX_ALL:(eff_r>0&&cfg_bt<=0)?BX_MAX:1;   /* no tint: none; faded edges: strips; a border needs a square box */
 bx_fade=(n==BX_ALL);fn=FADE_N;
 touch(F_BCRASH);logmsg("box: creating");
 for(u32 i=0;i<n;i++){
  u32 w=plane_new(page,tex,0.0f,0.0f,0.0f,!i);
  if(!w){logmsg("box: allocation failed");break;}
  bx_w[i]=w;bx_n=(int)i+1;
 }
 if(bx_fade&&bx_n<(int)n&&bx_n>=2*FADE_MIN+1){        /* not enough memory for all the strips: the ones there are make a fade with fewer, wider steps */
  fn=(bx_n-1)/2;bx_n=2*fn+1;n=(u32)bx_n;logx("box: fewer strips per side: ",(u32)fn);
 }
 for(int i=0;i<bx_n;i++){int o=(i<fn)?i:(i==fn)?fn:fn-1-(i-fn-1);bx_f[i]=bx_fade?fade_f(o):1.0f;}   /* distance from the edge, in strips: fn = the middle, full */
 if(bx_n!=(int)n){logmsg("box: incomplete; not used");box_alpha(0);box_drop();bx_off=1;sysLv2FsUnlink(F_BCRASH);return;}
 if(cfg_bt>0){
  for(int i=0;i<BD_N;i++){
   u32 w=plane_new(page,0,1.0f,1.0f,1.0f,0);
   if(!w){logmsg("box: allocation failed (border)");break;}
   bd_w[i]=w;bd_n=i+1;
  }
  if(bd_n!=BD_N){logmsg("box: border incomplete; border not used");bd_n=0;}
 }
 if(bx_sys&&ltex&&n){
  for(int i=0;i<2;i++){
   u32 w=plane_new(page,ltex,1.0f,1.0f,1.0f,0);
   if(!w){logmsg("box: allocation failed (line)");break;}
   ln_w[i]=w;ln_n=i+1;
  }
  if(ln_n!=2){logmsg("box: lines incomplete; lines not used");ln_n=0;}
 }
 for(int i=0;i<2;i++){
  u32 w=plane_new(page,0,1.0f,1.0f,1.0f,0);
  if(!w){logmsg("box: allocation failed (bar)");break;}
  bar_w[i]=w;bar_n=i+1;
 }
 if(bar_n!=2){logmsg("box: bar incomplete; bar not used");bar_n=0;}
 {u32 ex=imp_view_find(DISC_PLUG);                            /* the discs of the XMB, on the left: a CD and a DVD one, one plane each, only one shown */
  for(int i=0;i<2;i++){
   u32 dt=0;
   if(ex)imp_get_texture(&dt,ex,i?DISC_TEX_DVD:DISC_TEX_CD);
   logx(i?"box: DVD disc texture handle ":"box: CD disc texture handle ",dt);
   if(!dt&&i&&ex){                                           /* no gold DVD disc here: the plain silver one, tinted gold, so a DVD never shows the blue CD */
    imp_get_texture(&dt,ex,DISC_TEX_ICON);logx("box: DVD disc missing; silver disc handle ",dt);
    if(dt)dsc_tint[i]=1;
   }
   if(dt){u32 w=plane_new(page,dt,dsc_tint[i]?DVD_TINT_R:1.0f,dsc_tint[i]?DVD_TINT_G:1.0f,dsc_tint[i]?DVD_TINT_B:1.0f,0);if(w){dsc_w[i]=w;dsc_ok[i]=1;dsc_n=1;}else logmsg("box: allocation failed (disc)");}
  }
 }
 box_layout();
 logmsg(bx_sys?"box: created (system look)":bd_n?"box: created (with border)":"box: created");
 bx_t0=now_s();
}
static void apply_layout(void) {
 txt_layout(1);
 if(bx_n){box_layout();if(ov_shown)box_alpha(1);}
 lay_x=cfg_x;lay_y=cfg_y;lay_h=cfg_h;lay_w=cfg_w;lay_bh=cfg_bh;lay_r=box_r;lay_a=box_a;lay_bt=cfg_bt;lay_ba=cfg_ba;lay_dw=ov_dw;lay_fade=cfg_fade;
}
static void ov_forget(void) {              /* hide and abandon both widgets (they stay allocated) */
 txt_show(0);
 box_alpha(0);
 ov_w=0;ov_shown=0;ov_last[0]=0;box_drop();
}
static void ov_create(u32 page,const char *text) {
 u32 w;
 box_make(page);                            /* first: it has to be below the text */
 touch(F_CRASH);logmsg("creating widget");
 w=imp_sys_malloc(W_SIZE);
 if(!w){logmsg("widget allocation failed");sysLv2FsUnlink(F_CRASH);ov_dead=1;return;}
 memset((void*)(u64)w,0,W_SIZE);logmsg("widget allocated");
 imp_text_ctor(w,page,0);logmsg("widget constructed");
#ifdef OVERLAY_HOOK
 ov_w=w;ov_page=page;ov_chk=ov_setname(w);
 if(ov_chk){if(imp_findchild(page,OVNAME,0)==w)logmsg("attach check on");else{ov_chk=0;logmsg("attach check not usable (FindChild != widget)");}}
#endif
 w_color(w,0.0f,0.0f,0.0f,0.0f);logmsg("widget colour set");
 w_style(w,0x13,0x70);logmsg("widget created");
 if(!ws_ready&&!ws_detect(w)){logmsg("wstring layout not recognised; overlay stopped (see words above)");sysLv2FsUnlink(F_CRASH);ov_dead=1;ov_w=0;return;}
 {int dv;split_text(text,f_name,sizeof f_name,f_size,f_msg,f_msg2,f_pct,&dv,f_hint);disc_dvd=dv;logx(dv?"disc shown: DVD, picture ":"disc shown: CD, picture ",(u32)disc_pick()+1u);}
 name_hp=0;
 w_text(w,f_msg);logmsg("first SetText returned");
 ov_w=w;ov_page=page;ov_shown=0;
 tx_n=0;                                    /* name, size, percentage and the second line of the message: four more texts like the first */
 for(int i=0;i<TX_N;i++){
  u32 e=imp_sys_malloc(W_SIZE);
  if(!e){logmsg("widget allocation failed (extra text)");break;}
  memset((void*)(u64)e,0,W_SIZE);
  imp_text_ctor(e,page,0);
  w_color(e,0.0f,0.0f,0.0f,0.0f);w_style(e,0x13,0x70);
  w_text(e,i==0?f_name:i==1?f_size:i==2?f_pct:i==3?f_msg2:f_hint);
  tx_w[i]=e;tx_n=i+1;
 }
 if(tx_n!=TX_N){logmsg("extra texts incomplete; not used");tx_n=0;}
 apply_layout();logmsg("layout applied");
 memcpy(ov_last,text,slen(text)+1);
 ov_t0=now_s();
}
static u64 ov_heal_t,ov_text_t,ov_create_t;
static u32 ov_text_n,ov_heal_log;
/* The XMB may reset the widget behind our back (a fade, a page change). Put the colour back
 * once per second, and write down what was found the first few times: if the display ever
 * vanishes again the log says whether the XMB changed it. */
static void heal(void) {
 u32 a=rd32(ov_w+W_COLOR+12);
 if(a!=0x3F800000u&&ov_heal_log<8){ov_heal_log++;logx("heal: text alpha was ",a);}
 txt_show(1);
 box_alpha(1);
}
/* The panel has a fixed size now (the layout is the install screen's); it no longer grows with the text. */
static int need_w(const char *t) {(void)t;return 0;}
/* text: what to show; vis: 0 = nothing to show */
static void overlay_frame(const char *text,int vis) {
 u32 sys,page;u64 now;
 if(ov_dead||(!ov_w&&!vis))return;
 now=now_s();
 sys=imp_view_find("system_plugin");
 page=sys?imp_view_findwidget(sys,"page_notification"):0;
 if(!page){if(ov_w)logmsg("page_notification not found; widget dropped");ov_w=0;ov_page=0;ov_shown=0;ov_last[0]=0;box_drop();return;}
 if(ov_w&&!ov_attached(page)){logmsg("widget gone (page changed); will recreate");ov_w=0;ov_shown=0;ov_last[0]=0;box_drop();}
 if(ov_w&&bx_seq_applied!=box_seq){logmsg("box settings changed; rebuilding");ov_forget();bx_off=0;}
 if(!vis){if(ov_w&&ov_shown){txt_show(0);box_alpha(0);ov_shown=0;}ov_dw=0;return;}
 {int nw=need_w(text);if(nw>ov_dw)ov_dw=nw;}   /* it only grows while shown: no flicker as the digits change */
 if(!ov_w){
  if(ov_creates>=OV_MAX_CREATES){logmsg("too many re-creations; overlay stopped");ov_dead=1;return;}
  if(ov_create_t&&now<ov_create_t+OV_CREATE_GAP_S)return;
  ov_create_t=now;ov_creates++;ov_create(page,text);
  if(!ov_w)return;
  ov_text_t=now;ov_text_n=1;ov_heal_t=now;
 }
 if(!ov_shown){box_alpha(1);txt_show(1);ov_shown=1;ov_heal_t=now;}
 else if(now>=ov_heal_t+HEAL_S){ov_heal_t=now;heal();}
 if(lay_x!=cfg_x||lay_y!=cfg_y||lay_h!=cfg_h||lay_w!=cfg_w||lay_bh!=cfg_bh||lay_r!=box_r||lay_a!=box_a||lay_bt!=cfg_bt||lay_ba!=cfg_ba||lay_dw!=ov_dw||lay_fade!=cfg_fade)apply_layout();
 if(!eq(text,ov_last)&&now>=ov_text_t+(u64)cfg_rate){
  {char nn[96],ss[24],mm[96],m2[96],pp[8],hh[96];int dv;
   split_text(text,nn,sizeof nn,ss,mm,m2,pp,&dv,hh);
   if(dv!=disc_dvd){disc_dvd=dv;box_alpha(1);logx(dv?"disc shown: DVD, picture ":"disc shown: CD, picture ",(u32)disc_pick()+1u);}                                  /* the other kind of disc: show the other picture */
   if(!eq(mm,f_msg)){strcpy_n(f_msg,sizeof f_msg,mm);w_text(ov_w,f_msg);}      /* only what changed is set again */
   if(tx_n==TX_N){
    if(!eq(m2,f_msg2)){strcpy_n(f_msg2,sizeof f_msg2,m2);w_text(tx_w[3],f_msg2);}
    if(!eq(nn,f_name)){strcpy_n(f_name,sizeof f_name,nn);w_text(tx_w[0],f_name);}
    if(!eq(ss,f_size)){strcpy_n(f_size,sizeof f_size,ss);w_text(tx_w[1],f_size);}
    if(!eq(pp,f_pct)){strcpy_n(f_pct,sizeof f_pct,pp);w_text(tx_w[2],f_pct);}
    if(!eq(hh,f_hint)){strcpy_n(f_hint,sizeof f_hint,hh);w_text(tx_w[4],f_hint);}
   }
  }
  memcpy(ov_last,text,slen(text)+1);ov_text_t=now;
  txt_layout(0);bar_apply();
  if(++ov_text_n%25==0){char m[48]="text updates: ",h[24];dec(h,ov_text_n);cat(m,sizeof m,h);logmsg(m);}
 }
 if(bx_t0&&now>=bx_t0+4){sysLv2FsUnlink(F_BCRASH);logmsg("box ok; box crash marker cleared");bx_t0=0;}
 if(ov_t0&&now>=ov_t0+4){sysLv2FsUnlink(F_CRASH);logmsg("drawing ok; crash marker cleared");ov_t0=0;}
}

#ifdef OVERLAY_HOOK
/* ---- detour on paf's pafFrameworkBegin (same idea as VshFpsCounter) ---- */
static volatile int hk_on,hk_run,hk_pend;
static volatile u32 hk_frames;
static u32 hk_func,hk_toc,hk_tramp_addr,hk_len,hk_saved[6],hk_patch[6];
opd32 hook_opd32;                      /* read by hook_stub_code */
static char g_text[2][200];
static volatile int g_cur,g_vis;
static volatile u32 g_seq;             /* bumped by publish() when what to draw changed */
#define SYNC() __asm__ __volatile__("sync":::"memory")

/* Writes into this process's code (the VSH text is read-only to itself). Two ways, the first that works:
 *  - sys_dbg_write_process_memory (905): only where the firmware implements it (DEX, some CFW). A retail/CEX
 *    firmware answers ENOSYS (0x80010003): that is what a console log showed for every write.
 *  - PS3MAPI of Cobra, syscall 8: key 0x7777, opcode 0x0032 (SET_PROC_MEM), (pid, address, buffer, size).
 * The callers read the code back after writing, so a way that "succeeds" without changing anything is caught. */
#define PS3MAPI_KEY 0x7777
#define PS3MAPI_SET_PROC_MEM 0x0032
#define ENOSYS_RC ((int)0x80010003)
static int dbg_write(u32 dst,const void *src,u32 n) {
 u64 pid=0;int rc;
 {lv2syscall0(1);pid=p1;}
 {lv2syscall4(905,pid,(u64)dst,(u64)n,(u64)src);rc=(int)(s32)p1;}
 if(rc==ENOSYS_RC){
  {lv2syscall6(8,PS3MAPI_KEY,PS3MAPI_SET_PROC_MEM,pid,(u64)dst,(u64)src,(u64)n);rc=(int)(s32)p1;}
  if(rc)logx("dbg_write: PS3MAPI rc=",(u32)rc);
 }
 return rc;
}
static void icflush(u32 a,u32 n) {
 u32 e=a+n;
 for(a&=~127u;a<e;a+=128)__asm__ __volatile__("dcbst 0,%0\n\tsync\n\ticbi 0,%0\n\tsync\n\tisync"::"r"((u64)a):"memory");
}
static int words_equal(u32 addr,const u32 *w,unsigned n) {
 for(unsigned i=0;i<n;i++)if(rd32(addr+i*4)!=w[i])return 0;
 return 1;
}
static void publish(const char *t,int vis) {
 if(!vis){if(g_vis){g_vis=0;g_seq++;}return;}
 if(!eq(t,g_text[g_cur])){int n=g_cur^1;memcpy(g_text[n],t,slen(t)+1);SYNC();g_cur=n;SYNC();g_seq++;}
 if(!g_vis){g_vis=1;g_seq++;}
}
static void hook_main(u32 fw,float ft) {
 vopd o;
 o.func=hk_tramp_addr;o.rtoc=hk_toc;o.env=0;
 DT_FENCE(&o);
 ((void(*)(u32,float))&o)(fw,ft);      /* the original pafFrameworkBegin, through the trampoline */
 hk_frames++;
 /* Not every frame: only when something was published (a text, a setting) and, while the
  * widget is shown, about once per second for the upkeep in overlay_frame(). */
 {static u32 seen;static u32 last;u32 sq=g_seq;
  if(sq!=seen||(g_vis&&hk_frames-last>=60)||!hk_run){
   int c=g_cur;seen=sq;last=hk_frames;overlay_frame(g_text[c],g_vis&&hk_run);
  }}
}
static int hook_install(void) {
 u32 opd=slot_imp_framework_begin,orig[6],tw[64],stub=(u32)(u64)hook_stub_code,tramp=(u32)(u64)hook_tramp,i,k;
 int n,rc;
 {opd64 *o=(opd64*)hook_main;hook_opd32.func=(u32)(u64)o->func;hook_opd32.rtoc=(u32)(u64)o->rtoc;}
 if(!opd){logmsg("hook: pafFrameworkBegin import not resolved");return -1;}
 hk_func=rd32(opd);hk_toc=rd32(opd+4);
 logx("hook: descriptor ",opd);logx("hook: function   ",hk_func);logx("hook: paf TOC    ",hk_toc);
 if(!hk_func||(hk_func&3)||!hk_toc){logmsg("hook: bad descriptor");return -1;}
 hk_len=dt_far_len(stub,0);k=hk_len/4;
 for(i=0;i<k;i++){orig[i]=rd32(hk_func+i*4);logx("hook: insn ",orig[i]);}
 n=dt_build_tramp(tw,64,orig,hk_func,hk_len);
 if(n<=0){logx("hook: unsupported prologue, code ",(u32)n);return -1;}
 rc=dbg_write(tramp,tw,(u32)n*4);
 if(rc){logx("hook: trampoline write failed rc=",(u32)rc);return -1;}
 icflush(tramp,(u32)n*4);
 if(!words_equal(tramp,tw,(unsigned)n)){logmsg("hook: trampoline read-back differs");return -1;}
 logmsg("hook: trampoline written");
 hk_tramp_addr=tramp;
 for(i=0;i<k;i++)hk_saved[i]=orig[i];
 dt_far(hk_patch,stub,0,0,DT_BO_ALWAYS,0);
 SYNC();
 touch(F_HCRASH);hk_pend=1;
 rc=dbg_write(hk_func,hk_patch,hk_len);
 icflush(hk_func,hk_len);
 if(rc||!words_equal(hk_func,hk_patch,k)){logx("hook: patch failed rc=",(u32)rc);sysLv2FsUnlink(F_HCRASH);hk_pend=0;return -1;}
 hk_frames=0;hk_on=1;hk_run=1;
 logmsg("hook: installed");
 return 0;
}
static void hook_remove(void) {
 if(!hk_on)return;
 hk_on=0;
 if(!words_equal(hk_func,hk_patch,hk_len/4)){logmsg("hook: code changed by someone else; not restoring");return;}
 dbg_write(hk_func,hk_saved,hk_len);icflush(hk_func,hk_len);
 logmsg("hook: removed");
}

/* ---- detour on the XMB's "Remove Disc" ----
 * The item "Remove Disc" ("msg_disc_eject") of explore_plugin has a handler that calls paf export 0x55f2c2a6 (the
 * code at explore_plugin 0x9fdc0 and 0x9fd94 sets a flag and calls it; the same call is made from five more places).
 * That function is native code of the VSH (0x446ba8 in the firmware this was read from): it opens the optical drive
 * (device 0x101000000000006, syscall 600), asks it for its media status (ATAPI GET EVENT STATUS NOTIFICATION, 0x4a),
 * sends START STOP UNIT with LoEj=1 (0x1b, byte 4 = 2: eject) through syscall 616 and closes the drive (601). It
 * knows nothing of an image mounted by webMAN's disc mode, so it leaves the mounted image in place.
 * Here that function is detoured (the same method as pafFrameworkBegin above). While the copy plugin has an image
 * mounted (F_MOUNTED, rewritten by it every 2 s) the hook creates F_EJECT and returns 0 without calling the original:
 * the copy plugin then does the same eject command, waits for the disc to go and unmounts the image (eject_request()
 * in src/plugin.c). Without a fresh F_MOUNTED the original runs, unchanged: "Remove Disc" of a real disc is the
 * XMB's own. The function takes no arguments and returns an int, so the stub of hook_stub_eject.S has nothing to keep. */
static volatile int eh_on,eh_dis;
static u32 eh_func,eh_toc,eh_tramp,eh_len,eh_saved[6],eh_patch[6];
opd32 hook_opd32_eject;                /* read by hook_stub_eject_code */
static int image_mounted(void) {
 sysFSStat st;u64 now=now_s();
 if(sysLv2FsStat(F_MOUNTED,&st))return 0;
 return now<=(u64)st.st_mtime+MOUNT_FRESH_S;
}
static int eject_main(void) {
 int rc=0;
 touch(F_ECRASH);                                  /* stays if this call never comes back: the hook is off at the next start */
 if(image_mounted()){
  touch(F_EJECT);
  logmsg("eject: Remove Disc with an image mounted; the copy plugin takes the disc out and unmounts the image");
 }else{
  vopd o;
  o.func=eh_tramp;o.rtoc=eh_toc;o.env=0;
  DT_FENCE(&o);
  rc=((int(*)(void))&o)();                         /* the XMB's own Remove Disc, through the trampoline */
 }
 sysLv2FsUnlink(F_ECRASH);
 return rc;
}
/* The function must be the one that opens the optical drive: "lis r3,0x101" (the high half of device 0x101000000000006)
 * has to be among its first 64 instructions. A firmware where the NID is something else is left alone. */
static int eject_target_ok(u32 func) {
 for(unsigned i=0;i<64;i++)if(rd32(func+i*4)==0x3C600101u)return 1;
 return 0;
}
static int eject_hook_install(void) {
 u32 opd=slot_imp_eject,orig[6],tw[64],stub=(u32)(u64)hook_stub_eject_code,tramp=(u32)(u64)hook_tramp_eject,i,k;
 int n,rc;
 {opd64 *o=(opd64*)eject_main;hook_opd32_eject.func=(u32)(u64)o->func;hook_opd32_eject.rtoc=(u32)(u64)o->rtoc;}
 if(!opd){logmsg("eject hook: the Remove Disc import is not resolved");return -1;}
 eh_func=rd32(opd);eh_toc=rd32(opd+4);
 logx("eject hook: descriptor ",opd);logx("eject hook: function   ",eh_func);logx("eject hook: VSH TOC    ",eh_toc);
 if(!eh_func||(eh_func&3)||!eh_toc){logmsg("eject hook: bad descriptor");return -1;}
 if(!eject_target_ok(eh_func)){logmsg("eject hook: that function does not open the optical drive; not touching it");return -1;}
 eh_len=dt_far_len(stub,0);k=eh_len/4;
 for(i=0;i<k;i++){orig[i]=rd32(eh_func+i*4);logx("eject hook: insn ",orig[i]);}
 n=dt_build_tramp(tw,64,orig,eh_func,eh_len);
 if(n<=0){logx("eject hook: unsupported prologue, code ",(u32)n);return -1;}
 rc=dbg_write(tramp,tw,(u32)n*4);
 if(rc){logx("eject hook: trampoline write failed rc=",(u32)rc);return -1;}
 icflush(tramp,(u32)n*4);
 if(!words_equal(tramp,tw,(unsigned)n)){logmsg("eject hook: trampoline read-back differs");return -1;}
 eh_tramp=tramp;
 for(i=0;i<k;i++)eh_saved[i]=orig[i];
 dt_far(eh_patch,stub,0,0,DT_BO_ALWAYS,0);
 SYNC();
 touch(F_ECRASH);
 rc=dbg_write(eh_func,eh_patch,eh_len);
 icflush(eh_func,eh_len);
 if(rc||!words_equal(eh_func,eh_patch,k)){logx("eject hook: patch failed rc=",(u32)rc);sysLv2FsUnlink(F_ECRASH);return -1;}
 sysLv2FsUnlink(F_ECRASH);                         /* nothing runs this code until someone chooses Remove Disc */
 eh_on=1;
 logmsg("eject hook: installed");
 return 0;
}
static void eject_hook_remove(void) {
 if(!eh_on)return;
 eh_on=0;
 if(!words_equal(eh_func,eh_patch,eh_len/4)){logmsg("eject hook: code changed by someone else; not restoring");return;}
 dbg_write(eh_func,eh_saved,eh_len);icflush(eh_func,eh_len);
 logmsg("eject hook: removed");
}

/* ---- detour on the plugin lookup by name (blocks opening a game while a copy runs) ----
 * Opening the PS2 disc in the XMB while the copy plugin reads the disc freezes the console on a black screen. The
 * XMB looks the plugins up by name when an icon is opened (paf export 0xf21655f3, the same function as imp_view_find:
 * name in r3, returns the plugin or 0; native VSH code resolved through the import slot, so no address is fixed). It is
 * detoured (same method as the hooks above). While a copy runs, a lookup of "game_plugin" or "game_ext_plugin" returns 0,
 * as if the plugin were not there; every other lookup, and every lookup without a copy, goes through the trampoline.
 *
 * The hook runs in the thread that draws the XMB, while the copy plugin is writing to the disk at full speed, so it
 * does NOT touch the file system at all (a version that did, a few files per lookup and about ten lookups per click,
 * crashed the console after three or four clicks): it only reads variables that the worker thread keeps up to date
 * (xh_copy: a copy is running; xh_log: log the names; the pass list) and leaves what it saw in a small ring that the
 * worker writes to the log (xh_service(), every 250 ms). */
#define XH_MAXN 24
#define XH_FR 6
#define XH_RING 32
static volatile int xh_on,xh_dis,xh_copy,xh_log;
static u32 xh_func,xh_toc,xh_tramp,xh_len,xh_saved[6],xh_patch[6];
opd32 hook_opd32_exec;                 /* read by hook_stub_exec_code */
/* Lookups that must be answered truthfully even during a copy: one whose third to fifth return address has the low 16
 * bits in this list is let through (the modules load at another address at each start, the low 16 bits do not change).
 * /dev_hdd0/tmp/ps2dc_overlay.execpass (hex words, e.g. "2528 3b14", at most 8) sets the list; empty by default. */
#define F_XPASS PS2DC_DATA "/overlay.execpass"
#define F_XON PS2DC_DATA "/overlay.execblock"   /* the game start block is only installed while this file exists */
static u32 xh_pass[8];static volatile unsigned xh_npass;
typedef struct {char name[XH_MAXN];u32 bt[XH_FR];int act;} xh_rec;       /* act: 0 let through, 1 answered none, 2 only seen */
static xh_rec xh_ring[XH_RING];static volatile unsigned xh_head,xh_tail,xh_blocked,xh_lost;
static xh_rec xh_seen[24];static unsigned xh_nseen;static u64 xh_lastblk;static unsigned xh_burst;
static u32 xh_bt[XH_FR];
/* The chain of callers: the stub saved the caller's LR in the caller's frame (16(r1) of the stack pointer it was
 * entered with); each frame links to the one before (back chain at 0(sp)). Stops at anything that is not a stack
 * address going up. No memory is read outside the stack. */
static void xh_caller(void) {
 u64 *fp=(u64*)__builtin_frame_address(0);
 u64 stub_sp=fp?fp[0]:0,e=stub_sp?*(u64*)stub_sp:0,prev=stub_sp;
 unsigned i;
 for(i=0;i<XH_FR;i++)xh_bt[i]=0;
 for(i=0;i<XH_FR&&e>prev&&e-prev<0x10000&&!(e&15);i++){
  xh_bt[i]=(u32)*(u64*)(e+16);
  prev=e;e=*(u64*)e;
 }
}
static int xh_passes(void) {
 unsigned i,j,n=xh_npass;
 for(i=2;i<=4;i++)for(j=0;j<n;j++)if((xh_bt[i]&0xffff)==xh_pass[j])return 1;
 return 0;
}
/* Remembers what happened for the log (memory only): each distinct (name, chain) once per burst; a burst ends after
 * 2 s without a blocked lookup (one click, one menu). */
static void xh_record(const char *n,int act,u64 now) {
 unsigned k,j;
 if(act==1){
  if(!xh_lastblk||now>=xh_lastblk+2){xh_burst++;xh_nseen=0;}
  xh_lastblk=now;
 }
 for(k=0;k<xh_nseen;k++){
  if(!eq(xh_seen[k].name,n)||xh_seen[k].act!=act)continue;
  for(j=0;j<XH_FR&&xh_seen[k].bt[j]==xh_bt[j];j++);
  if(j==XH_FR)return;
 }
 if(xh_nseen<24){xh_rec *r=&xh_seen[xh_nseen++];strcpy_n(r->name,XH_MAXN,n);for(j=0;j<XH_FR;j++)r->bt[j]=xh_bt[j];r->act=act;}
 {unsigned h=xh_head;
  if(h-xh_tail>=XH_RING){xh_lost++;return;}
  {xh_rec *r=&xh_ring[h%XH_RING];strcpy_n(r->name,XH_MAXN,n);for(j=0;j<XH_FR;j++)r->bt[j]=xh_bt[j];r->act=act;}
  xh_head=h+1;}
}
static u32 exec_main(u32 name) {
 u32 rc;char n[XH_MAXN];unsigned i;
 for(i=0;i<sizeof n-1;i++){char ch=name?(char)*(volatile unsigned char*)(u64)(name+i):0;if(!ch)break;n[i]=(ch>=32&&ch<127)?ch:'?';}
 n[i]=0;
 if(eq(n,"game_plugin")||eq(n,"game_ext_plugin")){
  if(xh_copy){
   xh_caller();
   if(xh_passes())xh_record(n,0,now_s());
   else{xh_blocked++;xh_record(n,1,now_s());return 0;}
  }else if(xh_log){xh_caller();xh_record(n,2,now_s());}
 }
 {vopd o;
  o.func=xh_tramp;o.rtoc=xh_toc;o.env=0;
  DT_FENCE(&o);
  rc=((u32(*)(u32))&o)(name);}
 return rc;
}
/* Worker thread, every 250 ms: the state the hook reads, and the log lines of what it saw. */
static u64 xh_st;static unsigned xh_logged_blocked;
static void xh_load_pass(void) {
 char b[96];s32 fd;u64 got=0;unsigned i=0,n=0;
 if(sysLv2FsOpen(F_XPASS,SYS_O_RDONLY,&fd,0,0,0)){xh_npass=0;return;}
 memset(b,0,sizeof b);sysLv2FsRead(fd,b,sizeof b-1,&got);sysLv2FsClose(fd);
 {u32 tmp[8];
  for(;n<8&&b[i];){
   u32 v=0;int any=0;
   while(b[i]&&!((b[i]>='0'&&b[i]<='9')||(b[i]>='a'&&b[i]<='f')||(b[i]>='A'&&b[i]<='F')))i++;
   while((b[i]>='0'&&b[i]<='9')||(b[i]>='a'&&b[i]<='f')||(b[i]>='A'&&b[i]<='F')){v=v*16+(u32)(b[i]<='9'?b[i]-'0':(b[i]|32)-'a'+10);i++;any=1;}
   if(any)tmp[n++]=v&0xffff;
  }
  xh_npass=0;for(i=0;i<n;i++)xh_pass[i]=tmp[i];xh_npass=n;}
}
static void xh_service(void) {
 u64 t=now_s();
 if(!xh_on)return;
 xh_copy=(ps_kind==K_ACTIVE);
 if(t!=xh_st){xh_st=t;xh_log=exists(F_XLOG);xh_load_pass();}
 while(xh_tail!=xh_head){
  xh_rec r=xh_ring[xh_tail%XH_RING];unsigned j;char m[170]="exec: ",h[9];
  xh_tail++;
  cat(m,sizeof m,r.act==1?"answered none to ":r.act==0?"let through ":"saw ");cat(m,sizeof m,r.name);cat(m,sizeof m," from");
  for(j=0;j<XH_FR&&r.bt[j];j++){hex(h,r.bt[j],8);cat(m,sizeof m," ");cat(m,sizeof m,h);}
  logmsg(m);
 }
 if(xh_blocked!=xh_logged_blocked&&!(xh_blocked&(xh_blocked-1))){char m[64]="exec: blocked lookups so far ",d[24];dec(d,xh_blocked);cat(m,sizeof m,d);logmsg(m);}
 xh_logged_blocked=xh_blocked;
 if(xh_lost){char m[48]="exec: lost log records: ",d[24];dec(d,xh_lost);cat(m,sizeof m,d);logmsg(m);xh_lost=0;}
}
static int exec_hook_install(void) {
 u32 opd=slot_imp_view_find,orig[6],tw[64],stub=(u32)(u64)hook_stub_exec_code,tramp=(u32)(u64)hook_tramp_exec,i,k;
 int n,rc;
 {opd64 *o=(opd64*)exec_main;hook_opd32_exec.func=(u32)(u64)o->func;hook_opd32_exec.rtoc=(u32)(u64)o->rtoc;}
 if(!opd){logmsg("exec hook: the plugin lookup import is not resolved");return -1;}
 xh_func=rd32(opd);xh_toc=rd32(opd+4);
 logx("exec hook: function ",xh_func);
 if(!xh_func||(xh_func&3)||!xh_toc){logmsg("exec hook: bad descriptor");return -1;}
 xh_len=dt_far_len(stub,0);k=xh_len/4;
 if(k>6){logmsg("exec hook: jump too long");return -1;}
 for(i=0;i<k;i++)orig[i]=rd32(xh_func+i*4);
 n=dt_build_tramp(tw,64,orig,xh_func,xh_len);
 if(n<=0){logx("exec hook: unsupported prologue, code ",(u32)n);return -1;}
 rc=dbg_write(tramp,tw,(u32)n*4);
 if(rc){logx("exec hook: trampoline write failed rc=",(u32)rc);return -1;}
 icflush(tramp,(u32)n*4);
 if(!words_equal(tramp,tw,(unsigned)n)){logmsg("exec hook: trampoline read-back differs");return -1;}
 xh_tramp=tramp;
 for(i=0;i<k;i++)xh_saved[i]=orig[i];
 dt_far(xh_patch,stub,0,0,DT_BO_ALWAYS,0);
 SYNC();
 rc=dbg_write(xh_func,xh_patch,xh_len);
 icflush(xh_func,xh_len);
 if(rc||!words_equal(xh_func,xh_patch,k)){logx("exec hook: patch failed rc=",(u32)rc);return -1;}
 xh_copy=0;xh_log=0;xh_on=1;
 logmsg("exec hook: installed");
 return 0;
}
static void exec_hook_remove(void) {
 if(!xh_on)return;
 xh_on=0;xh_copy=0;
 if(!words_equal(xh_func,xh_patch,xh_len/4)){logmsg("exec hook: code changed by someone else; not restoring");return;}
 dbg_write(xh_func,xh_saved,xh_len);icflush(xh_func,xh_len);
 logmsg("exec hook: removed");
}
#endif

#if OVERLAY_SOUNDS
/* ---- own sounds: WAV files played through cellAudio (experimental) ----
 * The VSH has no library called "cellAudio" in its table of exports: it exports the SDK
 * functions it links statically (cellAudio, cellGcm...) under the library name "sdk" (webMAN
 * reads cellGcm from there too). So the six cellAudio functions are looked up by NID, first in
 * "sdk", then in a library called "cellAudio", then in any library, at run time and not through
 * imports: if one is not there the plugin still loads and the overlay falls back to an XMB
 * sound. The VSH already initialised audio for its own sounds, so Init is only called if opening
 * the port fails. The port is open for the length of one sound and the blocks (256 frames of
 * stereo float) are written a few blocks ahead of the block the hardware is reading. */
#ifndef VSH_TABLE_PTR
#define VSH_TABLE_PTR 0x1008C        /* where the VSH keeps the pointer to its export table */
#endif
#define AU_BLOCKS 8
#define AU_LEAD 5                    /* blocks kept queued ahead of the reader (about 27 ms) */
#define AU_MAX_FILE (2u*1024u*1024u)
enum {AU_INIT,AU_OPEN,AU_CFG,AU_START,AU_STOP,AU_CLOSE,AU_N};
static const u32 au_nid[AU_N]={0x0b168f92,0xcd7bc431,0x74a66af0,0x89be28f2,0x5b1e2c73,0x4129fe2d};
static const char *const au_name[AU_N]={"Init","PortOpen","GetPortConfig","PortStart","PortStop","PortClose"};
static u32 au_fn[AU_N];              /* descriptors of the cellAudio functions */
static int au_state;                 /* 0 not tried yet, 1 ready, -1 not available */
typedef struct {u64 nch,nblk,attr;float level;} au_par_t;          /* CellAudioPortParam */
typedef struct {u32 ri,status;u64 nch,nblk;u32 size,data;} au_cfg_t;  /* CellAudioPortConfig */
static au_par_t au_par;
static au_cfg_t au_cfg;
static u32 au_port;
static int au_init_done;
typedef struct {s32 fd;u32 hdr;char path[64];wav_info w;} au_snd;
static au_snd au_s[3];               /* start, done, fail: the WAV being played (file open, header read) */

#ifndef HOST_TEST
/* Calls a 32-bit {function, TOC} descriptor with up to four integer arguments. */
static s64 au_call(u32 opd,u64 a,u64 b,u64 c,u64 d) {
 vopd o;o.func=rd32(opd);o.rtoc=rd32(opd+4);o.env=0;
 DT_FENCE(&o);
 return ((s64(*)(u64,u64,u64,u64))&o)(a,b,c,d);
}
#else
s64 au_call(u32,u64,u64,u64,u64);
#endif
static s32 au_do(int i,u64 a,u64 b,u64 c,u64 d) {return (s32)au_call(au_fn[i],a,b,c,d);}
#define AU_CALL(i,a,b,c,d) au_do(i,(u64)(a),(u64)(b),(u64)(c),(u64)(d))

static int str_at(u32 a,const char *s) {
 for(unsigned i=0;;i++){unsigned char c=*(volatile unsigned char*)(u64)(a+i);if(c!=(unsigned char)s[i])return 0;if(!c)return 1;}
}
/* Walks the VSH table of export stubs: the library name is at +0x10, the FNID table at +0x14, the
 * descriptor table at +0x18 and the number of exports (u16) at +6. Returns the descriptor
 * address of the export, or 0. lib == 0 looks in every library; libout (28 bytes) gets the name
 * of the library the function was found in. */
static u32 au_lookup(const char *lib,u32 nid,char *libout) {
 u32 table=rd32(VSH_TABLE_PTR),n=0;
 if(libout)libout[0]=0;
 if(table<0x10000||(table&3))return 0;
 table+=0x984;
 while(n++<512){
  u32 stru=rd32(table),name;
  if(!stru||(stru&3))break;
  name=rd32(stru+0x10);
  if(name&&(!lib||str_at(name,lib))){
   u32 fnids=rd32(stru+0x14),funcs=rd32(stru+0x18),cnt=*(volatile u16*)(u64)(stru+6);
   if(cnt>4096)cnt=4096;
   for(u32 i=0;i<cnt;i++)if(rd32(fnids+i*4)==nid){
    if(libout){unsigned k=0;while(k<27){unsigned char c=*(volatile unsigned char*)(u64)(name+k);if(c<0x20||c>0x7e)break;libout[k++]=(char)c;}libout[k]=0;}
    return rd32(funcs+i*4);
   }
  }
  table+=4;
 }
 return 0;
}
/* Everything the log needs when the functions are not where expected: the libraries and how many
 * exports each has, and where the audio NIDs we know of are (if anywhere). */
static void au_dump(void) {
 static const u32 known[]={0x0b168f92,0xca5ac370,0xcd7bc431,0x74a66af0,0x89be28f2,0x5b1e2c73,0x4129fe2d,0x56dfe179,0x4109d08c,0x04af134e,0xdab029aa,0x9e4b1db8};
 u32 table=rd32(VSH_TABLE_PTR),n=0;
 char m[96]="audio: libraries:";
 if(table<0x10000||(table&3)){logmsg("audio: export table pointer looks wrong");return;}
 for(unsigned i=0;i<sizeof known/sizeof known[0];i++){
  char l[28],t[48]="audio: NID ";char h[9];
  u32 f=au_lookup(0,known[i],l);
  if(!f)continue;
  hex(h,known[i],8);cat(t,sizeof t,h);cat(t,sizeof t," is in ");cat(t,sizeof t,l);logmsg(t);
 }
 table+=0x984;
 while(n++<200){
  u32 stru=rd32(table),name;
  if(!stru||(stru&3))break;
  name=rd32(stru+0x10);
  if(name){
   char l[28],c[12];unsigned k=0;
   while(k<24){unsigned char ch=*(volatile unsigned char*)(u64)(name+k);if(ch<0x20||ch>0x7e)break;l[k++]=(char)ch;}
   l[k]=0;
   dec(c,*(volatile u16*)(u64)(stru+6));
   if(slen(m)+k+slen(c)+4>=sizeof m){logmsg(m);strcpy_n(m,sizeof m,"audio: libraries:");}
   cat(m,sizeof m," ");cat(m,sizeof m,l);cat(m,sizeof m,"(");cat(m,sizeof m,c);cat(m,sizeof m,")");
  }
  table+=4;
 }
 logmsg(m);
}
/* ---- cellAudio from libaudio.sprx ----
 * The log of a real console showed that the VSH export table has no cellAudio function at all (20
 * libraries, none of the audio NIDs in any of them): the VSH does not link cellAudio. Games get it
 * from libaudio.sprx, a module of its own. So the next place to look is the list of modules loaded
 * in the VSH process (syscalls 494 sys_prx_get_module_list and 495 sys_prx_get_module_info, numbers
 * from PSL1GHT's lv2/syscalls.h): any module whose name or file name has "audio" in it is scanned
 * for the export entry of the library "cellAudio". That entry has the layout of the VSH table's
 * ones (name at +0x10, FNID table at +0x14, descriptor table at +0x18, count (u16) at +6), so the
 * descriptors can be found from the address of the PortOpen NID. Every address that is read is
 * first checked to lie inside a segment of that module, so a wrong guess cannot fault.
 * If no module has it, and only if ps2dc_overlay.loadaudio exists, the overlay loads libaudio.sprx
 * itself (syscall 480) and starts it. Off by default: on a console the cellAudioInit of that
 * module crashed the XMB (the VSH has too little memory, or no business running a second audio
 * subsystem), so it is an experiment that has to be asked for. */
#define F_LOADAUDIO PS2DC_DATA "/overlay.loadaudio"
#define LIBAUDIO_PATH "/dev_flash/sys/external/libaudio.sprx"
#define PM_MAX 256
#define PM_NSEG 16
typedef struct {u64 size;u32 max,count,idlist,levels;} pm_list_t;
typedef struct {u64 size;char name[30];char ver[2];u32 attr,start,stop,nall,filename,fnsize,segments,nsegs;} pm_info_t;
typedef struct {u64 base,filesz,memsz,index,type;} pm_seg_t;
static u32 pm_ids[PM_MAX],pm_lev[PM_MAX];
static char pm_fname[256];
static pm_seg_t pm_seg[PM_NSEG];
static pm_list_t pm_list;
static pm_info_t pm_info;

static int pm_get_info(u32 id);
static s32 pm_sys_list(u64 flags) {s32 rc;{lv2syscall2(494,flags,(u64)&pm_list);rc=(s32)p1;}return rc;}
/* sys_prx_get_module_info (495). The first attempt on a console, with the info structure passed
 * as it is, failed even for a valid id, so the other way is tried too: an option structure of
 * 0x10 bytes {size, pointer to the info}, the pointer in the first 32-bit word of its slot (0) or
 * in the second (1). Whichever works first is remembered; pm_irc keeps the codes for the log. */
typedef struct {u64 size;u32 w0,w1;} pm_iopt_t;
static pm_iopt_t pm_iopt;
static int pm_ivar=-1;
static s32 pm_irc[3];
static s32 pm_sys_info(u32 id) {
 int v=pm_ivar>=0?pm_ivar:0,last=pm_ivar>=0?pm_ivar:2;
 for(;v<=last;v++){
  s32 rc;u64 arg;
  if(v==2)arg=(u64)&pm_info;
  else{pm_iopt.size=0x10;pm_iopt.w0=v==0?(u32)(u64)&pm_info:0;pm_iopt.w1=v==1?(u32)(u64)&pm_info:0;arg=(u64)&pm_iopt;}
  {lv2syscall3(495,(u64)id,0,arg);rc=(s32)p1;}
  pm_irc[v]=rc;
  if(!rc){pm_ivar=v;return 0;}
 }
 return -1;
}
static s32 pm_sys_own(void) {s32 rc;{lv2syscall1(461,(u64)(void*)&pm_get_info);rc=(s32)p1;}return rc;}   /* id of our own module */
/* sys_prx_start_module (481), the first step of its protocol: with cmd 1 the kernel gives the module's
 * entry (a function descriptor); the caller runs it. */
typedef struct {u64 size,cmd,entry,res,entry2;} pm_start_t;
static pm_start_t pm_so;
static s32 pm_sys_start(u32 id) {s32 rc;{lv2syscall3(481,(u64)id,0,(u64)&pm_so);rc=(s32)p1;}return rc;}
static u32 pm_loaded_id;               /* the libaudio module this overlay loaded itself (0: none) */
static int pm_started;
/* Memory. The first load of libaudio.sprx on a console worked; a later one failed with 0x80010004
 * (ENOMEM): the VSH has very little free memory (its sys_malloc already refused 127 KB). So the
 * free memory is logged (sys_memory_get_user_memory_size, 352) and, when the plain load answers
 * ENOMEM, the module is loaded on a memory container of its own (324 create, 497 load on it, 325
 * destroy when that fails as well). */
typedef struct {u32 total,avail;} pm_meminfo_t;
static pm_meminfo_t pm_mi;
static u32 pm_cont;                    /* the container libaudio was loaded on (0: none) */
static void pm_mem_log(const char *what) {
 s32 rc;char t[96];
 memset(&pm_mi,0,sizeof pm_mi);
 {lv2syscall1(352,(u64)&pm_mi);rc=(s32)p1;}
 t[0]=0;cat(t,sizeof t,"audio: memory ");cat(t,sizeof t,what);cat(t,sizeof t,": free ");
 logx(t,rc?0:pm_mi.avail);
}
static s32 pm_sys_cont_create(u32 *cid,u32 size) {s32 rc;{lv2syscall2(324,(u64)cid,(u64)size);rc=(s32)p1;}return rc;}
static s32 pm_sys_cont_destroy(u32 cid) {s32 rc;{lv2syscall1(325,(u64)cid);rc=(s32)p1;}return rc;}
static s32 pm_sys_load_cont(const char *path,u32 cid) {s32 rc;{lv2syscall4(497,(u64)path,(u64)cid,0,0);rc=(s32)p1;}return rc;}
static s32 pm_sys_load(const char *path) {s32 rc;{lv2syscall3(480,(u64)path,0,0);rc=(s32)p1;}return rc;}

/* Reads the segments (and names) of module id into pm_info, pm_seg and pm_fname. */
static int pm_get_info(u32 id) {
 memset(&pm_info,0,sizeof pm_info);memset(pm_seg,0,sizeof pm_seg);memset(pm_fname,0,sizeof pm_fname);
 pm_info.size=sizeof pm_info;
 pm_info.filename=(u32)(u64)pm_fname;pm_info.fnsize=sizeof pm_fname;
 pm_info.segments=(u32)(u64)pm_seg;pm_info.nsegs=PM_NSEG;
 return pm_sys_info(id)?-1:0;
}
static int pm_in(u32 a,u32 len) {                     /* [a, a+len) inside a segment of the module? */
 for(int i=0;i<PM_NSEG;i++){u64 b=pm_seg[i].base,e=b+pm_seg[i].memsz;if(b&&b<0xd0000000ULL&&a>=b&&(u64)a+len<=e)return 1;}
 return 0;
}
static int str_pre(u32 a,const char *s) {             /* the string at a starts with s */
 for(unsigned i=0;s[i];i++)if(*(volatile unsigned char*)(u64)(a+i)!=(unsigned char)s[i])return 0;
 return 1;
}
static int has_udio(const char *s,unsigned max) {     /* "audio" or "Audio" somewhere in s */
 for(unsigned i=0;i+4<=max&&s[i];i++)if(s[i]=='u'&&s[i+1]=='d'&&s[i+2]=='i'&&s[i+3]=='o')return 1;
 return 0;
}
/* a0 is where a PortOpen NID was seen: is it in the FNID table of a "cellAudio" export entry? Then
 * the descriptors of all six functions are taken from that entry. */
static int pm_try(u32 a0) {
 for(int i=0;i<PM_NSEG;i++){
  u64 b=pm_seg[i].base,n=pm_seg[i].filesz;
  if(!b||b>=0xd0000000ULL||n<0x20||n>0x1000000)continue;
  for(u64 o=0x14;o+8<=n;o+=4){
   u32 p=(u32)(b+o),w=rd32(p),s=p-0x14,nm,cnt,fn,j,k,got=0;
   if(w>a0||a0-w>=4u*4096u||(w&3))continue;
   nm=rd32(p-4);fn=rd32(p+4);cnt=*(volatile u16*)(u64)(s+6);
   if(!cnt||cnt>4096||(a0-w)/4>=cnt)continue;
   if(!pm_in(nm,10)||!pm_in(w,cnt*4)||!pm_in(fn,cnt*4)||!str_pre(nm,"cellAudio"))continue;
   for(j=0;j<AU_N;j++){
    for(k=0;k<cnt;k++)if(rd32(w+k*4)==au_nid[j]){
     u32 opd=rd32(fn+k*4);
     if(pm_in(opd,8)){au_fn[j]=opd;if(j!=AU_INIT&&j!=AU_STOP)got++;}
     break;
    }
   }
   if(got==AU_N-2)return 1;
  }
 }
 return 0;
}
static int pm_scan(void) {                            /* the module in pm_seg: is cellAudio in it? */
 u32 hits=0;
 for(int i=0;i<PM_NSEG;i++){
  u64 b=pm_seg[i].base,n=pm_seg[i].filesz;
  if(!b||b>=0xd0000000ULL||n<64||n>0x1000000)continue;
  for(u64 o=0;o+4<=n;o+=4)if(rd32((u32)(b+o))==au_nid[AU_OPEN]){hits++;if(pm_try((u32)(b+o)))return 1;}
 }
 logx("audio: PortOpen NID seen this many times in the module ",hits);
 return 0;
}
static void pm_name(char *m,unsigned cap) {            /* appends the module's name and file name to m */
 char nm[31];
 memcpy(nm,pm_info.name,30);nm[30]=0;
 cat(m,cap,nm);
 if(pm_fname[0]){const char *f=pm_fname;unsigned n=slen(f);if(n>40)f+=n-40;cat(m,cap," ");cat(m,cap,f);}
}
static void pm_log_add(char *m,unsigned cap,const char *name) {   /* packs names into log lines */
 if(slen(m)+slen(name)+2>=cap){logmsg(m);strcpy_n(m,cap,"audio: modules:");}
 cat(m,cap," ");cat(m,cap,name[0]?name:"?");
}
/* The ids of the modules loaded in the VSH, from the list syscall. On the console it answered
 * "ok, 0 modules"; the ids are not consecutive (our own was 0x23052106, the one of libaudio just
 * loaded 0x23153a19), so they cannot be probed one by one. A few flag values are tried. */
static u32 pm_enum(void) {
 static const u64 fl[6]={0,2,1,3,4,8};
 u32 n=0;s32 rc=-1,own;
 for(int k=0;k<6;k++){
  memset(&pm_list,0,sizeof pm_list);
  pm_list.size=sizeof pm_list;pm_list.max=PM_MAX;pm_list.idlist=(u32)(u64)pm_ids;pm_list.levels=(u32)(u64)pm_lev;
  rc=pm_sys_list(fl[k]);
  if(!rc&&pm_list.count){logx("audio: module list flags ",(u32)fl[k]);break;}
 }
 logx("audio: module list rc ",(u32)rc);logx("audio: module list count ",rc?0:pm_list.count);
 own=pm_sys_own();logx("audio: own module id ",(u32)own);
 if(!rc&&pm_list.count){n=pm_list.count;return n>PM_MAX?PM_MAX:n;}
 return 0;
}
/* Runs the entry of the module that was loaded here, once (see au_run). */
static void pm_start(void) {
 s32 rc;u32 opd;s64 res;
 if(!pm_loaded_id||pm_started)return;
 pm_started=1;
 if(pm_get_info(pm_loaded_id)){logmsg("audio: module start skipped: no segments to check the entry against");return;}
 memset(&pm_so,0,sizeof pm_so);pm_so.size=sizeof pm_so;pm_so.cmd=1;
 rc=pm_sys_start(pm_loaded_id);
 opd=(u32)pm_so.entry;
 logx("audio: module start rc ",(u32)rc);logx("audio: module entry ",opd);
 if(rc||!opd||pm_so.entry>0xffffffffULL||!pm_in(opd,8)){logmsg("audio: module start: no usable entry");return;}
 res=au_call(opd,0,0,0,0);
 logx("audio: module start returned ",(u32)res);
}
/* Walks the loaded modules, then (unless ps2dc_overlay.noloadaudio exists) loads libaudio.sprx.
 * Returns 1 when the six functions were found; au_fn then holds their descriptors. */
static int pm_find(void) {
 char m[160]="audio: modules:";
 u32 n=pm_enum(),i;s32 rc;
 logx("audio: modules loaded ",n);
 for(i=0;i<n;i++){
  if(pm_get_info(pm_ids[i]))continue;
  pm_log_add(m,sizeof m,pm_info.name);
  if(has_udio(pm_info.name,30)||has_udio(pm_fname,sizeof pm_fname)){
   char t[160]="audio: module with audio in its name: ";
   pm_name(t,sizeof t);logmsg(t);
   if(pm_scan()){if(slen(m)>15)logmsg(m);logmsg("audio: cellAudio found in that module");return 1;}
   logmsg("audio: cellAudio not in that module");
  }
 }
 if(slen(m)>15)logmsg(m);
 if(!exists(F_LOADAUDIO)){
  logmsg("audio: libaudio not found among the loaded modules; loading it is off (create ps2dc_overlay.loadaudio to try: on one console cellAudioInit then crashed the XMB)");
  return 0;
 }
 logmsg("audio: libaudio not found among the loaded modules; loading it (ps2dc_overlay.loadaudio)");
 pm_mem_log("before loading libaudio");
 rc=pm_sys_load(LIBAUDIO_PATH);
 logx("audio: load libaudio.sprx rc ",(u32)rc);
 if(rc==(s32)0x80010004){                      /* no memory: give the module a container of its own */
  static const u32 sz[2]={0x100000u,0x200000u};
  for(int k=0;k<2&&rc==(s32)0x80010004;k++){
   u32 cid=0;s32 cr=pm_sys_cont_create(&cid,sz[k]);
   logx("audio: memory container create rc ",(u32)cr);
   if(cr||!cid)continue;
   rc=pm_sys_load_cont(LIBAUDIO_PATH,cid);
   logx("audio: load libaudio.sprx on the container rc ",(u32)rc);
   if(rc>0)pm_cont=cid;
   else logx("audio: memory container destroy rc ",(u32)pm_sys_cont_destroy(cid));
  }
 }
 pm_mem_log("after loading libaudio");
 if(rc<=0)return 0;
 pm_loaded_id=(u32)rc;
 if(pm_get_info(pm_loaded_id)){
  logx("audio: module info failed, rc direct ",(u32)pm_irc[2]);logx("audio: module info failed, rc option, word 0 ",(u32)pm_irc[0]);
  logx("audio: module info failed, rc option, word 1 ",(u32)pm_irc[1]);
  logmsg("audio: no info about the module just loaded");return 0;
 }
 logx("audio: module info worked, way ",(u32)pm_ivar);
 {char t[160]="audio: loaded: ";pm_name(t,sizeof t);logmsg(t);}
 for(int q=0;q<PM_NSEG;q++)if(pm_seg[q].base){logx("audio: segment base ",(u32)pm_seg[q].base);logx("audio: segment file size ",(u32)pm_seg[q].filesz);}
 if(pm_scan()){logmsg("audio: cellAudio found in the module just loaded");return 1;}
 logmsg("audio: cellAudio not in the module just loaded");
 return 0;
}
/* Open, GetPortConfig, PortStart and PortClose are required; Init and PortStop are not (the
 * VSH has initialised audio itself, and closing a port stops it). */
static int au_resolve(void) {
 static const char *const libs[3]={"sdk","cellAudio",0};
 int missing=0;
 logmsg("audio: looking for the cellAudio functions");
 for(int i=0;i<AU_N;i++){
  char m[64]="audio: ",l[28];
  cat(m,sizeof m,au_name[i]);
  au_fn[i]=0;
  for(int k=0;k<3&&!au_fn[i];k++)au_fn[i]=au_lookup(libs[k],au_nid[i],l);
  if(au_fn[i]){cat(m,sizeof m," is in ");cat(m,sizeof m,l);}
  else{cat(m,sizeof m," not found");if(i!=AU_INIT&&i!=AU_STOP)missing++;}
  logmsg(m);
 }
 if(missing){
  if(!pm_find()){au_dump();return -1;}
 }
 logx("audio: PortOpen descriptor ",au_fn[AU_OPEN]);
 return 0;
}

/* The WAV is not loaded into memory. The VSH has too little of it: 0x64000 bytes were free with
 * libaudio loaded and even so a 128 KB block was refused (the memory is fragmented), and a 127 KB
 * sys_malloc was refused before that. So the samples pass through a window of AU_WIN bytes that is
 * part of the plugin's own data (it exists from the moment the plugin is loaded, nothing is
 * allocated when a sound plays); the file stays open while the sound plays and the window is read
 * again, at the right offset, whenever the samples needed are not in it. */
#define AU_WIN 0x8000u
static u8 au_win[AU_WIN] __attribute__((aligned(16)));

/* Opens the WAV of sound idx and reads its start, which is also the first window. */
static int au_load(int idx,const char *path) {
 au_snd *sn=&au_s[idx];sysFSStat st;u64 size,tot=0,got=0;u32 n;s32 fd;int rc;
 if(sysLv2FsStat(path,&st)){logmsg("audio: file not found");return -1;}
 size=(u64)st.st_size;
 if(size<44||size>AU_MAX_FILE){logx("audio: unusable file size ",(u32)size);return -2;}
 if(sysLv2FsOpen(path,SYS_O_RDONLY,&fd,0,0,0)){logmsg("audio: cannot open the file");return -4;}
 n=size<AU_WIN?(u32)size:AU_WIN;
 while(tot<n){got=0;if(sysLv2FsRead(fd,(void*)(au_win+tot),n-tot,&got)||!got)break;tot+=got;}
 if(tot!=n){sysLv2FsClose(fd);logx("audio: short read, bytes ",(u32)tot);return -5;}
 rc=wav_parse2(au_win,n,(u32)size,&sn->w);
 if(rc){sysLv2FsClose(fd);logx("audio: not a usable WAV, code ",(u32)rc);return rc;}
 sn->fd=fd;sn->hdr=n;strcpy_n(sn->path,sizeof sn->path,path);
 logx("audio: opened, frames ",sn->w.frames);logx("audio: sample rate ",sn->w.rate);
 return 0;
}
/* Makes sure the window holds the source frames [i0,i1). *w0 is the first frame in the window, *wn how
 * many there are and *addr where frame *w0 is. Returns 0, or -1 when the file cannot be read. */
static int au_window(const au_snd *sn,u32 *w0,u32 *wn,u32 *addr,u32 i0,u32 i1) {
 u32 bpf=2*sn->w.ch,want;u64 tot=0,got=0,pos=0,need;
 if(i1>sn->w.frames)i1=sn->w.frames;
 if(i0>=sn->w.frames||(i0>=*w0&&i1<=*w0+*wn))return 0;
 want=sn->w.frames-i0;if(want>AU_WIN/bpf)want=AU_WIN/bpf;
 need=(u64)want*bpf;
 if(sysLv2FsLSeek64(sn->fd,(u64)sn->w.off+(u64)i0*bpf,0,&pos))return -1;
 while(tot<need){got=0;if(sysLv2FsRead(sn->fd,(void*)(au_win+tot),need-tot,&got)||!got)break;tot+=got;}
 *w0=i0;*wn=(u32)(tot/bpf);*addr=(u32)(u64)au_win;
 return *wn>=i1-i0?0:-1;
}
static void au_drop(int idx) {                         /* the sound has been played: close its file */
 au_snd *sn=&au_s[idx];
 if(sn->fd)sysLv2FsClose(sn->fd);
 sn->fd=0;sn->path[0]=0;
}

/* Plays one loaded sound. Returns 0 when it played to the end. The port is always stopped and
 * closed again. */
static int au_run(const au_snd *sn) {
 u32 bpf=2*sn->w.ch,w0=0,wn=sn->hdr>sn->w.off?(sn->hdr-sn->w.off)/bpf:0,waddr=(u32)(u64)au_win+sn->w.off;
 u32 step=(u32)(((u64)sn->w.rate<<16)/AU_RATE),N,prev,stall=0,under=0,it,max_it;
 u64 pos=0,rd_abs,wr_abs,last_abs=0;
 volatile u64 *ri;float *base;int rc,src_done=0,ret=0;
 memset(&au_par,0,sizeof au_par);
 au_par.nch=2;au_par.nblk=AU_BLOCKS;au_par.attr=0;au_par.level=1.0f;
 au_port=0;
 if(pm_loaded_id&&!pm_started)pm_start();        /* libaudio was loaded here: its start comes before any call into it */
 rc=AU_CALL(AU_OPEN,&au_par,&au_port,0,0);
 if(rc&&au_fn[AU_INIT]&&!au_init_done){        /* maybe audio is not initialised: Init once, then try again */
  au_init_done=1;
  logx("audio: PortOpen failed, trying Init; rc ",(u32)rc);
  rc=AU_CALL(AU_INIT,0,0,0,0);logx("audio: Init rc ",(u32)rc);
  au_port=0;rc=AU_CALL(AU_OPEN,&au_par,&au_port,0,0);
 }
 if(rc){logx("audio: PortOpen failed ",(u32)rc);return -20;}
 logx("audio: port ",au_port);
 memset(&au_cfg,0,sizeof au_cfg);
 rc=AU_CALL(AU_CFG,au_port,&au_cfg,0,0);
 if(rc||au_cfg.nch!=2||au_cfg.nblk<2||au_cfg.nblk>32||!au_cfg.data||!au_cfg.ri){
  logx("audio: GetPortConfig rc ",(u32)rc);logx("audio: channels ",(u32)au_cfg.nch);logx("audio: blocks ",(u32)au_cfg.nblk);
  AU_CALL(AU_CLOSE,au_port,0,0,0);return -21;
 }
 N=(u32)au_cfg.nblk;base=(float*)(u64)au_cfg.data;ri=(volatile u64*)(u64)au_cfg.ri;
 logx("audio: buffer ",au_cfg.data);logx("audio: read index ",au_cfg.ri);
 memset(base,0,(u64)N*AU_BLOCK_FRAMES*2*sizeof(float));
 rc=AU_CALL(AU_START,au_port,0,0,0);
 if(rc){logx("audio: PortStart failed ",(u32)rc);AU_CALL(AU_CLOSE,au_port,0,0,0);return -22;}
 /* 2 ms per round; give up after twice the length of the sound plus a second and a half */
 max_it=(u32)((((u64)sn->w.frames*1000u/sn->w.rate)*2u+1500u)/2u);
 prev=(u32)(*ri%N);rd_abs=prev;wr_abs=rd_abs+2;
 for(it=0;it<max_it;it++){
  u32 cur=(u32)(*ri%N),adv=(cur+N-prev)%N;
  if(adv){rd_abs+=adv;prev=cur;stall=0;}
  else if(++stall>200){logmsg("audio: the reader does not advance; giving up");ret=-23;break;}
  if(wr_abs<=rd_abs){under++;wr_abs=rd_abs+2;}                /* the reader caught up: resync */
  while(wr_abs-rd_abs-1<AU_LEAD){
   float *dst=base+(u64)(wr_abs%N)*AU_BLOCK_FRAMES*2;
   if(!src_done){
    u32 i0=(u32)(pos>>16),i1=(u32)((pos+(u64)step*AU_BLOCK_FRAMES)>>16)+2;
    if(wn>sn->w.frames)wn=sn->w.frames;
    if(au_window(sn,&w0,&wn,&waddr,i0,i1)){logmsg("audio: cannot read the file; stopping");src_done=1;last_abs=wr_abs;memset(dst,0,AU_BLOCK_FRAMES*2*sizeof(float));}
    else if(au_fill(dst,(const u8*)(u64)((u64)waddr-(u64)w0*bpf),sn->w.frames,sn->w.ch,step,&pos)){src_done=1;last_abs=wr_abs;}
   }
   else memset(dst,0,AU_BLOCK_FRAMES*2*sizeof(float));
   wr_abs++;
  }
  if(src_done&&rd_abs>=last_abs+2)break;                       /* everything has been played */
  sleep_us(2000);
 }
 if(!ret&&it>=max_it){logmsg("audio: timeout");ret=-24;}
 if(au_fn[AU_STOP]){rc=AU_CALL(AU_STOP,au_port,0,0,0);logx("audio: PortStop rc ",(u32)rc);}
 rc=AU_CALL(AU_CLOSE,au_port,0,0,0);
 logx("audio: PortClose rc ",(u32)rc);
 logx("audio: underruns ",under);
 return ret;
}
static int au_play_wav(int idx,const char *path) {
 int rc;sysFSStat st;
 if(au_state<0)return -10;
 touch(F_ACRASH);
 /* The cellAudio functions come first (that can mean loading libaudio.sprx, which needs a lot of the
  * free memory), the WAV after. A file that is not there does not make the module load. */
 if(!au_state){
  if(sysLv2FsStat(path,&st)){logmsg("audio: file not found");sysLv2FsUnlink(F_ACRASH);return -1;}
  if(au_resolve()){au_state=-1;sysLv2FsUnlink(F_ACRASH);return -11;}
  au_state=1;
 }
 rc=au_load(idx,path);
 if(rc){sysLv2FsUnlink(F_ACRASH);return rc;}
 rc=au_run(&au_s[idx]);
 au_drop(idx);
 sysLv2FsUnlink(F_ACRASH);
 return rc;
}

/* ---- sounds ----
 * ps2dc_overlay.snd holds three names, for "start done fail". A name is
 *   /path.wav a WAV file (16-bit PCM, mono or stereo, 8-96 kHz, up to 10 s) played by the
 *             overlay through cellAudio, e.g. /dev_hdd0/tmp/ps2dc_start.wav
 *   snd_...   a system sound of the XMB (PlayRCOSound on system_plugin), e.g.
 *             snd_system_ok snd_trophy snd_system_ng snd_error snd_decide
 *             snd_cancel snd_cursor snd_option snd_category_decide
 *   beep1..3  the console's buzzer, 1 to 3 beeps (as in slaunch and vsh_menu)
 *   none      silence
 * Defaults: /dev_hdd0/tmp/ps2dc_start.wav and ps2dc_done.wav when they exist, else the XMB sounds
 * SND_START and SND_DONE; SND_FAIL for a failed copy. A WAV that cannot be played falls back
 * to the XMB sound of the same event. */
static int snd_off;
static char snd_n[3][64];
static const char *const snd_xmb[3]={SND_START,SND_DONE,SND_FAIL};
static const char *const snd_wav[3]={F_WAV_START,F_WAV_DONE,0};
static void snd_load(void) {
 char b[256],t[64];const char *p;
 for(int i=0;i<3;i++)strcpy_n(snd_n[i],sizeof snd_n[i],(snd_wav[i]&&exists(snd_wav[i]))?snd_wav[i]:snd_xmb[i]);
 if(!read_small(F_SND,b,sizeof b))return;
 p=b;
 for(int i=0;i<3;i++){p=stok(p,t,sizeof t);if(!p)break;strcpy_n(snd_n[i],sizeof snd_n[i],t);}
}
static void play(int idx) {               /* 0 start, 1 done, 2 fail */
 const char *name;char m[96]="sound: ";
 if(snd_off)return;
 snd_load();name=snd_n[idx];
 if(eq(name,"none"))return;
 cat(m,sizeof m,name);logmsg(m);
 if(name[0]=='/'){
  int rc=au_play_wav(idx,name);
  if(!rc){logmsg("sound: played");return;}
  logx("sound: file not played, code ",(u32)rc);
  name=snd_xmb[idx];                       /* fall back to the XMB sound of this event */
  strcpy_n(m,sizeof m,"sound: fallback ");cat(m,sizeof m,name);logmsg(m);
 }
 touch(F_SCRASH);
 if(name[0]=='b'&&name[1]=='e'&&name[2]=='e'&&name[3]=='p'){
  u64 param=(name[4]=='3')?0x01B6:(name[4]=='2')?0x0036:0x0006;
  {lv2syscall3(392,0x1007,0xA,param);}
 }else{
  u32 sys=imp_view_find("system_plugin");
  if(!sys){logmsg("sound: system_plugin not found");sysLv2FsUnlink(F_SCRASH);return;}
  imp_play_sound(sys,name,1.0f,0);
 }
 sysLv2FsUnlink(F_SCRASH);
}
#endif /* OVERLAY_SOUNDS */

/* Stamp of the config files: changes when any of them is created, edited or deleted. */
static u64 cfg_stamp(void) {
 static const char *const f[5]={F_POS,F_BOX,F_BORDER,F_RATE,F_FADE};
 u64 h=1469598103ULL;sysFSStat st;
 for(int i=0;i<5;i++){
  u64 v=0;
  if(!sysLv2FsStat(f[i],&st))v=(u64)st.st_mtime*31u+(u64)st.st_size+1u;
  h=h*1099511ULL+v+(u64)i;
 }
 return h;
}

/* One wake-up of the worker (once per second). Everything it keeps lives in statics so the
 * host test can drive it with a made-up clock. */
static int st_first=1;
#if OVERLAY_SOUNDS
static int st_snd_active,st_snd_idle,st_snd_req;
#endif
static u64 st_poll_t,st_stamp;
static void step(u64 now) {
 char text[200];
 int vis,kind;
   /* Files are looked at every POLL_S seconds only; the clock runs on its own. */
  if(st_first||now>=st_poll_t+POLL_S){
   u64 sp=cfg_stamp();
   st_poll_t=now;
   if(st_first||sp!=st_stamp){st_stamp=sp;read_cfg();}
   st_first=0;
   poll_status(now);
#if OVERLAY_SOUNDS
   /* start sound on the first live line; end sound when it turns into done/failed.
    * A few missed polls in a row (file being rewritten) must not look like an end. */
   if(ps_kind==K_ACTIVE){st_snd_idle=0;if(!st_snd_active){st_snd_active=1;st_snd_req=1;}}
   else if(ps_kind==K_DONE||ps_kind==K_FAILED){if(st_snd_active)st_snd_req=(ps_kind==K_DONE)?2:3;st_snd_active=0;st_snd_idle=0;}
   else if(st_snd_active&&++st_snd_idle>=3){st_snd_active=0;st_snd_idle=0;}
#endif
  }
  text[0]=0;vis=build_text(now,text,sizeof text,&kind);
  ov_pct=(ps_kind==K_ACTIVE)?(int)ps_pct:(vis?0:-1);
#ifdef OVERLAY_HOOK
  publish(text,vis);
  if(hk_pend&&hk_frames>=120){sysLv2FsUnlink(F_HCRASH);hk_pend=0;logmsg("hook ok; hook crash marker cleared");}
#else
  overlay_frame(text,vis);
#endif
#if OVERLAY_SOUNDS
  /* the sound comes last: playing a WAV takes a second or two and must not delay the drawing */
  if(st_snd_req){int r=st_snd_req-1;st_snd_req=0;play(r);}
#endif
}
/* The status file is looked at every WAKE_MS with one stat (its time stamp and size change when the copy
 * plugin writes a new state), and the full poll in step() is forced as soon as it changes: the overlay shows
 * a copy that starts, and an end marker, within WAKE_MS instead of at the next slow poll (POLL_S plus the
 * one-second tick used to add up to about 4 s). Nothing is read while the file does not change. */
#define WAKE_MS 250
static u64 status_sig(void) {sysFSStat st;if(sysLv2FsStat(PROGRESS,&st))return 0;return (u64)st.st_mtime*1000003ULL+(u64)st.st_size;}
/* Sleeps up to one second, in WAKE_MS steps; returns 1 (at once) when the status file changed. */
static int wait_tick(u64 *sig) {
 for(int i=0;i<1000/WAKE_MS&&running;i++){
  u64 now_sig;
  sleep_ms(WAKE_MS);
#ifdef OVERLAY_HOOK
  xh_service();
#endif
  now_sig=status_sig();
  if(now_sig!=*sig){*sig=now_sig;st_poll_t=0;return 1;}
 }
 return 0;
}
static void check_markers(void) {
#if OVERLAY_SOUNDS
 if(exists(F_NOSND)){snd_off=1;logmsg("sounds disabled by ps2dc_overlay.nosound");}
 if(exists(F_SCRASH)){snd_off=1;logmsg("last sound call did not return; sounds off (delete ps2dc_overlay.soundcrash to retry)");}
 if(exists(F_ACRASH)){
  au_state=-1;logmsg("last audio attempt did not finish; own sounds off (delete ps2dc_overlay.audiocrash to retry)");
  /* the sound plays inside the window in which the box and the interface are made, so their markers
   * were left behind by the same crash: they are not to blame, and the drawing is not turned off for it */
  if(exists(F_BCRASH)||exists(F_CRASH)){sysLv2FsUnlink(F_BCRASH);sysLv2FsUnlink(F_CRASH);logmsg("box and drawing markers of that moment cleared");}
 }
#endif
 if(exists(F_NOBOX)){bx_dis=1;logmsg("box disabled by ps2dc_overlay.nobox");}
 if(exists(F_BCRASH)){bx_dis=1;logmsg("last box attempt did not finish; no box (delete ps2dc_overlay.boxcrash to retry)");}
 /* A failed drawing or hook attempt only turns the drawing off. */
 if(exists(F_CRASH)){ov_dead=1;logmsg("last drawing attempt did not finish; not drawing (delete ps2dc_overlay.crash to retry)");}
#ifdef OVERLAY_HOOK
 if(exists(F_HCRASH)){ov_dead=1;logmsg("last hook installation did not finish; not drawing (delete ps2dc_overlay.hookcrash to retry)");}
 /* The Remove Disc hook is independent of the drawing: a failed drawing does not take it away. */
 if(exists(F_NOEJECT)){eh_dis=1;logmsg("Remove Disc hook disabled by ps2dc_overlay.noeject");}
 if(exists(F_NOEXEC)){xh_dis=1;logmsg("game start hook disabled by ps2dc_overlay.noexec");}
 if(exists(F_XCRASH)){xh_dis=1;logmsg("last game start hook call did not finish; hook off (delete ps2dc_overlay.execcrash to retry)");}
 if(exists(F_ECRASH)){eh_dis=1;logmsg("last Remove Disc hook call did not finish; hook off (delete ps2dc_overlay.ejectcrash to retry)");}
#endif
}

static void worker(void *unused) {
  (void)unused;
 logmsg("worker start");
 if(exists(F_OFF)){logmsg("disabled by ps2dc_overlay.off");goto done;}
 check_markers();
 for(int i=0;running&&i<180;i++){if(imp_view_find("explore_plugin"))break;sleep_ms(1000);}
 if(!running)goto done;
 sleep_ms(3000);
#ifdef OVERLAY_HOOK
 if(!ov_dead&&hook_install()){logmsg("hook not installed; not drawing");ov_dead=1;}
 if(!eh_dis&&eject_hook_install())logmsg("Remove Disc hook not installed; the XMB's own Remove Disc stays");
 if(!xh_dis&&exists(F_XON)){if(exec_hook_install())logmsg("game start hook not installed; opening the disc during a copy is not blocked");}
 else if(!xh_dis)logmsg("game start block is off (it crashes the console after a few clicks; create ps2dc_overlay.execblock to try it)");
#endif
 logmsg("watching progress file");
 {u64 sig=status_sig();
  while(running){
   step(now_s());
   wait_tick(&sig);
  }
 }
done:
#ifdef OVERLAY_HOOK
 if(xh_on){exec_hook_remove();sleep_ms(300);}
 if(eh_on){eject_hook_remove();sleep_ms(300);}
 if(hk_on){g_vis=0;hk_run=0;sleep_ms(300);hook_remove();sleep_ms(300);}
#endif
 logmsg("worker end");running=0;{lv2syscall1(41,0);}
}

int plugin_start(size_t argc,void *argv) {
 opd64 *o=(opd64*)worker;
 (void)argc;(void)argv;
 ps2dc_dirs();
 logmsg("start");
 worker_entry_opd.func=(u32)(u64)o->func;
 worker_entry_opd.rtoc=(u32)(u64)o->rtoc;
 running=1;
 if(sys_thread_create_ex(&worker_id,&worker_entry_opd,0,1500,0x10000,1,"ps2dc_overlay")){running=0;logmsg("worker create failed");return 1;}
 return 0;
}
int plugin_stop(size_t argc,void *argv) {
 (void)argc;(void)argv;running=0;
 if(worker_id){u64 result;sysThreadJoin(worker_id,&result);worker_id=0;}
 logmsg("stopped");return 0;
}
