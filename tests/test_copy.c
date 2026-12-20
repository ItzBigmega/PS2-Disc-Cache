#define main identity_test_main
#include "test_identity.c"
#undef main
#include <stdlib.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <errno.h>
#include <sys/mman.h>
#define HOST_TEST
#define REGION_SECTORS 16u      /* 16 regions in the 256-sector test disc */
#define RESUME_BACK 32u
#define F_RCO "/dev_hdd0/tmp/test.rco"      /* the sandbox has no /dev_flash */
#include "../src/plugin.c"
static char sandbox[128];static int part_fd=-1,short_write,corrupt,fail_sync,cancel_reads,no_space,read_calls;
static int scripted_answer=-1;
static int no_disc,eject_after,eject_reads,eject_fails,virt_eject,eject_rc2;
static char sent[8000];static unsigned sent_n;static int sock_rc=7,notified;static char notified_text[300];
static int t_socket(int a,int b,int c){(void)a;(void)b;(void)c;return sock_rc;}
static int t_connect(int s,const void *a,u32 n){(void)s;(void)a;(void)n;return 0;}
static int t_send(int s,const void *p,u32 n,int f){(void)s;(void)f;memcpy(sent+sent_n,p,n);sent_n+=n;sent[sent_n]=0;return (int)n;}
static int t_close(int s){(void)s;return 0;}
static int t_notify(int a,const char *m){(void)a;notified++;strncpy(notified_text,m,sizeof notified_text-1);return 0;}
static void net_on(void){socket_fn=t_socket;connect_fn=t_connect;send_fn=t_send;close_fn=t_close;sent_n=0;sent[0]=0;sock_rc=7;notified=0;}
static u64 corrupt_lo,corrupt_hi=~0ULL;
static u64 mock_time;static int status_opens;
static int big_alloc,allocs,frees;static u64 mock_capacity;static u64 max_read;
static DIR *dirs[16];
static int (*emu_script)(int);static int emu_calls;
static int open_calls,close_calls,eject_calls,eject_rc,open_rc,eject_keeps;static u32 eject_handle;static u64 eject_flag,eject_len;static unsigned char eject_cmd[56];   /* the optical drive: open (600), close (601), insert/eject (616) */
static int emu_always(int n){(void)n;return 1;}                 /* mounted from the first look and it stays */
static int emu_dance(int n){return n<20||n>=140;}               /* webMAN's first-time mount: mounted, then taken away for a while, then mounted again */
static int emu_late(int n){return n>=40;}                       /* the mount takes a second to show */
static int emu_never(int n){(void)n;return 0;}
static int emu_until_unmount(int n){(void)n;return !strstr(sent,"/unmount");}   /* mounted until webMAN is asked to unmount */                  /* never mounted */
static int emu_gone(int n){return n<10;}                        /* mounted, then taken away for good */
static const char *map_path(const char *p,char *out) {snprintf(out,1200,"%s%s",sandbox,p+9);return out;}
int sysLv2FsOpen(const char *p,int flags,s32 *fd,u32 mode,const void *arg,u64 args) {
 (void)arg;(void)args;char b[1200];if(strstr(p,"/progress.txt"))status_opens++;*fd=open(map_path(p,b),flags,mode);
 if(*fd>=0&&strstr(p,".part"))part_fd=*fd;return *fd<0?-errno:0;
}
int sysLv2FsClose(s32 fd){if(fd==part_fd)part_fd=-1;return close(fd);}
int sysLv2FsRead(s32 fd,void *p,u64 n,u64 *got){ssize_t r=read(fd,p,n);if(r<0)return -errno;*got=r;if(corrupt&&fd==part_fd&&r){u64 sec=(u64)(lseek(fd,0,SEEK_CUR)-r)/2048;if(sec>=corrupt_lo&&sec<corrupt_hi)((unsigned char*)p)[0]^=1;}return 0;}
int sysLv2FsWrite(s32 fd,const void *p,u64 n,u64 *got){if(short_write&&fd==part_fd)n/=2;ssize_t r=write(fd,p,n);if(r<0)return -errno;*got=r;return 0;}
int sysLv2FsStat(const char *p,sysFSStat *s){char b[1200];return stat(map_path(p,b),s);}
int sysLv2FsOpenDir(const char *p,s32 *fd){char b[1200];for(int i=0;i<16;i++)if(!dirs[i]){dirs[i]=opendir(map_path(p,b));*fd=i;return dirs[i]?0:-1;}return -1;}
int sysLv2FsReadDir(s32 fd,sysFSDirent *ent,u64 *n){struct dirent *e=readdir(dirs[fd]);*n=!!e;if(e){strcpy(ent->d_name,e->d_name);ent->d_type=e->d_type;}return 0;}
int sysLv2FsCloseDir(s32 fd){int r=closedir(dirs[fd]);dirs[fd]=0;return r;}
int sysLv2FsLSeek64(s32 fd,u64 off,s32 dir,u64 *pos){off_t r=lseek(fd,off,dir);*pos=r;return r<0?-errno:0;}
int sysLv2FsMkdir(const char *p,s32 mode){char b[1200];return mkdir(map_path(p,b),mode);}
int sysLv2FsUnlink(const char *p){char b[1200];return unlink(map_path(p,b));}
int sysLv2FsFsync(s32 fd){return fail_sync&&fd==part_fd?-1:fsync(fd);}
int sysLv2FsRename(const char *p,const char *q){char b[1200],c[1200];return rename(map_path(p,b),map_path(q,c));}
int sysThreadJoin(u64 t,u64 *r){(void)t;(void)r;return 0;}
static u64 fake_ev[8],fake_par[8];static int fake_n;
s64 mock_call(u64 sc,u64 a,u64 b,u64 c,u64 d,u64 e,u64 f,u64 g) {
 (void)a;(void)b;(void)g;
 if(sc==8&&a==0x7023){u8 *o=(u8*)b;int m=emu_script?emu_script(emu_calls++):0;*(s32*)(o+4)=m;if(m)strcpy((char*)(o+8),selected);else o[8]=0;return 0;}   /* emulator state: mounted or not, as scripted */
 if(sc==8&&a==0x7022){assert(d==UINT64_C(0x101000000000006));if(fake_n<8){fake_ev[fake_n]=b;fake_par[fake_n]=c;}fake_n++;return 0;}   /* fake storage event */
 if(sc==8){assert(a==0x7020);*(u32*)b=no_disc?0:0xff61;*(u32*)c=no_disc?0:0xff61;*(u32*)d=0;return 0;}
 if(sc==600){open_calls++;if(!open_rc)*(u32*)c=0x55;return open_rc;}
 if(sc==601){close_calls++;return 0;}
 if(sc==616){int um=strstr(sent,"/unmount")!=0,rc=(um&&eject_rc2)?eject_rc2:eject_rc;eject_calls++;eject_handle=(u32)a;eject_flag=b;eject_len=d;memcpy(eject_cmd,(void*)c,56);
  if(!rc&&!eject_keeps&&!(virt_eject&&!um))no_disc=1;return rc;}   /* virt_eject: while the image is mounted the command goes to Cobra's emulated drive and the real disc stays */   /* a good eject: the disc is gone */
 if(sc==609){if(!mock_capacity)return -1;u8 *o=(u8*)b;memset(o,0,60);u64 sc64=mock_capacity;u32 ss=2048;memcpy(o+40,&sc64,8);memcpy(o+48,&ss,4);return 0;}
 if(sc==348){if(!big_alloc)return -1;void *m=mmap(0,a,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_32BIT,-1,0);if(m==MAP_FAILED)return -1;*(u32*)c=(u32)(u64)m;allocs++;return 0;}
 if(sc==349){frees++;return 0;}
 if(sc==145){*(u64*)a=mock_time;*(u64*)b=0;return 0;}
 if(sc==602&&eject_after&&++eject_reads>=eject_after){no_disc=1;mock_time+=1;}   /* the disc is taken out, a second goes by */
 if(sc==602&&max_read&&d>(u64)max_read){read_calls++;return -5;}
 if(sc==602&&eject_fails&&no_disc){read_calls++;*(u32*)f=0;return -5;}   /* a drive with no disc: the read fails */
 if(sc==602){read_calls++;if(cancel_reads&&read_calls>=cancel_reads)running=0;int rc=reader(0,c,d,(void*)e);*(u32*)f=rc?0:d;return rc;}
 return 0;
}
static int test_mode(void){return 0;}
static int away_calls;static int away_mode(void){return away_calls-->0?1:0;}   /* outside the XMB for the first calls, then back */
static int r3_after=-1,pad_calls,l3r3_after=-1;
int imp_pad_get_data(u32 port,void *data){s32 *len=data;u16 *b=(u16*)((char*)data+4);(void)port;pad_calls++;
 if(r3_after>=0&&pad_calls>=r3_after){*len=8;b[2]=0x0004;}
 if(l3r3_after>=0&&pad_calls>=l3r3_after){*len=8;b[2]=0x0006;mock_time++;}return 0;}   /* one second per poll while held: the hold time passes */
