/* Included only by the HUD surface. Own all decoded fields until flip.
 * Coordinates are integer pixels after inverse Scene2D viewport mapping.
 * Bounds are half-open. The GPU tests four lanes per group. */
#ifdef MPU_WINDOWS
enum { UI_LIMIT=2560, UI_CLIPS=16 };
#else
enum { UI_LIMIT=1536, UI_CLIPS=16 };
#endif
typedef struct { int16_t l,t,r,b; } ui_box;
typedef struct {
  ui_box box;
  int16_t x,y;                  /* unclipped glyph origin or stroke centre */
  int16_t dx,dy;                /* UV increments or stroke normal */
  uint16_t width;               /* half width in Q10, zero for rectangles */
  uint8_t ink, glyph;
} ui_item;
#ifdef MPU_RETAINED
static ui_item *next_items(void);
static int layer_reset(void);
static int layer_begin(int slot);
static int layer_commit(int slot);
static int layer_move(int slot,int dx,int dy);
static int layer_clear(int slot);
static int layer_order(int idx,int slot);
static ui_item *ui_list;
#else
static ui_item ui_list[UI_LIMIT];
#endif
static ui_box ui_clips[UI_CLIPS];
static unsigned ui_depth, ui_used;
static void ui_reset(void) {
#ifdef MPU_RETAINED
  ui_list=next_items();
#endif
  ui_depth=ui_used=0;
  ui_clips[0]=(ui_box){0,0,1024,600};
}
static int ui_min(int x,int y) { return x<y ? x : y; }
static int ui_max(int x,int y) { return x>y ? x : y; }
static int ui_abs(int x) { return x<0 ? -x : x; }
static ui_box ui_cut(ui_box a,ui_box b) {
  return (ui_box){ui_max(a.l,b.l),ui_max(a.t,b.t),ui_min(a.r,b.r),ui_min(a.b,b.b)};
}
static int ui_push(ui_item item) {
  item.box=ui_cut(item.box,ui_clips[ui_depth]);
  if (item.box.l>=item.box.r || item.box.t>=item.box.b) return 1;
  if (ui_used==UI_LIMIT) return 0;
  ui_list[ui_used++]=item;
  return 1;
}
static int ui_fill(ui_box box,int ink) {
  return ui_push((ui_item){.box=box,.ink=ink});
}
static int ui_type(V value,unsigned type) { return ISPTR(value) && TID(value)==type; }
static int ui_is(V value,const char *s) {
  if (!ui_type(value,T_STR)) return 0;
  str_t *text=(str_t *)value;
  unsigned i=0;
  while (s[i] && i<text->len && text->bytes[i]==s[i]) ++i;
  return !s[i] && i==text->len;
}
static int ui_xyz(V v,int *x,int *y,int *z) {
  if (!ui_type(v,T_TUP3) && !ui_type(v,T_TUP4)) return 0;
  for (int i=0;i<3;i++)
    if (!ISINT(FPR_FLD(v,i)) || ui_abs(UNTAG(FPR_FLD(v,i)))>102400) return 0;
  *x=UNTAG(FPR_FLD(v,0)); *y=UNTAG(FPR_FLD(v,1)); *z=UNTAG(FPR_FLD(v,2));
  return 1;
}
/* Closest entry in a small subset of the board's indexed palette.
 * Use opaque ink for glass. Omit nearly transparent drop shadows. */
static int ui_ink(int r,int g,int b) {
  static const uint8_t palette[][4]={
    {0,17,29,50},{36,10,40,49},{50,31,31,34},{52,49,49,55},{55,68,67,76},
    {99,36,130,82},{104,27,109,133},{113,230,192,78},{120,109,108,122},
    {142,255,77,67},{163,47,168,106},{170,46,183,223},{183,119,118,133},
    {199,255,255,255},{206,255,96,83},{213,203,255,117},{227,58,210,133},
    {234,57,229,255},{248,177,175,197}
  };
  r=r*255/1000;g=g*255/1000;b=b*255/1000;
  int best=200000, ink=0;
  for (unsigned i=0;i<sizeof(palette)/sizeof(*palette);i++) {
    int dr=r-palette[i][1],dg=g-palette[i][2],db=b-palette[i][3];
    int d=dr*dr+dg*dg+db*db;
    if (d<best) { best=d; ink=palette[i][0]; }
  }
  return ink;
}
/* Milliem advances mirrored from programs/mods/fontm.fpr. Keep kerning
 * positions independent of the lower resolution 5x8 bitmap atlas. */
