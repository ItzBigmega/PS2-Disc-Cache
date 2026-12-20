/* WAV parsing and audio block filling for the overlay's own sounds. GPL-3.0-or-later.
 *
 * Pure functions: they read and write caller-supplied memory only, so the host test
 * (tests/test_overlay.c) runs exactly the code the PRX runs. The system side (finding the
 * cellAudio functions, the port, the timing) is in overlay.c.
 *
 * Accepted files: RIFF/WAVE, PCM, 16 bit, 1 or 2 channels, 8000..96000 Hz, up to 10 s.
 * Anything else is refused and the overlay falls back to an XMB sound. The audio port
 * runs at 48 kHz, so other rates are resampled with linear interpolation. */
#ifndef PS2DC_AUDIO_H
#define PS2DC_AUDIO_H

#define AU_BLOCK_FRAMES 256        /* cellAudio block: 256 frames of float, interleaved */
#define AU_RATE 48000
#define AU_MAX_SECONDS 10

typedef struct {
 u32 ch;                          /* 1 or 2 */
 u32 rate;                        /* Hz */
 u32 off;                         /* offset of the first sample in the file */
 u32 frames;                      /* sample frames available */
} wav_info;

#define WAV_ERR_RIFF   (-1)       /* not a RIFF/WAVE file */
#define WAV_ERR_FMT    (-2)       /* no fmt chunk before the data */
#define WAV_ERR_FORMAT (-3)       /* not 16-bit PCM, 1-2 channels, 8-96 kHz */
#define WAV_ERR_DATA   (-4)       /* no data chunk */
#define WAV_ERR_LONG   (-5)       /* longer than AU_MAX_SECONDS */
#define WAV_ERR_EMPTY  (-6)       /* no samples */

static inline u32 le16(const u8 *p) {return (u32)p[0]|((u32)p[1]<<8);}
static inline u32 le32(const u8 *p) {return (u32)p[0]|((u32)p[1]<<8)|((u32)p[2]<<16)|((u32)p[3]<<24);}
static inline int wav_tag(const u8 *p,const char *t) {return p[0]==(u8)t[0]&&p[1]==(u8)t[1]&&p[2]==(u8)t[2]&&p[3]==(u8)t[3];}

/* Looks through the chunks (unknown ones, such as LIST metadata, are skipped). */
/* d holds the first n bytes of a file of total bytes (n < total when only the start is in memory, as
 * when a long file is read through a small window); wav_parse is the case n == total. */
static inline int wav_parse2(const u8 *d,u32 n,u32 total,wav_info *w) {
 u32 pos=12,have_fmt=0,ch=0,rate=0;
 if(n<44||!wav_tag(d,"RIFF")||!wav_tag(d+8,"WAVE"))return WAV_ERR_RIFF;
 while(pos+8<=n){
  u32 sz=le32(d+pos+4),body=pos+8;
  if(wav_tag(d+pos,"fmt ")){
   if(sz<16||body+16>n)return WAV_ERR_FMT;
   if(le16(d+body)!=1||le16(d+body+14)!=16)return WAV_ERR_FORMAT;       /* PCM, 16 bit */
   ch=le16(d+body+2);rate=le32(d+body+4);
   if(ch<1||ch>2||rate<8000||rate>96000)return WAV_ERR_FORMAT;
   have_fmt=1;
  }else if(wav_tag(d+pos,"data")){
   u32 avail=total-body,bytes=sz<avail?sz:avail,frames;
   if(!have_fmt)return WAV_ERR_FMT;
   frames=bytes/(2*ch);
   if(!frames)return WAV_ERR_EMPTY;
   if(frames>rate*AU_MAX_SECONDS)return WAV_ERR_LONG;
   w->ch=ch;w->rate=rate;w->off=body;w->frames=frames;
   return 0;
  }
  if(sz>n||body+sz>n)break;                                             /* truncated chunk */
  pos=body+sz+(sz&1u);                                                 /* chunks are word aligned */
 }
 return have_fmt?WAV_ERR_DATA:WAV_ERR_FMT;
}

static inline int wav_parse(const u8 *d,u32 n,wav_info *w) {return wav_parse2(d,n,n,w);}

static inline int wav_s16(const u8 *pcm,u32 frame,u32 ch,u32 c) {
 const u8 *p=pcm+((u64)frame*ch+c)*2;
 return (int)(short)(u16)le16(p);
}

/* Fills one block (AU_BLOCK_FRAMES frames of interleaved stereo float) from 16-bit PCM,
 * resampling to 48 kHz by linear interpolation. pos is the read position in source frames
 * with 16 fractional bits; step is (rate << 16) / 48000. Mono is copied to both channels.
 * Returns 1 when the source has been used up (the rest of the block is silence). */
static inline int au_fill(float *dst,const u8 *pcm,u32 frames,u32 ch,u32 step,u64 *pos) {
 int done=0;
 for(u32 k=0;k<AU_BLOCK_FRAMES;k++){
  u64 p=*pos;u32 i=(u32)(p>>16),f=(u32)(p&0xFFFFu);
  if(i>=frames){dst[2*k]=0.0f;dst[2*k+1]=0.0f;done=1;continue;}
  {
   u32 j=(i+1<frames)?i+1:i;
   for(u32 c=0;c<2;c++){
    u32 cc=(ch==2)?c:0;
    int a=wav_s16(pcm,i,ch,cc),b=wav_s16(pcm,j,ch,cc);
    dst[2*k+c]=((float)a+(float)(b-a)*(float)f*(1.0f/65536.0f))*(1.0f/32768.0f);
   }
  }
  *pos=p+step;
 }
 if((*pos>>16)>=frames)done=1;
 return done;
}
#endif
