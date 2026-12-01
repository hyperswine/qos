/* gamehost.c -- the host mechanisms of the native game runner
 * (native/mods/gamerun.fpr): FP-RISC entry points over the raw GPU, input
 * and sound tiers QOS Portable's host uses (hal/unix: gfx_raw.h,
 * snd_raw.h), a monotonic clock, and append-only record files for the
 * game's storage tasks. Linked into a `fpr build` executable; no QOS. */
#include "os_value.h"
#include "gfx_raw.h"
#include "snd_raw.h"
#include <stdio.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#ifdef FPR_DESKTOP_GL
#include <GLFW/glfw3.h>
#endif

static V gh_init(V w, V h) { gfx_init((int)UNTAG(w), (int)UNTAG(h)); return V_UNIT; }
FPR_FN(fpr_g_GameHost_x2einit, gh_init, 2);

static V gh_mesh(V name, V text) {
  char *n = os_cstr(name, "GameHost.mesh");
  const str_t *t = (const str_t *)text;
  int64_t r = gfx_mesh_load(n, (const char *)t->bytes, t->len);
  free(n);
  return TAG(r);
}
FPR_FN(fpr_g_GameHost_x2emesh, gh_mesh, 2);

/* draws, or -1 when the renderer refused the scene */
static V gh_render(V scene, V ents, V dist) {
  int64_t draws = 0, bytes = 0;
  int rc = UNTAG(dist) == 0 ? gfx_render_scene((uint64_t)scene, &draws, &bytes)
                            : gfx_render_overlay((uint64_t)scene, (uint64_t)ents, UNTAG(dist), &draws, &bytes);
  return TAG(rc ? -1 : draws);
}
FPR_FN(fpr_g_GameHost_x2erender, gh_render, 3);

static V gh_snap(V path) { char *p = os_cstr(path, "GameHost.snap"); int rc = gfx_save_ppm(p); free(p); return TAG(rc); }
FPR_FN(fpr_g_GameHost_x2esnap, gh_snap, 1);

/* one input event at a time: poll answers its kind (0 = none) and keeps
 * the two arguments for evA / evB */
static int64_t ev_a, ev_b;
static V gh_poll(V u) { (void)u; int64_t k = 0; return TAG(gfx_input_poll(&k, &ev_a, &ev_b) ? k : 0); }
FPR_FN(fpr_g_GameHost_x2epoll, gh_poll, 1);
static V gh_ev_a(V u) { (void)u; return TAG(ev_a); }
FPR_FN(fpr_g_GameHost_x2eevA, gh_ev_a, 1);
static V gh_ev_b(V u) { (void)u; return TAG(ev_b); }
FPR_FN(fpr_g_GameHost_x2eevB, gh_ev_b, 1);

/* 1 once the player has asked the window to close (desktop GL only) */
static V gh_closing(V u) { (void)u;
#ifdef FPR_DESKTOP_GL
  GLFWwindow *w = glfwGetCurrentContext();
  return TAG(w && glfwWindowShouldClose(w));
#else
  return TAG(0);
#endif
}
FPR_FN(fpr_g_GameHost_x2eclosing, gh_closing, 1);

static V gh_now_ms(V u) { (void)u; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t);
  return TAG((int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000); }
FPR_FN(fpr_g_GameHost_x2enowMs, gh_now_ms, 1);
static V gh_sleep_ms(V ms) { int64_t m = UNTAG(ms); if (m > 0) usleep((useconds_t)(m * 1000)); return V_UNIT; }
FPR_FN(fpr_g_GameHost_x2esleepMs, gh_sleep_ms, 1);

static V gh_tone(V wave, V f0, V f1, V ms, V vol, V delay) {
  return TAG(qos_snd_play(UNTAG(wave), UNTAG(f0), UNTAG(f1), UNTAG(ms), UNTAG(vol), UNTAG(delay)));
}
FPR_FN(fpr_g_GameHost_x2etone, gh_tone, 6);
static V gh_music(V path, V vol) { char *p = os_cstr(path, "GameHost.music"); int r = qos_snd_music(p, UNTAG(vol)); free(p); return TAG(r); }
FPR_FN(fpr_g_GameHost_x2emusic, gh_music, 2);

/* ---- storage: one file per name, records "<length>\n<bytes>" appended
 * and fsynced; replay joins every record, latest answers the last ---- */
static V gh_append(V path, V text) {
  char *p = os_cstr(path, "GameHost.append");
  const str_t *t = (const str_t *)text;
  FILE *f = fopen(p, "ab"); free(p);
  if (!f) return os_errno();
  int bad = fprintf(f, "%llu\n", (unsigned long long)t->len) < 0 || fwrite(t->bytes, 1, t->len, f) != t->len
            || fflush(f) || fsync(fileno(f));
  if (fclose(f)) bad = 1;
  return bad ? os_errno() : os_ok(os_str("", 0));
}
FPR_FN(fpr_g_GameHost_x2eappend, gh_append, 2);

static V gh_read(V path, int latest) {
  char *p = os_cstr(path, "GameHost.read");
  FILE *f = fopen(p, "rb"); free(p);
  if (!f) return os_err("no such file");
  buf_t out = {0, 0, 0}; unsigned long long len; int seen = 0, bad = 0;
  while (fscanf(f, "%llu", &len) == 1 && fgetc(f) == '\n') {
    if (latest) out.n = 0;
    if (!buf_room(&out, len) || fread(out.p + out.n, 1, len, f) != len) { bad = 1; break; }
    out.n += len; seen = 1;
  }
  fclose(f);
  V r = bad ? os_err("damaged record file") : (latest && !seen) ? os_err("no such file") : os_ok(os_str(out.p ? out.p : "", out.n));
  free(out.p);
  return r;
}
static V gh_replay(V path) { return gh_read(path, 0); }
FPR_FN(fpr_g_GameHost_x2ereplay, gh_replay, 1);
static V gh_latest(V path) { return gh_read(path, 1); }
FPR_FN(fpr_g_GameHost_x2elatest, gh_latest, 1);
static V gh_mkdirs(V path) {
  char *p = os_cstr(path, "GameHost.mkdirs");
  for (char *s = p + 1; *s; s++) if (*s == '/') { *s = 0; mkdir(p, 0755); *s = '/'; }
  mkdir(p, 0755); free(p); return V_UNIT;
}
FPR_FN(fpr_g_GameHost_x2emkdirs, gh_mkdirs, 1);
