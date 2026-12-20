/* The logic of the installer: files, boot_plugins.txt, and the replacement of system_plugin.rco. GPL-3.0-or-later.
 * Only what is needed from the system comes through sysLv2Fs* (so the tests run it on the host with a mock) and INS_MOUNT /
 * INS_UMOUNT (/dev_blind). The caller includes the system headers (u8.. types, sys/file.h, string.h, stdlib.h) first. */
#ifndef INS_H
#define INS_H
#ifndef INS_PAYLOAD
#define INS_PAYLOAD "/dev_hdd0/game/PS2DCINST/USRDIR/payload"
#endif
#define INS_PLUGINS "/dev_hdd0/plugins"
#define INS_SPRX INS_PLUGINS "/ps2_disc_cache.sprx"
#define INS_DATA INS_PLUGINS "/ps2_disc_cache"
#define INS_BACKUP_DIR INS_DATA "/backup"
#define INS_BACKUP INS_BACKUP_DIR "/system_plugin.rco"
#ifndef INS_BOOT
#define INS_BOOT "/dev_hdd0/boot_plugins.txt"
#endif
#ifndef INS_RCO
#define INS_RCO "/dev_blind/vsh/resource/system_plugin.rco"
#endif
#ifndef INS_MOUNT
#define INS_MOUNT() 0
#define INS_UMOUNT() 0
#endif
static u32 slen(const char *s) {u32 n=0;while(s[n])n++;return n;}   /* rco.h needs it */
#include "../../src/rco.h"
#include "sha1.h"

enum {R_NONE=0,R_PATCHED=1,R_HAD=2,R_UNSUPPORTED=3,R_ERROR=4,R_RESTORED=5,R_NOBACKUP=6};
typedef struct {
 int plugin;     /* 1 the plugin file was copied (install) or removed (uninstall) */
 int data;       /* number of files copied to the plugin folder */
 int boot;       /* 1 boot_plugins.txt changed, 0 it was already right */
 int rco;        /* R_*: what happened to system_plugin.rco */
 int err;        /* 1: something failed (the report tells what) */
 char note[160]; /* detail of the failure */
} ins_rep;
static u8 ins_win[RCO_WIN];

static int ins_exists(const char *p) {sysFSStat st;return !sysLv2FsStat(p,&st);}
static void ins_note(ins_rep *r,const char *a,const char *b) {
 unsigned n=0;
 while(a[n]&&n<sizeof r->note-1){r->note[n]=a[n];n++;}
 for(unsigned i=0;b&&b[i]&&n<sizeof r->note-1;i++)r->note[n++]=b[i];
 r->note[n]=0;r->err=1;
}
/* A note with a number at the end ("... (code -15)"), so installer.log and the screen say what failed. */
static void ins_note_code(ins_rep *r,const char *a,int code) {
 char t[200];unsigned n=0;char d[16];unsigned m=0;unsigned v=(unsigned)(code<0?-code:code);
 while(a[n]&&n<sizeof t-30){t[n]=a[n];n++;}
 t[n++]=' ';t[n++]='(';t[n++]='c';t[n++]='o';t[n++]='d';t[n++]='e';t[n++]=' ';
 if(code<0)t[n++]='-';
 do{d[m++]=(char)('0'+v%10);v/=10;}while(v&&m<sizeof d);
 while(m)t[n++]=d[--m];
 t[n++]=')';t[n++]='.';t[n]=0;
 ins_note(r,t,0);
}
static int ins_read(const char *p,u8 **buf,u32 *len) {
 sysFSStat st;s32 fd;u64 got;u8 *b;u32 n,o=0;
 if(sysLv2FsStat(p,&st))return -1;
 n=(u32)st.st_size;
 b=(u8*)malloc(n?n:1);
 if(!b)return -2;
 if(sysLv2FsOpen(p,SYS_O_RDONLY,&fd,0,0,0)){free(b);return -1;}
 while(o<n){got=0;if(sysLv2FsRead(fd,b+o,n-o,&got)||!got){sysLv2FsClose(fd);free(b);return -3;}o+=(u32)got;}
 sysLv2FsClose(fd);
 *buf=b;*len=n;return 0;
}
static int ins_write(const char *p,const u8 *b,u32 n) {
 s32 fd;u64 w;u32 o=0;
 if(sysLv2FsOpen(p,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_TRUNC,&fd,0666,0,0))return -1;
 while(o<n){w=0;if(sysLv2FsWrite(fd,b+o,n-o,&w)||!w){sysLv2FsClose(fd);return -2;}o+=(u32)w;}
 sysLv2FsFsync(fd);sysLv2FsClose(fd);
 return 0;
}
/* The file p gets the bytes b: written to p.tmp first, read back and compared, then renamed over p. p is never half written.
 * Returns 0, or <0: -1 p.tmp could not be written, -2 it did not read back the same, -3 (keep) the old file could not be read,
 * -4 (keep) its backup p.bak could not be written, -5 (keep) the new file could not be put in place (the old one was put back),
 * -6 the new file could not be put in place. */
