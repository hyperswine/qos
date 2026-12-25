/* Graphics.qa is the only caller. A complete Render message owns the
 * back page until the hardware acknowledges its scan. No pointers or
 * addresses from clients become DMA addresses. */
#include "board.h"
#include "desktop_volume.h"
#include "font.h"
#ifndef SURFACE_TEST
#include "fpr.h"
#endif

#define GPU ((volatile uint32_t *)MPU_RASTER)
#define VIDEO ((volatile uint32_t *)MPU_SCANOUT)
#define DESC ((volatile uint32_t *)(MPU_SCAN_BASE + 0xa0000))
#ifdef MPU_GAME
enum { CAP = 512 };
#else
enum { CAP = 192 };
#endif
enum { TILE_W = 128, TILE_H = 60 };
_Static_assert(0xa0000 + CAP * 128 <= DESKTOP_TAIL, "DMA directory exceeds page");
_Static_assert(1024 * 600 <= 0xa0000, "DMA directory overlaps scanout");
_Static_assert(MPU_SCAN_BASE - 1048576 == MPU_RAM + 6 * 1048576, "page 0");

typedef struct {
  int x, y, w, h;
  int layer, u, v, scale;
} sprite;
static sprite items[CAP];
static unsigned count, has_image;
#ifdef MPU_GAME
#include "mesh.h"
#ifndef SURFACE_TEST
static int wait_for(volatile uint32_t *, unsigned, unsigned);
#endif
#include "geometry.h"
#ifndef SURFACE_TEST
static unsigned frames, last_scan, scans, peak_faces, peak_tile, peak_dma;
static void record_frame(void) {
  unsigned scan=VIDEO[0]>>16;
  if (frames++) scans+=(scan-last_scan)&65535;
  last_scan=scan;
  if (faces>peak_faces) peak_faces=faces;
  if (biggest_tile>peak_tile) peak_tile=biggest_tile;
  if (submitted>peak_dma) peak_dma=submitted;
}
#endif
#endif
#ifndef SURFACE_TEST
static unsigned initialized, pending;
#endif
static uint8_t picture[1024];
static int image_w, image_h;

#ifndef SURFACE_TEST
static void texel(unsigned addr, unsigned value) {
  GPU[2] = addr;
  GPU[3] = value;
}
static void alphabet(void) {
  for (unsigned i = 0; i < 96; ++i)
    for (unsigned y = 0; y < 8; ++y)
      for (unsigned x = 0; x < 6; ++x) {
        int on = x < 5 && (font[i][x] & (1u << y));
        texel(i/16*1024 + (i/4%4*8+y)*32 + i%4*8+x, on ? 7 : 0);
      }
  for (int i = 0; i < 64; ++i)
    texel(6 * 1024 + i, i);
}

#endif
#ifdef MPU_HUD
#include "hud.h"
#endif
#if defined(MPU_WINDOWS) && defined(SPECTRE_MPU) && !defined(SURFACE_TEST)
#include "qlink_sruart.h"
#endif
#ifdef MPU_WINDOW_TEST
#include "../../tests/mpuwindow_probe.h"
static void probe_number(unsigned v) {
  if (v>=10) probe_number(v/10);
  qcon_putc('0'+v%10);
}
static void report_observation(void) {
  observe();
  /* The fixture's title bars are 44 px high. Report candidate rectangles
   * in paint order, including after a move. Keep application text private. */
  for (const char *s="headers"; *s; s++) qcon_putc(*s);
  for (unsigned i=0; i<ui_used; ++i) {
    const ui_box r = ui_list[i].box;
    if (r.b - r.t != 44 || r.r - r.l < 300) continue;
    qcon_putc(' '); probe_number(r.l);
    qcon_putc(','); probe_number(r.t);
    qcon_putc(','); probe_number(r.r-r.l);
  }
  qcon_putc('\n');
#ifdef MPU_HANDOFF
  if (frames && header(148,108,573) && header(164,93,617)>header(148,108,573) &&
      glyphs("lap1") && glyphs("lap2") && glyphs("Readmealive")) live|=128;
#endif
  for (const char *s="trial live=";*s;s++) qcon_putc(*s);
  probe_number(live);
  for (const char *s=" geometry=";*s;s++) qcon_putc(*s);
  probe_number(observed);
  qcon_putc('\n');
}
#endif
static int begin_frame(void) {
#ifdef MPU_HUD
  ui_reset();
#endif
  count = has_image = 0;
#ifdef MPU_GAME
#ifndef SURFACE_TEST
  prep_start=GPU[4];
#endif
  faces = biggest_tile = submitted = 0;
#endif
  return 1;
}

