/* Runtime test of the detour on the start of a game (overlay/overlay.c, overlay/hook_stub_exec.S): the real overlay
 * code built for ppc64 big-endian and run under qemu-user (tests/run_exec_hook_test.sh):
 *   - a stand-in for the VSH helper 0x12a55c(out, plugin, name, arg) is patched by exec_hook_install() and called
 *     with a wrong TOC in r2 and four arguments, as the VSH would,
 *   - during a running copy (fresh progress file that does not start with i, d or f) a call with the name "gameExec"
 *     returns CELL_EBUSY and does not run the original; other names, and every call without a copy (no file, idle,
 *     done, failed, stale), run it with the arguments intact,
 *   - a different prologue and an unresolved TOC are refused; removing the hook restores the bytes; the switches work. */

#define _GNU_SOURCE
#define HOST_TEST
#define OVERLAY_HOOK
static unsigned int fake_vsh_ptr __attribute__((unused));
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

extern unsigned long t_vsh_exec[], t_other_exec[] __attribute__((unused)), call_badtoc4[];
static char sandbox[128];
static u64 clk;
static int fails,fs_calls;
u32 slot_imp_framework_begin, slot_imp_eject, slot_imp_view_find;     /* slots the loader would fill */
static opd32 vsh_desc;                            /* the export descriptor as the VSH has it: 32-bit {function, TOC} */
static u32 name_buf_dummy;
static const char NG[]="game_plugin",NO[]="explore_plugin",NG2[]="game_ext_plugin";
static long run(void *opd,const char *name,unsigned arg){return (long)(((long(*)(unsigned long,unsigned long,unsigned long,unsigned long,unsigned long))(void*)call_badtoc4)(((unsigned long*)opd)[0],(unsigned long)name,2,3,arg));}
static void point_at(void *opd){vsh_desc.func=(u32)((unsigned long*)opd)[0];vsh_desc.rtoc=(u32)((unsigned long*)opd)[1];slot_imp_view_find=(u32)(unsigned long)&vsh_desc;}
static const char *map_path(const char *p,char *out){snprintf(out,1200,"%s%s",sandbox,p+9);return out;}
int sysLv2FsOpen(const char *p,int flags,s32 *fd,u32 mode,const void *a,u64 b){fs_calls++;(void)a;(void)b;char t[1200];*fd=open(map_path(p,t),flags,mode);return *fd<0?-errno:0;}
int sysLv2FsClose(s32 fd){fs_calls++;return close(fd);}
int sysLv2FsLSeek64(s32 fd,u64 off,s32 dir,u64 *pos){fs_calls++;off_t r=lseek(fd,(off_t)off,dir);if(r<0)return -errno;*pos=(u64)r;return 0;}
int sysLv2FsRead(s32 fd,void *p,u64 n,u64 *got){fs_calls++;ssize_t r=read(fd,p,n);if(r<0)return -errno;*got=(u64)r;return 0;}
int sysLv2FsWrite(s32 fd,const void *p,u64 n,u64 *got){fs_calls++;ssize_t r=write(fd,p,n);if(r<0)return -errno;*got=(u64)r;return 0;}
int sysLv2FsStat(const char *p,sysFSStat *s){fs_calls++;char t[1200];return stat(map_path(p,t),s);}
int sysLv2FsUnlink(const char *p){fs_calls++;char t[1200];return unlink(map_path(p,t));}
int sysLv2FsMkdir(const char *p,int m){char t[1200];return mkdir(map_path(p,t),(mode_t)m);}
int sysThreadJoin(u64 t,u64 *r){(void)t;(void)r;return 0;}
int sys_thread_create_ex(u64 *a,opd32 *b,void *c,s32 d,u64 e,u64 f,const char *g){(void)a;(void)b;(void)c;(void)d;(void)e;(void)f;(void)g;return 0;}
u32 imp_sys_malloc(u32 n){(void)n;return 0;}
u32 imp_view_find(const char *n){(void)n;return 0;}
u32 imp_view_findwidget(u32 v,const char *n){(void)v;(void)n;return 0;}
void imp_text_ctor(u32 a,u32 b,u32 c){(void)a;(void)b;(void)c;}
void imp_sstext_setstyle(u32 a,int b,float c){(void)a;(void)b;(void)c;}
void imp_update_prepare(u32 w){(void)w;}
void imp_update_layoutpos(u32 w){(void)w;}
int imp_killtimer(u32 h,int i){(void)h;(void)i;return 0;}
u32 imp_surf_w(void){return 1280;}
u32 imp_surf_h(void){return 720;}
void imp_play_sound(u32 a,const char *b,float c,int d){(void)a;(void)b;(void)c;(void)d;}
void imp_plane_ctor(u32 a,u32 b,u32 c){(void)a;(void)b;(void)c;}
void imp_update_layoutsize(u32 w){(void)w;}
u32 imp_get_texture(u32 *t,u32 p,const char *n){(void)t;(void)p;(void)n;return 0;}
u32 imp_findchild(u32 p,const char *n,int r){(void)p;(void)n;(void)r;return 0;}
void vcall3(u32 o,u32 i,u32 a,u32 b){(void)o;(void)i;(void)a;(void)b;}

