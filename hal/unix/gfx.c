/* Intent: Scene-driven OpenGL/GLES 3.1 renderer and input poller implementing
 * hal/unix/gfx_raw.h (with mesh/GL/scene submodules in gfx_mesh.inc,
 * gfx_gl.inc, gfx_scene.inc) over GLFW desktop GL or surfaceless EGL + DRM
 * scanout (hal/unix/drm_scanout.h).
 * Invariant: walks FP-RISC scene values read-only and allocation-free; one
 * graphics actor serializes all GL calls and rebinds the context if migrated
 * across hart threads; explicit FPR_EVDEV replay disables live GLFW input. */

/* gfx.c (posix) — the GPU tier: a scene-driven render function.
 *
 * A C port of the gl_scene ES 3.1 renderer (es_renderer.hpp /
 * egl_headless.cpp — the Haskell-FFI original), re-seated as an FPRISC
 * HAL capability: instead of CScene structs crossing a Haskell FFI, the
 * render function WALKS AN FPRISC VALUE directly.  Same architecture as
 * the original: content-addressed mesh upload (each MeshId uploaded
 * once), the static/dynamic instance split (statics compiled to GPU
 * buffers once; dynamics re-uploaded per frame), one instanced draw per
 * (mesh, tier), offscreen FBO under surfaceless EGL, readback for
 * presentation.
 *
 * FPRISC surface (all linearized by ONE graphics service actor — the
 * GL context is thread-bound, so exactly one actor, pinned to its
 * spawn hart, may own these):
 *
 *   glInit w h        -> Int 1      create context + renderer (once)
 *   glRender scene    -> (draws, dynBytes)   walk + draw one frame
 *   glSavePpm path    -> Int 0/1    read back the FBO, write a PPM
 *   inputPoll u       -> (kind, a, b)   kind 0 = none (uniform shape)
 *
 * The Scene VALUE, in FPRISC terms (all numbers Int MILLI-units —
 * FPRISC has no floats; the walker divides by 1000):
 *
 *   scene  = (statics, dynamics, lights, camera)     4-tuple
 *   entity = (mesh, pos, yawMilli, scale, color)     5-tuple
 *   pos/scale/color = (x, y, z)                      triple
 *   light  = (pos, color)                            pair
 *   camera = (eye, target, fovMilli) triple, OR an Int = the
 *            2D case: eye distance in milli on +Z, origin target
 *   statics/dynamics/lights = lists of the above
 *
 * Input: keyboard is nonblocking stdin bytes; mouse is /dev/input/mice
 * (the kernel's 3-byte PS/2-style aggregate — works on a Linux console
 * with no window system at all; absent in containers/ssh, in which case
 * inputPoll simply never reports mouse events).  Events:
 *   (1, byte, 0) key   (2, dx, dy) relative move   (3, buttons, 0)
 *   (7, x, y) desktop pointer in framebuffer coordinates, top-left origin */
#include "fpr.h"
#include "hostlog.h"
#include "evdev_raw.h"
#ifdef FPR_DESKTOP_GL
#ifndef __APPLE__
#define GL_GLEXT_PROTOTYPES 1 /* GL/glcorearb.h gates prototypes on this;
                               * macOS's OpenGL/gl3.h always declares them */
#endif
#define GLFW_INCLUDE_GLCOREARB
#include <GLFW/glfw3.h>
#else
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <GLES2/gl2ext.h>
#include <drm/drm_fourcc.h>
#endif
#include <errno.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#ifndef FPR_DESKTOP_GL
#include "drm_scanout.h"
#endif
#include "font_sdf.h" /* the text face: an SDF atlas baked by (retired) tools/mkfont.py */

/* Opt-in mechanism timestamps. Application input-to-frame correlation lives
 * in the FP-RISC diagnostic model and the external report tool. No frame
 * budget, input policy or GPU synchronization changes in the normal path. */
