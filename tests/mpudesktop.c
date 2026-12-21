/* QEMU only. Keep the real scheduler, namespace, QLog, Graphics.qa,
 * packages and loader. Substitute scripted events and inspect the text
 * that would have been submitted to the hardware descriptor encoder. */
#include "../bsp/spectre-mpu/metrics.c"
static unsigned opened, running, returning, homes;
#ifdef DESKTOP_FAILURES
static unsigned refused, bad, failed;
#endif
static int starts(V text, const char *prefix) {
  str_t *s = (str_t *)text;
  for (unsigned i=0; prefix[i]; ++i)
    if (i >= s->len || prefix[i] != s->bytes[i]) return 0;
  return 1;
}
static void show(V text) {
  str_t *s = (str_t *)text;
  for (uw i=0; i<s->len; ++i) hal_putc(s->bytes[i]);
  hal_putc('\n');
}
static V report(V text) {
  show(text);
#ifdef DESKTOP_FAILURES
  if (starts(text,"exit denied refused grant")) ++refused;
  if (starts(text,"exit broken bad image")) ++bad;
  if (starts(text,"exit pressure failed: dead actor: memory: this program's budget of 32768 bytes")) ++failed;
#endif
  if (starts(text,"exit clock closed clock") || starts(text,"exit files closed files")) ++returning;
  return TAG(1);
}
static V video(V field) { (void)field; return TAG(0); }
static V draw(V op, V x, V y, V w, V h, V data) {
  (void)x; (void)y; (void)w; (void)h;
  if (UNTAG(op) == 2) {
    show(data);
    if (starts(data,"Native note saved")) ++opened;
    if (starts(data,"stopwatch 0:")) ++running;
    if (starts(data,"QOS  /  Main") && returning) ++homes;
  }
  return TAG(1);
}
#define KEY(k) (65536+(k))
#define CLICK(x,y) (1<<24)+1024*(y)+(x), (2<<24)+1, (2<<24)
static V input(V ignored) {
  (void)ignored;
  static unsigned at;
  static const unsigned events[] = {
#ifdef DESKTOP_FAILURES
    KEY(28), CLICK(410,200), CLICK(760,200), CLICK(180,350),
    KEY(108), CLICK(140,102), KEY(1)
#else
    KEY(28), KEY(57), CLICK(200,180), KEY(1),
    CLICK(410,200), KEY(108), CLICK(140,102), KEY(1)
#endif
  };
  if (at == sizeof(events)/sizeof(*events)) {
#ifdef DESKTOP_FAILURES
    int pass = opened && homes && returning == 1 && refused == 1 && bad == 1 && failed == 1;
#else
    int pass = opened && running && homes >= 2 && returning == 2;
#endif
    const char *result = pass ? "desktop: HOLDS\n" : "desktop: FAILED\n";
    while (*result) hal_putc(*result++);
    hal_poweroff(!pass);
    return TAG(0);
  }
  return TAG(events[at++]);
}
FPR_FN(fpr_g_Sys_x2empuReport, report, 1);
FPR_FN(fpr_g_Sys_x2empuDraw, draw, 6);
FPR_FN(fpr_g_Sys_x2empuVideo, video, 1);
FPR_FN(fpr_g_Sys_x2empuKey, input, 1);
