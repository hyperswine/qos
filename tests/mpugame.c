/* virt32 observer. Use the real bounded descriptor path before simulating
 * a successful flip. Script a save, a second launch and a complete game. */
#include "../bsp/spectre-mpu/metrics.c"
#include "../bsp/spectre-mpu/game.c"
#define SURFACE_TEST 1
#include "../bsp/spectre-mpu/surface.c"
static int stage,requested,turns,preview;
static unsigned high[9];
static int prefix(V text, const char *p) {
  str_t *s = (str_t *)text;
  for (unsigned i=0; p[i]; ++i)
    if (i>=s->len || p[i]!=s->bytes[i]) return 0;
  return 1;
}
static void line(const char *s) { while (*s) hal_putc(*s++); hal_putc('\n'); }
static V report_game(V text) {
  str_t *s=(str_t *)text;
  for(uw i=0;i<s->len;i++) hal_putc(s->bytes[i]);
  hal_putc('\n');
  if (prefix(text,"exit terra saved 2 ")) {
    if (high[4]<700 || high[5]>255 || high[6]<1000 || preview!=7) hal_poweroff(1);
    stage=2;
  }
  else if (prefix(text,"exit terra finished ")) stage=4;
  else if (prefix(text,"exit terra ") || prefix(text,"exit main bad")) hal_poweroff(1);
  return TAG(1);
}
static V video_game(V field) {
  unsigned n=UNTAG(field);
  if(n==9) for (int i=0;i<9;i++) high[i]=0;
  return TAG(n<9 ? high[n] : 0);
}
static V draw_game(V op, V x, V y, V w, V h, V data) {
  str_t *s = (str_t *)data;
  switch (UNTAG(op)) {
    case 0: return TAG(begin_frame());
    case 4: return TAG(1);
    case 5: {
      static uint32_t scratch[256*32];
      for(int y=0;y<600;y+=60) for(int x=0;x<1024;x+=128)
        if (directory(scratch,x,y)<0) return TAG(0);
      if(faces>high[4]) high[4]=faces;
      if(biggest_tile>high[5]) high[5]=biggest_tile;
      if(submitted>high[6]) high[6]=submitted;
      high[7]++;
      return TAG(1);
    }
    case 2:
      if (prefix(data,"QOS  /  Main")) {
        if (stage == 4) { line("game: HOLDS"); hal_poweroff(0); }
        if (stage==0 || stage==2) { requested=28; ++stage; }
      }
      if (prefix(data,"TERRA II   YOUR TURN") && !requested) {
        if (preview<7) {
          static const int detail[]={67,68,87,88,6,28,28};
          requested=detail[preview++];
        } else if (stage==1 && turns++>0) requested=1;
        else requested=57;
      }
      if (prefix(data,"TERRA II   GAME OVER")) requested=1;
  }
  int accepted = enqueue(UNTAG(op),UNTAG(x),UNTAG(y),UNTAG(w),UNTAG(h),s->bytes,s->len);
  if (!accepted) {
    line("Rejected item");
    if (UNTAG(op)==2) report_game(data);
  }
  return TAG(accepted);
}
static V input_game(V ignored) {
  (void)ignored;
  int k=requested; requested=0;
  return TAG(k ? 65536+k : 0);
}
FPR_FN(fpr_g_Sys_x2empuReport, report_game, 1);
FPR_FN(fpr_g_Sys_x2empuDraw, draw_game, 6);
FPR_FN(fpr_g_Sys_x2empuVideo, video_game, 1);
FPR_FN(fpr_g_Sys_x2empuKey, input_game, 1);
