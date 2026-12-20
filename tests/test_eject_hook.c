/* Runtime test of the detour on the XMB's "Remove Disc" (overlay/overlay.c, overlay/hook_stub_eject.S), the real
 * overlay code, built for ppc64 big-endian and run under qemu-user (see tests/run_eject_hook_test.sh):
 *   - a stand-in for the VSH function is patched by eject_hook_install(), called with a wrong TOC in r2 as paf would,
 *   - with a fresh /dev_hdd0/tmp/ps2dc_mounted the hook creates /dev_hdd0/tmp/ps2dc_eject, returns 0 and does NOT run
 *     the original; without the file, or with an old one, the original runs and returns its own value,
 *   - a function that does not open the optical drive is refused, an unresolved import is refused, and removing the
 *     hook restores the original bytes. */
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

extern unsigned long t_vsh_eject[], t_other_func[], call_badtoc0[];
static char sandbox[128];
static u64 clk;
static int fails;
/* slots the loader would fill */
u32 slot_imp_framework_begin, slot_imp_eject, slot_imp_view_find;
static opd32 vsh_desc;                       /* the export descriptor as the VSH has it: 32-bit {function, TOC} */

static const char *map_path(const char *p,char *out){snprintf(out,1200,"%s%s",sandbox,p+9);return out;}
int sysLv2FsOpen(const char *p,int flags,s32 *fd,u32 mode,const void *a,u64 b){(void)a;(void)b;char t[1200];*fd=open(map_path(p,t),flags,mode);return *fd<0?-errno:0;}
int sysLv2FsClose(s32 fd){return close(fd);}
int sysLv2FsLSeek64(s32 fd,u64 off,s32 dir,u64 *pos){off_t r=lseek(fd,(off_t)off,dir);if(r<0)return -errno;*pos=(u64)r;return 0;}
int sysLv2FsRead(s32 fd,void *p,u64 n,u64 *got){ssize_t r=read(fd,p,n);if(r<0)return -errno;*got=(u64)r;return 0;}
int sysLv2FsWrite(s32 fd,const void *p,u64 n,u64 *got){ssize_t r=write(fd,p,n);if(r<0)return -errno;*got=(u64)r;return 0;}
int sysLv2FsStat(const char *p,sysFSStat *s){char t[1200];return stat(map_path(p,t),s);}
int sysLv2FsUnlink(const char *p){char t[1200];return unlink(map_path(p,t));}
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
static long run(void *opd){return (long)(((long(*)(unsigned long))(void*)call_badtoc0)(((unsigned long*)opd)[0]));}
static void point_at(void *opd){vsh_desc.func=(u32)((unsigned long*)opd)[0];vsh_desc.rtoc=(u32)((unsigned long*)opd)[1];slot_imp_eject=(u32)(unsigned long)&vsh_desc;}

int main(void){
 char cmd[160];
 setvbuf(stdout,NULL,_IONBF,0);
 snprintf(sandbox,sizeof sandbox,"/tmp/ps2dc_ejecttest_%d",(int)getpid());
 mkdir(sandbox,0777);
 snprintf(cmd,sizeof cmd,"%s/tmp",sandbox);mkdir(cmd,0777);
 snprintf(cmd,sizeof cmd,"%s/tmp/ps2_disc_cache",sandbox);mkdir(cmd,0777);snprintf(cmd,sizeof cmd,"%s/plugins",sandbox);mkdir(cmd,0777);snprintf(cmd,sizeof cmd,"%s/plugins/ps2_disc_cache",sandbox);mkdir(cmd,0777);
 clk=1700000000ull;

 static volatile int pass;for(pass=0;pass<2;pass++){del(F_MOUNTED);del(F_EJECT);
 no905=pass;dbg_writes=mapi_writes=0;
 /* the unresolved import and the wrong function are refused and nothing is written */
 slot_imp_eject=0;check("unresolved import refused",eject_hook_install(),-1);
 point_at(t_other_func);check("wrong function refused",eject_hook_install(),-1);
 check("wrong function untouched",run(t_other_func),9);
 check("nothing written",dbg_writes+mapi_writes,0);
 check("no crash marker left",has(F_ECRASH),0);

 /* the VSH function: patch it */
 point_at(t_vsh_eject);
 check("baseline original",run(t_vsh_eject),7);
 unsigned before[8];memcpy(before,(void*)((unsigned long*)t_vsh_eject)[0],sizeof before);
 check("install",eject_hook_install(),0);
 check("hook on",eh_on,1);
 check("crash marker cleared after install",has(F_ECRASH),0);
 assert(memcmp(before,(void*)((unsigned long*)t_vsh_eject)[0],sizeof before)!=0);   /* the code really was changed */

 /* no marker: Remove Disc is the XMB's own, the original runs through the trampoline and returns its value */
 check("no marker: original runs",run(t_vsh_eject),7);
 check("no marker: no request",has(F_EJECT),0);
 check("crash marker cleared after a call",has(F_ECRASH),0);
 /* an old marker (a leftover of a crash) counts as no marker */
 put(F_MOUNTED,clk-MOUNT_FRESH_S-1);
 check("old marker: original runs",run(t_vsh_eject),7);
 check("old marker: no request",has(F_EJECT),0);
 /* a fresh marker: the request is made, the original does not run, the result is 0 */
 put(F_MOUNTED,clk-3);
 check("fresh marker: original not run",run(t_vsh_eject),0);
 check("fresh marker: request made",has(F_EJECT),1);
 check("crash marker cleared after a call (2)",has(F_ECRASH),0);
 put(F_MOUNTED,clk-MOUNT_FRESH_S);                              /* exactly at the limit still counts */
 del(F_EJECT);check("limit: original not run",run(t_vsh_eject),0);check("limit: request made",has(F_EJECT),1);
 /* the plugin took the request and unmounted: marker gone, the original runs again */
 del(F_EJECT);del(F_MOUNTED);
 check("after unmount: original runs",run(t_vsh_eject),7);
 check("after unmount: no request",has(F_EJECT),0);

 /* removing the hook restores the bytes, and then even a fresh marker changes nothing */
 eject_hook_remove();
 check("removed: bytes restored",memcmp(before,(void*)((unsigned long*)t_vsh_eject)[0],sizeof before),0);
 put(F_MOUNTED,clk);
 check("removed: original runs",run(t_vsh_eject),7);
 check("removed: no request",has(F_EJECT),0);
 check("hook off",eh_on,0);

 /* the two switches: the marker files turn it off at the next start */
 eh_dis=0;put(F_NOEJECT,clk);check_markers();check("noeject disables",eh_dis,1);del(F_NOEJECT);
 eh_dis=0;put(F_ECRASH,clk);check_markers();check("ejectcrash disables",eh_dis,1);del(F_ECRASH);
 eh_dis=0;check_markers();check("no markers: enabled",eh_dis,0);

 check(pass?"no 905: written through PS3MAPI":"905: written through 905",pass?(mapi_writes>=3&&dbg_writes==0):(dbg_writes>=3&&mapi_writes==0),1);
 }
 snprintf(cmd,sizeof cmd,"rm -rf %s",sandbox);if(system(cmd))fails++;
 if(fails){printf("%d FAILED\n",fails);return 1;}
 puts("PASS: Remove Disc detour: refuses the wrong function, hooks the VSH one, fresh marker -> ps2dc_eject and no original, old/no marker -> original, restore, switches");
 return 0;
}
