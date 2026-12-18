#ifndef QOS_GFX_PIXELS_H
#define QOS_GFX_PIXELS_H

/* Input and the app viewport use logical coordinates. Only rasterisation
 * follows backing pixels. Keep the existing allocation ceiling for 8K windows. */
static inline void gfx_pixels(int w, int h, int native_w, int native_h,
                              int scale, int *out_w, int *out_h) {
  int pw = w, ph = h;
  if (scale == 2 && w <= 4096 && h <= 4096) {
    pw = 2 * w; ph = 2 * h;
  } else if (scale != 1 && native_w > 0 && native_h > 0 &&
             native_w <= 8192 && native_h <= 8192) {
    pw = native_w; ph = native_h;
  }
  *out_w = pw; *out_h = ph;
}
#endif