static int gfx_profile_enabled(void) { return getenv("FPR_GFX_PROFILE") != NULL; }
static int64_t gfx_profile_us(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
static void gfx_profile_frame(int64_t start, int64_t drawn, int retained) {
  if (!start) return;
  int64_t submitted = gfx_profile_us();
  int finish = getenv("FPR_GFX_PROFILE_FINISH") != NULL;
  if (finish) glFinish();
  int64_t end = gfx_profile_us();
  qos_hostlog("[gfx-profile] frame start_us=%lld drawn_us=%lld submitted_us=%lld end_us=%lld retained=%d finish=%d",
    (long long)start, (long long)drawn, (long long)submitted, (long long)end, retained, finish);
}

#include "gfx_mesh.inc"

/* ==== renderer state (RenderCache, fixed-capacity C tables) ========== */
typedef struct { float model[16]; float color[4]; float clip[4]; } inst_t; /* rgb + alpha; clip x0 y0 x1 y1 (world) */
typedef struct titem titem_t;

/* the mesh table grows (doubling from this): a program may carry any
 * number of meshes, bounded by memory alone */
#define MESHES_FIRST 128
#define MAX_TEXT 4096 /* glyphs per frame, all text entities together */
#define TVF 13        /* floats per text vertex: pos3 uv2 rgba clip4 */
#define CLIP_FAR 1.0e9f
/* per mesh per tier: a 5x8 glyph is up to 40
 * cube instances, and a text-heavy screen
 * (the CLI, the browser listing) runs to
 * thousands -- 4096 was sized for 3x5 */
#define MAX_INST 16384

typedef struct {
  char *name;
  uw name_len;
  uint32_t name_hash;
  int next_named; /* one-based slot in the same bucket, zero ends the chain */
  GLuint vao, vbo, ebo;
  GLsizei indexCount;
  GLuint staticVBO; GLsizei staticCount;
  GLuint dynVBO;
  /* per-frame staging (walker output); the first nopaque are opaque */
  inst_t *stage; int nstage, nopaque;
} mesh_t;

static struct {
  int inited;
#ifdef FPR_DESKTOP_GL
  GLFWwindow *window;
  GLuint uiFbo, uiColor, uiDepth;
  int uiTried;
#else
  EGLDisplay dpy; EGLContext ctx;
#endif
  GLuint prog; GLint uProj, uView, uLightPos, uLightColor, uAmbient, uFog, uFogRange, uUnlit, uEyePos, uHemi;
  GLuint fbo, fboColor, fboDepth;
  /* the text pass: one SDF atlas, one streaming quad buffer */
  GLuint tprog, tvao, tvbo, ttex; GLint tuView, tuProj, tuFog, tuFogRange, tuTex;
  float *tstage; int ntext;
  /* the translucent pass: every mesh's tail and the text, sorted together */
  titem_t *titems; int titemCap; inst_t *tinst; float *tsorted; GLuint tinstVBO;
  /* the clip rect in force while walking a list (world x0 y0 x1 y1);
   * Ent "clip" pos 0 (w, h, 1) c sets it, a zero-width one clears it */
  float clip[4];
  int w, h, initW, initH; /* logical window size */
  int pixelW, pixelH;     /* actual colour and depth attachments */
  mesh_t *meshes; int nmeshes, mesh_cap;
  int *mesh_buckets; /* mesh_cap buckets; entries survive meshes reallocating */
  int staticCompiled;
  uint64_t lastStatics; /* value identity of the compiled statics list */
  pthread_t boundTid; int haveTid; /* thread the context is current on */
#ifndef FPR_DESKTOP_GL
  drm_out_t drm; /* the monitor link (drm_scanout.h); .on = 0 offscreen */
  EGLImageKHR scanoutImage;
  GLuint scanoutFbo, scanoutColor;
  int scanoutTried;
#endif
} G;
static uint64_t mesh_generation;
static int retained_ui_valid, retained_ui_reported;

#ifdef FPR_DESKTOP_GL
#define GFX_EVENT_CAP 64
typedef struct { int64_t kind, a, c; } gfx_event_t;
static gfx_event_t gfx_events[GFX_EVENT_CAP];
static unsigned gfx_event_read, gfx_event_write;
static double gfx_cursor_x, gfx_cursor_y;
static int gfx_have_cursor;
static int gfx_mouse_buttons;

static void gfx_key_cb(GLFWwindow *window, int key, int scancode, int action, int mods);
static void gfx_char_cb(GLFWwindow *window, unsigned int codepoint);
static void gfx_cursor_cb(GLFWwindow *window, double x, double y);
static void gfx_scroll_cb(GLFWwindow *window, double xoff, double yoff);
static void gfx_mouse_cb(GLFWwindow *window, int button, int action, int mods);
static void gfx_focus_cb(GLFWwindow *window, int focused);
#include "gfx_pixels.h"
static void gfx_size_cb(GLFWwindow *window, int w, int h);
static int gfx_target_dirty;
static void gfx_framebuffer_cb(GLFWwindow *window, int w, int h) {
  (void)window; (void)w; (void)h;
  gfx_target_dirty = 1;
  retained_ui_valid = 0;
}
static void gfx_sync_target(void);
#endif

static int gfx_input_poll_raw(int64_t *kind_out, int64_t *a_out, int64_t *c_out);

/* EGL contexts are thread-bound.  The graphics service actor's mailbox
 * is the intended serialization, but the multi-hart scheduler may
 * migrate an unpinned actor between hart threads -- so every entry
 * point rebinds if it finds itself on a new thread.  Callers are still
 * serialized (one graphics actor); this only moves the binding. */
#include "gfx_gl.inc"
#include "gfx_scene.inc"

/* ---- Public input entry point ---- */

int gfx_input_poll(int64_t *kind_out, int64_t *a_out, int64_t *c_out) {
  int result = gfx_input_poll_raw(kind_out, a_out, c_out);
  if (result && *kind_out && gfx_profile_enabled())
    qos_hostlog("[gfx-profile] input us=%lld kind=%lld a=%lld b=%lld",
      (long long)gfx_profile_us(), (long long)*kind_out, (long long)*a_out, (long long)*c_out);
  return result;
}

/* ---- Helpers ---- */

#ifdef FPR_DESKTOP_GL
static int gfx_live_input(void) {
  const char *source = getenv("FPR_EVDEV");
  return !source || !*source || !strcmp(source, "auto");
}

static void gfx_event_push(int64_t kind, int64_t a, int64_t c) {
  unsigned next = (gfx_event_write + 1) % GFX_EVENT_CAP;
  if (next == gfx_event_read) gfx_event_read = (gfx_event_read + 1) % GFX_EVENT_CAP;
  gfx_events[gfx_event_write] = (gfx_event_t){kind, a, c};
  gfx_event_write = next;
}

/* GLFW keys become SYNTHETIC EVDEV -- translated to evdev
 * codes and injected into evdev_raw's decoder, so the modifier state
 * machine, the appkit keymap, and FPR_EVDEV replay determinism are
 * all untouched (under FPR_EVDEV the injection is dropped and the
 * explicit source wins).  Modifier keys are injected AS KEYS -- the
 * one machine tracks them; GLFW's `mods` bitmask is deliberately
 * ignored so there is exactly one source of shift truth. */
static unsigned short gfx_glfw_to_evdev(int key) {
  switch (key) {
    case GLFW_KEY_A: return 30;  case GLFW_KEY_B: return 48;
    case GLFW_KEY_C: return 46;  case GLFW_KEY_D: return 32;
    case GLFW_KEY_E: return 18;  case GLFW_KEY_F: return 33;
    case GLFW_KEY_G: return 34;  case GLFW_KEY_H: return 35;
    case GLFW_KEY_I: return 23;  case GLFW_KEY_J: return 36;
    case GLFW_KEY_K: return 37;  case GLFW_KEY_L: return 38;
    case GLFW_KEY_M: return 50;  case GLFW_KEY_N: return 49;
    case GLFW_KEY_O: return 24;  case GLFW_KEY_P: return 25;
    case GLFW_KEY_Q: return 16;  case GLFW_KEY_R: return 19;
    case GLFW_KEY_S: return 31;  case GLFW_KEY_T: return 20;
    case GLFW_KEY_U: return 22;  case GLFW_KEY_V: return 47;
    case GLFW_KEY_W: return 17;  case GLFW_KEY_X: return 45;
    case GLFW_KEY_Y: return 21;  case GLFW_KEY_Z: return 44;
    case GLFW_KEY_1: return 2;   case GLFW_KEY_2: return 3;
    case GLFW_KEY_3: return 4;   case GLFW_KEY_4: return 5;
    case GLFW_KEY_5: return 6;   case GLFW_KEY_6: return 7;
    case GLFW_KEY_7: return 8;   case GLFW_KEY_8: return 9;
    case GLFW_KEY_9: return 10;  case GLFW_KEY_0: return 11;
    case GLFW_KEY_SPACE: return 57;
    case GLFW_KEY_ENTER: return 28;
    case GLFW_KEY_ESCAPE: return 1;
    case GLFW_KEY_BACKSPACE: return 14;
    case GLFW_KEY_TAB: return 15;
    case GLFW_KEY_MINUS: return 12;      case GLFW_KEY_EQUAL: return 13;
    case GLFW_KEY_LEFT_BRACKET: return 26;
    case GLFW_KEY_RIGHT_BRACKET: return 27;
    case GLFW_KEY_SEMICOLON: return 39;  case GLFW_KEY_APOSTROPHE: return 40;
    case GLFW_KEY_GRAVE_ACCENT: return 41;
    case GLFW_KEY_BACKSLASH: return 43;
    case GLFW_KEY_COMMA: return 51;      case GLFW_KEY_PERIOD: return 52;
    case GLFW_KEY_SLASH: return 53;
    case GLFW_KEY_UP: return 103;        case GLFW_KEY_DOWN: return 108;
    case GLFW_KEY_LEFT: return 105;      case GLFW_KEY_RIGHT: return 106;
    case GLFW_KEY_HOME: return 102;      case GLFW_KEY_END: return 107;
    case GLFW_KEY_PAGE_UP: return 104;   case GLFW_KEY_PAGE_DOWN: return 109;
    case GLFW_KEY_DELETE: return 111;    case GLFW_KEY_INSERT: return 110;
    case GLFW_KEY_LEFT_SHIFT: return 42; case GLFW_KEY_RIGHT_SHIFT: return 54;
    case GLFW_KEY_LEFT_CONTROL: return 29;
    case GLFW_KEY_RIGHT_CONTROL: return 97;
    case GLFW_KEY_LEFT_ALT: return 56;   case GLFW_KEY_RIGHT_ALT: return 100;
    case GLFW_KEY_CAPS_LOCK: return 58;
    default:
      if (key >= GLFW_KEY_F1 && key <= GLFW_KEY_F10)
        return (unsigned short)(59 + (key - GLFW_KEY_F1)); /* F1..F10 */
      if (key == GLFW_KEY_F11) return 87;
      if (key == GLFW_KEY_F12) return 88;
      return 0;
  }
}

static void gfx_key_cb(GLFWwindow *window, int key, int scancode, int action, int mods) {
  (void)window; (void)scancode; (void)mods;
  if (!gfx_live_input()) return;
  unsigned short code = gfx_glfw_to_evdev(key);
  if (code) {
    /* Native modifier facts rehydrate the shared decoder after focus changes.
     * The decoder still owns all keycode biasing and caps-lock semantics. */
    gfx_event_push(4, 42, (mods & GLFW_MOD_SHIFT) != 0);
    /* A combined Ctrl snapshot masquerading as left Ctrl would leave
     * a phantom key held after releasing right Ctrl. */
    if (code != 29 && code != 97) {
      gfx_event_push(4, 29, glfwGetKey(window, GLFW_KEY_LEFT_CONTROL) == GLFW_PRESS);
      gfx_event_push(4, 97, glfwGetKey(window, GLFW_KEY_RIGHT_CONTROL) == GLFW_PRESS);
    }
    gfx_event_push(4, 56, (mods & GLFW_MOD_ALT) != 0);
    gfx_event_push(4, code, action == GLFW_REPEAT ? 2 : action != GLFW_RELEASE);
  }
}

static void gfx_char_cb(GLFWwindow *window, unsigned int codepoint) {
  (void)window;
  /* ASCII control input is already represented by the evdev key above.
   * Do not enqueue a second activation for the matching character event. */
  if (gfx_live_input() && codepoint >= 128) gfx_event_push(1, codepoint, 0);
}

static void gfx_pointer_position(GLFWwindow *window, double x, double y) {
  (void)window;
  if (gfx_live_input()) gfx_event_push(7, (int64_t)x, (int64_t)y);
}

static void gfx_cursor_cb(GLFWwindow *window, double x, double y) {
  if (gfx_live_input() && gfx_have_cursor) {
    /* Collapse only complete, unread motion pairs. Preserve relative travel
     * and the latest absolute position without crossing a button edge. */
    unsigned n = (gfx_event_write + GFX_EVENT_CAP - gfx_event_read) % GFX_EVENT_CAP;
    unsigned prev = (gfx_event_write + GFX_EVENT_CAP - 2) % GFX_EVENT_CAP;
    gfx_event_t *rel = &gfx_events[prev], *abspos = &gfx_events[(prev + 1) % GFX_EVENT_CAP];
    int64_t dx = (int64_t)(x - gfx_cursor_x), dy = (int64_t)(gfx_cursor_y - y);
    if (n >= 2 && rel->kind == 2 && abspos->kind == 7) {
      rel->a += dx;
      rel->c += dy;
      gfx_event_write = (prev + 1) % GFX_EVENT_CAP;
    } else gfx_event_push(2, dx, dy);
  }
  gfx_cursor_x = x; gfx_cursor_y = y; gfx_have_cursor = 1;
  gfx_pointer_position(window, x, y);
}

/* the wheel: kind 6, a = vertical notches x10 (a trackpad's fractions
 * survive), c = horizontal */
static void gfx_scroll_cb(GLFWwindow *window, double xoff, double yoff) {
  (void)window;
  if (gfx_live_input()) gfx_event_push(6, (int64_t)lround(yoff * 10.0), (int64_t)lround(xoff * 10.0));
}

static void gfx_mouse_cb(GLFWwindow *window, int button, int action, int mods) {
  (void)mods;
  if (gfx_live_input() && button >= 0 && button < 31) {
    double x, y;
    glfwGetCursorPos(window, &x, &y);
    gfx_pointer_position(window, x, y);
    if (action == GLFW_PRESS) gfx_mouse_buttons |= 1 << button;
    else if (action == GLFW_RELEASE) gfx_mouse_buttons &= ~(1 << button);
    gfx_event_push(3, gfx_mouse_buttons, 0);
  }
}

/* Report native facts only. Focus/navigation/click policy belongs to FP-RISC. */
static void gfx_focus_cb(GLFWwindow *window, int focused) {
  (void)window;
  if (!gfx_live_input()) return;
  if (!focused) {
    /* Abandon clicks/keys, but keep the newest surface-size fact. Otherwise
     * a resize immediately followed by focus loss would leave a stale FBO. */
    gfx_event_t resize = {0, 0, 0};
    while (gfx_event_read != gfx_event_write) {
      gfx_event_t event = gfx_events[gfx_event_read];
      gfx_event_read = (gfx_event_read + 1) % GFX_EVENT_CAP;
      if (event.kind == 5) resize = event;
    }
    gfx_event_read = gfx_event_write = 0;
    if (resize.kind) gfx_event_push(resize.kind, resize.a, resize.c);
    gfx_mouse_buttons = 0; gfx_have_cursor = 0;
    qos_evdev_reset_modifiers();
  }
  gfx_event_push(8, focused != 0, 0);
}

static void gfx_size_cb(GLFWwindow *window, int w, int h) {
  (void)window;
  if (w > 0 && h > 0 && w <= 8192 && h <= 8192 && (w != G.w || h != G.h))
    gfx_event_push(5, w, h);
}

/* GLFW can change the backing scale without a logical resize. Reallocate
 * only on the graphics owner, once per frame after queued resize events. */
static void gfx_sync_target(void) {
  if (!gfx_target_dirty) return;
  gfx_target_dirty = 0;
  int w, h;
  gfx_desktop_pixels(&w, &h);
  if (w == G.pixelW && h == G.pixelH) return;
  gfx_bind_thread();
  gfx_target_storage(w, h);
  glBindFramebuffer(GL_FRAMEBUFFER, G.fbo);
  if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
    fpr_cpanic("gfx: resized framebuffer incomplete");
  retained_ui_valid = 0;
}

static int gfx_input_poll_raw(int64_t *kind_out, int64_t *a_out, int64_t *c_out) {
  gfx_bind_thread();
  glfwPollEvents(); /* fires the callbacks: keys inject into evdev_raw */
  /* Let the shell drain its sessions and shut down Portable normally. */
  if (G.window && glfwWindowShouldClose(G.window)) {
    glfwSetWindowShouldClose(G.window, GLFW_FALSE);
    *kind_out = 11;
    *a_out = *c_out = 0;
    return 1;
  }
  /* keys come back through the ONE decoder (modifier biasing, replay
   * precedence); the local queue keeps only mouse + char events */
  if (!gfx_live_input() && qos_evdev_poll(kind_out, a_out, c_out)) return 1;
  const char *pointer_replay = getenv("FPR_POINTER_EVDEV");
  if (pointer_replay && *pointer_replay && qos_mice_poll(kind_out, a_out, c_out)) return 1;
  while (gfx_event_read != gfx_event_write) {
    gfx_event_t event = gfx_events[gfx_event_read];
    gfx_event_read = (gfx_event_read + 1) % GFX_EVENT_CAP;
    if (event.kind == 5) {
      G.w = (int)event.a; G.h = (int)event.c;
      gfx_target_dirty = 1;
      retained_ui_valid = 0;
    }
    if (event.kind == 4) {
      if (qos_evdev_decode_key((unsigned short)event.a, (int)event.c, kind_out, a_out, c_out)) return 1;
      continue;
    }
    *kind_out = event.kind; *a_out = event.a; *c_out = event.c;
    return 1;
  }
  *kind_out = 0; *a_out = 0; *c_out = 0;
  return 0;
}
#else
#include <termios.h>
static struct termios gfx_tty_orig;
static int gfx_tty_restore_armed;

static void gfx_tty_restore(void) {
  if (gfx_tty_restore_armed) tcsetattr(0, TCSANOW, &gfx_tty_orig);
}

static int gfx_input_poll_raw(int64_t *kind_out, int64_t *a_out, int64_t *c_out) {
  /* evdev keyboard first (FPR_EVDEV -- a real event node, a simulated
   * device FIFO, or a pre-baked event file; evdev_raw.h): press AND
   * release arrive as distinct (4, keycode, value) events, which is
   * what a control-input consumer actually wants and stdin can't say */
  if (qos_evdev_poll(kind_out, a_out, c_out)) return 1;
  /* keyboard: one nonblocking stdin byte.  If stdin is a TERMINAL,
   * flip it raw once (no canonical buffering, no echo) so keys arrive
   * as they are pressed -- typing straight into the qosp/posix.bin
   * terminal then drives the shell live, no FIFO needed.  Restored at
   * exit. */
  static int raw_done = 0;
  if (!raw_done) {
    raw_done = 1;
    if (isatty(0)) {
      static struct termios orig;
      if (tcgetattr(0, &orig) == 0) {
        struct termios t = orig;
        t.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
        t.c_cc[VMIN] = 0;
        t.c_cc[VTIME] = 0;
        tcsetattr(0, TCSANOW, &t);
        gfx_tty_orig = orig;
        gfx_tty_restore_armed = 1;
        atexit(gfx_tty_restore);
      }
    }
  }
  int fl = fcntl(0, F_GETFL);
  fcntl(0, F_SETFL, fl | O_NONBLOCK);
  unsigned char b;
  ssize_t r = read(0, &b, 1);
  fcntl(0, F_SETFL, fl);
  int kind = 0; sw a = 0, c = 0;
  if (r == 1) { kind = 1; a = b; }
  else {
    /* mouse: the shared tier (mice_raw.c) -- /dev/input/mice */
    int64_t mk = 0, ma = 0, mc = 0;
    if (qos_mice_poll(&mk, &ma, &mc)) { kind = (int)mk; a = (sw)ma; c = (sw)mc; }
  }
  *kind_out = kind; *a_out = a; *c_out = c;
  return kind != 0;
}
#endif
