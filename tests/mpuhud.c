/* QEMU-only descriptor observer. Use the real session, grants, QLog and
 * scene encoder. No simulated HDMI or claims about hardware timing. */
#include "../bsp/spectre-mpu/metrics.c"
#define SURFACE_TEST 1
#include "../bsp/spectre-mpu/surface.c"

static unsigned frames, largest, commands, idle_at;
#include "mpuwindow_probe.h"
static uint32_t directory_words[256*32];
static void log_line(const char *s) {
  while (*s) hal_putc(*s++);
  hal_putc('\n');
}
static void number(unsigned n) {
  if (n >= 10) number(n/10);
  hal_putc('0'+n%10);
}
#ifdef MPU_PAGED
static unsigned page_mask;
#ifdef MPU_HANDOFF
static unsigned game_frames, game_faces, returned, saved, playing, polls, quit;
#ifdef MPU_HANDOFF_REPEAT
#define TRIPS 2
#else
#define TRIPS 1
#endif
#endif
static int prefix(str_t *s,const char *p) {
  for (unsigned i=0;p[i];i++)
    if (i>=s->len || s->bytes[i]!=p[i]) return 0;
  return 1;
}
#ifdef MPU_PAGE_STRESS
static void *extra[32];
static unsigned count_extra, pressured;
static void add_pressure(void) {
  pressured=1;
  while (buddy_free_bytes()>1441792 && count_extra<32) {
    int busy=0;
    void *block=buddy_alloc_try(65536-FPR_BUDDY_HEADER,&busy);
    if (!block) break;
    extra[count_extra++]=block;
  }
  log_line("test temporary background allocation in bytes");
  number(count_extra*65536);
  hal_putc(10);
}
#endif
#endif
static V report_hud(V text) {
  str_t *s=(str_t *)text;
#ifdef MPU_PAGED
#ifdef MPU_HANDOFF
  if (prefix(s,"evicted clock pid=")) page_mask|=4;
  if (prefix(s,"restored clock pid=") && (page_mask&4)) page_mask|=8;
  if (prefix(s,"placed terra free=")) {
    playing=1;
    game_frames=game_faces=polls=quit=0;
  }
  if (prefix(s,"exit terra ")) playing=0;
  if (prefix(s,"exit terra saved ")) ++saved;
#endif
  if (prefix(s,"evicted files pid=")) page_mask|=1;
  if (prefix(s,"restored files pid=") && (page_mask&1)) page_mask|=2;
#ifdef MPU_PAGE_STRESS
  if (prefix(s,"evicted clock pid=") && count_extra) {
    page_mask|=4;
    while (count_extra) buddy_free(extra[--count_extra]);
  }
  if (prefix(s,"restored clock pid=") && (page_mask&4)) page_mask|=8;
#endif
#endif
  for (unsigned i=0;i<s->len;i++) hal_putc(s->bytes[i]);
  hal_putc('\n');
  return TAG(1);
}
/* Replay descriptor planes in software using the physical colour table.
 * Reserve the same scanout address above the board linker heap. All
 * commands use increasing constant depths, so later hits always win. */
#ifdef MPU_RETAINED
static unsigned skipped,rendered;
static uint8_t *pixels;
#else
static uint8_t *const pixels=(uint8_t *)MPU_SCAN_BASE;
#endif
static const uint32_t rgb[256]={
#include "hud-palette.h"
};
static uint32_t signature;
static unsigned plane(const uint32_t *p,int dx,int dy) {
  return p[0]+dx*p[1]+dy*p[2];
}
static int raster(int ox,int oy,int n) {
  for (int j=0;j<n;j++) {
    const uint32_t *p=directory_words+32*j;
    unsigned left=p[1]&255,top=(p[1]>>8)&255;
    unsigned right=((p[1]>>16)&255)|3, bottom=p[1]>>24;
    if (right>=TILE_W || bottom>=TILE_H || left>right || top>bottom ||
        p[11]!=(unsigned)(j+1)*256 || p[12] || p[13]) return 0;
    for (unsigned y=top;y<=bottom;y++) for (unsigned x=left;x<=right;x++) {
      int dx=x-left,dy=y-top;
      if ((plane(p+2,dx,dy)|plane(p+5,dx,dy)|plane(p+8,dx,dy))&(1<<22)) continue;
      int u=plane(p+14,dx,dy)/256%32, v=plane(p+17,dx,dy)/256%32;
      unsigned page=p[0]&7,index=u+v*32;
      if (page<6) {
        int k=page*16+v/8*4+u/8;
        index=(u%8<5 && (font[k][u%8]&(1u<<(v%8)))) ? 7 : 0;
      } else if (page!=6 || index>=64) return 0;
      pixels[(oy+y)*1024+ox+x]=index+(p[0]>>3)*64;
    }
  }
  return 1;
}
/* Cross both a tile boundary and a four-lane group. The partially
 * visible glyph must keep sampling its original, unclipped cell. */
