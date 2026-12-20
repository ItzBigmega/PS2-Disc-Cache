/* Which of the plugin's own XMB sounds does system_plugin.rco have? GPL-3.0-or-later.
 *
 * The three sounds (snd_ps2dc_start, snd_ps2dc_done, snd_ps2dc_cancel) only exist if they were added to
 * /dev_flash/vsh/resource/system_plugin.rco (see the README). When webMAN is asked for a sound that the RCO does not
 * have, nothing is played (not tested on a console), so the plugin looks first, once, and uses the XMB's own sounds
 * (snd_system_ok, snd_trophy, snd_cancel) for the ones that are missing.
 *
 * The RCO keeps the names of its objects in a table that is compressed with zlib (the file here: a zlib stream a few
 * bytes after the header, 62 KB when inflated, with every snd_ name in it). This file inflates the zlib streams that
 * start in the first 1 KB of the RCO, one after the other, and looks for the names in the bytes as they come out
 * (nothing is kept but the last 32 KB, which the inflate needs for its back references, so the buffer is the
 * caller's). If no zlib stream is found the whole file is searched as it is (an RCO whose tables are not compressed).
 * The inflate is the usual canonical-Huffman decoder (like Mark Adler's puff.c), written to read from the file. */
#ifndef PS2DC_RCO_H
#define PS2DC_RCO_H
#define RCO_WIN 32768u
#define RCO_NAMES 3
static const char *const rco_name[RCO_NAMES]={"snd_ps2dc_start","snd_ps2dc_done","snd_ps2dc_cancel"};
typedef struct {
 s32 fd;u8 ib[512];unsigned ip,il;u32 bb;int bc;int eof;
 u8 *w;u32 wo;unsigned mask;
 /* signature of the table of names (the installer): FNV-1a 64 of every run of at least 6 characters of [A-Za-z0-9_.],
  * without our own three names, added up (tsum), xored (txor) and counted (tcnt); th/tl are the run being read */
 u64 tsum,txor,th,own[RCO_NAMES];u32 tcnt,tl;
} rco_t;
#define RCO_FNV0 0xcbf29ce484222325ULL
static u64 rco_fnv(const char *n) {u64 h=RCO_FNV0;while(*n){h^=(u8)*n++;h*=0x100000001b3ULL;}return h;}
static void rco_tok_end(rco_t *s) {
 if(s->tl>=6){
  int own=0;
  for(unsigned k=0;k<RCO_NAMES;k++)if(s->th==s->own[k])own=1;
  if(!own){s->tsum+=s->th;s->txor^=s->th;s->tcnt++;}
 }
 s->th=RCO_FNV0;s->tl=0;
}
static int rco_byte(rco_t *s) {
 if(s->ip>=s->il){
  u64 g=0;
  if(s->eof||sysLv2FsRead(s->fd,s->ib,sizeof s->ib,&g)||!g){s->eof=1;return -1;}
  s->il=(unsigned)g;s->ip=0;
 }
 return s->ib[s->ip++];
}
static int rco_bits(rco_t *s,int need,u32 *out) {
 u32 v=s->bb;
 while(s->bc<need){int b=rco_byte(s);if(b<0)return -1;v|=(u32)b<<s->bc;s->bc+=8;}
 s->bb=v>>need;s->bc-=need;
 *out=v&((1u<<need)-1u);
 return 0;
}
static void rco_put(rco_t *s,u8 c) {
 s->w[s->wo&(RCO_WIN-1)]=c;s->wo++;
 if((c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')||c=='_'||c=='.'){s->th^=c;s->th*=0x100000001b3ULL;s->tl++;}
 else rco_tok_end(s);
 for(unsigned k=0;k<RCO_NAMES;k++){
  const char *n=rco_name[k];unsigned l=slen(n);
  if((char)c!=n[l-1]||s->wo<l)continue;
  unsigned i=0;
  while(i<l&&s->w[(s->wo-l+i)&(RCO_WIN-1)]==(u8)n[i])i++;
  if(i==l)s->mask|=1u<<k;
 }
}
static int rco_dec(rco_t *s,const short *count,const short *symbol) {
 int code=0,first=0,index=0;
 for(int len=1;len<=15;len++){
  u32 b;
  if(rco_bits(s,1,&b))return -1;
  code|=(int)b;
  int c=count[len];
  if(code-c<first)return symbol[index+(code-first)];
  index+=c;first+=c;first<<=1;code<<=1;
 }
 return -1;
}
static int rco_cons(short *count,short *symbol,const short *length,int n) {
 short offs[16];int left=1;
 for(int len=0;len<=15;len++)count[len]=0;
 for(int sym=0;sym<n;sym++)count[length[sym]]++;
 if(count[0]==n)return 0;
 for(int len=1;len<=15;len++){left<<=1;left-=count[len];if(left<0)return left;}
 offs[1]=0;
 for(int len=1;len<=14;len++)offs[len+1]=(short)(offs[len]+count[len]);
 for(int sym=0;sym<n;sym++)if(length[sym]!=0)symbol[offs[length[sym]]++]=(short)sym;
 return left;
}
static int rco_codes(rco_t *s,const short *lc,const short *ls,const short *dc,const short *ds) {
 static const short lens[29]={3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
 static const short lext[29]={0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
 static const short dists[30]={1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
 static const short dext[30]={0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
 int sym;
 do{
  if(s->wo>(1u<<21))return -1;                  /* far more than any name table: not what we are looking for */
  sym=rco_dec(s,lc,ls);
  if(sym<0)return -1;
  if(sym<256)rco_put(s,(u8)sym);
  else if(sym>256){
   u32 e;int len,dist,d;
   sym-=257;if(sym>=29)return -1;
   if(rco_bits(s,lext[sym],&e))return -1;
   len=lens[sym]+(int)e;
   d=rco_dec(s,dc,ds);if(d<0||d>=30)return -1;
   if(rco_bits(s,dext[d],&e))return -1;
   dist=dists[d]+(int)e;
   if((u32)dist>s->wo||(u32)dist>RCO_WIN)return -1;
   while(len--)rco_put(s,s->w[(s->wo-(u32)dist)&(RCO_WIN-1)]);
  }
 }while(sym!=256);
 return 0;
}
static int rco_inflate(rco_t *s) {
 int last;
 do{
  u32 type,l;
  if(rco_bits(s,1,&l)||rco_bits(s,2,&type))return -1;
  last=(int)l;
  if(type==0){
   u32 len,nlen;
   s->bb=0;s->bc=0;
   {int a=rco_byte(s),b=rco_byte(s),c=rco_byte(s),d=rco_byte(s);
    if((a|b|c|d)<0)return -1;
    len=(u32)a|((u32)b<<8);nlen=(u32)c|((u32)d<<8);}
   if(len!=(~nlen&0xffffu))return -1;
   while(len--){int c=rco_byte(s);if(c<0)return -1;rco_put(s,(u8)c);}
  }else if(type==1||type==2){
   short lc[16],ls[288],dc[16],ds[30],length[320];
   if(type==1){
    int i;
    for(i=0;i<144;i++)length[i]=8;
    for(;i<256;i++)length[i]=9;
    for(;i<280;i++)length[i]=7;
    for(;i<288;i++)length[i]=8;
    rco_cons(lc,ls,length,288);
    for(i=0;i<30;i++)length[i]=5;
    rco_cons(dc,ds,length,30);
   }else{
    static const short order[19]={16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};
    u32 nl,nd,nc;int index,err;
    if(rco_bits(s,5,&nl)||rco_bits(s,5,&nd)||rco_bits(s,4,&nc))return -1;
    nl+=257;nd+=1;nc+=4;
    if(nl>286||nd>30)return -1;
    for(index=0;index<(int)nc;index++){u32 v;if(rco_bits(s,3,&v))return -1;length[order[index]]=(short)v;}
    for(;index<19;index++)length[order[index]]=0;
    if(rco_cons(lc,ls,length,19)!=0)return -1;
    index=0;
    while(index<(int)(nl+nd)){
     int sym=rco_dec(s,lc,ls);
     if(sym<0)return -1;
     if(sym<16)length[index++]=(short)sym;
     else{
      int rep,ln=0;u32 e;
      if(sym==16){if(index==0)return -1;ln=length[index-1];if(rco_bits(s,2,&e))return -1;rep=3+(int)e;}
      else if(sym==17){if(rco_bits(s,3,&e))return -1;rep=3+(int)e;}
      else{if(rco_bits(s,7,&e))return -1;rep=11+(int)e;}
      if(index+rep>(int)(nl+nd))return -1;
      while(rep--)length[index++]=(short)ln;
     }
    }
    if(length[256]==0)return -1;
    err=rco_cons(lc,ls,length,(int)nl);
    if(err<0||(err>0&&(int)nl-lc[0]!=1))return -1;
    err=rco_cons(dc,ds,length+nl,(int)nd);
    if(err<0||(err>0&&(int)nd-dc[0]!=1))return -1;
   }
   if(rco_codes(s,lc,ls,dc,ds))return -1;
  }else return -1;
 }while(!last);
 return 0;
}
static void rco_seek(rco_t *s,u64 off) {
 u64 pos=0;
 sysLv2FsLSeek64(s->fd,(s64)off,0,&pos);
 s->ip=s->il=0;s->bb=0;s->bc=0;s->eof=0;s->wo=0;s->th=RCO_FNV0;s->tl=0;
}
/* Looks in the RCO at path. win is RCO_WIN bytes of scratch. Returns -1 if the file cannot be read, 0 if it was
 * searched and no zlib stream could be read from it (searched as it is), 1 if the names came out of a zlib stream;
 * *mask gets one bit per name of rco_name[] that was found. sig (may be 0) gets the signature of the table of names
 * (sum, xor, count: see rco_t), of the zlib streams only. */
static int rco_probe_sig(const char *path,u8 *win,unsigned *mask,u64 *sum,u64 *xr,u32 *cnt) {
 rco_t s;u8 head[1024];u64 g=0;int streams=0;
 *mask=0;if(sum)*sum=0;if(xr)*xr=0;if(cnt)*cnt=0;
 if(sysLv2FsOpen(path,SYS_O_RDONLY,&s.fd,0,0,0))return -1;
 s.w=win;s.mask=0;s.ip=s.il=0;s.bb=0;s.bc=0;s.eof=0;s.wo=0;s.tsum=s.txor=0;s.tcnt=0;s.th=RCO_FNV0;s.tl=0;
 for(unsigned k=0;k<RCO_NAMES;k++)s.own[k]=rco_fnv(rco_name[k]);
 if(sysLv2FsRead(s.fd,head,sizeof head,&g)||g<16){sysLv2FsClose(s.fd);return -1;}
 for(u64 i=0;i+2<g;i++){
  if(head[i]!=0x78||((((unsigned)head[i]<<8)|head[i+1])%31u)!=0)continue;
  u64 a=s.tsum,b=s.txor;u32 c=s.tcnt;
  rco_seek(&s,i+2);
  if(!rco_inflate(&s)&&s.wo>=4096){rco_tok_end(&s);streams++;}
  else{s.tsum=a;s.txor=b;s.tcnt=c;}                  /* a candidate that was not a stream: its characters do not count */
 }
 if(!streams){                                        /* tables not compressed: the bytes of the file as they are */
  int c;
  rco_seek(&s,0);
  while((c=rco_byte(&s))>=0)rco_put(&s,(u8)c);
 }
 sysLv2FsClose(s.fd);
 *mask=s.mask;
 if(streams){if(sum)*sum=s.tsum;if(xr)*xr=s.txor;if(cnt)*cnt=s.tcnt;}
 return streams?1:0;
}
static int rco_probe(const char *path,u8 *win,unsigned *mask) {return rco_probe_sig(path,win,mask,0,0,0);}
#endif