static int ins_put2(const char *p,const u8 *b,u32 n,int keep) {
 char t[300];u8 *c=0;u32 cl=0;unsigned i=0;
 while(p[i]&&i<sizeof t-5){t[i]=p[i];i++;}
 t[i++]='.';t[i++]='t';t[i++]='m';t[i++]='p';t[i]=0;
 if(ins_write(t,b,n)){sysLv2FsUnlink(t);return -1;}
 if(ins_read(t,&c,&cl)||cl!=n||memcmp(c,b,n)){if(c)free(c);sysLv2FsUnlink(t);return -2;}
 free(c);
 if(sysLv2FsRename(t,p)){
  if(keep){
   /* System files. The PS3's file system may refuse to rename over a file that exists (the plain rename above then fails), and the old
    * file must not be removed unless the way back is safe: its bytes are kept in memory and in p.bak first, and put back if the new
    * file cannot take its place. */
   u8 *old=0;u32 ol=0;char bk[300];unsigned k=0;
   while(p[k]&&k<sizeof bk-5){bk[k]=p[k];k++;}
   bk[k++]='.';bk[k++]='b';bk[k++]='a';bk[k++]='k';bk[k]=0;
   if(ins_read(p,&old,&ol)){sysLv2FsUnlink(t);return -3;}
   if(ins_write(bk,old,ol)){free(old);sysLv2FsUnlink(bk);sysLv2FsUnlink(t);return -4;}
   sysLv2FsUnlink(p);
   if(sysLv2FsRename(t,p)){
    ins_write(p,old,ol);                                  /* the old file back, as it was */
    free(old);sysLv2FsUnlink(t);return -5;
   }
   free(old);sysLv2FsUnlink(bk);
   return 0;
  }
  sysLv2FsUnlink(p);if(sysLv2FsRename(t,p)){sysLv2FsUnlink(t);return -6;}
 }
 return 0;
}
static int ins_put(const char *p,const u8 *b,u32 n) {return ins_put2(p,b,n,0);}
static int ins_putk(const char *p,const u8 *b,u32 n) {return ins_put2(p,b,n,1);}
static void ins_mkdirs(const char *p) {
 char t[300];unsigned i;
 for(i=0;p[i]&&i<sizeof t-1;i++){t[i]=p[i];if(p[i+1]=='/'||!p[i+1]){t[i+1]=0;if(i>0)sysLv2FsMkdir(t,0777);}}
}
static int ins_copy(const char *from,const char *to) {
 u8 *b;u32 n;int rc=ins_read(from,&b,&n);
 if(rc)return rc;
 rc=ins_put(to,b,n);free(b);return rc;
}
static int ins_each(const char *dir,int (*fn)(const char *name,void *ctx),void *ctx) {
 s32 fd;sysFSDirent e;u64 n;
 if(sysLv2FsOpenDir(dir,&fd))return -1;
 for(;;){n=0;if(sysLv2FsReadDir(fd,&e,&n)||!n)break;if(e.d_name[0]=='.')continue;if(fn(e.d_name,ctx))break;}
 sysLv2FsCloseDir(fd);
 return 0;
}

