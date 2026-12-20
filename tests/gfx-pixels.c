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
  assert(gfx_ui_samples(1280,720,1) == 0);
  assert(gfx_ui_samples(1280,720,2) == 2);
  assert(gfx_ui_samples(3840,2160,8) == 4);
  assert(gfx_ui_samples(2160,3840,4) == 4);
  assert(gfx_ui_samples(3841,2160,8) == 0);
  assert(gfx_ui_samples(1280,0,4) == 0);
  float step = (18.0f - 0.017f) / 720;
  /* Logs tile at 1280x720. The side band must meet the corner. */
  assert(gfx_ui_aligned(5.819f, step / 2) == 233 * step);
  assert(gfx_ui_aligned(0.399f, step) == 16 * step);
  assert(gfx_ui_aligned(6.019f, step / 2) == 241 * step);
  assert(gfx_ui_aligned(-0.225f, step) == -9 * step);
  assert(gfx_ui_aligned(0.224f, step) == 9 * step);
  assert(gfx_ui_aligned(0.037f, step) == 0.037f);
}
