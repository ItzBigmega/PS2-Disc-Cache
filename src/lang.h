/* Translations, shared by the copy plugin and by the overlay.
 *
 * Every text the person sees (notifications, the overlay's lines) is a key of LANG_KEYS below with its English text built in, so the
 * plugin works with no file at all. The translations are in PS2DC_DATA/lang.txt (UTF-8):
 *
 *     # comment
 *     language = auto          <- "auto": the language of the console; or a code ("pt") to force one
 *     [pt]
 *     copy_skipped = Cópia ignorada. ...
 *
 * One [section] per language code, "key = text" lines; "\n" in a text is a line break, "{1}", "{2}", "{3}" are the values the plugin
 * puts in (a game name, a number). A key that is missing from the file keeps its English text. Adding a language is adding a section.
 *
 * The console's language is read from the XMB settings object of the VSH (xsetting_0AF1F161, slot 0x28 "GetSystemLanguage", which
 * gives the usual 0..19 language numbers). The copy plugin finds it out and writes the code to PS2DC_RUN/language; the overlay reads that
 * file, so there is a single place where the language is decided. */
#ifndef PS2DC_LANG_H
#define PS2DC_LANG_H

/* X(enum name, key in lang.txt, English text) */
#define LANG_KEYS(X) \
 X(L_ASK_COPY,"ask_copy","This PS2 disc is not on the hard drive yet.\nPress R3 to copy it ({1} s left).") \
 X(L_COPY_SKIPPED,"copy_skipped","Copy skipped. Reinsert the disc to be asked again.") \
 X(L_COPY_TITLE,"copy_title","Copying PS2 disc: {1}\nPress L3 + R3 to cancel.") \
 X(L_COPY_DONE,"copy_done","PS2 copy complete: {1}. Start the game from the disc icon in the Game menu.") \
 X(L_CANCEL_REMOVED,"cancel_removed","PS2 disc removed. Copy cancelled.\n{1}\nUnfinished copy deleted. Reinsert the disc to start again.") \
 X(L_CANCEL_OTHER,"cancel_other","PS2 copy cancelled.\n{1}\nThe unfinished copy was deleted.") \
 X(L_NO_SPACE,"no_space","Not enough free space on the hard drive for this disc.") \
 X(L_NAME_EXISTS,"name_exists","A different file with the same name is already on the hard drive, so the copy was not started.") \
 X(L_COPY_NOT_STARTED,"copy_not_started","The copy could not start. The hard drive may be full or protected.") \
 X(L_INFO_COPYING,"info_copying","Copying your PS2 disc to the hard drive.\nPlease wait and do not start the game yet.\nPress L3 + R3 to cancel.") \
 X(L_INFO_CHECKING,"info_checking","Copy finished. Checking that it is complete...") \
 X(L_PROGRESS_COPY,"progress_copy","Copying PS2 disc: {1}% ({2} of {3} GB)\nPlease do not start the game yet.\nPress L3 + R3 to cancel.") \
 X(L_PROGRESS_CHECK,"progress_check","Checking copy: {1}% ({2} of {3} GB)\nPlease do not start the game yet.\nPress L3 + R3 to cancel.") \
 X(L_CHECK_FAILED,"check_failed","The copy did not pass the final check and was removed. Please try again.") \
 X(L_COPY_FAILED,"copy_failed","Something went wrong while copying, so the unfinished copy was removed. Please try again.") \
 X(L_EJECT_FAILED,"eject_failed","The disc could not be taken out. The game stays mounted.") \
 X(L_TIDY_FAILED,"tidy_failed","Could not tidy up after the disc was removed.") \
 X(L_EJECT_AFTER_UNMOUNT,"eject_after_unmount","The game was unmounted, but the disc could not be taken out.") \
 X(L_DRIVE_OPEN_FAILED,"drive_open_failed","Could not read the disc. Take it out and insert it again.") \
 X(L_DISC_UNREADABLE,"disc_unreadable","Could not read this disc. It may be dirty, scratched or not a PS2 game.") \
 X(L_SCAN_CANCELLED,"scan_cancelled","Cancelled. Insert the disc again to try again.") \
 X(L_MOUNT_FAILED,"mount_failed","The copy is saved, but the game could not be set up automatically.") \
 X(L_START_FAILED,"start_failed","PS2 Disc Cache could not start.") \
 X(L_READY,"ready","PS2 Disc Cache is ready. Insert a PS2 disc.") \
 X(L_OV_COPYING,"overlay_copying","Copying...") \
 X(L_OV_CHECKING,"overlay_checking","Verifying copy...") \
 X(L_OV_WARN,"overlay_warn","Do not remove the disc")