/* w,h in pixels for fills and in source texels for a 2x indexed image.
 * Labels are opaque 12x16 cells. The atlas has a spare 32x32 image page. */
static int enqueue(int kind, int x, int y, int w, int h,
                   const uint8_t *bytes, unsigned len) {
  if (count >= CAP || x < -4096 || x > 4096 || y < -4096 || y > 4096)
    return 0;
#ifdef MPU_GAME
  if (kind == 6) return mesh(x,y,w,h,bytes,len);
#endif
  if (kind >= 256 && kind <= 511 && w > 0 && w <= 4096 && h > 0 && h <= 4096 && len == 0) {
    int i = kind - 256;
    items[count++] = (sprite){x,y,w,h,6 | ((i >> 6) << 3),i%32,i/32%2,0};
  } else if (kind == 2 && len <= CAP-count) {
    for (unsigned i = 0; i < len; i++) {
      int k = bytes[i] - 32;
      if (k < 0 || k >= 96)
        return 0;
      items[count++] = (sprite){x+(int)i*12,y,12,16,k/16 | 24,k%4*8,k/4%4*8,128};
    }
  } else if (kind == 3 && !has_image && w > 0 && w <= 32 && h > 0 && h <= 32 &&
             len == (unsigned)(w*h)) {
    for (unsigned i = 0; i < len; ++i) {
      if (bytes[i] >= 64)
        return 0;
      picture[i] = bytes[i];
    }
    image_w = w;
    image_h = h;
    has_image = 1;
    items[count++] = (sprite){x,y,w*2,h*2,7 | 24,0,0,128};
  } else return 0;
  return 1;
}

static int descriptor(volatile uint32_t *p, const sprite *s, int ox, int oy, int z) {
  int x = s->x - ox, y = s->y - oy;
  int l = x > 0 ? x : 0, t = y > 0 ? y : 0;
  int r = x+s->w < TILE_W ? x+s->w : TILE_W;
  int b = y+s->h < TILE_H ? y+s->h : TILE_H;
  if (l >= r || t >= b)
    return 0;
  int start = l & ~3;
  p[0] = s->layer;
  p[1] = start | (t << 8) | ((r-1) << 16) | ((b-1) << 24);
  for (int j = 2; j < 20; j++) p[j] = 0;
  /* Four pixels per step. Both end groups need per-lane edge tests. */
  p[2] = start-l; p[3] = 1;
  p[5] = r-1-start; p[6] = -1;
  p[11] = z << 8;
  p[14] = s->u*256 + (start-x)*s->scale;
  p[15] = s->scale;
  p[17] = s->v*256 + (t-y)*s->scale;
  p[19] = s->scale;
  return 1;
}

#ifdef MPU_GAME
/* Each tile has an independent 8-bit depth sequence. Zero is clear.
 * Stop before wrap, even though the DMA directory has more room. A
 * failed back page never flips. The SDK can retry at a cheaper LOD. */
