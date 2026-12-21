/* Fixture-only frame checks shared by virt32 and the volatile windows-test
 * profile. Never expose application strings on the UART. */
static unsigned observed;
#ifdef MPU_WINDOWS
static unsigned live;
#endif
/* Header rectangles and their order come from the real Scene2D layout.
 * Track an exposed header being raised, dragged and then resized. */
static int header(int x,int y,int w) {
  for (unsigned i=0;i<ui_used;i++) {
    ui_box b=ui_list[i].box;
    if (b.l==x && b.t==y && b.r==x+w && b.b==y+44) return (int)i+1;
  }
  return 0;
}
static int glyphs(const char *text) {
  for (unsigned i=0;i<ui_used;i++) {
    unsigned j=0;
    while (text[j] && i+j<ui_used && ui_list[i+j].glyph==text[j]) j++;
    if (!text[j]) return 1;
  }
  return 0;
}
static void observe(void) {
  int a=header(112,72,573), b=header(148,108,573);
  if (glyphs("Clock") && glyphs("Files") && glyphs("OPEN")) observed|=1;
  if (a && !b) observed|=2;
  if (a && b>a) observed|=4;
  if (b && a>b) observed|=8;
  if (b && header(164,93,573)>b) observed|=16;
  if (b && header(164,93,617)>b) observed|=32;
#ifdef MPU_WINDOWS
  /* Every string is from the actual SDK view, even when the other
   * window occludes it. Spaces advance the pen without a descriptor. */
  int running=glyphs("stopwatch") && !glyphs("paused");
  int lap=running && glyphs("lap1");
  int file=glyphs("Readmealive");
  if (glyphs("stopwatchpaused")) live|=1;
  if (lap && !b) live|=2;
  if (lap && b && glyphs("Notes") && glyphs("Readme")) live|=4;
  if (lap && file && b>a && a) live|=8;
  if (lap && file && b && header(164,93,617)>b) live|=16;
  if (lap && file && glyphs("lap2")) live|=32;
  if (lap && !file && glyphs("lap2") && b>header(164,93,617) && glyphs("Notes")) live|=64;
#endif
}
