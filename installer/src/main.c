/* PS2 Disc Cache installer for the PS3 (GameOS, PSL1GHT). GPL-3.0-or-later.
 * Its own screen (text drawn by ui.h on the RSX framebuffer, no system dialogs), chosen with the controller:
 *   Install Full / Install Lite / Uninstall / Exit (Up/Down, Cross = confirm, Circle = back or exit), then the work of ins.h.
 * NOT compiled or run by the author: written from the PSL1GHT headers and samples without them at hand; the logic (ins.h) and the
 * drawing (ui.h) are tested on the host (installer/tests). If a name below does not match your PSL1GHT, the compiler says where. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>
#include <ppu-lv2.h>
#include <sys/file.h>
#include <sysutil/sysutil.h>
#include <io/pad.h>
#include <rsx/rsx.h>
#include <sysutil/video.h>

/* /dev_blind: the flash of the console, writable. lv2 syscalls 837 (mount) and 838 (unmount); needs a CFW (Cobra) that allows it. */
static s32 ins_mount_blind(void) {
 lv2syscall8(837,(u64)"CELL_FS_IOS:BUILTIN_FLSH1",(u64)"CELL_FS_FAT",(u64)"/dev_blind",0,0,0,0,0);
 return_to_user_prog(s32);
}
static s32 ins_umount_blind(void) {
 lv2syscall1(838,(u64)"/dev_blind");
 return_to_user_prog(s32);
}
#define INS_MOUNT() ins_mount_blind()
#define INS_UMOUNT() ins_umount_blind()
#include "ins.h"
#include "ui.h"

/* DEBUG: one line per step in /dev_hdd0/tmp/ps2_disc_cache/installer.log (opened and closed every time, so it survives a crash) */
#define LOG(...) do{sysLv2FsMkdir("/dev_hdd0/tmp",0777);sysLv2FsMkdir("/dev_hdd0/tmp/ps2_disc_cache",0777);FILE *lf_=fopen("/dev_hdd0/tmp/ps2_disc_cache/installer.log","a");if(lf_){fprintf(lf_,__VA_ARGS__);fputc('\n',lf_);fclose(lf_);}}while(0)

/* ---- text: English and Portuguese ---- */
enum {T_TITLE,T_M_FULL,T_M_LITE,T_M_UNI,T_M_EXIT,T_D_FULL,T_D_LITE,T_D_UNI,T_CONFIRM,T_YES,T_NO,T_WORK,T_HINT,T_HINT_DONE,
 T_NOFILES,T_DONE_I,T_DONE_U,T_PLUGIN,T_DATA,T_BOOT,T_RCO_PATCHED,T_RCO_HAD,T_RCO_UNSUP,T_RCO_ERR,T_RCO_RESTORED,T_RCO_NOBACKUP,T_ERR,T_KEPT,T_NOTHING,T_LITE,T_COUNT};