static const uint16_t ui_advance[95]={
  348,456,521,838,696,1002,872,306,457,457,523,838,
  380,415,380,366,696,696,696,696,696,696,696,696,
  696,696,400,400,838,838,838,580,1000,774,762,734,
  830,683,683,821,837,372,372,775,638,995,837,850,
  733,850,770,720,682,812,774,1103,771,724,725,457,
  366,457,838,500,500,675,716,593,716,678,435,716,
  712,343,343,665,343,1042,712,687,716,716,493,595,
  478,712,652,924,645,652,582,712,366,712,838,
};
static int ui_label(str_t *s,int x,int y,int em) {
  if (em<1 || em>128 || s->len>512) return 0;
  int pen=x*1000, height=ui_max(8,em*4/5), top=y-height;
  for (unsigned i=0;i<s->len;i++) {
    unsigned ch=(uint8_t)s->bytes[i];
    if ((ch&192)==128) continue;
    if (ch<32 || ch>126) ch='?';
    int left=pen/1000;
    pen+=em*ui_advance[ch-32];
    int right=pen/1000;
    if (left>=ui_clips[ui_depth].r) break;
    if (ch==' ' || right<=left) continue;
    if (!ui_push((ui_item){.box={left,top,right,y},.x=left,.y=top,
        .dx=6*256/(right-left),.dy=8*256/height,.glyph=ch})) return 0;
  }
  return 1;
}
/* Merge adjacent scanlines with the same radius into one rectangle. */
static int ui_quarter(int cx,int cy,int sx,int sy,int r,int ink,int arc) {
  if (r>512) return 0;
  int len=r;
  for (int j=0;j<r;) {
    int start=j,old=len;
    while (j<r && len==old) {
      ++j;
      while (len>0 && (2*len-1)*(2*len-1)+(2*j+1)*(2*j+1)>4*r*r) --len;
    }
    int inner=arc ? ui_max(old-1,len)-1 : 0;
    inner=ui_max(0,inner);
    if (!ui_fill((ui_box){sx>0 ? cx+inner : cx-old,sy>0 ? cy-j : cy+start,
                          sx>0 ? cx+old : cx-inner,sy>0 ? cy-start : cy+j},ink)) return 0;
  }
  return 1;
}
/* Bhaskara sine approximation for the thin rotated quads in shellart.
 * Arguments in milliradians. Result in Q10. */