static int test_space(const char *p,u32 *bs,u64 *free){(void)p;*bs=4096;*free=no_space?0:1000000;return 0;}
static void reset(void){fixture();mock_capacity=0;running=1;part_fd=-1;short_write=corrupt=fail_sync=cancel_reads=no_space=read_calls=0;mode_fn=test_mode;pad_fn=imp_pad_get_data;pad_calls=0;r3_after=-1;l3r3_after=-1;space_fn=test_space;notify_fn=0;last_status=0;last_pct=-1;last_phase=0;mock_time=0;socket_fn=0;connect_fn=0;send_fn=0;close_fn=0;sent_n=0;notified=0;no_disc=eject_after=eject_reads=eject_fails=virt_eject=eject_rc2=0;open_calls=close_calls=eject_calls=eject_rc=open_rc=eject_keeps=0;emu_script=0;emu_calls=0;cur_is_cd=0;corrupt_lo=0;corrupt_hi=~0ULL;
 sysLv2FsUnlink(F_VERIFY);sysLv2FsUnlink(F_SND);sysLv2FsUnlink(F_TITLES);}
static void put_file(const char *path,const char *text){char b[1200];FILE *fp;map_path(path,b);fp=fopen(b,"w");assert(fp);fputs(text,fp);fclose(fp);}
static int images(void) {char p[1200];map_path(ROOT,p);DIR *d=opendir(p);if(!d)return 0;int n=0;struct dirent *e;while((e=readdir(d)))if(e->d_name[0]!='.')n++;closedir(d);return n;}
int main(void) {
 strcpy(sandbox,"/tmp/ps2cache-test-XXXXXX");assert(mkdtemp(sandbox));char p[1200];snprintf(p,sizeof p,"%s/tmp",sandbox);assert(!mkdir(p,0700));
 {char q[1200];snprintf(q,sizeof q,"%s/tmp/ps2_disc_cache",sandbox);assert(!mkdir(q,0700));snprintf(q,sizeof q,"%s/plugins",sandbox);assert(!mkdir(q,0700));snprintf(q,sizeof q,"%s/plugins/ps2_disc_cache",sandbox);assert(!mkdir(q,0700));}
 rco_mask=7;                                                   /* an RCO with the three sounds (the tests of the RCO are below) */
 disc_id id;u32 h=1;reset();assert(!identify(reader,0,0,&id));
 r3_after=-1;assert(!confirm_copy(id.serial));                 /* no R3 within 30 s: skipped */
 pad_calls=0;r3_after=50;assert(confirm_copy(id.serial));     /* R3 pressed: copy */
 /* the four shoulder buttons held during the copy: cancelled (no image, no partial file), the icon back, and the disc is NOT ejected */
 pad_calls=0;l3r3_after=3;fake_n=0;eject_calls=0;{int n0=images();assert(rip(&h,&id)==-90&&images()==n0&&!eject_calls);}
 assert(fake_n==4&&fake_ev[2]==7&&fake_ev[3]==3&&!hidden);l3r3_after=-1;
 fake_n=0;assert(!rip(&h,&id));
 /* the icon is hidden for the copy (events 4, 8) and brought back after it (7, then 3 with the real type up) */
 assert(fake_n==4&&fake_ev[0]==4&&fake_ev[1]==8&&fake_ev[2]==7&&fake_ev[3]==3&&fake_par[3]==((u64)0xff61<<32)&&!fake_par[0]&&!fake_par[2]);assert(!hidden);
 assert(images()==1);assert(scan(ROOT,&id,0,0)==1);sysFSStat st;assert(!sysLv2FsStat(selected,&st)&&st.st_size==sizeof disc);
 {char first[1024];memcpy(first,selected,sizeof first);
  assert(!rip(&h,&id));assert(images()==2);assert(strcmp(first,selected));   /* name taken: alternate name, nothing overwritten */
  assert(!sysLv2FsStat(first,&st)&&st.st_size==sizeof disc);
  char second[1024];memcpy(second,selected,sizeof second);
  assert(rip(&h,&id)==-2);assert(images()==2);                              /* both names taken: refused */
  assert(!sysLv2FsUnlink(first));assert(!sysLv2FsUnlink(second));}
 /* readable names */
 {char o[40];
  nice_label("JAK_AND_DAXTER                  ","SLES_526.70",o,sizeof o);assert(!strcmp(o,"JAK AND DAXTER"));
  nice_label("SLES_52670                      ","SLES_526.70",o,sizeof o);assert(!o[0]);
  nice_label("SLES_526.70","SLES_526.70",o,sizeof o);assert(!o[0]);
  nice_label("CDROM                           ","SLES_526.70",o,sizeof o);assert(!o[0]);
  nice_label("                                ","SLES_526.70",o,sizeof o);assert(!o[0]);
  nice_label("GT4/ \\:*?\"<>|                    ","SCES_510.53",o,sizeof o);assert(!strcmp(o,"GT4"));
  nice_label("Final Fantasy X","SLUS_203.12",o,sizeof o);assert(!strcmp(o,"Final Fantasy X"));}
 /* identity reads the PVD label */
 {disc_id lab;memcpy(disc[16]+40,"MY_GAME_TITLE                   ",32);
  assert(!identify(reader,0,0,&lab));assert(!memcmp(lab.label,"MY_GAME_TITLE",13));
  memset(disc[16]+40,0,32);}
 reset();short_write=1;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();fail_sector=0;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();fail_sync=1;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();corrupt=1;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();cancel_reads=1;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();no_space=1;assert(rip(&h,&id)!=0);assert(images()==0);
 /* outside the XMB the copy waits and goes on by itself, it is not cancelled */
 reset();mode_fn=away_mode;away_calls=7;assert(!rip(&h,&id)&&away_calls<0);assert(images()==1);
 {char b[1200];FILE *fp;static unsigned char got[256*2048];map_path(selected,b);fp=fopen(b,"rb");assert(fp&&fread(got,2048,256,fp)==256);fclose(fp);assert(!memcmp(got,disc,sizeof got));}
 /* a partial of this disc left by a copy that was interrupted (no cancel, the XMB was closed): continued, same image, fewer reads */
 {char pn[1100]="",hx[17],b[1200];FILE *fp;static unsigned char got[256*2048];
  reset();hex(hx,id.fingerprint,16);cat(pn,sizeof pn,ROOT "/");cat(pn,sizeof pn,id.serial);cat(pn,sizeof pn,"-");cat(pn,sizeof pn,hx);cat(pn,sizeof pn,".iso.part");
  map_path(ROOT,b);mkdir(b,0777);map_path(pn,b);fp=fopen(b,"wb");assert(fp);
  memset(got,0xAA,sizeof got);fwrite(disc,2048,5,fp);fwrite(got,2048,1,fp);fwrite(disc[6],2048,90,fp);fwrite(got,2048,32,fp);fclose(fp);   /* 128 sectors: the last 32 are the part that is read again (poisoned here) */
  read_calls=0;assert(!rip(&h,&id));assert(read_calls>0);
  map_path(selected,b);fp=fopen(b,"rb");assert(fp&&fread(got,2048,256,fp)==256);fclose(fp);assert(!memcmp(got,disc,5*2048)&&got[5*2048]==0xAA&&!memcmp(got+6*2048,disc[6],250*2048));   /* sector 5 (poisoned, before the rewind) was kept: the kept part is not read again; the rest equals the disc */
  map_path(pn,b);assert(access(b,F_OK)!=0);}   /* the partial became the image */
 {char cmd[1300],rd[1200];map_path(ROOT,rd);snprintf(cmd,sizeof cmd,"rm -rf %s/*",rd);assert(!system(cmd));}   /* clean for the next tests */
 reset();assert(!rip(&h,&id));disc[255][0]=9;disc_id other;assert(!identify(reader,0,0,&other));assert(scan(ROOT,&other,0,0)==0);
 /* 512 KB runtime buffer; drive rejects reads above 64 sectors -> chunk halves, copy still exact */
 sysLv2FsUnlink(selected);reset();big_alloc=1;max_read=64;allocs=frees=0;{int rr=rip(&h,&id);if(rr)printf("rip rc=%d\n",rr);assert(!rr);}assert(images()==1);
 assert(allocs==1&&frees==1&&xfer==transfer&&xfer_max==READ_CHUNK_SECTORS);
 {disc_id again;s32 f2;assert(!sysLv2FsOpen(selected,SYS_O_RDONLY,&f2,0,0,0));assert(!identify(file_read,&f2,0,&again));sysLv2FsClose(f2);assert(same_disc(&id,&again));}
 assert(!sysLv2FsUnlink(selected));big_alloc=0;max_read=0;
 /* dual-layer disc end to end: both layers copied, ISO matches the disc on rescan */
 sysLv2FsUnlink(selected);reset();both32(disc[16]+80,128);
 mock_capacity=256;{disc_id dl;assert(!identify(reader,0,256,&dl));assert(dl.blocks==256&&dl.layer0==128);
  assert(!rip(&h,&dl));sysFSStat ds;assert(!sysLv2FsStat(selected,&ds)&&ds.st_size==256*2048);
  assert(scan(ROOT,&dl,0,0)>0);assert(!sysLv2FsUnlink(selected));}

 /* scan with a name hint: images named with the serial are found by the hint, others only by the full scan */
 reset();assert(!rip(&h,&id));
 assert(scan(ROOT,&id,0,id.serial)>0);                      /* "<serial>.iso" or "<label> [<serial>].iso" */
 assert(scan(ROOT,&id,0,"NOPE_000.00")==0);                  /* hint matches nothing: no image opened */
 {char renamed[1100];snprintf(renamed,sizeof renamed,ROOT "/other tool name.iso");assert(!sysLv2FsRename(selected,renamed));
  assert(scan(ROOT,&id,0,id.serial)==0);                     /* name without the serial: the hint pass misses it ... */
  assert(scan(ROOT,&id,0,0)>0);                              /* ... the full scan finds it by content */
  assert(!sysLv2FsUnlink(renamed));}
 assert(has("a/SLES_503.30.iso","SLES_503.30")&&!has("a/b.iso","SLES")&&has("x","")&&!has("","x"));
 /* progress file: fixed width, written only when it changes or on a beat, start time instead of elapsed */
 {char buf[256];FILE *fp;
  reset();mock_time=1000;copy_start=1000;status_opens=0;
  status_write("Copying",0,1000,0);assert(status_opens==1);
  status_write("Copying",1,1000,0);assert(status_opens==1);  /* same percent, same second: no write */
  mock_time=1002;status_write("Copying",10,1000,0);assert(status_opens==2);   /* percent changed */
  mock_time=1003;status_write("Copying",10,1000,0);assert(status_opens==2);   /* nothing new, not yet a beat */
  mock_time=1007;status_write("Copying",10,1000,0);assert(status_opens==3);   /* 5 s beat: still alive */
  {char p2[1200];map_path(PS2DC_RUN "/progress.txt",p2);fp=fopen(p2,"r");assert(fp);memset(buf,0,sizeof buf);assert(fgets(buf,sizeof buf,fp));fclose(fp);}
  assert(!strcmp(buf,"Copying     1         10       1000       1000 #DVD\n")&&strlen(buf)==52);
  {size_t copying_len=strlen(buf);
   mock_time=1008;status_write("Verifying",0,1000,0);assert(status_opens==4);   /* phase change */
   {char p2[1200];map_path(PS2DC_RUN "/progress.txt",p2);fp=fopen(p2,"r");memset(buf,0,sizeof buf);assert(fgets(buf,sizeof buf,fp));fclose(fp);}
   assert(strlen(buf)==copying_len&&!strncmp(buf,"Verifying",9));}               /* same width: in-place rewrite is complete */
  status_write("done",0,0,1);
  {char p2[1200];map_path(PS2DC_RUN "/progress.txt",p2);fp=fopen(p2,"r");memset(buf,0,sizeof buf);assert(fgets(buf,sizeof buf,fp));fclose(fp);assert(!strcmp(buf,"done\n"));}
  mock_time=2000;copy_start=2000;status_write("Copying",5,1000,0);                /* next copy starts clean, no leftovers from "done" */
  {char p2[1200];map_path(PS2DC_RUN "/progress.txt",p2);fp=fopen(p2,"r");memset(buf,0,sizeof buf);assert(fgets(buf,sizeof buf,fp));fclose(fp);assert(!strncmp(buf,"Copying     0",13)&&strlen(buf)==52);}
  /* a whole 4.7 GB copy at ~11 MB/s writes the file about 200 times, not ~430 (once per second) */
  reset();mock_time=3000;copy_start=3000;status_opens=0;
  for(u32 d=0;d<=2294921;d+=512){mock_time=3000+(u64)d/(2294921/430);status_write("Copying",d,2294921,0);}
  printf("status writes for a ~430 s copy: %d\n",status_opens);assert(status_opens>90&&status_opens<=210);}
 /* ---- speed: hash, regions, verification modes, no identity reads in the middle of the copy ---- */
 {unsigned char buf[4096] __attribute__((aligned(8)));for(int i=0;i<4096;i++)buf[i]=(unsigned char)(i*7+3);
  u64 a=bulk_hash(HSEED,buf,4096);
  assert(a==bulk_hash(bulk_hash(HSEED,buf,2048),buf+2048,2048));       /* the way the data is cut into chunks does not matter */
  assert(a==bulk_hash(bulk_hash(bulk_hash(HSEED,buf,512),buf+512,1536),buf+2048,2048));
  buf[1000]^=1;assert(bulk_hash(HSEED,buf,4096)!=a);                    /* one flipped bit is seen */
  buf[1000]^=1;buf[4095]^=0x80;assert(bulk_hash(HSEED,buf,4096)!=a);}   /* ... also in the last byte */
 region_count=100;{int n=0;for(u32 i=0;i<100;i++)n+=region_selected(i,VERIFY_QUICK);
  assert(n>=2&&n<=8&&region_selected(0,VERIFY_QUICK)&&region_selected(99,VERIFY_QUICK));
  for(u32 i=0;i<100;i++)assert(region_selected(i,VERIFY_FULL));}
 region_count=MAX_REGIONS;{int n=0;for(u32 i=0;i<MAX_REGIONS;i++)n+=region_selected(i,VERIFY_QUICK);assert(n>=2&&n<=8);}
 region_count=5;for(u32 i=0;i<5;i++)assert(region_selected(i,VERIFY_QUICK));   /* small image: everything is checked */
 {reset();regions_begin(256);assert(region_count==16);assert(verify_sectors(256,VERIFY_FULL)==256&&verify_sectors(256,VERIFY_QUICK)==8*16);}
 /* quick (the default) reads back 8 of the 16 regions: damage in region 4 is found, damage in region 1 is not (full finds it, off does not look) */
 reset();corrupt=1;corrupt_lo=64;corrupt_hi=80;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();corrupt=1;corrupt_lo=16;corrupt_hi=32;assert(!rip(&h,&id));assert(images()==1);assert(!sysLv2FsUnlink(selected));
 reset();put_file(F_VERIFY,"full\n");corrupt=1;corrupt_lo=16;corrupt_hi=32;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();put_file(F_VERIFY,"Full");corrupt=1;corrupt_lo=255*0+240;corrupt_hi=256;assert(rip(&h,&id)!=0);assert(images()==0);
 reset();put_file(F_VERIFY,"off\n");corrupt=1;read_calls=0;assert(!rip(&h,&id));assert(images()==1);assert(!sysLv2FsUnlink(selected));
 assert(read_calls<=32);                                              /* only the copy reads and the final identity check hit the drive */
 reset();put_file(F_VERIFY,"nonsense");corrupt=1;assert(rip(&h,&id)!=0);assert(images()==0);   /* unknown word: quick */
 /* the image must have its full size: a short write is caught by the write, a short file by the size check */
 reset();short_write=1;assert(rip(&h,&id)!=0);assert(images()==0);
 /* the drive is not asked to identify the disc again in the middle of the copy: 16 reads of 16 sectors, then the final check */
 reset();read_calls=0;assert(!rip(&h,&id));assert(read_calls>=16&&read_calls<=32);assert(!sysLv2FsUnlink(selected));
 /* the disc is taken out in the middle (found by the once-a-second check, not by an identification read) */
 reset();mock_time=100;eject_after=5;assert(rip(&h,&id)!=0);assert(images()==0);
 /* ---- the name of the game: clean_title, the titles list, the file name, the notification with the PS2 logo ---- */
 {char o[96];
  /* the same inputs and outputs as clean() in tools/make_titles.py, which builds the list */
  clean_title("Ratchet & Clank: Up Your Arsenal",o,sizeof o);assert(!strcmp(o,"Ratchet & Clank - Up Your Arsenal"));
  clean_title("Xenosaga Episode II [Disc 1 of 2]",o,sizeof o);assert(!strcmp(o,"Xenosaga Episode II (Disc 1 of 2)"));
  clean_title(".hack//Infection Part 1",o,sizeof o);assert(!strcmp(o,"hack Infection Part 1"));
  clean_title("  Spaced   Out  ",o,sizeof o);assert(!strcmp(o,"Spaced Out"));
  clean_title("Title...",o,sizeof o);assert(!strcmp(o,"Title"));
  clean_title("A/B\\C_D",o,sizeof o);assert(!strcmp(o,"A B C D"));
  clean_title("Quote \"x\" ? * < > | z",o,sizeof o);assert(!strcmp(o,"Quote x z"));
  clean_title("Buzz! Junior - Jungle Party",o,sizeof o);assert(!strcmp(o,"Buzz! Junior - Jungle Party"));
  clean_title("Jak & Daxter: The Precursor Legacy",o,sizeof o);assert(!strcmp(o,"Jak & Daxter - The Precursor Legacy"));
  clean_title("Long title that does not fit in a very small buffer",o,24);assert(strlen(o)<24&&o[strlen(o)-1]!=' ');
  /* the list */
  reset();
  {char longline[400];memset(longline,'x',sizeof longline);memcpy(longline,"SLES50999 ",10);longline[300]=0;
   char list[900];snprintf(list,sizeof list,"# comment\nSCES54219 Buzz! Junior - Jungle Party\nSCES542190 Not this one\n%s\r\nSLES50330 Jak & Daxter: The Precursor Legacy\nSLES54194 Carol Vorderman's Sudoku",longline);
   put_file(F_TITLES,list);
   assert(title_lookup("SCES_542.19",o,sizeof o)&&!strcmp(o,"Buzz! Junior - Jungle Party"));
   assert(title_lookup("sles_503.30",o,sizeof o)&&!strcmp(o,"Jak & Daxter - The Precursor Legacy"));      /* lower case, cleaned */
   assert(title_lookup("SLES_541.94",o,sizeof o)&&!strcmp(o,"Carol Vorderman's Sudoku"));                /* last line, no newline */
   assert(!title_lookup("SCES_542.1",o,sizeof o)&&!o[0]);                                                /* a prefix of a serial is not the serial */
   assert(!title_lookup("SLES_509.99",o,sizeof o));                                                      /* line longer than the buffer: ignored */
   assert(!title_lookup("SLES_999.99",o,sizeof o));
   assert(!title_lookup("",o,sizeof o)&&!title_lookup("A_1",o,sizeof o));}
  sysLv2FsUnlink(F_TITLES);assert(!title_lookup("SCES_542.19",o,sizeof o)&&!o[0]);                       /* no list: nothing */
  /* the name wins over the volume label; without it the label, then the serial */
  {disc_id d2;memset(&d2,0,sizeof d2);strcpy(d2.serial,"SCES_542.19");strcpy(d2.label,"BUZZ_JUNIOR");
   disc_title(&d2,o,sizeof o);assert(!strcmp(o,"BUZZ JUNIOR"));
   put_file(F_TITLES,"SCES54219 Buzz! Junior - Jungle Party\n");disc_title(&d2,o,sizeof o);assert(!strcmp(o,"Buzz! Junior - Jungle Party"));
   sysLv2FsUnlink(F_TITLES);strcpy(d2.label,"CDROM");disc_title(&d2,o,sizeof o);assert(!o[0]);}}
 /* the image is saved as "<name> [<serial>].iso", and the start notification carries the name and the PS2 logo */
 reset();net_on();put_file(F_TITLES,"SLES50330 Jak & Daxter: The Precursor Legacy\n");
 assert(!rip(&h,&id));assert(images()==1);
 assert(strstr(selected,"/Jak & Daxter - The Precursor Legacy [SLES_503.30].iso")&&!strcmp(cur_title,"Jak & Daxter - The Precursor Legacy"));
 assert(strstr(sent,"GET /popup.ps3?Copying%20PS2%20disc%3a%20Jak%20and%20Daxter%20-%20The%20Precursor%20Legacy%0aPress%20L3%20%2b%20R3%20to%20cancel.&icon=46&snd=snd_ps2dc_start HTTP/1.0\r\n"));   /* "&" would cut the text; the disc picture (a DVD here), then the start sound */
 assert(!sysLv2FsUnlink(selected));
 reset();net_on();assert(!rip(&h,&id));                                                                  /* no list: as before, and the serial in the notification */
 assert(strstr(sent,"&icon=46&snd=snd_ps2dc_start HTTP")&&strstr(sent,"Copying%20PS2%20disc%3a%20"));assert(!sysLv2FsUnlink(selected));
 /* webMAN does not answer: the plain system notification is used */
 reset();net_on();sock_rc=-1;notify_fn=t_notify;popup_ex("PS2 copy complete: Buzz! Junior",43,SND_DONE);assert(notified==1&&!strcmp(notified_text,"PS2 copy complete: Buzz! Junior")&&!sent_n);
 reset();popup_ex("no network at all",43,SND_DONE);                                                                     /* no function pointers: nothing happens, nothing crashes */
 /* the mount request is what it was: a path with spaces and brackets is percent-encoded */
 reset();net_on();assert(!mount_request("/dev_hdd0/PS2ISO/Buzz! Junior [SCES_542.19].iso"));
 assert(!strncmp(sent,"GET /mount.ps3/dev_hdd0/PS2ISO/Buzz%21%20Junior%20%5bSCES_542.19%5d.iso HTTP/1.0\r\n",76));
 reset();net_on();assert(!mount_request("/unmount"));assert(!strncmp(sent,"GET /mount.ps3/unmount HTTP/1.0\r\n",32));
 /* ---- which of our sounds the RCO has: read from the table of names (zlib) of the RCO, XMB sounds for the missing ones ---- */
 {static const struct {const char *file;int rc;int mask;} cases[]={
   {"rco_all.rco",1,7},{"rco_none.rco",1,0},{"rco_start_cancel.rco",1,5},{"rco_plain.rco",0,3},{"rco_junk.rco",0,0}};
  char cmd[1500],nm[48],rp[1200];
  map_path(F_RCO,rp);
  for(unsigned i=0;i<sizeof cases/sizeof *cases;i++){
   unsigned m=99;
   snprintf(cmd,sizeof cmd,"cp tests/fixtures/%s %s",cases[i].file,rp);assert(!system(cmd));
   assert(rco_probe(F_RCO,transfer,&m)==cases[i].rc);assert((int)m==cases[i].mask);
  }
  {unsigned m=99;snprintf(cmd,sizeof cmd,"rm -f %s",rp);assert(!system(cmd));assert(rco_probe(F_RCO,transfer,&m)==-1&&m==0);}   /* no file */
  /* the real RCO of the project (the three sounds added to it) */
  snprintf(cmd,sizeof cmd,"cp system_plugin.rco %s",rp);if(!system(cmd)){unsigned m=0;assert(rco_probe(F_RCO,transfer,&m)==1&&m==7);}
  /* names: with the three present the PS2 sounds, otherwise the XMB's own; the failure sound is the XMB's in both cases */
  snprintf(cmd,sizeof cmd,"cp tests/fixtures/rco_start_cancel.rco %s",rp);assert(!system(cmd));
  reset();rco_look();assert(rco_mask==5);
  snd_name(SND_START,nm,sizeof nm);assert(!strcmp(nm,"snd_ps2dc_start"));snd_name(SND_DONE,nm,sizeof nm);assert(!strcmp(nm,"snd_trophy"));
  snd_name(SND_CANCEL,nm,sizeof nm);assert(!strcmp(nm,"snd_ps2dc_cancel"));snd_name(SND_FAIL,nm,sizeof nm);assert(!strcmp(nm,"snd_system_ng"));
  snprintf(cmd,sizeof cmd,"cp tests/fixtures/rco_none.rco %s",rp);assert(!system(cmd));
  reset();rco_look();assert(rco_mask==0);
  snd_name(SND_START,nm,sizeof nm);assert(!strcmp(nm,"snd_system_ok"));snd_name(SND_DONE,nm,sizeof nm);assert(!strcmp(nm,"snd_trophy"));
  snd_name(SND_CANCEL,nm,sizeof nm);assert(!strcmp(nm,"snd_cancel"));snd_name(SND_FAIL,nm,sizeof nm);assert(!strcmp(nm,"snd_system_ng"));
  /* a notification then asks webMAN for the XMB's sound */
  sent_n=0;net_on();popup_ex("x",-1,SND_START);assert(strstr(sent,"&snd=snd_system_ok HTTP"));
  /* the RCO cannot be read: the XMB's sounds too (there is always a sound) */
  snprintf(cmd,sizeof cmd,"rm -f %s",rp);assert(!system(cmd));
  reset();rco_look();assert(rco_mask==-1);snd_name(SND_START,nm,sizeof nm);assert(!strcmp(nm,"snd_system_ok"));
  rco_mask=7;                                                    /* back to the rest of the tests */
  printf("ok sounds follow system_plugin.rco\n");}
 /* ---- the sounds are played by this plugin, with the notifications ---- */
 {char nm[48];
  reset();snd_name(SND_START,nm,sizeof nm);assert(!strcmp(nm,"snd_ps2dc_start"));snd_name(SND_DONE,nm,sizeof nm);assert(!strcmp(nm,"snd_ps2dc_done"));
  snd_name(SND_FAIL,nm,sizeof nm);assert(!strcmp(nm,"snd_system_ng"));snd_name(SND_CANCEL,nm,sizeof nm);assert(!strcmp(nm,"snd_ps2dc_cancel"));   /* the defaults */
  put_file(F_SND,"snd_my_start  -\tsnd_trophy\n");
  snd_name(SND_START,nm,sizeof nm);assert(!strcmp(nm,"snd_my_start"));
  snd_name(SND_DONE,nm,sizeof nm);assert(!nm[0]);                                                          /* "-" is silence */
  snd_name(SND_FAIL,nm,sizeof nm);assert(!strcmp(nm,"snd_trophy"));snd_name(SND_CANCEL,nm,sizeof nm);assert(!strcmp(nm,"snd_ps2dc_cancel"));     /* three words: the fourth keeps its default */
  put_file(F_SND,"9 none");snd_name(SND_START,nm,sizeof nm);assert(!strcmp(nm,"9"));                       /* a webMAN sound number */
  snd_name(SND_DONE,nm,sizeof nm);assert(!nm[0]);snd_name(SND_FAIL,nm,sizeof nm);assert(!strcmp(nm,"snd_system_ng"));   /* fewer words: the default */
  put_file(F_SND,"../etc play.ps3 snd_a&b");                                                               /* nothing that could change the request */
  for(int i=0;i<3;i++){snd_name(i,nm,sizeof nm);assert(!nm[0]);}snd_name(SND_CANCEL,nm,sizeof nm);assert(!strcmp(nm,"snd_ps2dc_cancel"));
  put_file(F_SND,"a b c snd_four");snd_name(SND_CANCEL,nm,sizeof nm);assert(!strcmp(nm,"snd_four"));
  put_file(F_SND,"snd_x\r\nsnd_y\r\nsnd_z");snd_name(SND_FAIL,nm,sizeof nm);assert(!strcmp(nm,"snd_z"));   /* CR LF, no newline at the end */
  assert(snd_ok("snd_ps2dc_start")&&snd_ok("5")&&!snd_ok("12")&&!snd_ok("snd_")&&!snd_ok("sound")&&!snd_ok("snd_a b")&&!snd_ok("snd_a?b"));}
 /* start: the text, the PS2 logo and the start sound in one request; webMAN plays the sound first and keeps the icon */
 reset();net_on();{disc_id d2;memset(&d2,0,sizeof d2);strcpy(d2.serial,"SCES_542.19");strcpy(cur_title,"Buzz! Junior - Jungle Party");
  copy_notice(&d2);assert(strstr(sent,"GET /popup.ps3?Copying%20PS2%20disc%3a%20Buzz%21%20Junior%20-%20Jungle%20Party%0aPress%20L3%20%2b%20R3%20to%20cancel.&icon=46&snd=snd_ps2dc_start HTTP/1.0\r\n"));
  /* end */
  sent_n=0;done_notice(&d2);assert(strstr(sent,"&icon=46&snd=snd_ps2dc_done HTTP/1.0\r\n")&&strstr(sent,"PS2%20copy%20complete%3a%20Buzz%21"));
  /* no name: the serial; a long name is cut to what webMAN can take (240 characters with the icon and the sound) */
  cur_title[0]=0;sent_n=0;copy_notice(&d2);assert(strstr(sent,"Copying%20PS2%20disc%3a%20SCES_542.19%0aPress%20L3%20%2b%20R3%20to%20cancel.&icon=46"));
  strcpy(cur_title,"A Very Long Game Title That Goes On And On And On And On And On And On Forever (Disc 1 of 2)");
  sent_n=0;done_notice(&d2);{char *e=strstr(sent," HTTP/1.0");assert(e&&(unsigned)(e-sent)<400);}
  assert(!strstr(sent,"Forever")&&strstr(sent,"A%20Very%20Long%20Game%20Title"));
  {char t[64];short_name("A Very Long Game Title That Goes On And On And On And On And On",t,sizeof t);assert(strlen(t)<=60&&t[strlen(t)-1]!=' ');
   short_name("Short",t,sizeof t);assert(!strcmp(t,"Short"));}
  /* silence is a choice: with "-" for the start the notification has the icon and no &snd= */
  put_file(F_SND,"- - -");strcpy(cur_title,"X");sent_n=0;copy_notice(&d2);assert(strstr(sent,"&icon=46 HTTP/1.0")&&!strstr(sent,"snd="));
  /* the notifications show the disc that is being copied, like the overlay: a CD the PS2 CD logo (43, item_tex_disc_cd_ps2), a DVD the DVD disc (46, item_tex_disc_dvd) */
  assert(ICON_DISC_CD==43&&ICON_DISC_DVD==46);
  put_file(F_SND,"");strcpy(cur_title,"Buzz! Junior - Jungle Party");
  cur_is_cd=1;sent_n=0;copy_notice(&d2);assert(strstr(sent,"Jungle%20Party%0aPress%20L3%20%2b%20R3%20to%20cancel.&icon=43&snd=snd_ps2dc_start HTTP/1.0\r\n")&&!strstr(sent,"icon=46"));
  sent_n=0;done_notice(&d2);assert(strstr(sent,"&icon=43&snd=snd_ps2dc_done HTTP/1.0\r\n")&&!strstr(sent,"icon=46"));
  cur_is_cd=0;sent_n=0;copy_notice(&d2);assert(strstr(sent,"&icon=46&snd=")&&!strstr(sent,"icon=43"));
  sent_n=0;done_notice(&d2);assert(strstr(sent,"&icon=46&snd=snd_ps2dc_done")&&!strstr(sent,"icon=43"));
  /* and the whole path: a PS2 CD (0xFF60, small image) is announced with the CD logo, a DVD with the DVD one */
  reset();net_on();cur_is_cd=1;assert(!rip(&h,&id));assert(strstr(sent,"&icon=43&snd=snd_ps2dc_start")&&!strstr(sent,"icon=46"));assert(!sysLv2FsUnlink(selected));
  reset();net_on();cur_is_cd=0;assert(!rip(&h,&id));assert(strstr(sent,"&icon=46&snd=snd_ps2dc_start")&&!strstr(sent,"icon=43"));assert(!sysLv2FsUnlink(selected));}
 /* a failed copy plays the failure sound, with the plain notification (no icon); a cancelled one plays nothing */
 reset();net_on();short_write=1;assert(rip(&h,&id)!=0);
 assert(strstr(sent,"Something%20went%20wrong")&&strstr(sent,"&snd=snd_system_ng HTTP/1.0\r\n")&&!strstr(sent,"Something%20went%20wrong%20while%20copying%2c%20so%20the%20unfinished%20copy%20was%20removed.%20Please%20try%20again.&icon"));
 reset();net_on();corrupt=1;assert(rip(&h,&id)!=0);assert(strstr(sent,"did%20not%20pass%20the%20final%20check")&&strstr(sent,"&snd=snd_system_ng"));
 reset();net_on();mock_time=100;eject_after=5;assert(rip(&h,&id)!=0);                               /* interrupted: its own sound, the plain notification, no error sound */
 {const char *c=strstr(sent,"GET /popup.ps3?PS2%20disc%20removed.");assert(c&&!strstr(sent,"snd_system_ng"));
  assert(!strncmp(c,"GET /popup.ps3?PS2%20disc%20removed.%20Copy%20cancelled.%0aSLES_503.30%0aUnfinished%20copy%20deleted.%20Reinsert%20the%20disc%20to%20start%20again.&snd=snd_ps2dc_cancel HTTP/1.0\r\n",170));
  assert(!strstr(c,"&icon="));}   /* the disc was taken out: what happened, the game, what became of the copy; the cancel sound, no icon */
 /* the disc is taken out and the next read FAILS (a real drive): still a cancel, with its own sound, not an error */
 reset();net_on();mock_time=100;eject_after=5;eject_fails=1;assert(rip(&h,&id)!=0);assert(images()==0);
 assert(strstr(sent,"GET /popup.ps3?PS2%20disc%20removed.%20Copy%20cancelled.%0a")&&strstr(sent,"&snd=snd_ps2dc_cancel HTTP/1.0\r\n")&&!strstr(sent,"snd_system_ng")&&!strstr(sent,"Something%20went%20wrong"));
 /* the three lines carry the name of the game (the serial without a list; cut to 40 characters with one) */
 reset();net_on();put_file(F_TITLES,"SLES50330 Buzz! Junior - Jungle Party With A Name That Is Much Too Long To Show\n");mock_time=100;eject_after=5;assert(rip(&h,&id)!=0);
 assert(strstr(sent,"%0aBuzz%21%20Junior%20-%20Jungle%20Party%20With%20A%20Name%0aUnfinished"));   /* cut at a word, 40 characters at most */
 {char *e=strstr(sent," HTTP/1.0");assert(e&&(unsigned)(e-sent)<330);}                              /* text, sound: well inside webMAN's 240 characters once decoded */
 /* stopped for another reason (not the disc): the shorter text, which does not say that the disc was removed */
 reset();net_on();cancel_reads=1;assert(rip(&h,&id)!=0);assert(images()==0);
 assert(strstr(sent,"GET /popup.ps3?PS2%20copy%20cancelled.%0a")&&strstr(sent,"%0aThe%20unfinished%20copy%20was%20deleted.&snd=snd_ps2dc_cancel HTTP/1.0\r\n")&&!strstr(sent,"disc%20removed"));
 /* a read that fails with the disc still in the drive is a real error: the error sound */
 reset();net_on();mock_time=100;max_read=1;assert(rip(&h,&id)!=0);max_read=0;
 assert(strstr(sent,"&snd=snd_system_ng")&&!strstr(sent,"snd_ps2dc_cancel"));
 /* a success sends the start sound and nothing else: the end belongs to the mount */
 reset();net_on();assert(!rip(&h,&id));assert(strstr(sent,"&snd=snd_ps2dc_start")&&!strstr(sent,"snd_ps2dc_done")&&!strstr(sent,"snd_system_ng"));assert(!sysLv2FsUnlink(selected));
 /* the status line ends with the name of the game (the overlay shows it); fixed-width fields, so the in-place rewrites keep the length */
 reset();{char b[200],b2[200];FILE *fp;char path[1200];
  strcpy(cur_title,"Buzz! Junior - Jungle Party");copy_start=1700000000;last_phase=0;last_pct=-1;last_status=0;
  status_write("Copying",5,100,1);map_path(STATUS,path);fp=fopen(path,"r");assert(fp);memset(b,0,sizeof b);fread(b,1,sizeof b-1,fp);fclose(fp);
  assert(!strcmp(b,"Copying     5          5        100 1700000000 #DVD Buzz! Junior - Jungle Party\n"));   /* the kind of disc, then the name */
  status_write("Verifying",99,100,1);fp=fopen(path,"r");memset(b2,0,sizeof b2);fread(b2,1,sizeof b2-1,fp);fclose(fp);
  assert(!strcmp(b2,"Verifying  99         99        100 1700000000 #DVD Buzz! Junior - Jungle Party\n")&&strlen(b2)==strlen(b));
  cur_title[0]=0;last_phase=0;last_pct=-1;last_status=0;status_write("Copying",5,100,1);fp=fopen(path,"r");memset(b,0,sizeof b);fread(b,1,sizeof b-1,fp);fclose(fp);
  assert(!strcmp(b,"Copying     5          5        100 1700000000 #DVD\n"));                  /* no name: just the kind of disc */
  cur_is_cd=1;last_phase=0;last_pct=-1;last_status=0;status_write("Copying",5,100,1);fp=fopen(path,"r");memset(b,0,sizeof b);fread(b,1,sizeof b-1,fp);fclose(fp);
  assert(!strcmp(b,"Copying     5          5        100 1700000000 #CD\n"));                   /* a PS2 CD (0xFF60) */
  strcpy(cur_title,"Gran Turismo 4");last_phase=0;last_pct=-1;last_status=0;status_write("Copying",5,100,1);fp=fopen(path,"r");memset(b,0,sizeof b);fread(b,1,sizeof b-1,fp);fclose(fp);
  assert(!strcmp(b,"Copying     5          5        100 1700000000 #CD Gran Turismo 4\n"));
  cur_is_cd=0;
  strcpy(cur_title,"A Very Long Game Title That Goes On And On And On And On And On Forever");last_phase=0;last_pct=-1;last_status=0;
  status_write("Copying",5,100,1);fp=fopen(path,"r");memset(b,0,sizeof b);fread(b,1,sizeof b-1,fp);fclose(fp);
  assert(strstr(b,"Forever")&&b[strlen(b)-1]=='\n');                                              /* 71 characters: the whole name goes to the overlay (it used to be cut at 40) */
  strcpy(cur_title,"Kono Aozora ni Yakusoku wo - Melody of the Sun and Sea (Limited Edition)");last_phase=0;last_pct=-1;last_status=0;
  status_write("Copying",5,100,1);fp=fopen(path,"r");memset(b,0,sizeof b);fread(b,1,sizeof b-1,fp);fclose(fp);
  assert(strstr(b,"(Limited Edition)\n"));                                                         /* a real 72-character title in full */
  strcpy(cur_title,"A Very Long Game Title That Goes On And On And On And On And On And On And On Forever And Ever");last_phase=0;last_pct=-1;last_status=0;
  status_write("Copying",5,100,1);fp=fopen(path,"r");memset(b,0,sizeof b);fread(b,1,sizeof b-1,fp);fclose(fp);
  assert(strlen(b)<=140&&strstr(b,"A Very Long Game Title")&&!strstr(b,"Forever")&&b[strlen(b)-1]=='\n');   /* beyond 80 characters it is cut at a word, and the line stays under 160 bytes */
  cur_title[0]=0;last_phase=0;last_pct=-1;last_status=0;}
 /* ---- the CONFIG of the game: copied next to the image before the mount, like webMAN does (so webMAN mounts once, not mount - unmount - mount) ---- */
 {char cmd[1400],txt[200];FILE *fp;char path[1200];
  snprintf(cmd,sizeof cmd,"mkdir -p %s/PS2ISO %s/game/PS2CONFIG/USRDIR/CONFIG/NET %s/game/MANAGUNZ0/USRDIR/sys/CONFIG/GX",sandbox,sandbox,sandbox);assert(!system(cmd));
  #define ISO1 "/dev_hdd0/PS2ISO/Buzz! Junior - Jungle Party [SCES_542.19].iso"
  #define CONF1 ISO1 ".CONFIG"
  #define A_DIRECT "/dev_hdd0/game/PS2CONFIG/USRDIR/SCES_542.19.CONFIG"
  #define A_NET "/dev_hdd0/game/PS2CONFIG/USRDIR/CONFIG/NET/SCES_542.19.CONFIG"
  #define A_MGZ "/dev_hdd0/game/MANAGUNZ0/USRDIR/sys/CONFIG/GX/SCES_542.19.CONFIG"
  #define WMCFG "/dev_hdd0/tmp/wm_config.bin"
  #define READ_TXT(P) do{map_path(P,path);fp=fopen(path,"r");memset(txt,0,sizeof txt);if(fp){fread(txt,1,sizeof txt-1,fp);fclose(fp);}else strcpy(txt,"<none>");}while(0)
  reset();
  ps2_config(ISO1,"SCES_542.19");assert(!path_exists(CONF1));                                         /* no CONFIG for the game anywhere: nothing copied, webMAN mounts without */
  put_file(A_MGZ,"mgz\n");ps2_config(ISO1,"SCES_542.19");READ_TXT(CONF1);assert(!strcmp(txt,"mgz\n"));    /* ManaGunZ's */
  sysLv2FsUnlink(CONF1);put_file(A_NET,"net\n");ps2_config(ISO1,"SCES_542.19");READ_TXT(CONF1);assert(!strcmp(txt,"net\n"));   /* PS2CONFIG's folder first, before ManaGunZ's of the same kind */
  put_file(CONF1,"mine\n");put_file(A_DIRECT,"direct\n");ps2_config(ISO1,"SCES_542.19");READ_TXT(CONF1);assert(!strcmp(txt,"mine\n"));    /* one that is already there is never replaced */
  sysLv2FsUnlink(CONF1);ps2_config(ISO1,"SCES_542.19");READ_TXT(CONF1);assert(!strcmp(txt,"direct\n"));   /* <serial>.CONFIG in PS2CONFIG wins over the subfolders */
  map_path(CONF1,path);strcat(path,".part");assert(access(path,F_OK));                                  /* no temporary file left */
  /* other game, other file name (the image can be named anything) */
  sysLv2FsUnlink(A_DIRECT);sysLv2FsUnlink(A_NET);sysLv2FsUnlink(A_MGZ);sysLv2FsUnlink(CONF1);
  ps2_config("/dev_hdd0/PS2ISO/SLES_503.30.iso","SLES_503.30");assert(!path_exists("/dev_hdd0/PS2ISO/SLES_503.30.iso.CONFIG"));
  /* webMAN's "Auto CONFIG" off (byte 584 of its settings = 1): the CONFIG is not copied; on (0), a missing or short file: it is */
  put_file(A_NET,"net\n");
  {char cfg[600];memset(cfg,0,sizeof cfg);cfg[584]=1;map_path(WMCFG,path);fp=fopen(path,"w");fwrite(cfg,1,sizeof cfg,fp);fclose(fp);
   assert(!auto_config_on());ps2_config(ISO1,"SCES_542.19");assert(!path_exists(CONF1));
   cfg[584]=0;fp=fopen(path,"w");fwrite(cfg,1,sizeof cfg,fp);fclose(fp);assert(auto_config_on());ps2_config(ISO1,"SCES_542.19");assert(path_exists(CONF1));sysLv2FsUnlink(CONF1);
   fp=fopen(path,"w");fwrite(cfg,1,100,fp);fclose(fp);assert(auto_config_on());ps2_config(ISO1,"SCES_542.19");assert(path_exists(CONF1));sysLv2FsUnlink(CONF1);   /* short file: on */
   unlink(path);assert(auto_config_on());}
  sysLv2FsUnlink(A_NET);
  assert(find_config("SCES_542.19",txt,sizeof txt)==0&&!txt[0]);put_file(A_MGZ,"x");assert(find_config("SCES_542.19",txt,sizeof txt)==1&&!strcmp(txt,A_MGZ));sysLv2FsUnlink(A_MGZ);}
 /* ---- a mount counts when it stays mounted: webMAN unmounts and mounts again an image that has no CONFIG yet ---- */
 {int rc;const unsigned settle_looks=SETTLE_MS/SETTLE_STEP_MS;
  strcpy(selected,"/dev_hdd0/PS2ISO/Buzz! Junior - Jungle Party [SCES_542.19].iso");
  /* mounted at once and stays: done after SETTLE_MS (60 looks of 50 ms), and the request is the usual one */
  reset();net_on();emu_script=emu_always;rc=mount_image();
  assert(!rc&&strstr(sent,"GET /mount.ps3/dev_hdd0/PS2ISO/Buzz%21%20Junior%20-%20Jungle%20Party%20%5bSCES_542.19%5d.iso HTTP/1.0\r\n"));
  assert((unsigned)emu_calls==1+settle_looks+1);                                                         /* the first look, the 60 of the wait, the last check */
  /* webMAN's first-time mount: mounted, then unmounted for a while (the real disc is back), then mounted again: it is not done until the second mount has held */
  reset();net_on();emu_script=emu_dance;rc=mount_image();
  assert(!rc&&(unsigned)emu_calls>=140+settle_looks);                                                    /* it did NOT return at the first mount (look 0) */
  assert((unsigned)emu_calls<=140+settle_looks+2);                                                       /* and not later than needed once the second mount is there */
  /* mounted later (the request takes a while) */
  reset();net_on();emu_script=emu_late;rc=mount_image();assert(!rc&&(unsigned)emu_calls==40+1+settle_looks+1);
  /* never mounted: the 15 seconds, then the failure that tells the person the copy is saved but the game was not set up */
  reset();net_on();emu_script=emu_never;rc=mount_image();assert(rc==-4&&emu_calls==600);
  /* mounted and then taken away for good: not reported as mounted (after SETTLE_MAX_MS at most) */
  reset();net_on();emu_script=emu_gone;rc=mount_image();assert(rc==-4&&(unsigned)emu_calls<=3+SETTLE_MAX_MS/SETTLE_STEP_MS);
  /* webMAN does not answer: no mount at all */
  reset();net_on();sock_rc=-1;emu_script=emu_always;rc=mount_image();assert(rc!=0&&emu_calls==0);
  /* the plugin stopping in the middle of the wait is not a mount */
  reset();net_on();emu_script=emu_always;running=0;rc=mount_image();assert(rc==-4);running=1;}

 /* ---- taking the disc out: the drive command, the request, and the log of what the system does ---- */
 {int owned;char lp[1200];
  strcpy(selected,"/dev_hdd0/PS2ISO/Buzz! Junior - Jungle Party [SCES_542.19].iso");
  /* the command is webMAN's eject: open the optical drive, START STOP UNIT with LoEj through syscall 616, close */
  reset();assert(!eject_drive());
  assert(open_calls==1&&close_calls==1&&eject_calls==1&&eject_handle==0x55&&eject_flag==1&&eject_len==56);
  assert(eject_cmd[0]==0x1b&&eject_cmd[1]==0x01&&eject_cmd[2]==0&&eject_cmd[3]==0&&eject_cmd[4]==0x02&&eject_cmd[0x23]==0x0c&&eject_cmd[5]==0);
  reset();open_rc=-1;assert(eject_drive()==-1&&eject_calls==0&&close_calls==0);              /* the drive cannot be opened: nothing is sent */
  reset();eject_rc=-2;assert(eject_drive()==-2&&eject_calls==1&&close_calls==1);             /* the drive refuses: the error comes back, the drive is closed */
  /* no request file: nothing happens */
  reset();net_on();emu_script=emu_until_unmount;owned=1;assert(!eject_request(&owned)&&eject_calls==0&&owned==1&&!sent_n);
  /* a request when no image of this plugin is mounted: consumed and ignored, the disc stays */
  reset();net_on();emu_script=emu_never;put_file(F_EJECT,"");owned=0;assert(eject_request(&owned)&&eject_calls==0&&!path_exists(F_EJECT)&&!sent_n&&!no_disc);
  reset();net_on();emu_script=emu_never;put_file(F_EJECT,"");owned=1;assert(eject_request(&owned)&&eject_calls==0&&!sent_n);   /* owned, but webMAN has mounted something else */
  /* a request with the image mounted: eject, the system sees the disc go, the image is unmounted, ownership is given up */
  reset();net_on();emu_script=emu_until_unmount;put_file(F_EJECT,"");owned=1;
  assert(eject_request(&owned)&&eject_calls==2&&no_disc&&!path_exists(F_EJECT)&&owned==0);   /* once before the unmount, once after */
  assert(strstr(sent,"GET /mount.ps3/unmount HTTP/1.0\r\n")&&!strstr(strstr(sent,"/unmount")+1,"/unmount"));       /* one unmount request */
  /* the system still reports the disc after the eject: the unmount is done anyway, after the wait */
  reset();net_on();emu_script=emu_until_unmount;eject_keeps=1;put_file(F_EJECT,"");owned=1;
  assert(eject_request(&owned)&&eject_calls==2&&!no_disc&&strstr(sent,"/unmount")&&owned==0);   
  /* the real case on a console: the first command is taken by Cobra's emulated drive (image unmounted, disc stays), the second
   * one, after the unmount, reaches the real drive and the disc comes out */
  reset();net_on();emu_script=emu_until_unmount;virt_eject=1;put_file(F_EJECT,"");owned=1;
  assert(eject_request(&owned)&&eject_calls==2&&no_disc&&owned==0&&strstr(sent,"/unmount"));
  /* ... and when that second command is refused: the person is told, the image stays unmounted */
  reset();net_on();notify_fn=t_notify;emu_script=emu_until_unmount;virt_eject=1;eject_rc2=-2;put_file(F_EJECT,"");owned=1;
  assert(eject_request(&owned)&&eject_calls==7&&!no_disc&&notified==1&&owned==0);   /* the first one, the second and 5 retries */
  /* the drive refuses to eject: nothing is unmounted, the person is told, the request is used up */
  reset();net_on();notify_fn=t_notify;emu_script=emu_always;eject_rc=-2;put_file(F_EJECT,"");owned=1;
  assert(eject_request(&owned)&&eject_calls==1&&owned==1&&!strstr(sent,"/unmount")&&notified==1&&!path_exists(F_EJECT));
  /* webMAN does not answer the unmount: the person is told and the image is still ours */
  reset();net_on();notify_fn=t_notify;sock_rc=-1;emu_script=emu_always;put_file(F_EJECT,"");owned=1;
  assert(eject_request(&owned)&&eject_calls==1&&owned==1&&notified==1);
  /* the plugin stopping in the middle: no hang */
  reset();net_on();emu_script=emu_always;running=0;put_file(F_EJECT,"");owned=1;assert(eject_request(&owned));running=1;
  /* the file the overlay's Remove Disc hook looks at: made while an image is mounted, rewritten every MARK_BEAT_S seconds
   * (with the time, so its date is the beat), gone when nothing is mounted */
  {char b[1200],t[40];FILE *fp;
   reset();mark_on=0;mark_t=0;mock_time=1000;map_path(F_MOUNTED,b);
   mounted_marker(0);assert(!path_exists(F_MOUNTED)&&!mark_on);                    /* nothing mounted: no file */
   mounted_marker(1);assert(path_exists(F_MOUNTED)&&mark_on);
   t[0]=0;fp=fopen(b,"r");assert(fp&&fgets(t,sizeof t,fp));fclose(fp);assert(!strcmp(t,"1000"));
   put_file(F_MOUNTED,"x");mock_time=1001;mounted_marker(1);                        /* inside the beat: not touched */
   t[0]=0;fp=fopen(b,"r");assert(fp&&fgets(t,sizeof t,fp));fclose(fp);assert(!strcmp(t,"x"));
   mock_time=1002;mounted_marker(1);                                                /* a beat later: rewritten */
   t[0]=0;fp=fopen(b,"r");assert(fp&&fgets(t,sizeof t,fp));fclose(fp);assert(!strcmp(t,"1002")&&mark_on);
   mounted_marker(0);assert(!path_exists(F_MOUNTED)&&!mark_on);                    /* unmounted: gone */
   mounted_marker(0);assert(!path_exists(F_MOUNTED));                              /* and nothing to do twice */
   put_file(F_MOUNTED,"old");mark_on=0;mounted_marker(0);assert(path_exists(F_MOUNTED));   /* a file that is not ours is left to the start-up cleaning */
  }
  /* the log of what the system does: the first look, every change, nothing for a repeat, and an end */
  {FILE *fp;char line[400];int n;
   #define WATCH_LINES(n_) do{n_=0;map_path(LOG,lp);fp=fopen(lp,"r");if(fp){while(fgets(line,sizeof line,fp))if(strstr(line,"PS2 cache: watch +"))n_++;fclose(fp);}}while(0)
   reset();map_path(LOG,lp);unlink(lp);emu_script=emu_always;watch_reset();
   WATCH_LINES(n);assert(n==0);
   watch(0xff61,0xff61,0xff61);WATCH_LINES(n);assert(n==1);                                             /* the first look */
   for(int i=0;i<20;i++)watch(0xff61,0xff61,0xff61);WATCH_LINES(n);assert(n==1);                        /* nothing changed: nothing written */
   watch(0,0,0xff61);WATCH_LINES(n);assert(n==2);                                                       /* the disc is gone (the eject button) */
   fp=fopen(lp,"r");{int seen_real0=0,seen_ff61=0;while(fgets(line,sizeof line,fp)){if(strstr(line,"real 0000 effective 0000 fake ff61"))seen_real0=1;if(strstr(line,"real ff61 effective ff61 fake ff61"))seen_ff61=1;}fclose(fp);assert(seen_real0&&seen_ff61);}
   emu_script=emu_never;watch(0,0,0xff61);WATCH_LINES(n);assert(n==3);                                  /* the emulator state is part of it */
   fp=fopen(lp,"r");{int emu0=0;while(fgets(line,sizeof line,fp))if(strstr(line,"emulator 0 /dev_bdvd"))emu0=1;fclose(fp);assert(emu0);}
   watch_reset();emu_script=emu_always;watch(0xff61,0xff61,0xff61);WATCH_LINES(n);assert(n==4);          /* a new image mounted: a new first look */
   for(int i=0;i<400;i++)watch(i%2?0xff61:0,0xff61,0xff61);WATCH_LINES(n);assert(n==3+WATCH_MAX_LINES);   /* the log cannot be flooded: at most WATCH_MAX_LINES for one mounted image (3 came from the one before) */
   unlink(lp);watch_reset();}
  #undef WATCH_LINES
 }

 /* ---- translations (lang.h): the real lang.txt of the package, and the rules of the parser ---- */
 {char cmd[1400],dst[1200];
  reset();map_path(LANG_FILE,dst);
  snprintf(cmd,sizeof cmd,"cp data/ps2_disc_cache/lang.txt %s",dst);assert(!system(cmd));
  /* English: every key is in [en] and says exactly what is built into the plugin */
  lang_load("en");for(int i=0;i<L_COUNT;i++){if(!lang_val[i]||strcmp(lang_val[i],lang_text[i]))fprintf(stderr,"key %s: [%s] vs [%s]\n",lang_name[i],lang_val[i]?lang_val[i]:"(null)",lang_text[i]);assert(lang_val[i]&&!strcmp(lang_val[i],lang_text[i]));}
  /* Portuguese: every key is there, none left in English by accident, and the same {1} {2} {3} as the English text */
  lang_load("pt");
  for(int i=0;i<L_COUNT;i++){
   const char *e=lang_text[i],*q=lang_val[i];assert(q&&*q);
   for(char v='1';v<='3';v++){char k[4]={'{',v,'}',0};assert((strstr(e,k)!=0)==(strstr(q,k)!=0));}
   assert(strcmp(e,q)||i==L_OV_WARN-100);   /* translated (no text is the same as the English one) */
  }
  /* every language of the package: the whole file is read (it fits the buffer), every key is translated, with the same {1} {2} {3}
   * and the same number of line breaks as the English text, and nothing is left in English by accident */
  {static const char *const codes[]={"pt","fr","es","de","it","ja","ru","pl"};
   for(unsigned c=0;c<sizeof codes/sizeof *codes;c++){
    lang_load(codes[c]);assert(lang_file_state==1&&lang_n==L_COUNT&&!strcmp(lang_now,codes[c]));
    for(int i=0;i<L_COUNT;i++){
     const char *e=lang_text[i],*q=lang_val[i];assert(q&&*q&&strcmp(e,q));
     for(char v='1';v<='3';v++){char k[4]={'{',v,'}',0};assert((strstr(e,k)!=0)==(strstr(q,k)!=0));}
     {int ne=0,nq=0;for(const char *z=e;*z;z++)ne+=*z=='\n';for(const char *z=q;*z;z++)nq+=*z=='\n';assert(ne==nq);}   /* the line breaks were turned into real ones */
     {int bad=0;for(const unsigned char *z=(const unsigned char*)q;*z;z++)if(*z=='\\'||*z=='\r')bad=1;assert(!bad);}   /* no stray backslash or CR left */
    }
   }
   lang_load("xx");assert(lang_n==0);   /* a language that is not in the file: English */
   lang_load("pt");
  }
  assert(!strcmp(lang_now,"pt"));
  /* the texts the person sees come out in Portuguese, UTF-8, and go to webMAN percent-encoded */
  reset();net_on();{disc_id d2;memset(&d2,0,sizeof d2);strcpy(d2.serial,"SLES_503.30");cur_title[0]=0;copy_notice(&d2);
   assert(strstr(sent,"GET /popup.ps3?A%20copiar%20disco%20PS2%3a%20SLES%5f503.30&icon=")||strstr(sent,"GET /popup.ps3?A%20copiar%20disco%20PS2%3a%20"));
   sent_n=0;done_notice(&d2);assert(strstr(sent,"C%c3%b3pia%20PS2%20conclu%c3%adda")||strstr(sent,"C%c3%b3pia%20PS2%20conclu%c3%addda")||strstr(sent,"%c3%b3pia"));}
  /* language = en forces English whatever the console says; a key missing from a section keeps the English text */
  put_file(LANG_FILE,"# test\nlanguage = en\n[pt]\nno_space = so este\n");
  lang_load("pt");assert(!strcmp(lang_now,"en")&&!strcmp(LT(L_NO_SPACE),lang_text[L_NO_SPACE]));
  put_file(LANG_FILE,"language=auto\n[pt]\nno_space = so este\n[en]\nno_space = other\n");
  lang_load("pt");assert(!strcmp(lang_now,"pt")&&!strcmp(LT(L_NO_SPACE),"so este")&&!strcmp(LT(L_READY),lang_text[L_READY]));
  lang_load("en");assert(!strcmp(LT(L_NO_SPACE),"other"));
  put_file(LANG_FILE,"[PT]\r\n  copy_title   =   Copiar \\n {1} \\\\ fim  \r\n");   /* the section name and the key may be in any case/with spaces; \n and \\ */
  lang_load("pt");{char o[100];lang_fmt(o,sizeof o,L_COPY_TITLE,"X",0,0);assert(!strcmp(o,"Copiar \n X \\ fim"));}
  /* no file at all: English, and nothing breaks */
  sysLv2FsUnlink(LANG_FILE);lang_load("pt");assert(!strcmp(LT(L_READY),lang_text[L_READY]));
  /* the values: {1} {2} {3}, and a text longer than the buffer is cut, not overrun */
  {char o[12];lang_fmt(o,sizeof o,L_PROGRESS_COPY,"50","1.0","2.0");assert(strlen(o)==11);}
  {char o[300];lang_fmt(o,sizeof o,L_PROGRESS_COPY,"50","1.0","2.0");assert(!strncmp(o,"Copying PS2 disc: 50% (1.0 of 2.0 GB)",37));}
  /* the code of the console's language number */
  assert(!strcmp(lang_code_of(1),"en")&&!strcmp(lang_code_of(6),"pt")&&!strcmp(lang_code_of(16),"pt")&&!strcmp(lang_code_of(17),"en")&&!strcmp(lang_code_of(-1),"en")&&!strcmp(lang_code_of(99),"en"));
  /* the code is saved for the overlay, and the overlay takes it */
  lang_load("pt");lang_save();lang_now[0]=0;lang_load_saved();assert(!strcmp(lang_now,"pt")&&!strcmp(LT(L_READY),lang_text[L_READY]));   /* the code comes back from the saved file; with no lang.txt the texts are the built-in English ones */
  sysLv2FsUnlink(LANG_SAVED);lang_load_saved();assert(!strcmp(lang_now,"en"));   /* nothing saved: English */
  put_file(LANG_FILE,"[pt]\nready = Pronto\n");lang_load("pt");lang_save();lang_load("en");lang_load_saved();assert(!strcmp(lang_now,"pt")&&!strcmp(LT(L_READY),"Pronto"));
  lang_load("en");
 }
 puts("PASS: actual copy/scan code: success, no overwrite, short write, drive failure, fsync failure, corrupt readback, cancellation, disk full, mismatch, 512 KB buffer with adaptive chunk size, dual-layer copy, 8 bytes per step hash, region-based read-back (quick/full/off), no identification reads mid-copy, game names (titles list, cleaning, file name), notifications with the PS2 disc logo and the sounds (start, end, failure, cancel) through webMAN");
 return 0;
}