#define LG_FN static __attribute__((unused))
#ifndef SYS_O_TRUNC
#define SYS_O_TRUNC 001000 /* same value as lv2/sysfs.h */
#endif
#define LANG_ENUM(e,k,t) e,
#define LANG_NAME(e,k,t) k,
#define LANG_TEXT(e,k,t) t,
enum {LANG_KEYS(LANG_ENUM) L_COUNT};
static const char *const lang_name[L_COUNT]={LANG_KEYS(LANG_NAME)};
static const char *const lang_text[L_COUNT]={LANG_KEYS(LANG_TEXT)};

#define LANG_FILE PS2DC_DATA "/lang.txt"
#define LANG_SAVED PS2DC_RUN "/language"
static char lang_buf[65536];            /* the file (all the languages, about 24 KB now); the texts of the chosen language point into it */
static const char *lang_val[L_COUNT];   /* 0: not translated, the English text is used */
static char lang_now[8]="en";
static int lang_file_state;             /* 0 lang.txt could not be opened, 1 read, 2 read but longer than the buffer (cut) */
static int lang_n;                      /* texts found for lang_now (of L_COUNT) */           /* the code in use */

/* The text of a key in the language in use. */
LG_FN const char *LT(int k) {return (k>=0&&k<L_COUNT&&lang_val[k])?lang_val[k]:lang_text[k];}

LG_FN unsigned lg_len(const char *s) {unsigned n=0;while(s[n])n++;return n;}
LG_FN int lg_same(const char *a,const char *b) {while(*a&&*a==*b){a++;b++;}return *a==*b;}
LG_FN char lg_lower(char c) {return (c>='A'&&c<='Z')?(char)(c+32):c;}
LG_FN int lg_same_i(const char *a,const char *b) {while(*a&&lg_lower(*a)==lg_lower(*b)){a++;b++;}return *a==*b;}
LG_FN char *lg_trim(char *s) {
 while(*s==' '||*s=='\t')s++;
 unsigned n=lg_len(s);
 while(n&&(s[n-1]==' '||s[n-1]=='\t'||s[n-1]=='\r'))s[--n]=0;
 return s;
}
/* The language number of the console (CELL_SYSUTIL_LANG_*) -> the code of the section. Brazilian and European Portuguese share "pt". */
LG_FN const char *lang_code_of(int id) {
 /* The numbers are those that THIS console's VSH gives (measured: Portuguese (Portugal) gives 6, plugin.log "console language id 6"), which
 * are one lower than CELL_SYSUTIL_LANG from 6 up (there Dutch is 6 and Portuguese 7). 0..5 are not measured and are taken as they are
 * in CELL_SYSUTIL_LANG. */
 static const char *const c[20]={"ja","en","fr","es","de","it","pt","ru","ko","zh","zh","fi","sv","da","no","pl","pt","en","tr","en"};
 return (id>=0&&id<20)?c[id]:"en";
}
LG_FN void lg_copy(char *o,unsigned cap,const char *s) {unsigned i=0;while(s[i]&&i+1<cap){o[i]=s[i];i++;}o[i]=0;}