static const char *const tx[2][T_COUNT]={
 {"PS2 Disc Cache - Installer",
  "Install: Full version","Install: Lite version","Uninstall","Exit",
  "Plugin and the 3 XMB sounds. system_plugin.rco is changed (a copy of the original is kept).",
  "Plugin only. system_plugin.rco is not touched.",
  "Puts the original system_plugin.rco back (if there is a copy) and removes the plugin.",
  "Uninstall PS2 Disc Cache? The original system_plugin.rco is put back (if there is a copy) and the plugin is removed.",
  "Yes, uninstall","No, go back",
  "Working, do not turn off the console...",
  "Up/Down: choose     Cross: confirm     Circle: exit",
  "Cross or Circle: exit",
  "The installer's files are missing. Install the package again.",
  "Installation finished.\n\n",
  "Uninstall finished.\n\n",
  "Plugin: ",
  "Files in /dev_hdd0/plugins/ps2_disc_cache: ",
  "boot_plugins.txt: ",
  "XMB sounds: installed (copy of the original saved).\n",
  "XMB sounds: already there.\n",
  "XMB sounds: this firmware's system_plugin.rco is not one this installer knows, left as it is. The plugin works with the XMB's own sounds.\n",
  "XMB sounds: FAILED, nothing was changed in system_plugin.rco.\n",
  "system_plugin.rco: the original was put back.\n",
  "system_plugin.rco has the sounds but there is no copy of the original to put back.\n",
  "ERROR: ",
  "Your settings and titles in /dev_hdd0/plugins/ps2_disc_cache were kept.\n",
  "Nothing to do.\n",
  "(Lite version: system_plugin.rco not touched.)\n"},
 {"PS2 Disc Cache - Instalador",
  "Instalar: vers\xc3\xa3o Full","Instalar: vers\xc3\xa3o Lite","Desinstalar","Sair",
  "Plugin e os 3 sons do XMB. O system_plugin.rco \xc3\xa9 alterado (guarda-se uma c\xc3\xb3pia do original).",
  "S\xc3\xb3 o plugin. O system_plugin.rco n\xc3\xa3o \xc3\xa9 tocado.",
  "Rep\xc3\xb5" "e o system_plugin.rco original (se houver c\xc3\xb3pia) e remove o plugin.",
  "Desinstalar o PS2 Disc Cache? O system_plugin.rco original volta (se houver c\xc3\xb3pia) e o plugin \xc3\xa9 removido.",
  "Sim, desinstalar","N\xc3\xa3o, voltar",
  "A trabalhar, n\xc3\xa3o desligues a consola...",
  "Cima/Baixo: escolher     Cruz: confirmar     C\xc3\xadrculo: sair",
  "Cruz ou C\xc3\xadrculo: sair",
  "Faltam ficheiros do instalador. Instala o pacote outra vez.",
  "Instala\xc3\xa7\xc3\xa3o conclu\xc3\xad" "da.\n\n",
  "Desinstala\xc3\xa7\xc3\xa3o conclu\xc3\xad" "da.\n\n",
  "Plugin: ",
  "Ficheiros em /dev_hdd0/plugins/ps2_disc_cache: ",
  "boot_plugins.txt: ",
  "Sons do XMB: instalados (c\xc3\xb3pia do original guardada).\n",
  "Sons do XMB: j\xc3\xa1 existiam.\n",
  "Sons do XMB: o system_plugin.rco deste firmware n\xc3\xa3o \xc3\xa9 conhecido pelo instalador e ficou como estava. O plugin funciona com os sons do pr\xc3\xb3prio XMB.\n",
  "Sons do XMB: FALHOU, o system_plugin.rco n\xc3\xa3o foi alterado.\n",
  "system_plugin.rco: o original foi reposto.\n",
  "O system_plugin.rco tem os sons mas n\xc3\xa3o h\xc3\xa1 c\xc3\xb3pia do original para repor.\n",
  "ERRO: ",
  "As tuas defini\xc3\xa7\xc3\xb5" "es e os t\xc3\xadtulos em /dev_hdd0/plugins/ps2_disc_cache foram mantidos.\n",
  "Nada a fazer.\n",
  "(Vers\xc3\xa3o Lite: o system_plugin.rco n\xc3\xa3o foi tocado.)\n"}};
static int L;   /* 0 English, 1 Portuguese */

/* ---- screen: two RSX framebuffers; ui.h draws into the one that is not shown ---- */
#define CB_SIZE 0x100000
#define HOST_SIZE (32*1024*1024)   /* must be well above CB_SIZE: the command buffer lives inside it (1 MB here made rsxInit fail with 0x802100FF) */
static gcmContextData *ctx;
static u32 *fb[2];static u32 fbofs[2];static u32 W,H,PITCH;static int cur;static int quit;
static ui_scr scr[2];
static void flip_wait(void){while(gcmGetFlipStatus()!=0)usleep(200);gcmResetFlipStatus();}
static void screen_init(void) {
 void *host;
 videoState st;videoResolution res;videoConfiguration vc;
 LOG("screen_init: start");
 host=memalign(1024*1024,HOST_SIZE);
 LOG("memalign host=%p",host);
 {int rr=rsxInit(&ctx,CB_SIZE,HOST_SIZE,host);LOG("rsxInit=%d ctx=%p",rr,(void*)ctx);if(rr!=0){LOG("rsxInit failed, exiting");_exit(1);}}   /* rsxInit (not gcmInitBody) also starts the RSX heap that rsxMemalign needs */
 videoGetState(0,0,&st);
 videoGetResolution(st.displayMode.resolution,&res);
 LOG("video res id=%d %dx%d",(int)st.displayMode.resolution,(int)res.width,(int)res.height);
 memset(&vc,0,sizeof vc);
 vc.resolution=st.displayMode.resolution;vc.format=VIDEO_BUFFER_FORMAT_XRGB;vc.pitch=res.width*4;vc.aspect=VIDEO_ASPECT_AUTO;
 videoConfigure(0,&vc,NULL,0);
 videoGetState(0,0,&st);
 gcmSetFlipMode(GCM_FLIP_VSYNC);
 LOG("flipmode set");
 W=res.width;H=res.height;PITCH=W*4;
 for(int i=0;i<2;i++){
  fb[i]=(u32*)rsxMemalign(64,PITCH*H);
  LOG("fb[%d]=%p",i,(void*)fb[i]);
  if(!fb[i])_exit(1);
  rsxAddressToOffset(fb[i],&fbofs[i]);
  gcmSetDisplayBuffer(i,fbofs[i],PITCH,W,H);
  ui_init(&scr[i],fb[i],W,H,W);
  ui_clear(&scr[i]);
 }
}
static int first_frame=1;
static void frame(void) {   /* shows the buffer that was drawn and goes on to the other one */
 if(first_frame){gcmResetFlipStatus();first_frame=0;}else flip_wait();   /* no flip queued yet on the first call: waiting would never end */
 gcmSetFlip(ctx,(u8)cur);rsxFlushBuffer(ctx);gcmSetWaitFlip(ctx);
 cur^=1;
}
static void sys_cb(u64 status,u64 param,void *ud){(void)param;(void)ud;if(status==SYSUTIL_EXIT_GAME)quit=1;}