static int directory(volatile uint32_t *out, int x, int y) {
  unsigned n=0;
  for (unsigned i=0;i<count;i++) {
    const sprite *s=items+i;
    if (s->x>=x+TILE_W || s->y>=y+TILE_H || s->x+s->w<=x || s->y+s->h<=y) continue;
    if (s->scale<0) {
      for (int j=s->u;j<s->v;j++) {
        int used=face_command(out+n*32,triangles+j,x,y,n+1);
        n+=used;
        if (n>255) return -1;
      }
    } else {
      n+=descriptor(out+n*32,s,x,y,n+1);
      if (n>255) return -1;
    }
  }
  if (n>biggest_tile) biggest_tile=n;
  submitted+=n;
  return (int)n;
}
#endif

#ifndef SURFACE_TEST
static int wait_for(volatile uint32_t *reg, unsigned mask, unsigned expected) {
  for (unsigned i = 0; i < 250000; ++i)
    if ((*reg & mask) == expected) return 1;
  return 0;
}
static int complete(void) {
  /* A timed out flip may still latch. Never reuse either page until
   * resolving the previous request and draining both engines. */
  if (!wait_for(GPU,1,0) || !wait_for(VIDEO,1,0)) return 0;
#ifdef MPU_GAME
  if (accelerated && !wait_for(GEO,1,0)) return 0;
#endif
  if (pending && !wait_for(VIDEO,30,pending*10)) return 0;
  pending = 0;
  return 1;
}
#ifdef MPU_RETAINED
static unsigned moving,drawn,begin_cycles,begin_busy,last_input,input_pending;
#ifdef MPU_WINDOW_TEST
static unsigned force_park;
static V trial_threshold(V unused) {
  (void)unused;
  unsigned threshold=force_park ? 8388608 : 393216;
  force_park=0;
  return TAG(threshold);
}
FPR_FN(fpr_g_Sys_x2empuThreshold,trial_threshold,1);
static void sample_number(const char *name,unsigned value) {
  while (*name) qcon_putc(*name++);
  probe_number(value);
}
static void sample_present(void) {
  unsigned now=GPU[4],busy=GPU[8],scan=VIDEO[0]>>16;
  sample_number(moving ? "cursor tiles=" : "scene tiles=",drawn);
  sample_number(" paint=",now-begin_cycles);
  sample_number(" raster=",busy-begin_busy);
  sample_number(" input=",input_pending ? now-last_input : 0);
  sample_number(" scan=",scan);
  sample_number(" misses=",VIDEO[2]);
  qcon_putc(10);
}
#endif
#endif
static int paint_rows(int first, int end) {
  if (!complete()) return 0;
#ifdef MPU_RETAINED
  if (!first) {
    if (!ui_used) forget_scene();
    else {
      drawn=0;
      begin_cycles=GPU[4];
      begin_busy=GPU[8];
      if (!moving && !retain_scene()) return 0;
    }
  }
#endif
  if (!initialized) {
#ifdef MPU_GAME
    accelerated=GEO[7]==0x51475331;
    invalidate();
#endif
    alphabet();
    initialized = 1;
  }
  if (first == 0 && has_image)
    for (int y = 0; y < image_h; y++)
      for (int x = 0; x < image_w; x++)
        texel(7*1024+y*32+x,picture[y*image_w+x]);
  unsigned target = 1 ^ ((VIDEO[0] >> 3) & 1);
#ifdef MPU_GAME
#ifdef MPU_HUD
  if (ui_used) invalidate();
  if (!ui_used && accelerated) {
#else
  if (accelerated) {
#endif
    if (!stream_rows(first,end,target)) return 0;
  } else
#endif
  for (int y = first; y < end; y += TILE_H)
    for (int x = 0; x < 1024; x += TILE_W) {
#ifdef MPU_RETAINED
      if (ui_used) {
        if (!repaint[target][8*(y/TILE_H)+x/TILE_W]) continue;
        drawn++;
      }
#endif
#if defined(MPU_WINDOWS) && defined(SPECTRE_MPU)
      /* A full redraw can span seconds. Keep the polled UART moving
       * between tiles. Only the shell consumes the queued events. */
      qcon_poll();
#endif
#ifdef MPU_GAME
#ifdef MPU_HUD
#ifdef MPU_RETAINED
      int n = ui_used ? retained_directory(DESC,x,y) : directory(DESC,x,y);
#else
      int n = ui_used ? ui_directory(DESC,x,y) : directory(DESC,x,y);
#endif
#else
      int n = directory(DESC,x,y);
#endif
      if (n < 0) return 0;
#else
      unsigned n = 0;
#ifdef MPU_HUD
      if (ui_used) {
        int emitted = ui_directory(DESC,x,y);
        if (emitted < 0) return 0;
        n = emitted;
      } else
#endif
      for (unsigned i = 0; i < count; i++)
        n += descriptor(DESC + n*32, &items[i], x, y, i+1);
#endif
      asm volatile("fence rw,rw" ::: "memory");
      GPU[1] = (uint32_t)DESC;
      GPU[0] = n;
      if (!wait_for(GPU,1,0) || !wait_for(VIDEO,1,0)) return 0;
      VIDEO[1] = target*8192 + y*8 + x/TILE_W;
    }
  if (!wait_for(VIDEO,1,0)) return 0;
  if (end < 600) return 1;
#ifdef MPU_GAME
  unsigned flip_start=GPU[4];
#endif
  pending = 2 + target;
  VIDEO[0] = pending;
  if (!complete()) return 0;
#ifdef MPU_WINDOW_TEST
#ifdef MPU_RETAINED
  if (ui_used) sample_present();
  if (!moving && ui_used) {
    report_observation();
    if (glyphs("Row01")) { for (const char *p="rows first\n";*p;p++) qcon_putc(*p); }
    if (glyphs("Row24")) { for (const char *p="rows last\n";*p;p++) qcon_putc(*p); }
  }
#else
  if (ui_used) report_observation();
#endif
#endif
#ifdef MPU_GAME
#ifdef MPU_HUD
  if (ui_used) {
#ifdef MPU_RETAINED
    scene_presented(target);
    if (!moving) input_pending=0;
#endif
    return 1;
  }
#endif
  unsigned cost=GPU[4]-flip_start;
  if (cost>present_peak) present_peak=cost;
  if (accelerated)
    for (int i=0;i<10;i++) dirty[target][i]=0;
  record_frame();
#endif
  return 1;
}
static V draw(V kind, V x, V y, V w, V h, V data) {
#ifdef MPU_TEST_NOTE
  /* Test volume only. Report a match only after the completed flip.
     Never print an application's label contents. */
  static int note;
  if (UNTAG(kind) == 0) note = 0;
  if (UNTAG(kind) == 2) {
    str_t *label = (str_t *)data;
    static const char expected[] = "Native note saved";
    unsigned i = 0;
    while (i < label->len && i < sizeof(expected)-1 && label->bytes[i] == expected[i]) ++i;
    if (i == sizeof(expected)-1 && i == label->len) note = 1;
  }
  if (UNTAG(kind) == 5) {
    int ok = paint_rows(300,600);
    if (ok && note)
      for (const char *p = "fixture note presented\n"; *p; ++p) hal_putc(*p);
    return TAG(ok);
  }
#endif
  if (UNTAG(kind) == 0) return TAG(begin_frame());
  if (UNTAG(kind) == 4) return TAG(paint_rows(0,300));
  if (UNTAG(kind) == 5) return TAG(paint_rows(300,600));
#ifdef MPU_RETAINED
  if (UNTAG(kind) == 15) return TAG(layer_flatten());
  if (UNTAG(kind) == 16) return TAG(1);
#else
  if (UNTAG(kind) == 15 || UNTAG(kind) == 16) return TAG(0);
#endif
  str_t *s = (str_t *)data;
  return TAG(enqueue(UNTAG(kind),UNTAG(x),UNTAG(y),UNTAG(w),UNTAG(h),s->bytes,s->len));
}
static V sample_video(V field) {
  unsigned status = VIDEO[0];
  switch (UNTAG(field)) {
    case 0: return TAG(status >> 16);
    case 1: return TAG(VIDEO[1] >> 16);
    case 2: return TAG(VIDEO[1] & 65535);
    case 3: return TAG(VIDEO[2]);
#ifdef MPU_GAME
    case 4: return TAG(peak_faces);
    case 5: return TAG(peak_tile);
    case 6: return TAG(peak_dma);
    case 7: return TAG(frames);
    case 8: return TAG(scans);
    case 9:
#ifdef MPU_RETAINED
      forget_scene();
#endif
      reset_metrics();
      frames=scans=peak_faces=peak_tile=peak_dma=0;
      return TAG(0);
    case 10: case 11: case 12: case 13: case 14: case 15: case 16: case 17: case 18:
      return TAG(metrics(UNTAG(field)) & 0x3fffffff);
    case 19: return TAG(accelerated);
#endif
    default: return TAG(status & 31);
  }
}
FPR_FN(fpr_g_Sys_x2empuDraw, draw, 6);
FPR_FN(fpr_g_Sys_x2empuVideo, sample_video, 1);
#endif

#ifndef SURFACE_TEST
#include "qlink_sruart.h"
/* The next event, with a run of pointer moves reduced to the last. A
 * frame takes longer than the host's move interval, so answering every
 * move would leave a drag further behind the hand with each one. Order
 * against keys and buttons is unchanged. */
static int next_event(uint8_t *evt) {
  static uint8_t held[4];
  static int holding;
  if (holding) __builtin_memcpy(evt,held,4);
  else if (qport_in_read(&qlink_board_port,evt,4) != 4) return 0;
  holding = 0;
  while (evt[0] == 2 && qport_in_read(&qlink_board_port,held,4) == 4) {
    if (held[0] != 2) { holding = 1; break; }
    __builtin_memcpy(evt,held,4);
  }
  return 1;
}
/* Keep the desktop alive while the HDMI pins are idle. Bit 5 advertises
 * the switch. Older fabrics fault on reads as well as writes to +0x10. */
static unsigned hdmi_state(unsigned action) {
  if (!(VIDEO[0] & (1u << 5))) return QLINK_HDMI_UNSUPPORTED;
  if (action != QLINK_HDMI_STATUS) {
    VIDEO[4] = action;
    /* Requested bit 0 and synchronized applied bit 1 must agree. */
    if (!wait_for(VIDEO + 4, 3, action * 3)) return QLINK_HDMI_TIMEOUT;
  }
  return (VIDEO[4] >> 1) & 1;
}
static V read_key(V unused) {
  uint8_t evt[4];
  if (!next_event(evt)) return TAG(0);
  if (evt[0] == QLINK_HDMI && evt[1] <= QLINK_HDMI_STATUS &&
      evt[2] && evt[2] == qlink_board_port.session) {
    evt[1] = hdmi_state(evt[1]);
    qport_send(&qlink_board_port, QLINK_CH_DISPLAY, evt, sizeof evt);
    return TAG(0);
  }
  if (evt[0] < 1 || evt[0] > 3) return TAG(0);
#ifdef MPU_RETAINED
  if (retained) {
    last_input=GPU[4]; input_pending=1;
    unsigned pos=evt[1]+256u*evt[2]+65536u*evt[3];
#ifdef MPU_WINDOW_TEST
    if (evt[0]==1 && pos==65536+64) {
      force_park=1;
      return TAG(0);
    }
#endif
    if (evt[0]==2 && pos<1024u*600u && ui_used &&
        (pointer_x!=(int)(pos%1024) || pointer_y!=(int)(pos/1024))) {
      move_pointer(pos%1024,pos/1024);
      moving=1;
      if (!paint_rows(0,300) || !paint_rows(300,600)) forget_scene();
      moving=0;
    }
  }
#endif
  return TAG(evt[1] + 256u*evt[2] + 65536u*evt[3] + ((evt[0]-1u)<<24));
}
FPR_FN(fpr_g_Sys_x2empuKey, read_key, 1);
#endif