static int check_clips(void) {
  ui_reset();
  ui_clips[1]=ui_cut(ui_clips[0],(ui_box){124,56,133,66});
  ui_clips[2]=ui_cut(ui_clips[1],(ui_box){127,59,135,68});
  ui_depth=2;
  if (!ui_fill((ui_box){110,48,160,100},163)) return 0;
  if (!ui_push((ui_item){.box={125,57,131,65},.x=125,.y=57,.dx=256,.dy=256,.glyph='A'})) return 0;
  if (ui_directory(directory_words,0,0)!=-1) return 0;
  ui_depth=0;
  for (int y=54;y<70;y++) for (int x=120;x<140;x++) pixels[1024*y+x]=42;
  for (int y=0;y<=60;y+=60) for (int x=0;x<=128;x+=128) {
    int n=ui_directory(directory_words,x,y);
    if (n!=2 || !raster(x,y,n)) return 0;
  }
  for (int y=54;y<70;y++) for (int x=120;x<140;x++) {
    int expected=42;
    if (x>=127 && x<133 && y>=59 && y<66) {
      expected=163;
      if (x<131 && y<65)
        expected=(x<130 && (font['A'-32][x-125]&(1<<(y-57)))) ? 199 : 192;
    }
    if (pixels[1024*y+x]!=expected) return 0;
  }
  ui_reset();
  for (int i=0;i<256;i++) if (!ui_fill((ui_box){1,1,2,2},7)) return 0;
  return ui_directory(directory_words,0,0)==-1;
}
#ifdef MPU_RETAINED
/* Replay independently on alternating pages. Cross both tile edges,
 * travel to a far corner, and check every pixel of the old underlay. */
