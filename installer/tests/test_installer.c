/* Host test of installer/src/ins.h with a mock of the file functions: the paths /dev_hdd0 and /dev_blind live in a folder.
 * Run by run_tests.sh, which makes the payload and the files with tests/make_rco_fixtures.py first. */
#define _GNU_SOURCE
#include <assert.h>
#include <stdarg.h>
#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
typedef uint8_t u8;typedef uint16_t u16;typedef uint32_t u32;typedef uint64_t u64;typedef int32_t s32;typedef int64_t s64;
typedef struct {s32 st_mode,st_uid,st_gid;u64 at_,mt_,ct_;u64 st_size,st_blksize;} sysFSStat;   /* (st_atime.. are macros of sys/stat.h) */
typedef struct {u8 d_type,d_namlen;char d_name[256];} sysFSDirent;
#define SYS_O_RDONLY 0
#define SYS_O_WRONLY 1
#define SYS_O_CREAT 0100
#define SYS_O_TRUNC 001000
static const char *SB;
static char *mp(const char *p,char *b) {if(strncmp(p,"/dev_",5)){snprintf(b,1300,"%s",p);return b;}snprintf(b,1300,"%s%s",SB,p);return b;}   /* the disks live in SB; other paths are the host's */
static int fail_rename_rco,mount_fails,mounted,fail_write_rco,no_overwrite,fail_boot_rename;
s32 sysLv2FsOpen(const char *p,s32 f,s32 *fd,u32 m,const void *a,u64 s){char b[1300];(void)a;(void)s;
 int fl=(f&1)?O_WRONLY:O_RDONLY;if(f&0100)fl|=O_CREAT;if(f&001000)fl|=O_TRUNC;
 if(!strncmp(p,"/dev_blind",10)&&!mounted)return -1;
 if(fail_write_rco&&strstr(p,"system_plugin.rco.tmp")&&(f&1))return -1;
 *fd=open(mp(p,b),fl,m?m:0666);return *fd<0?-1:0;}
s32 sysLv2FsRead(s32 fd,void *b,u64 n,u64 *o){ssize_t r=read(fd,b,n);if(r<0)return -1;*o=(u64)r;return 0;}
s32 sysLv2FsWrite(s32 fd,const void *b,u64 n,u64 *o){ssize_t r=write(fd,b,n);if(r<0)return -1;*o=(u64)r;return 0;}
s32 sysLv2FsClose(s32 fd){return close(fd);}
s32 sysLv2FsFsync(s32 fd){return fsync(fd);}
s32 sysLv2FsStat(const char *p,sysFSStat *s){char b[1300];struct stat st;if(stat(mp(p,b),&st))return -1;memset(s,0,sizeof *s);s->st_size=(u64)st.st_size;return 0;}
s32 sysLv2FsMkdir(const char *p,s32 m){char b[1300];return mkdir(mp(p,b),(mode_t)m);}
s32 sysLv2FsUnlink(const char *p){char b[1300];return unlink(mp(p,b));}
s32 sysLv2FsRename(const char *a,const char *c){char b[1300],d[1300];struct stat sb;if(fail_rename_rco&&strstr(c,"system_plugin.rco")&&!strstr(c,"backup"))return -1;
 if(fail_boot_rename&&strstr(c,"boot_plugins.txt")&&!strstr(c,".tmp")&&!strstr(c,".bak"))return -1;   /* the new boot_plugins.txt never gets in */
 if(no_overwrite&&!stat(mp(c,d),&sb))return -1;                                                       /* like the console: no rename over a file that exists */
 return rename(mp(a,b),mp(c,d));}
s32 sysLv2FsLSeek64(s32 fd,s64 o,s32 w,u64 *r){off_t x=lseek(fd,o,w);if(x<0)return -1;*r=(u64)x;return 0;}
static DIR *dirs[8];
s32 sysLv2FsOpenDir(const char *p,s32 *fd){char b[1300];for(int i=0;i<8;i++)if(!dirs[i]){dirs[i]=opendir(mp(p,b));if(!dirs[i])return -1;*fd=i;return 0;}return -1;}
s32 sysLv2FsReadDir(s32 fd,sysFSDirent *e,u64 *n){struct dirent *d=readdir(dirs[fd]);if(!d){*n=0;return 0;}memset(e,0,sizeof *e);strncpy(e->d_name,d->d_name,255);*n=1;return 0;}
s32 sysLv2FsCloseDir(s32 fd){closedir(dirs[fd]);dirs[fd]=0;return 0;}
#define INS_PAYLOAD "/dev_hdd0/payload"
static int do_mount(void){if(mount_fails)return -1;mounted=1;return 0;}
static int do_umount(void){mounted=0;return 0;}
#define INS_MOUNT() do_mount()
#define INS_UMOUNT() do_umount()
#include "../src/ins.h"