/* ---- boot_plugins.txt ---- */
static int ins_ends(const char *l,unsigned n,const char *suffix) {
 unsigned m=slen(suffix);
 if(n<m)return 0;
 for(unsigned i=0;i<m;i++){char c=l[n-m+i];if(c>='A'&&c<='Z')c=(char)(c+32);if(c!=suffix[i])return 0;}
 return 1;
}
/* Our line (/dev_hdd0/plugins/ps2_disc_cache.sprx) is kept once, or added (add=1), or removed (add=0); the line of the old
 * separate overlay (ps2dc_overlay.sprx) is always removed; every other line stays as it is. Returns the length written to out
 * (cap is at least inlen+100), -1 if out is too small. *changed says if the text is different. */
static int ins_boot_text(const char *in,u32 il,char *out,u32 cap,int add,int *changed) {
 u32 o=0,p=0;int seen=0,crlf=0;
 *changed=0;
 if(cap<il+100)return -1;
 for(u32 i=0;i+1<il;i++)if(in[i]=='\r'&&in[i+1]=='\n'){crlf=1;break;}
 while(p<il){
  u32 s=p,e=p,t;
  while(e<il&&in[e]!='\n')e++;
  t=e;
  if(e<il)e++;                                            /* e: after the line break */
  {u32 te=t;while(te>s&&(in[te-1]=='\r'||in[te-1]==' '||in[te-1]=='\t'))te--;
   int drop=0;
   if(ins_ends(in+s,te-s,"ps2dc_overlay.sprx"))drop=1;
   else if(ins_ends(in+s,te-s,"/ps2_disc_cache.sprx")){if(!add||seen)drop=1;seen=1;}
   if(drop){*changed=1;p=e;continue;}}
  for(u32 i=s;i<e;i++)out[o++]=in[i];
  p=e;
 }
 if(add&&!seen){
  if(o&&out[o-1]!='\n'){if(crlf)out[o++]='\r';out[o++]='\n';}
  {const char *l=INS_SPRX;while(*l)out[o++]=*l++;}
  if(crlf)out[o++]='\r';
  out[o++]='\n';
  *changed=1;
 }
 return (int)o;
}
/* add=1: our line is in boot_plugins.txt, add=0: it is not. 1 changed, 0 was already right, <0 error (-2 out of memory or too long,
 * -11 .. -16: the code of ins_put2 minus 10; -1 no memory). */
static int ins_boot(int add) {
 u8 *b=0;u32 n=0;char *o;int ch=0,len,rc;
 if(ins_read(INS_BOOT,&b,&n)){b=0;n=0;}
 o=(char*)malloc(n+128);
 if(!o){if(b)free(b);return -1;}
 len=ins_boot_text(b?(const char*)b:"",n,o,n+128,add,&ch);
 if(b)free(b);
 if(len<0){free(o);return -2;}
 if(ch&&(rc=ins_putk(INS_BOOT,(const u8*)o,(u32)len))){free(o);return -10+rc;}   /* -11 .. -16: see ins_put2 */
 free(o);
 return ch;
}

