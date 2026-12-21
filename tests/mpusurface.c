/* Independent pixel reference for tests/mpugraphics.fpr. Supply the
 * palette.hex used for synthesis on stdin. */
#include <stdio.h>
#include <assert.h>
#include <stdint.h>
#include "../bsp/spectre-mpu/font.h"
static uint32_t palette[256];
static uint8_t frame[600][1024];

static void fill(int x, int y, int w, int h, int i) {
  for (int v = y; v < y+h; ++v)
    for (int u = x; u < x+w; ++u)
      if ((unsigned)v < 600 && (unsigned)u < 1024)
        frame[v][u] = i;
}
static void label(int x, int y, const char *s) {
  for (; *s; ++s, x+=12)
    for (int v = 0; v < 8; v++)
      for (int u = 0; u < 6; u++) {
        int on = u < 5 && (font[*s-32][u] & (1<<v));
        fill(x+2*u,y+2*v,2,2,on ? 199 : 192);
      }
}
static uint32_t signature(void) {
  uint32_t h = 0;
  for (int v=0;v<600;v++)
    for (int u=0;u<1024;u++)
      h = ((h<<5) | (h>>27)) + palette[frame[v][u]];
  return h;
}
int main(void) {
  for (int i=0;i<256;i++)
    if (scanf("%x",&palette[i]) != 1) return 1;
  fill(-23,-10,1070,98,171);
  fill(113,117,809,343,132);
  fill(114,118,807,341,0);
  fill(1001,581,400,100,239);
  label(39,35,"QOS  /  SPECTRE-MPU");
  label(157,165,"COUNTER");
  label(157,405,"ENTER   Increment");
  for (int i=0;i<21;i++)
    fill(121+2*(i%7),57+2*(i/7),2,2,(i%7>=2 && i%7<=4) ? 229 : 225);
  for (int i=1;i<=2;i++) {
    label(157,206,i==1 ? "Value  1" : "Value  2");
    uint32_t h=signature();
    printf("Value %d scan %08x hi=%u lo=%u\n", i, h, h>>16, h&65535);
  }
}
