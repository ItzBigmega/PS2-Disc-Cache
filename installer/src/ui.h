/* Text on a 32-bit framebuffer with an 8x16 bitmap font (Latin-1), word wrap and UTF-8 input. GPL-3.0-or-later.
 * No system calls: tests/test_ui.c runs it on the host and writes a picture. */
#ifndef UI_H
#define UI_H
#include "font8x16.h"
typedef struct {unsigned *px;unsigned w,h,stride,scale,mx,my;} ui_scr;
#define UI_BG   0xff101820u
#define UI_FG   0xffe8e8e8u
#define UI_DIM  0xff90a0b0u
#define UI_HEAD 0xff60c0ffu
#define UI_SEL  0xff60c0ffu
#define UI_SELT 0xff101820u
#define UI_OK   0xff70e090u
#define UI_BAD  0xffff7070u
#define UI_LINE 18u                               /* pixels per text line before scaling */
static void ui_init(ui_scr *s,unsigned *px,unsigned w,unsigned h,unsigned stride_px) {
 s->px=px;s->w=w;s->h=h;s->stride=stride_px;
 s->scale=h/360;if(s->scale<1)s->scale=1;          /* 480p: 1, 720p: 2, 1080p: 3 */
 s->mx=w/16;s->my=h/16;                           /* margin: televisions crop the edges */
}
static unsigned ui_cols(const ui_scr *s) {return (s->w-2*s->mx)/(8*s->scale);}
static unsigned ui_rows(const ui_scr *s) {return (s->h-2*s->my)/(UI_LINE*s->scale);}
static void ui_fill(ui_scr *s,unsigned x,unsigned y,unsigned w,unsigned h,unsigned col) {
 for(unsigned j=0;j<h&&y+j<s->h;j++){unsigned *d=s->px+(y+j)*s->stride;for(unsigned i=0;i<w&&x+i<s->w;i++)d[x+i]=col;}
}
static void ui_clear(ui_scr *s) {ui_fill(s,0,0,s->w,s->h,UI_BG);}
static void ui_glyph(ui_scr *s,unsigned col,unsigned row,unsigned cp,unsigned fg) {
 unsigned k=s->scale,x0=s->mx+col*8*k,y0=s->my+row*UI_LINE*k;
 if(cp<0x20||cp>0xff)cp=0x3f;
 const unsigned char *g=font8x16[cp-0x20];
 for(unsigned y=0;y<16;y++)for(unsigned x=0;x<8;x++)if(g[y]>>(7-x)&1)ui_fill(s,x0+x*k,y0+y*k,k,k,fg);
}
static unsigned ui_next(const char **p) {         /* next UTF-8 code point (Latin-1 range kept, others become '?') */
 const unsigned char *q=(const unsigned char*)*p;unsigned c=*q;
 if(!c)return 0;
 if(c<0x80){*p+=1;return c;}
 if((c&0xe0)==0xc0&&(q[1]&0xc0)==0x80){*p+=2;c=((c&0x1f)<<6)|(q[1]&0x3f);return c<0x100?c:0x3f;}
 {unsigned n=(c&0xf0)==0xe0?3:(c&0xf8)==0xf0?4:1;*p+=n;return 0x3f;}
}
static unsigned ui_len(const char *s,unsigned n) { /* code points in the first n bytes of s */
 unsigned c=0;const char *e=s+n;while(s<e&&ui_next(&s))c++;return c;
}
/* draws s at (col,row), wrapping at word boundaries inside the screen (the lines after the first start at col). Returns the next free row. */
static unsigned ui_puts(ui_scr *s,unsigned col,unsigned row,const char *t,unsigned fg) {
 unsigned cols=ui_cols(s),rows=ui_rows(s),x=col;
 while(*t&&row<rows){
  if(*t=='\n'){row++;x=col;t++;continue;}
  if(*t==' '){if(x>col)x++;t++;if(x>=cols){row++;x=col;}continue;}
  {const char *e=t;unsigned wl;while(*e&&*e!=' '&&*e!='\n')e++;
   wl=ui_len(t,(unsigned)(e-t));
   if(x>col&&x+wl>cols){row++;x=col;if(row>=rows)break;}
   while(t<e){const char *b=t;unsigned cp=ui_next(&t);(void)b;if(x>=cols){row++;x=col;if(row>=rows)break;}ui_glyph(s,x,row,cp,fg);x++;}
  }
 }
 return x>col?row+1:row;
}
/* a highlighted line (a menu item): the bar over the whole width, the text on it */
static void ui_bar(ui_scr *s,unsigned row,const char *t) {
 unsigned k=s->scale;
 ui_fill(s,s->mx-4*k,s->my+row*UI_LINE*k,s->w-2*s->mx+8*k,UI_LINE*k,UI_SEL);
 ui_puts(s,1,row,t,UI_SELT);
}
#endif