/* ---- controller: buttons that went down since the last call (button[2]/[3] are the raw digital1/digital2 bytes) ---- */
#define PB_UP 0x0010u
#define PB_DOWN 0x0040u
#define PB_CROSS 0x4000u
#define PB_CIRCLE 0x2000u
static u32 pad_prev;
static u32 pad_pressed(void) {
 padInfo pi;padData pd;u32 now=0;
 ioPadGetInfo(&pi);
 for(int i=0;i<7;i++){
  if(!pi.status[i])continue;
  if(ioPadGetData(i,&pd)!=0||pd.len<=0)continue;
  now|=(u32)(pd.button[2]&0xff)|((u32)(pd.button[3]&0xff)<<8);
 }
 {u32 p=now&~pad_prev;pad_prev=now;return p;}
}
static void tick(void) {sysUtilCheckCallback();frame();}

/* ---- screens: each is drawn into both buffers (the one shown and the next), then the loop only flips ---- */
enum {S_MENU,S_CONFIRM,S_WORK,S_DONE};
static const char *report_text;
static void draw(int screen,int sel) {
 for(int b=0;b<2;b++){
  ui_scr *s=&scr[b];unsigned row=0;
  ui_clear(s);
  ui_puts(s,0,row,tx[L][T_TITLE],UI_HEAD);row+=2;
  if(screen==S_MENU){
   static const int item[4]={T_M_FULL,T_M_LITE,T_M_UNI,T_M_EXIT};
   static const int desc[4]={T_D_FULL,T_D_LITE,T_D_UNI,-1};
   for(int i=0;i<4;i++){if(i==sel)ui_bar(s,row,tx[L][item[i]]);else ui_puts(s,1,row,tx[L][item[i]],UI_FG);row++;}
   row++;
   if(desc[sel]>=0)ui_puts(s,0,row,tx[L][desc[sel]],UI_DIM);
   ui_puts(s,0,ui_rows(s)-1,tx[L][T_HINT],UI_DIM);
  }else if(screen==S_CONFIRM){
   row=ui_puts(s,0,row,tx[L][T_CONFIRM],UI_FG)+1;
   for(int i=0;i<2;i++){if(i==sel)ui_bar(s,row,tx[L][i?T_NO:T_YES]);else ui_puts(s,1,row,tx[L][i?T_NO:T_YES],UI_FG);row++;}
   ui_puts(s,0,ui_rows(s)-1,tx[L][T_HINT],UI_DIM);
  }else if(screen==S_WORK){
   ui_puts(s,0,row,tx[L][T_WORK],UI_FG);
  }else{
   ui_puts(s,0,row,report_text,UI_FG);
   ui_puts(s,0,ui_rows(s)-1,tx[L][T_HINT_DONE],UI_DIM);
  }
 }
}
static void show(int screen,int sel,int frames) {draw(screen,sel);for(int i=0;i<frames;i++)tick();}
static char rbuf[1200];
static void report(const ins_rep *r,int uninstall,int full) {
 char *m=rbuf;unsigned n=0;
 #define ADD(s) do{const char *q_=(s);while(*q_&&n<sizeof rbuf-1)m[n++]=*q_++;m[n]=0;}while(0)
 ADD(tx[L][uninstall?T_DONE_U:T_DONE_I]);
 if(r->err){ADD(tx[L][T_ERR]);ADD(r->note);ADD("\n");}
 if(r->plugin){ADD(tx[L][T_PLUGIN]);ADD(uninstall?"removed\n":"/dev_hdd0/plugins/ps2_disc_cache.sprx\n");}
 if(!uninstall&&r->data){char d[16];snprintf(d,sizeof d,"%d\n",r->data);ADD(tx[L][T_DATA]);ADD(d);}
 if(r->boot){ADD(tx[L][T_BOOT]);ADD(uninstall?"line removed\n":"line added\n");}
 if(!uninstall&&!full)ADD(tx[L][T_LITE]);
 switch(r->rco){
  case R_PATCHED:ADD(tx[L][T_RCO_PATCHED]);break;
  case R_HAD:ADD(tx[L][T_RCO_HAD]);break;
  case R_UNSUPPORTED:ADD(tx[L][T_RCO_UNSUP]);break;
  case R_ERROR:if(!r->err)ADD(tx[L][T_RCO_ERR]);break;
  case R_RESTORED:ADD(tx[L][T_RCO_RESTORED]);break;
  case R_NOBACKUP:ADD(tx[L][T_RCO_NOBACKUP]);break;
  default:break;
 }
 if(uninstall&&!r->plugin&&!r->boot&&r->rco==R_NONE&&!r->err)ADD(tx[L][T_NOTHING]);
 if(uninstall)ADD(tx[L][T_KEPT]);
 report_text=rbuf;
}