/* ---- system_plugin.rco ---- */
static u64 ins_hex(const char **p) {
 u64 v=0;
 while(**p==' ')(*p)++;
 for(;;(*p)++){char c=**p;int d;if(c>='0'&&c<='9')d=c-'0';else if(c>='a'&&c<='f')d=c-'a'+10;else break;v=(v<<4)|(u64)d;}
 return v;
}
typedef struct {u64 sum,xr;u32 cnt,size;char sha[41];} ins_sig;
static int ins_sig_parse(const char *t,ins_sig *g) {
 if(t[0]!='v'||t[1]!='1'||t[2]!=' ')return -1;
 t+=3;
 g->sum=ins_hex(&t);g->xr=ins_hex(&t);
 while(*t==' ')t++;
 g->cnt=0;while(*t>='0'&&*t<='9')g->cnt=g->cnt*10+(u32)(*t++-'0');
 while(*t==' ')t++;
 for(int i=0;i<40;i++){if(!*t)return -2;g->sha[i]=*t++;}g->sha[40]=0;
 while(*t==' ')t++;
 g->size=0;while(*t>='0'&&*t<='9')g->size=g->size*10+(u32)(*t++-'0');
 return g->size?0:-3;
}
typedef struct {u64 sum,xr;u32 cnt;char name[64];int found;} ins_find;
static int ins_find_cb(const char *name,void *ctx) {
 ins_find *f=(ins_find*)ctx;unsigned n=slen(name);
 if(n<5||strcmp(name+n-4,".sig"))return 0;
 {char p[300];u8 *b;u32 bl;ins_sig g;unsigned i=0;const char *d=INS_PAYLOAD "/rco/";
  while(d[i]){p[i]=d[i];i++;}
  for(unsigned k=0;name[k]&&i<sizeof p-1;k++){p[i++]=name[k];}
  p[i]=0;
  if(ins_read(p,&b,&bl))return 0;
  {char *t=(char*)malloc(bl+1);if(!t){free(b);return 0;}memcpy(t,b,bl);t[bl]=0;free(b);
   int ok=!ins_sig_parse(t,&g);free(t);
   if(ok&&g.sum==f->sum&&g.xr==f->xr&&g.cnt==f->cnt){
    {unsigned k=0;for(;k<n-4&&k<sizeof f->name-1;k++){f->name[k]=name[k];}f->name[k]=0;}
    f->found=1;return 1;}}}
 return 0;
}
static void ins_rco_install(ins_rep *r) {
 unsigned mask=0;ins_find f;int rc;u8 *cur=0,*neu=0;u32 cl=0,nl=0;
 memset(&f,0,sizeof f);
 if(INS_MOUNT()){r->rco=R_ERROR;ins_note(r,"The system files could not be opened for writing.",0);return;}
 rc=rco_probe_sig(INS_RCO,ins_win,&mask,&f.sum,&f.xr,&f.cnt);
 if(rc<0){r->rco=R_ERROR;ins_note(r,"system_plugin.rco could not be read.",0);goto out;}
 if(mask==7){r->rco=R_HAD;goto out;}                       /* the three sounds are in it already */
 if(rc!=1){r->rco=R_UNSUPPORTED;goto out;}
 ins_each(INS_PAYLOAD "/rco",ins_find_cb,&f);
 if(!f.found){r->rco=R_UNSUPPORTED;goto out;}
 {char p[300],q[300];ins_sig g;u8 *t=0;u32 tl=0;char h[41];
  snprintf(p,sizeof p,INS_PAYLOAD "/rco/%s.sig",f.name);
  if(ins_read(p,&t,&tl)){r->rco=R_ERROR;ins_note(r,"The patched RCO of the installer could not be read.",0);goto out;}
  {char *tx=(char*)malloc(tl+1);memcpy(tx,t,tl);tx[tl]=0;free(t);rc=ins_sig_parse(tx,&g);free(tx);}
  snprintf(q,sizeof q,INS_PAYLOAD "/rco/%s.rco",f.name);
  if(rc||ins_read(q,&neu,&nl)||nl!=g.size){r->rco=R_ERROR;ins_note(r,"The patched RCO of the installer is damaged.",0);goto out;}
  sha1_hex(neu,nl,h);
  if(strcmp(h,g.sha)){r->rco=R_ERROR;ins_note(r,"The patched RCO of the installer is damaged (checksum).",0);goto out;}
 }
 if(ins_read(INS_RCO,&cur,&cl)){r->rco=R_ERROR;ins_note(r,"system_plugin.rco could not be read.",0);goto out;}
 ins_mkdirs(INS_BACKUP_DIR);
 if(!ins_exists(INS_BACKUP)&&ins_putk(INS_BACKUP,cur,cl)){r->rco=R_ERROR;ins_note(r,"The backup of system_plugin.rco could not be made, nothing was changed.",0);goto out;}
 if(ins_putk(INS_RCO,neu,nl)){
  r->rco=R_ERROR;ins_note(r,"system_plugin.rco could not be written.",0);
  ins_putk(INS_RCO,cur,cl);                                 /* put the original back */
  goto out;}
 r->rco=R_PATCHED;
out:
 if(cur)free(cur);
 if(neu)free(neu);
 INS_UMOUNT();
}
/* Puts the RCO of the backup back (if the console's has our sounds). */
static void ins_rco_restore(ins_rep *r) {
 unsigned mask=0,bmask=0;u8 *b=0;u32 bl=0;int rc;
 if(INS_MOUNT()){r->rco=R_ERROR;ins_note(r,"The system files could not be opened for writing.",0);return;}
 rc=rco_probe(INS_RCO,ins_win,&mask);
 if(rc<0||mask==0){r->rco=R_NONE;goto out;}                 /* it has none of our sounds: nothing to undo */
 if(!ins_exists(INS_BACKUP)){r->rco=R_NOBACKUP;goto out;}
 if(ins_read(INS_BACKUP,&b,&bl)||bl<8192||b[0]!='F'||b[1]!='R'||b[2]!='P'||b[3]!=0){r->rco=R_ERROR;ins_note(r,"The backup of system_plugin.rco is not valid; it was not used.",0);goto out;}
 rc=rco_probe(INS_BACKUP,ins_win,&bmask);
 if(rc<0||bmask!=0){r->rco=R_ERROR;ins_note(r,"The backup of system_plugin.rco has our sounds; it was not used.",0);goto out;}
 if(ins_putk(INS_RCO,b,bl)){r->rco=R_ERROR;ins_note(r,"system_plugin.rco could not be restored.",0);goto out;}
 sysLv2FsUnlink(INS_BACKUP);
 r->rco=R_RESTORED;
out:
 if(b)free(b);
 INS_UMOUNT();
}