static int ui_sin(int a) {
  a%=6284;
  if (a<0) a+=6284;
  int sign=a>3142 ? -1 : 1;
  if (a>3142) a-=3142;
  int t=a*(3142-a)/128;
  return sign*(1024*16*t/(385631-4*t));
}
static int ui_coord(int scaled) { return (scaled+204800+25)/50-4096; }
static V ui_entity(V mesh,V pos,V yaw,V scale,V color) {
  int x,y,z,w,h,d,r,g,b;
  if (!ui_xyz(pos,&x,&y,&z) || !ui_xyz(scale,&w,&h,&d) || !ui_xyz(color,&r,&g,&b) ||
      r<0 || g<0 || b<0 || r>1000 || g>1000 || b>1000) return TAG(0);
#ifdef MPU_RETAINED
  if (ui_is(mesh,"layer:reset")) return TAG(layer_reset());
  if (ui_is(mesh,"layer:begin")) return TAG(layer_begin(x));
  if (ui_is(mesh,"layer:commit")) return TAG(layer_commit(x));
  if (ui_is(mesh,"layer:move")) return TAG(layer_move(x,y,z));
  if (ui_is(mesh,"layer:clear")) return TAG(layer_clear(x));
  if (ui_is(mesh,"layer:order")) return TAG(layer_order(x,y));
#endif
  int cx=ui_coord(25600+2*x), cy=ui_coord(15000-2*y);
  ui_box box={ui_coord(25600+2*x-w),ui_coord(15000-2*y-h),
              ui_coord(25600+2*x+w),ui_coord(15000-2*y+h)};
  if (ui_is(mesh,"clip")) {
    if (!w && !h && !d) {
      if (!ui_depth) return TAG(0);
      --ui_depth;
    } else {
      if (w<0 || h<0 || ui_depth+1>=UI_CLIPS) return TAG(0);
      ui_clips[ui_depth+1]=ui_cut(box,ui_clips[ui_depth]);
      ++ui_depth;
    }
    return TAG(1);
  }
  if (ui_type(color,T_TUP4)) {
    V alpha=FPR_FLD(color,3);
    if (!ISINT(alpha) || UNTAG(alpha)<0 || UNTAG(alpha)>1000) return TAG(0);
    if (UNTAG(alpha)<180) return TAG(1);
  }
  int ink=ui_ink(r,g,b);
  if (ui_type(mesh,T_TUP2) && FPR_FLD(mesh,0)==TAG(0) && ui_type(FPR_FLD(mesh,1),T_STR))
    return TAG(ui_label((str_t *)FPR_FLD(mesh,1),cx,cy,w/25));
  if (ui_is(mesh,"corner") || ui_is(mesh,"arc"))
    return TAG(ui_quarter(cx,cy,w,h,ui_abs(w)/25,ink,ui_is(mesh,"arc")));
  if (w<0 || h<0) return TAG(0);
  if (ui_is(mesh,"disc")) {
    for (int i=0;i<4;i++)
      if (!ui_quarter(cx,cy,i&1,i&2,w/50,ink,0)) return TAG(0);
    return TAG(1);
  }
  if (!ui_is(mesh,"quad")) return TAG(0);
  if (yaw==TAG(0)) return TAG(ui_fill(box,ink));
  int pitch,roll,angle;
  if (!ui_xyz(yaw,&pitch,&roll,&angle) || pitch || roll || h>1600) return TAG(0);
  int nx=ui_sin(angle),ny=ui_sin(angle+1571);
  int rx=(ui_abs(ny)*w+ui_abs(nx)*h+25599)/51200;
  int ry=(ui_abs(nx)*w+ui_abs(ny)*h+25599)/51200;
  /* Two edge planes define the band. Only one remains to mask lanes.
   * Split the last group if both sides cut groups. For a narrower
   * band confined to one group, encode individual columns instead. */
  ui_item line={.box=ui_cut((ui_box){cx-rx,cy-ry,cx+rx,cy+ry},ui_clips[ui_depth]),
      .x=cx,.y=cy,.dx=nx,.dy=ny,.width=ui_max(1,h*1024/50),.ink=ink};
  ui_box bnd=line.box;
  if (bnd.l>=bnd.r || bnd.t>=bnd.b) return TAG(1);
  if ((bnd.l&3) && (bnd.r&3)) {
    int edge=bnd.r&~3;
    if (edge<=bnd.l) {
      for (int i=bnd.l;i<bnd.r;i++) {
        int low=bnd.b,high=bnd.t;
        for (int j=bnd.t;j<bnd.b;j++) {
          int dist=(i-cx)*nx+(j-cy)*ny;
          if (dist>=-line.width && dist<line.width) {
            low=ui_min(low,j); high=j+1;
          }
        }
        if (!ui_fill((ui_box){i,low,i+1,high},ink)) return TAG(0);
      }
      return TAG(1);
    }
    line.box.r=edge;
    if (!ui_push(line)) return TAG(0);
    line.box.l=edge; line.box.r=bnd.r;
  }
  return TAG(ui_push(line));
}
FPR_FN(fpr_g_Sys_x2empuEntity,ui_entity,5);

static int ui_emit(volatile uint32_t *out,int ox,int oy,const ui_item *list,
                   const uint16_t *order,unsigned length,int n) {
  ui_box tile={ox,oy,ox+TILE_W,oy+TILE_H};
  for (unsigned i=0;i<length;i++) {
    const ui_item *s=list+(order ? order[i] : i);
    ui_box b=ui_cut(s->box,tile);
    if (b.l>=b.r || b.t>=b.b) continue;
    if (n==255) return -1;
    int l=b.l-ox,t=b.t-oy,r=b.r-ox,start=l&~3;
    volatile uint32_t *p=out+n*32;
    for (int j=2;j<20;j++) p[j]=0;
    p[1]=start | (t<<8) | ((r-1)<<16) | ((uint32_t)(b.b-oy-1)<<24);
    p[2]=start-l;p[3]=1;p[5]=r-1-start;p[6]=-1;
    p[11]=(++n)<<8;
    if (s->glyph) {
      int k=s->glyph-32;
      p[0]=k/16 | 24;
      p[14]=(k%4)*2048+(ox+start-s->x)*s->dx; p[15]=s->dx;
      p[17]=(k/4%4)*2048+(b.t-s->y)*s->dy; p[19]=s->dy;
    } else {
      p[0]=6 | ((s->ink>>6)<<3);
      p[14]=(s->ink%32)*256; p[17]=(s->ink/32%2)*256;
      if (s->width) {
        int dist=(ox+start-s->x)*s->dx+(b.t-s->y)*s->dy;
        p[2]=s->width+dist;p[3]=s->dx;p[4]=s->dy;
        p[5]=s->width-1-dist;p[6]=-s->dx;p[7]=-s->dy;
        if (r&3) { p[8]=r-1-start; p[9]=-1; }
        else { p[8]=start-l; p[9]=1; }
      }
    }
  }
  return n;
}

static inline int ui_directory(volatile uint32_t *out,int ox,int oy) {
  return ui_depth ? -1 : ui_emit(out,ox,oy,ui_list,0,ui_used,0);
}
#ifdef MPU_RETAINED
#include "retained.h"
#endif