static int check_cursor(void) {
  const int xy[][2]={{128,60},{0,0},{1023,599},{512,360},{900,302}};
  uint8_t *ref=(uint8_t *)(MPU_SCAN_BASE-1048576);
  for (int k=0;k<5;k++) {
    unsigned page=(frames+k)%2;
    int x=xy[k][0],y=xy[k][1];
    move_pointer(x,y);
    pixels=ref+614400*(1+page);
    for (int j=0;j<600;j+=TILE_H)
      for (int i=0;i<1024;i+=TILE_W)
        if (repaint[page][8*(j/TILE_H)+i/TILE_W]) {
          int n=retained_directory(directory_words,i,j);
          if (n<=0 || !raster(i,j,n)) return 0;
        }
    scene_presented(page);
    for (int i=0;i<614400;i++) {
      int dx=ui_abs(i%1024-x),dy=ui_abs(i/1024-y);
      unsigned value=ref[i];
      if ((dx<=6 && dy<=1) || (dy<=6 && dx<=1)) value=0;
      if ((!dx && dy<=5) || (!dy && dx<=5)) value=199;
      if (pixels[i]!=value) return 0;
    }
  }
  pixels=ref;
  return 1;
}
#endif
static V video_hud(V field) {
  switch (UNTAG(field)) {
    case 1:return TAG(signature>>16);
    case 2:return TAG(signature&65535);
    default:return TAG(0);
  }
}
static V draw_hud(V op,V x,V y,V w,V h,V data) {
  (void)x;(void)y;(void)w;(void)h;(void)data;
  if (UNTAG(op)==0) return TAG(begin_frame());
#ifdef MPU_RETAINED
  if (UNTAG(op)==15) return TAG(layer_flatten());
  if (UNTAG(op)==16) return TAG(1);
#else
  if (UNTAG(op)==15 || UNTAG(op)==16) return TAG(0);
#endif
#ifdef MPU_HANDOFF
  if (UNTAG(op)!=4 && UNTAG(op)!=5) {
    str_t *s=(str_t *)data;
    return TAG(enqueue(UNTAG(op),UNTAG(x),UNTAG(y),UNTAG(w),UNTAG(h),s->bytes,s->len));
  }
#else
  if (UNTAG(op)!=4 && UNTAG(op)!=5) return TAG(0);
#endif
  int first=UNTAG(op)==4 ? 0 : 300;
#ifdef MPU_HANDOFF
  if (!ui_used) {
#ifdef MPU_RETAINED
    forget_scene();
#endif
    for (int j=first;j<first+300;j+=TILE_H)
      for (int i=0;i<1024;i+=TILE_W)
        if (directory(directory_words,i,j)<0) return TAG(0);
    if (first) {
      game_frames++;
      if (faces>game_faces) game_faces=faces;
    }
    return TAG(1);
  }
#endif
#ifdef MPU_RETAINED
  unsigned target=frames%2;
  if (!first && !retain_scene()) return TAG(0);
  uint8_t *ref=(uint8_t *)(MPU_SCAN_BASE-1048576);
  uint8_t *back=ref+614400*(1+target);
#endif
  for (int j=first;j<first+300;j+=TILE_H)
    for (int i=0;i<1024;i+=TILE_W) {
#ifdef MPU_RETAINED
      pixels=back;
      if (repaint[target][j/TILE_H*8+i/TILE_W]) {
        int m=retained_directory(directory_words,i,j);
        if (m<=0 || !raster(i,j,m)) return TAG(0);
        rendered++;
      } else skipped++;
      pixels=ref;
#endif
      int n=ui_directory(directory_words,i,j);
      if (n<=0 || n>255 || !raster(i,j,n)) return TAG(0);
      if ((unsigned)n>largest) largest=n;
      commands+=n;
    }
  if (first) {
#ifdef MPU_RETAINED
    for (unsigned i=0;i<614400;i++) if (ref[i]!=back[i]) {
      log_line("retained pixel mismatch"); return TAG(0);
    }
    scene_presented(target);
#endif
    signature=0;
    for (int i=0;i<614400;i++) signature=((signature<<5)|(signature>>27))+rgb[pixels[i]];
    ++frames; observe();
#ifdef MPU_HANDOFF
    if (saved==returned+1 && header(164,93,617)>header(148,108,573) && header(148,108,573) &&
        glyphs("lap1") && glyphs("lap2") && glyphs("Readmealive")) ++returned;
#endif
#ifdef MPU_WINDOWS
    number(live);hal_putc(32);
#endif
    number(observed); hal_putc(32);
    number(frames);hal_putc(' ');number(ui_used);hal_putc(' ');number(largest);hal_putc(' ');
    number(commands);hal_putc(' ');number(peak);hal_putc('\n');
    commands=0;
  }
  return TAG(1);
}
#define MOVE(x,y) ((1u<<24)+1024*(y)+(x))
#define DOWN ((2u<<24)+1)
#define UP (2u<<24)
static V input_hud(V ignored) {
  (void)ignored;
  static unsigned at;
#ifdef MPU_WINDOWS
#define KEY_DOWN(k) (65536+(k))
#ifdef MPU_HANDOFF
  if (playing) {
    if (++polls>50000) { log_line("game timeout"); hal_poweroff(1); }
    if (!game_frames) return TAG(0);
    if (!game_faces && polls%128==0) return TAG(KEY_DOWN(67));
    if (game_faces && !quit++) return TAG(KEY_DOWN(16));
    return TAG(0);
  }
#endif
  static const unsigned events[]={
    MOVE(46,115),DOWN,UP,KEY_DOWN(57),KEY_DOWN(38),
    MOVE(46,182),DOWN,UP,KEY_DOWN(108),KEY_DOWN(57),
    MOVE(250,90),DOWN,MOVE(302,111),UP,
    MOVE(731,472),DOWN,MOVE(775,504),UP,KEY_DOWN(38),
#ifdef MPU_HANDOFF
    MOVE(46,249),DOWN,UP,
#ifdef MPU_HANDOFF_REPEAT
    MOVE(46,249),DOWN,UP,
#endif
#endif
    MOVE(154,125),DOWN,UP,KEY_DOWN(14),
#ifdef MPU_PAGE_STRESS
    MOVE(320,100),DOWN,UP,KEY_DOWN(38),MOVE(154,125),DOWN,UP,
#endif
    0,0,0,0,0};
#else
  static const unsigned events[]={MOVE(46,115),DOWN,UP,MOVE(46,182),DOWN,UP,
    MOVE(250,90),DOWN,MOVE(302,111),UP,
    MOVE(731,472),DOWN,MOVE(775,504),UP,
    MOVE(750,520),0,0,0,0,0};
#endif
#ifdef MPU_PAGE_STRESS
  if (live==63 && !pressured) add_pressure();
#endif
  if (at==sizeof(events)/sizeof(*events)-5) idle_at=frames;
  if (at==sizeof(events)/sizeof(*events)) {
    int pass=observed==63 && frames==idle_at && largest<=255;
#ifdef MPU_PAGE_STRESS
    pass=pass && page_mask==15 && glyphs("lap1") && glyphs("lap2") && glyphs("lap3");
#elif defined(MPU_HANDOFF)
    log_line("game frames, faces, saved, returned, page mask");
    number(game_frames);hal_putc(32);number(game_faces);hal_putc(32);
    number(saved);hal_putc(32);number(returned);hal_putc(32);number(page_mask);hal_putc(10);
    pass=pass && game_frames && game_faces && saved==TRIPS && returned==TRIPS && page_mask==15;
#elif defined(MPU_PAGED)
    pass=pass && page_mask==3;
#endif
#ifdef MPU_RETAINED
    log_line("rendered and skipped tiles");
    number(rendered);hal_putc(32);number(skipped);hal_putc(10);
    pass=pass && skipped && rendered+skipped==frames*80;
    pass=pass && check_cursor();
#endif
    pass=pass && check_clips();
#ifdef MPU_PAGED
    pass=pass && live==127 && peak<buddy_arena_size();
#elif defined(MPU_WINDOWS)
    pass=pass && live==127 && peak<3500000;
#else
    pass=pass && peak<2600000;
#endif
    log_line(pass ? "hud: HOLDS" : "hud: FAILED");
    hal_poweroff(!pass);
    return TAG(0);
  }
  return TAG(events[at++]);
}
FPR_FN(fpr_g_Sys_x2empuReport, report_hud, 1);
FPR_FN(fpr_g_Sys_x2empuDraw, draw_hud, 6);
FPR_FN(fpr_g_Sys_x2empuVideo, video_hud, 1);
FPR_FN(fpr_g_Sys_x2empuKey, input_hud, 1);
