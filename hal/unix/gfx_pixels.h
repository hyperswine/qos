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
/* Bound the extra RGBA8 + depth storage to four samples at UHD. */
static inline int gfx_ui_samples(int w, int h, int supported) {
  if (w <= 0 || h <= 0 || w > (3840 * 2160) / h || supported < 2) return 0;
  return supported >= 4 ? 4 : 2;
}

/* Scene2D stores half-pixel centres in integer milli-units. ShellArt
 * then scales both centre and size by (camera - depth) / camera and
 * truncates again. Recover only values within that quantisation error.
 * Otherwise adjacent pieces of a rounded box can leave a sample uncovered. */
static inline float gfx_ui_aligned(float value, float step) {
  if (step <= 0.003f) return value;
  float units = value / step;
  if (units < -65536 || units > 65536) return value;
  int nearest = (int)(units < 0 ? units - 0.5f : units + 0.5f);
  float aligned = nearest * step;
  float delta = aligned - value;
  return delta < -0.00151f || delta > 0.00151f ? value : aligned;
}
#endif