/* ---- the whole thing ---- */
typedef struct {ins_rep *r;} ins_ctx;
static int ins_data_cb(const char *name,void *ctx) {
 ins_ctx *c=(ins_ctx*)ctx;char a[300],b[300];
 snprintf(a,sizeof a,INS_PAYLOAD "/ps2_disc_cache/%s",name);
 snprintf(b,sizeof b,INS_DATA "/%s",name);
 if(ins_copy(a,b)){ins_note(c->r,"A file could not be copied: ",name);return 1;}
 c->r->data++;
 return 0;
}
/* full=1 also puts the three sounds in system_plugin.rco. A failure of the RCO does not stop the rest (the plugin works without it). */
static void ins_install(int full,ins_rep *r) {
 ins_ctx c;
 memset(r,0,sizeof *r);c.r=r;
 if(!ins_exists(INS_PAYLOAD "/ps2_disc_cache.sprx")){ins_note(r,"The installer's files are missing (ps2_disc_cache.sprx).",0);return;}
 ins_mkdirs(INS_PLUGINS);ins_mkdirs(INS_DATA);
 {u8 *h=0;u32 hl=0;int ok;                                  /* a signed SPRX starts with "SCE\0": anything else (an RCO, an unsigned PRX) is not a plugin */
  ok=!ins_read(INS_PAYLOAD "/ps2_disc_cache.sprx",&h,&hl)&&hl>=64&&h[0]=='S'&&h[1]=='C'&&h[2]=='E'&&h[3]==0;
  if(h)free(h);
  if(!ok){ins_note(r,"ps2_disc_cache.sprx in the installer is not a signed SPRX; nothing was installed.",0);return;}}
 if(ins_copy(INS_PAYLOAD "/ps2_disc_cache.sprx",INS_SPRX)){ins_note(r,"The plugin could not be copied to /dev_hdd0/plugins.",0);return;}
 r->plugin=1;
 ins_each(INS_PAYLOAD "/ps2_disc_cache",ins_data_cb,&c);
 if(r->err)return;
 {int b=ins_boot(1);if(b<0){ins_note_code(r,"boot_plugins.txt could not be updated",b);return;}r->boot=b;}
 if(full)ins_rco_install(r);
}
static void ins_uninstall(ins_rep *r) {
 memset(r,0,sizeof *r);
 ins_rco_restore(r);                                       /* first the RCO: if it fails the plugin stays */
 if(r->rco==R_ERROR)return;
 {int b=ins_boot(0);if(b<0){ins_note_code(r,"boot_plugins.txt could not be updated",b);return;}r->boot=b;}
 if(ins_exists(INS_SPRX)){sysLv2FsUnlink(INS_SPRX);r->plugin=1;}
}
#endif