int main(int argc,char **argv) {
 int lang=1,screen=S_MENU,sel=0,have;(void)argc;(void)argv;
 LOG("=== main start ===");
 screen_init();
 LOG("screen_init done");
 sysUtilRegisterCallback(SYSUTIL_EVENT_SLOT0,sys_cb,NULL);
 if(!sysUtilGetSystemParamInt(SYSUTIL_SYSTEMPARAM_ID_LANG,&lang))L=(lang==7||lang==17)?1:0;   /* CELL_SYSUTIL_LANG: 7 pt-PT, 17 pt-BR */
 LOG("lang=%d L=%d",lang,L);
 LOG("ioPadInit=%d",(int)ioPadInit(7));
 have=ins_exists(INS_PAYLOAD "/ps2_disc_cache.sprx");
 LOG("payload exists=%d (%s)",have,INS_PAYLOAD);
 if(!have){report_text=tx[L][T_NOFILES];screen=S_DONE;}
 show(screen,sel,3);
 LOG("menu shown");
 while(!quit){
  u32 p=pad_pressed();int redraw=0,act=-1;
  if(screen==S_DONE){if(p&(PB_CROSS|PB_CIRCLE))break;}
  else{
   int n=screen==S_MENU?4:2;
   if(p&PB_UP){sel=(sel+n-1)%n;redraw=1;}
   if(p&PB_DOWN){sel=(sel+1)%n;redraw=1;}
   if(p&PB_CROSS)act=sel;
   if(p&PB_CIRCLE){if(screen==S_CONFIRM){screen=S_MENU;sel=2;redraw=1;}else break;}
  }
  if(act>=0){
   LOG("screen=%d choice=%d",screen,act);
   if(screen==S_MENU){
    if(act==3)break;
    if(act==2){screen=S_CONFIRM;sel=1;redraw=1;}
    else{ins_rep r;memset(&r,0,sizeof r);show(S_WORK,0,3);LOG("install full=%d",act==0);ins_install(act==0,&r);LOG("install done err=%d rco=%d note=%s",r.err,r.rco,r.note);report(&r,0,act==0);screen=S_DONE;redraw=1;}
   }else{
    if(act==0){ins_rep r;memset(&r,0,sizeof r);show(S_WORK,0,3);LOG("uninstall");ins_uninstall(&r);LOG("uninstall done err=%d rco=%d note=%s",r.err,r.rco,r.note);report(&r,1,0);screen=S_DONE;redraw=1;}
    else{screen=S_MENU;sel=2;redraw=1;}
   }
  }
  if(redraw)draw(screen,sel);
  tick();
 }
 LOG("end");
 ioPadEnd();
 return 0;
}
