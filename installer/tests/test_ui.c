/* Host test of ui.h: draws sample screens (English and Portuguese texts, long lines that wrap) and writes PPM pictures
 * to the folder given as argument; checks that text was drawn inside the margins. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/ui.h"
static int bad;
#define CHECK(c) do{if(!(c)){printf("FAIL line %d: %s\n",__LINE__,#c);bad=1;}}while(0)
static void ppm(const ui_scr *s,const char *dir,const char *name) {
 char p[256];snprintf(p,sizeof p,"%s/%s.ppm",dir,name);
 FILE *f=fopen(p,"wb");if(!f){bad=1;return;}
 fprintf(f,"P6\n%u %u\n255\n",s->w,s->h);
 for(unsigned y=0;y<s->h;y++)for(unsigned x=0;x<s->w;x++){unsigned c=s->px[y*s->stride+x];fputc((c>>16)&255,f);fputc((c>>8)&255,f);fputc(c&255,f);}
 fclose(f);
}
static unsigned outside(const ui_scr *s) {   /* pixels that are not background inside the outer 3/4 of the margins */
 unsigned n=0,mx=s->mx*3/4,my=s->my*3/4;
 for(unsigned y=0;y<s->h;y++)for(unsigned x=0;x<s->w;x++)if((x<mx||x>=s->w-mx||y<my||y>=s->h-my)&&s->px[y*s->stride+x]!=UI_BG)n++;
 return n;
}
int main(int argc,char **argv) {
 static const unsigned res[3][2]={{720,480},{1280,720},{1920,1080}};
 const char *dir=argc>1?argv[1]:".";
 for(int r=0;r<3;r++){
  unsigned w=res[r][0],h=res[r][1];unsigned *px=malloc((size_t)w*h*4);ui_scr s;char nm[32];
  ui_init(&s,px,w,h,w);ui_clear(&s);
  CHECK(ui_cols(&s)>=40);CHECK(ui_rows(&s)>=14);
  ui_puts(&s,0,0,"PS2 Disc Cache - Instalador",UI_HEAD);
  ui_bar(&s,2,"Instalar: vers\xc3\xa3o Full");
  ui_puts(&s,1,3,"Instalar: vers\xc3\xa3o Lite",UI_FG);
  ui_puts(&s,1,4,"Desinstalar",UI_FG);
  ui_puts(&s,0,6,"Plugin e os 3 sons do XMB. O system_plugin.rco \xc3\xa9 alterado (guarda-se uma c\xc3\xb3pia do original). Ac\xc3\xa7\xc3\xa3o \xc3\x81\xc3\x89\xc3\x95 \xc3\xa0\xc3\xaa\xc3\xb5 \xe2\x82\xac.",UI_DIM);
  {unsigned nr=ui_puts(&s,0,9,"Sons do XMB: instalados.\nboot_plugins.txt: line added\n",UI_OK);CHECK(nr==11);}
  ui_puts(&s,0,ui_rows(&s)-1,"Cima/Baixo: escolher     Cruz: confirmar     C\xc3\xadrculo: sair",UI_DIM);
  CHECK(outside(&s)==0);
  snprintf(nm,sizeof nm,"ui_%u",h);ppm(&s,dir,nm);
  /* a very long word and a text that does not fit must not write outside the screen */
  ui_clear(&s);
  {char big[3000];memset(big,'W',sizeof big-1);big[sizeof big-1]=0;ui_puts(&s,0,0,big,UI_FG);
   for(int i=0;i<200;i++)ui_puts(&s,0,i,"x y z\n\n",UI_FG);}
  CHECK(outside(&s)==0);
  free(px);
 }
 printf(bad?"ui test FAILED\n":"ui test passed\n");
 return bad;
}