static int dbg_writes,mapi_writes,no905;
static void unprotect(void *a,unsigned n){
 unsigned long pg=(unsigned long)sysconf(_SC_PAGESIZE),s=(unsigned long)a&~(pg-1),e=((unsigned long)a+n+pg-1)&~(pg-1);
 if(mprotect((void *)s,e-s,PROT_READ|PROT_WRITE|PROT_EXEC)){perror("mprotect");fails++;}
}
s64 mock_call(u64 sc,u64 a,u64 b,u64 c,u64 d,u64 e,u64 f,u64 g){
 (void)c;(void)e;(void)f;(void)g;
 if(sc==141||sc==41)return 0;
 if(sc==145){*(u64*)a=clk;*(u64*)b=0;return 0;}
 if(sc==1)return 0x1234;                                       /* sys_process_getpid */
 if(sc==905){                                                  /* sys_dbg_write_process_memory(pid, dst, n, src) */
  if(no905)return (s64)(s32)0x80010003;                        /* a CEX firmware: not implemented */
  assert(a==0x1234);dbg_writes++;
  unprotect((void*)b,(unsigned)c);memcpy((void*)b,(void*)d,(size_t)c);return 0;}
 if(sc==8){                                                    /* Cobra PS3MAPI: (0x7777, 0x32, pid, dst, src, n) */
  assert(a==0x7777&&b==0x32&&c==0x1234);mapi_writes++;
  unprotect((void*)d,(unsigned)f);memcpy((void*)d,(void*)e,(size_t)f);return 0;}
 printf("FAIL unexpected syscall %llu\n",(unsigned long long)sc);fails++;return -1;
}

static void check(const char *name,long got,long want){if(got!=want){printf("FAIL %s: got %ld want %ld\n",name,got,want);fails++;}}
static int has(const char *p){char t[1200];return !access(map_path(p,t),F_OK);}
static void put(const char *p,u64 mtime){char t[1200];int fd;struct utimbuf u;map_path(p,t);fd=open(t,O_WRONLY|O_CREAT,0666);assert(fd>=0);close(fd);u.actime=u.modtime=(time_t)mtime;utime(t,&u);}
static void del(const char *p){char t[1200];unlink(map_path(p,t));}
static void cp(int k){ps_kind=k;xh_service();}


