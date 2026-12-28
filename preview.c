#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "ui.h"
static unsigned img[1280*720];
int main(void){static Ui u={.count=2,.progress=-1,.fs=1,.right=1,.fcur=2};
u.d[0].sectors=60437492;u.d[0].fsi=(FsInfo){"exFAT","","","5D9C464B","MBR, 0x07",32768,29510};
u.d[1].sectors=15728640;u.d[1].port=1;
ui_draw(&u,img,1280,720);FILE*f=fopen("a.ppm","wb");fprintf(f,"P6 1280 720 255\n");for(int i=0;i<1280*720;i++){fputc(img[i]>>16,f);fputc(img[i]>>8,f);fputc(img[i],f);}return fclose(f);}
