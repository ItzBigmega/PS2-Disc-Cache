/* SHA-1 (public domain algorithm), small. */
#ifndef INS_SHA1_H
#define INS_SHA1_H
typedef struct {u32 h[5];u64 n;u8 b[64];u32 bl;} sha1_t;
static u32 sha1_rol(u32 v,int s){return (v<<s)|(v>>(32-s));}
static void sha1_blk(sha1_t *c,const u8 *p) {
 u32 w[80],a=c->h[0],b=c->h[1],d=c->h[3],e=c->h[4],cc=c->h[2],t;
 for(int i=0;i<16;i++)w[i]=((u32)p[4*i]<<24)|((u32)p[4*i+1]<<16)|((u32)p[4*i+2]<<8)|p[4*i+3];
 for(int i=16;i<80;i++)w[i]=sha1_rol(w[i-3]^w[i-8]^w[i-14]^w[i-16],1);
 for(int i=0;i<80;i++){
  u32 f,k;
  if(i<20){f=(b&cc)|(~b&d);k=0x5a827999;}
  else if(i<40){f=b^cc^d;k=0x6ed9eba1;}
  else if(i<60){f=(b&cc)|(b&d)|(cc&d);k=0x8f1bbcdc;}
  else{f=b^cc^d;k=0xca62c1d6;}
  t=sha1_rol(a,5)+f+e+k+w[i];e=d;d=cc;cc=sha1_rol(b,30);b=a;a=t;
 }
 c->h[0]+=a;c->h[1]+=b;c->h[2]+=cc;c->h[3]+=d;c->h[4]+=e;
}
static void sha1_init(sha1_t *c){c->h[0]=0x67452301;c->h[1]=0xefcdab89;c->h[2]=0x98badcfe;c->h[3]=0x10325476;c->h[4]=0xc3d2e1f0;c->n=0;c->bl=0;}
static void sha1_add(sha1_t *c,const u8 *p,u32 n) {
 c->n+=n;
 while(n){u32 k=64-c->bl;if(k>n)k=n;memcpy(c->b+c->bl,p,k);c->bl+=k;p+=k;n-=k;if(c->bl==64){sha1_blk(c,c->b);c->bl=0;}}
}
static void sha1_end(sha1_t *c,u8 out[20]) {
 u64 bits=c->n*8;u8 z=0x80;
 sha1_add(c,&z,1);z=0;
 while(c->bl!=56)sha1_add(c,&z,1);
 {u8 l[8];for(int i=0;i<8;i++)l[i]=(u8)(bits>>(56-8*i));sha1_add(c,l,8);}
 for(int i=0;i<5;i++){out[4*i]=(u8)(c->h[i]>>24);out[4*i+1]=(u8)(c->h[i]>>16);out[4*i+2]=(u8)(c->h[i]>>8);out[4*i+3]=(u8)c->h[i];}
}
static void sha1_hex(const u8 *d,u32 n,char out[41]) {
 sha1_t c;u8 h[20];static const char x[]="0123456789abcdef";
 sha1_init(&c);sha1_add(&c,d,n);sha1_end(&c,h);
 for(int i=0;i<20;i++){out[2*i]=x[h[i]>>4];out[2*i+1]=x[h[i]&15];}
 out[40]=0;
}
#endif