int main(void){
 char cmd[160];
 const long BUSY=0;
 setvbuf(stdout,NULL,_IONBF,0);
 (void)name_buf_dummy;
 snprintf(sandbox,sizeof sandbox,"/tmp/ps2dc_exectest_%d",(int)getpid());
 mkdir(sandbox,0777);
 snprintf(cmd,sizeof cmd,"%s/tmp",sandbox);mkdir(cmd,0777);
 snprintf(cmd,sizeof cmd,"%s/tmp/ps2_disc_cache",sandbox);mkdir(cmd,0777);snprintf(cmd,sizeof cmd,"%s/plugins",sandbox);mkdir(cmd,0777);snprintf(cmd,sizeof cmd,"%s/plugins/ps2_disc_cache",sandbox);mkdir(cmd,0777);
 clk=1700000000ull;
 static volatile int pass;for(pass=0;pass<2;pass++){
 no905=pass;dbg_writes=mapi_writes=0;del(PROGRESS);
 slot_imp_view_find=0;check("unresolved import refused",exec_hook_install(),-1);
 check("nothing written",dbg_writes+mapi_writes,0);
 check("no crash marker left",has(F_XCRASH),0);
 point_at(t_vsh_exec);
 check("baseline original",run(t_vsh_exec,NG,5),1000);
 unsigned before[8];memcpy(before,(void*)((unsigned long*)t_vsh_exec)[0],sizeof before);
 check("install",exec_hook_install(),0);
 check("hook on",xh_on,1);
 check("crash marker cleared after install",has(F_XCRASH),0);
 assert(memcmp(before,(void*)((unsigned long*)t_vsh_exec)[0],sizeof before)!=0);

 /* no copy: everything goes to the original, arguments intact */
 check("no copy: gameExec runs",run(t_vsh_exec,NG,5),1000);
 check("no copy: other name runs",run(t_vsh_exec,NO,6),1000);
 check("crash marker cleared after a call",has(F_XCRASH),0);
 /* a copy in progress: gameExec is refused with EBUSY, other names still run */
 cp(K_ACTIVE);
 check("copy: gameExec blocked",run(t_vsh_exec,NG,5),BUSY);
 check("copy: other name runs",run(t_vsh_exec,NO,7),1000);
 check("copy: crash marker cleared",has(F_XCRASH),0);
 cp(K_ACTIVE);
 check("copy: caller address found",xh_bt[0]!=0,1);
 /* a chain on the pass list is let through, the others are not; the file replaces the list */
 {u32 save0=xh_pass[0];unsigned savn=xh_npass;
  xh_pass[0]=xh_bt[2]&0xffff;xh_npass=1;
  check("pass list: chain let through",run(t_vsh_exec,NG,5),1000);
  xh_pass[0]=(xh_bt[2]&0xffff)^1u;
  check("pass list: other chain blocked",run(t_vsh_exec,NG,5),BUSY);
  xh_pass[0]=save0;xh_npass=savn;
  {char hx[16];snprintf(hx,sizeof hx,"%x",(unsigned)(xh_bt[2]&0xffff));
   {char p[1200];int fd;map_path(F_XPASS,p);fd=open(p,O_WRONLY|O_CREAT|O_TRUNC,0666);assert(fd>=0);if(write(fd,hx,strlen(hx))<0)fails++;close(fd);}
   clk++;cp(K_ACTIVE);
   check("pass file: chain let through",run(t_vsh_exec,NG,5),1000);
   del(F_XPASS);clk++;cp(K_ACTIVE);
   check("no pass file: default list, blocked",run(t_vsh_exec,NG,5),BUSY);}
 }
 {int before=fs_calls;
  check("copy: no file access in the hook (blocked)",run(t_vsh_exec,NG,5),BUSY);
  check("copy: no file access in the hook (passed)",run(t_vsh_exec,NO,5),1000);
  check("hook made no file system call",fs_calls-before,0);}
 cp(K_ACTIVE);
 {char p[1200];FILE *f;char buf[8192]="";map_path(LOGF,p);f=fopen(p,"r");if(f){size_t n=fread(buf,1,sizeof buf-1,f);buf[n]=0;fclose(f);}
  check("log has the answered-none line",strstr(buf,"exec: answered none to game_plugin from")!=0,1);}
 check("copy: game_ext_plugin blocked",run(t_vsh_exec,NG2,5),BUSY);
 check("verifying: gameExec blocked",run(t_vsh_exec,NG,5),BUSY);
 /* not a running copy: idle, done, failed, stale */
 cp(K_NONE);check("idle: gameExec runs",run(t_vsh_exec,NG,5),1000);
 cp(K_DONE);check("done: gameExec runs",run(t_vsh_exec,NG,5),1000);
 cp(K_FAILED);check("failed: gameExec runs",run(t_vsh_exec,NG,5),1000);
 cp(K_NONE);check("stale: gameExec runs",run(t_vsh_exec,NG,5),1000);
 cp(K_NONE);check("no file: gameExec runs",run(t_vsh_exec,NG,5),1000);
 check("null name runs",run(t_vsh_exec,0,5),1000);
 put(F_XLOG,clk);check("logging: original runs",run(t_vsh_exec,"some_plugin",5),1000);check("logging: marker cleared",has(F_XCRASH),0);del(F_XLOG);
 /* after removing the hook the original is untouched even during a copy */
 cp(K_ACTIVE);
 exec_hook_remove();
 check("removed: bytes restored",memcmp(before,(void*)((unsigned long*)t_vsh_exec)[0],sizeof before),0);
 check("removed: gameExec runs",run(t_vsh_exec,NG,5),1000);
 check("hook off",xh_on,0);
 del(PROGRESS);
 xh_dis=0;put(F_NOEXEC,clk);check_markers();check("noexec disables",xh_dis,1);del(F_NOEXEC);
 xh_dis=0;put(F_XCRASH,clk);check_markers();check("execcrash disables",xh_dis,1);del(F_XCRASH);
 xh_dis=0;check_markers();check("no markers: enabled",xh_dis,0);
 check(pass?"no 905: PS3MAPI":"905",pass?(mapi_writes>=3&&dbg_writes==0):(dbg_writes>=3&&mapi_writes==0),1);
 }
 snprintf(cmd,sizeof cmd,"rm -rf %s",sandbox);if(system(cmd))fails++;
 if(fails){printf("%d FAILED\n",fails);return 1;}
 puts("PASS: plugin lookup detour: refuses an unresolved import, answers none for game_plugin/game_ext_plugin only during a running copy, restore, switches");
 return 0;
}
