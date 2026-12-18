#include "../hal/unix/gfx_pixels.h"
#include <assert.h>

static void check(int w, int h, int fw, int fh, int scale, int x, int y) {
  int a, b;
  gfx_pixels(w, h, fw, fh, scale, &a, &b);
  assert(a == x && b == y);
}
int main(void) {
  check(1280,720,2560,1440,0,2560,1440);
  check(1280,720,1280,720,0,1280,720);
  check(800,600,1200,900,0,1200,900);
  check(800,600,0,0,0,800,600);
  check(800,600,1600,1200,1,800,600);
  check(800,600,800,600,2,1600,1200);
  check(5000,3000,10000,6000,2,5000,3000);
}
