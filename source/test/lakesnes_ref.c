// LakeSnes itself with the same pad script format as main_host
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "snes.h"
#include "cart.h"
typedef struct{int f,n;unsigned b;}St; static St st[20000]; static int nst;
static unsigned pb(char*s){const char*N[]={"B","Y","SELECT","START","UP","DOWN","LEFT","RIGHT","A","X","L","R"};unsigned v=0;for(char*t=strtok(s,"+");t;t=strtok(0,"+"))for(int i=0;i<12;i++)if(!strcmp(t,N[i]))v|=1u<<i;return v;}
int main(int c,char**v){FILE*f=fopen(v[1],"rb");static uint8_t rom[8<<20];int n=fread(rom,1,sizeof rom,f);fclose(f);int fr=atoi(v[2]);
f=fopen(v[3],"r");char l[128],b[64];int a,e,k,h;while(fgets(l,128,f)){if(sscanf(l,"R %d %d %d %d %63s",&a,&e,&k,&h,b)==5){unsigned m=pb(b);for(int i=a;i<e&&nst<20000;i+=k)st[nst++]=(St){i,h,m};}else if(sscanf(l,"%d %d %63s",&a,&k,b)==3)st[nst++]=(St){a,k,pb(b)};}
int from=atoi(v[4]),every=atoi(v[5]);Snes*s=snes_init();snes_loadRom(s,rom,n);if(c>7){f=fopen(v[7],"rb");fread(s->cart->ram,1,s->cart->ramSize,f);fclose(f);}snes_setPixelFormat(s,pixelFormatRGBX);static uint8_t px[512*480*4];
for(int i=0;i<fr;i++){unsigned p=0;for(int j=0;j<nst;j++)if(i>=st[j].f&&i<st[j].f+st[j].n)p|=st[j].b;for(int j=0;j<12;j++)snes_setButtonState(s,1,j,p>>j&1);snes_runFrame(s);
if(i>=from&&(i+1)%every==0){snes_setPixels(s,px);char q[256];sprintf(q,"%s/f%06d.ppm",v[6],i+1);FILE*o=fopen(q,"wb");fprintf(o,"P6 256 224 255\n");for(int y=0;y<224;y++)for(int x=0;x<256;x++){uint8_t*t=px+((y*2+16)*512+x*2)*4;fputc(t[3],o);fputc(t[2],o);fputc(t[1],o);}fclose(o);}}return 0;}