/* Reads lang.txt and takes the texts of the section `code` ("auto" in the file's `language =` line means: this code). */
LG_FN void lang_load(const char *code) {
 s32 fd;u64 got=0;
 for(int i=0;i<L_COUNT;i++)lang_val[i]=0;
 lg_copy(lang_now,sizeof lang_now,code);
 lang_n=0;lang_file_state=0;
 if(sysLv2FsOpen(LANG_FILE,SYS_O_RDONLY,&fd,0,0,0))return;
 sysLv2FsRead(fd,lang_buf,sizeof lang_buf-1,&got);sysLv2FsClose(fd);
 lang_file_state=got>=sizeof lang_buf-1?2:1;
 lang_buf[got<sizeof lang_buf-1?got:sizeof lang_buf-1]=0;
 /* the part before the first [section]: "language = xx" forces a language. The lines are looked at in a copy: nothing is written into the file's text. */
 for(const char *p=lang_buf;*p&&*p!='[';){
  char l[80];unsigned n=0;
  while(*p&&*p!='\n'){if(n+1<sizeof l)l[n++]=*p;p++;}
  l[n]=0;if(*p)p++;
  {char *t=lg_trim(l);
   if((t[0]=='l'||t[0]=='L')&&lg_lower(t[1])=='a'&&lg_lower(t[2])=='n'){
    char *e=t;while(*e&&*e!='=')e++;
    if(*e=='='){*e=0;char *k=lg_trim(t),*v=lg_trim(e+1);
     if(lg_same_i(k,"language")&&*v&&!lg_same_i(v,"auto")&&lg_len(v)<sizeof lang_now)lg_copy(lang_now,sizeof lang_now,v);}
   }}
 }
 int in=0;char *p=lang_buf;
 while(*p){
  char *line=p;while(*p&&*p!='\n')p++;
  if(*p)*p++=0;
  line=lg_trim(line);
  if(!*line||*line=='#'||*line==';')continue;
  if(*line=='['){char *e=line+1;while(*e&&*e!=']')e++;*e=0;in=lg_same_i(lg_trim(line+1),lang_now);continue;}
  if(!in)continue;
  char *e=line;while(*e&&*e!='=')e++;
  if(*e!='=')continue;
  *e=0;
  {char *key=lg_trim(line),*val=e+1;
   while(*val==' '||*val=='\t')val++;
   {unsigned n=lg_len(val);while(n&&(val[n-1]==' '||val[n-1]=='\t'||val[n-1]=='\r'))val[--n]=0;}
   /* \n -> line break, \\ -> \ (in place: the result is never longer) */
   {char *r=val,*w=val;while(*r){if(*r=='\\'&&r[1]=='n'){*w++='\n';r+=2;}else if(*r=='\\'&&r[1]=='\\'){*w++='\\';r+=2;}else *w++=*r++;}*w=0;}
   for(int i=0;i<L_COUNT;i++)if(lg_same(key,lang_name[i])){if(!lang_val[i])lang_n++;lang_val[i]=val;break;}
  }
 }
}

/* The copy plugin: the language of the console (xsetting_0AF1F161()->GetSystemLanguage); the code is saved for the overlay. The
 * object is a table of 32-bit descriptors; nothing is trusted: any failure leaves English. */
#ifndef LANG_NO_DETECT
extern u32 imp_xsetting_obj(void);
extern int call_opd32_1(u32 opd,u32 arg);
LG_FN int lang_console_id(void) {
 static volatile int out;
 u32 obj=imp_xsetting_obj();
 if(!obj)return -1;
 u32 fd=*(volatile u32*)(u64)(obj+0x28);
 if(!fd)return -1;
 out=-1;
 if(call_opd32_1(fd,(u32)(u64)&out))return -1;
 return out;
}
#endif
LG_FN void lang_save(void) {
 s32 fd;u64 w;
 if(sysLv2FsOpen(LANG_SAVED,SYS_O_WRONLY|SYS_O_CREAT|SYS_O_TRUNC,&fd,0666,0,0))return;
 sysLv2FsWrite(fd,lang_now,lg_len(lang_now),&w);sysLv2FsClose(fd);
}
/* The overlay: the code that the plugin saved (English if there is none). */
LG_FN void lang_load_saved(void) {
 char c[8]="en";s32 fd;u64 got=0;
 if(!sysLv2FsOpen(LANG_SAVED,SYS_O_RDONLY,&fd,0,0,0)){char b[8];for(unsigned z=0;z<sizeof b;z++)b[z]=0;sysLv2FsRead(fd,b,7,&got);sysLv2FsClose(fd);
  {char *t=lg_trim(b);if(*t)lg_copy(c,sizeof c,t);}}
 lang_load(c);
}

/* A text with its values put in: {1}, {2} and {3} are replaced by a1, a2 and a3. */
LG_FN void lang_fmt(char *o,unsigned cap,int key,const char *a1,const char *a2,const char *a3) {
 const char *t=LT(key);unsigned n=0;
 while(*t&&n+1<cap){
  if(t[0]=='{'&&t[1]>='1'&&t[1]<='3'&&t[2]=='}'){
   const char *a=t[1]=='1'?a1:t[1]=='2'?a2:a3;
   if(a)while(*a&&n+1<cap)o[n++]=*a++;
   t+=3;
  }else o[n++]=*t++;
 }
 o[n]=0;
}
#endif