static void sh(const char *fmt,...) {char c[3000];va_list a;va_start(a,fmt);vsnprintf(c,sizeof c,fmt,a);va_end(a);assert(!system(c));}
static char *slurp(const char *p,u32 *n) {char b[1300];FILE *f=fopen(mp(p,b),"rb");if(!f)return 0;fseek(f,0,SEEK_END);*n=(u32)ftell(f);fseek(f,0,SEEK_SET);char *d=malloc(*n+1);assert(fread(d,1,*n,f)==*n);d[*n]=0;fclose(f);return d;}
static void put(const char *p,const char *t) {char b[1300];FILE *f=fopen(mp(p,b),"wb");assert(f);fputs(t,f);fclose(f);}
static void same(const char *a,const char *b) {u32 n1,n2;char *x=slurp(a,&n1),*y=slurp(b,&n2);assert(x&&y&&n1==n2&&!memcmp(x,y,n1));free(x);free(y);}
static int has(const char *p) {char b[1300];return !access(mp(p,b),F_OK);}

int main(int argc,char **argv) {
 /* argv[1]: sandbox, argv[2]: the payload made by build_payload.py, argv[3]: a RCO without our sounds (stock), argv[4]: the same with them (patched) */
 assert(argc>=5);SB=argv[1];
 sh("rm -rf %s && mkdir -p %s/dev_hdd0/tmp %s/dev_blind/vsh/resource && cp -r %s %s/dev_hdd0/payload",SB,SB,SB,argv[2],SB);
 {char t[1300];snprintf(t,sizeof t,"%s/dev_hdd0/payload/rco",SB);}
 /* ---- boot_plugins.txt ---- */
 {char o[600];int ch;int n;
  n=ins_boot_text("",0,o,600,1,&ch);assert(ch&&n==(int)strlen("/dev_hdd0/plugins/ps2_disc_cache.sprx\n")&&!memcmp(o,"/dev_hdd0/plugins/ps2_disc_cache.sprx\n",n));
  {const char *in="/dev_hdd0/plugins/webftp_server.sprx\n";n=ins_boot_text(in,strlen(in),o,600,1,&ch);assert(ch&&n==(int)(strlen(in)+38));assert(!memcmp(o,in,strlen(in)));}
  {const char *in="/dev_hdd0/plugins/webftp_server.sprx";n=ins_boot_text(in,strlen(in),o,600,1,&ch);o[n]=0;assert(ch&&!strcmp(o,"/dev_hdd0/plugins/webftp_server.sprx\n/dev_hdd0/plugins/ps2_disc_cache.sprx\n"));}
  {const char *in="/dev_hdd0/plugins/a.sprx\r\n/dev_hdd0/plugins/ps2dc_overlay.sprx\r\n";n=ins_boot_text(in,strlen(in),o,600,1,&ch);o[n]=0;assert(ch&&!strcmp(o,"/dev_hdd0/plugins/a.sprx\r\n/dev_hdd0/plugins/ps2_disc_cache.sprx\r\n"));}   /* the old overlay line goes, CRLF kept */
  {const char *in="/x/a.sprx\n/dev_hdd0/plugins/ps2_disc_cache.sprx\n/x/b.sprx\n";n=ins_boot_text(in,strlen(in),o,600,1,&ch);assert(!ch&&n==(int)strlen(in)&&!memcmp(o,in,n));}   /* already there: untouched */
  {const char *in="/x/a.sprx\n/dev_hdd0/plugins/ps2_disc_cache.sprx\n/x/b.sprx\n/dev_hdd0/plugins/PS2_DISC_CACHE.SPRX  \n";n=ins_boot_text(in,strlen(in),o,600,1,&ch);o[n]=0;assert(ch&&!strcmp(o,"/x/a.sprx\n/dev_hdd0/plugins/ps2_disc_cache.sprx\n/x/b.sprx\n"));}   /* a duplicate goes */
  {const char *in="/x/a.sprx\n/dev_hdd0/plugins/ps2_disc_cache.sprx\n/x/b.sprx\n";n=ins_boot_text(in,strlen(in),o,600,0,&ch);o[n]=0;assert(ch&&!strcmp(o,"/x/a.sprx\n/x/b.sprx\n"));}
  {const char *in="/x/a.sprx\n";n=ins_boot_text(in,strlen(in),o,600,0,&ch);assert(!ch&&n==(int)strlen(in));}
  assert(ins_boot_text("x",1,o,50,1,&ch)==-1);
  printf("ok boot_plugins.txt\n");}
 /* ---- sha1 ---- */
 {char h[41];sha1_hex((const u8*)"abc",3,h);assert(!strcmp(h,"a9993e364706816aba3e25717850c26c9cd0d89d"));
  sha1_hex((const u8*)"",0,h);assert(!strcmp(h,"da39a3ee5e6b4b0d3255bfef95601890afd80709"));
  {u8 big[1000];memset(big,'a',sizeof big);sha1_hex(big,1000,h);assert(!strcmp(h,"291e9a6c66994949b57ba5e650361e98fc36b1ba"));}
  printf("ok sha1\n");}
 /* ---- the signature of the console's RCO against the payload's (stock = the patched one without our names) ---- */
 {unsigned m;u64 s1,x1;u32 c1;char cmd[2000];
  sh("cp %s %s/dev_blind/vsh/resource/system_plugin.rco",argv[3],SB);
  do_mount();assert(rco_probe_sig(INS_RCO,ins_win,&m,&s1,&x1,&c1)==1&&m==0&&c1==273);do_umount();
  assert(has("/dev_hdd0/payload/rco/4.93.sig"));
  (void)cmd;
  printf("ok signature of the stock RCO (273 names)\n");}

 /* ---- install, Lite: plugin, data, boot; the RCO is not touched ---- */
 /* a file system that refuses to rename over an existing file (as the console does): boot_plugins.txt is still updated, nothing is left behind */
 {ins_rep r;sh("rm -rf %s/dev_hdd0/plugins %s/dev_hdd0/boot_plugins.txt*",SB,SB);
  put("/dev_hdd0/boot_plugins.txt","/dev_hdd0/plugins/webftp_server.sprx\n");
  no_overwrite=1;ins_install(0,&r);no_overwrite=0;assert(!r.err&&r.boot==1);
  {u32 n;char *t=slurp("/dev_hdd0/boot_plugins.txt",&n);assert(!strcmp(t,"/dev_hdd0/plugins/webftp_server.sprx\n/dev_hdd0/plugins/ps2_disc_cache.sprx\n"));free(t);}
  {char pth[1300];struct stat sb;snprintf(pth,sizeof pth,"%s/dev_hdd0/boot_plugins.txt.tmp",SB);assert(stat(pth,&sb));snprintf(pth,sizeof pth,"%s/dev_hdd0/boot_plugins.txt.bak",SB);assert(stat(pth,&sb));}   /* no .tmp or .bak left */
  /* and when the new file cannot take its place at all: the old boot_plugins.txt is back as it was, and the error says which step */
  sh("rm -rf %s/dev_hdd0/plugins %s/dev_hdd0/boot_plugins.txt*",SB,SB);
  put("/dev_hdd0/boot_plugins.txt","/dev_hdd0/plugins/webftp_server.sprx\n");
  fail_boot_rename=1;ins_install(0,&r);fail_boot_rename=0;assert(r.err&&strstr(r.note,"boot_plugins.txt")&&strstr(r.note,"code -15"));
  {u32 n;char *t=slurp("/dev_hdd0/boot_plugins.txt",&n);assert(!strcmp(t,"/dev_hdd0/plugins/webftp_server.sprx\n"));free(t);}
  printf("ok boot_plugins.txt where rename over a file is refused\n");}
 {ins_rep r;sh("rm -rf %s/dev_hdd0/plugins %s/dev_hdd0/boot_plugins.txt",SB,SB);
  put("/dev_hdd0/boot_plugins.txt","/dev_hdd0/plugins/webftp_server.sprx\n");
  ins_install(0,&r);assert(!r.err&&r.plugin&&r.data==2&&r.boot==1&&r.rco==R_NONE);
  same("/dev_hdd0/payload/ps2_disc_cache.sprx","/dev_hdd0/plugins/ps2_disc_cache.sprx");
  same("/dev_hdd0/payload/ps2_disc_cache/lang.txt","/dev_hdd0/plugins/ps2_disc_cache/lang.txt");
  {u32 n;char *t=slurp("/dev_hdd0/boot_plugins.txt",&n);assert(!strcmp(t,"/dev_hdd0/plugins/webftp_server.sprx\n/dev_hdd0/plugins/ps2_disc_cache.sprx\n"));free(t);}
  same(argv[3],"/dev_blind/vsh/resource/system_plugin.rco");assert(!has("/dev_hdd0/plugins/ps2_disc_cache/backup/system_plugin.rco"));
  ins_install(0,&r);assert(!r.err&&r.boot==0);                                     /* again: nothing new in boot_plugins.txt */
  printf("ok install Lite\n");}
 /* ---- install, Full ---- */
 {ins_rep r;
  ins_install(1,&r);assert(!r.err&&r.rco==R_PATCHED);
  same(argv[4],"/dev_blind/vsh/resource/system_plugin.rco");
  same(argv[3],"/dev_hdd0/plugins/ps2_disc_cache/backup/system_plugin.rco");     /* the copy of the original */
  assert(!has("/dev_blind/vsh/resource/system_plugin.rco.tmp")&&!mounted);
  ins_install(1,&r);assert(!r.err&&r.rco==R_HAD);                                   /* already has the sounds */
  same(argv[3],"/dev_hdd0/plugins/ps2_disc_cache/backup/system_plugin.rco");     /* the backup is still the original */
  printf("ok install Full (backup, replace, again)\n");}
 /* ---- uninstall: the original comes back and the plugin goes ---- */
 {ins_rep r;ins_uninstall(&r);assert(!r.err&&r.rco==R_RESTORED&&r.plugin&&r.boot==1);
  same(argv[3],"/dev_blind/vsh/resource/system_plugin.rco");assert(!has("/dev_hdd0/plugins/ps2_disc_cache/backup/system_plugin.rco"));
  assert(!has("/dev_hdd0/plugins/ps2_disc_cache.sprx")&&has("/dev_hdd0/plugins/ps2_disc_cache/lang.txt"));
  {u32 n;char *t=slurp("/dev_hdd0/boot_plugins.txt",&n);assert(!strcmp(t,"/dev_hdd0/plugins/webftp_server.sprx\n"));free(t);}
  ins_uninstall(&r);assert(!r.err&&r.rco==R_NONE&&r.boot==0&&!r.plugin);          /* again: nothing left to do */
  printf("ok uninstall\n");}
 /* ---- an RCO that is not the one of the payload: not touched (Lite is installed) ---- */
 {ins_rep r;sh("cp %s %s/dev_blind/vsh/resource/system_plugin.rco",argv[5],SB);
  ins_install(1,&r);assert(!r.err&&r.plugin&&r.rco==R_UNSUPPORTED);
  {char t[1300];snprintf(t,sizeof t,"cmp %s %s/dev_blind/vsh/resource/system_plugin.rco",argv[5],SB);assert(!system(t));}
  assert(!has("/dev_hdd0/plugins/ps2_disc_cache/backup/system_plugin.rco"));
  printf("ok an unknown RCO is left alone\n");}
 /* ---- failures: the flash cannot be opened; the write fails (the original stays) ---- */
 {ins_rep r;sh("cp %s %s/dev_blind/vsh/resource/system_plugin.rco",argv[3],SB);
  mount_fails=1;ins_install(1,&r);assert(r.err&&r.plugin&&r.rco==R_ERROR);mount_fails=0;same(argv[3],"/dev_blind/vsh/resource/system_plugin.rco");
  fail_write_rco=1;ins_install(1,&r);assert(r.err&&r.rco==R_ERROR);fail_write_rco=0;same(argv[3],"/dev_blind/vsh/resource/system_plugin.rco");
  fail_rename_rco=1;ins_install(1,&r);assert(r.err&&r.rco==R_ERROR);fail_rename_rco=0;same(argv[3],"/dev_blind/vsh/resource/system_plugin.rco");
  assert(!has("/dev_blind/vsh/resource/system_plugin.rco.tmp"));
  /* no payload sprx: nothing at all is done */
  sh("rm -f %s/dev_hdd0/payload/ps2_disc_cache.sprx",SB);ins_install(1,&r);assert(r.err&&!r.plugin);
  printf("ok failures leave the original\n");}
 /* ---- a "plugin" that is not a signed SPRX (the RCO by mistake): not installed ---- */
 {ins_rep r;sh("cp %s %s/dev_hdd0/payload/ps2_disc_cache.sprx && rm -f %s/dev_hdd0/plugins/ps2_disc_cache.sprx",argv[3],SB,SB);
  ins_install(0,&r);assert(r.err&&!r.plugin&&!has("/dev_hdd0/plugins/ps2_disc_cache.sprx"));
  printf("ok a payload that is not a SPRX is refused\n");}
 /* ---- uninstall without a backup, with our sounds in the RCO ---- */
 {ins_rep r;sh("cp %s %s/dev_blind/vsh/resource/system_plugin.rco && rm -rf %s/dev_hdd0/plugins/ps2_disc_cache/backup",argv[4],SB,SB);
  ins_uninstall(&r);assert(!r.err&&r.rco==R_NOBACKUP);same(argv[4],"/dev_blind/vsh/resource/system_plugin.rco");
  printf("ok uninstall without backup\n");}
 printf("all installer tests passed\n");
 return 0;
}
