/* QGS1 screen-space stream. Only Graphics.qa can choose addresses. Keep
 * exact prior records in the gap between page 1 pixels and the DMA banks.
 * A dirty bit means a page may still contain an older version of the tile. */
#define GEO ((volatile uint32_t *)MPU_GEOMETRY)
#define RECORD_BASE (MPU_SCAN_BASE + 0x96000u)
#define HEADER_BASE (MPU_SCAN_BASE + 0x9c000u)
typedef struct { uint32_t a,b,c,style; } primitive;
_Static_assert(CAP+20*48 <= 1536, "too many primitives");
_Static_assert(RECORD_BASE+1536*sizeof(primitive) == HEADER_BASE, "record window");
_Static_assert(HEADER_BASE+CAP*4 <= MPU_SCAN_BASE+0xa0000u, "header mirror");
static unsigned prior;
static uint8_t dirty[2][10];
static void invalidate(void) {
  prior=0;
  for (int i=0;i<10;i++) dirty[0][i]=dirty[1][i]=255;
}
static void damage(unsigned h) {
  unsigned left=h&7, right=(h>>3)&7, top=(h>>6)&15, bottom=(h>>10)&15;
  unsigned mask=(256u>>(7-right))-(1u<<left);
  for (unsigned row=top;row<=bottom;row++) {
    dirty[0][row]|=mask;
    dirty[1][row]|=mask;
  }
}
static uint32_t point16(int x,int y) {
  return (uint16_t)x | ((uint32_t)y<<16);
}
static int replace_record(volatile primitive *p, primitive v, int force) {
  if (!force && p->a==v.a && p->b==v.b && p->c==v.c && p->style==v.style) return 0;
  *p=v;
  return 1;
}
/* Preserve painter order. Damage both old and new bounds on movement,
 * deletion, regrouping or changed content. The icon atlas is mutable. */
static unsigned prepare(volatile primitive *records, volatile uint32_t *mirror,
                        volatile uint32_t *headers) {
  unsigned groups=0,at=0;
  for (unsigned i=0;i<count;i++) {
    const sprite *s=&items[i];
    int x=s->x,y=s->y,r=x+s->w-1,b=y+s->h-1;
    int model=s->scale<0;
    if (x>=1024 || r<0 || y>=600 || b<0 || (model && s->u==s->v)) continue;
    unsigned n=model ? s->v-s->u : 1;
    unsigned h=(unsigned)model<<31 | at<<20 | n<<14 |
      (x<0 ? 0 : x/128) | (r>1023 ? 7 : r/128)<<3 |
      (y<0 ? 0 : y/60)<<6 | (b>599 ? 9 : b/60)<<10;
    unsigned old=groups<prior ? mirror[groups] : 0;
    int changed=h!=old;
    if (changed) {
      if (old) damage(old);
      mirror[groups]=headers[groups]=h;
    }
    if (model) {
      for (int j=s->u;j<s->v;j++) {
        const face *f=&triangles[j];
        primitive v={point16(f->x[0],f->y[0]),point16(f->x[1],f->y[1]),
                     point16(f->x[2],f->y[2]),6u | ((f->ink>>6)<<3) | ((f->ink&63)<<5)};
        changed |= replace_record(records+at++,v,h!=old);
      }
    } else {
      primitive v={point16(x,y),point16(r,b),0,
                   s->layer | s->u<<5 | s->v<<10 | (s->scale!=0)<<15};
      changed |= replace_record(records+at++,v,h!=old);
      if ((s->layer&7)==7) changed=1;
    }
    if (changed) damage(h);
    groups++;
  }
  for (unsigned i=groups;i<prior;i++) damage(mirror[i]);
  prior=groups;
  return groups;
}

#ifndef SURFACE_TEST
static unsigned accelerated, prep_start, prep_peak, present_peak, skipped;
static unsigned baseline[6];
static void reset_metrics(void) {
  prep_peak=present_peak=skipped=0;
  if (GEO[7]!=0x51475331) return;
  baseline[0]=GPU[8]; baseline[1]=GPU[9]; baseline[2]=GEO[3];
  baseline[3]=GEO[4]; baseline[4]=GEO[5]; baseline[5]=VIDEO[3];
}
static unsigned metrics(unsigned field) {
  if (!accelerated) return 0;
  switch (field) {
    case 10: return prep_peak;
    case 11: return present_peak;
    case 12: return skipped;
    case 13: return GPU[8]-baseline[0];
    case 14: return GPU[9]-baseline[1];
    case 15: return GEO[3]-baseline[2];
    case 16: return GEO[4]-baseline[3];
    case 17: return GEO[5]-baseline[4];
    case 18: return VIDEO[3]-baseline[5];
    default: return 0;
  }
}
static int stream_rows(int first, int end, unsigned target) {
  if (!first) {
    prepare((volatile primitive *)RECORD_BASE,(volatile uint32_t *)HEADER_BASE,GEO+512);
    asm volatile("fence iorw,iorw" ::: "memory");
    GEO[1]=RECORD_BASE;
    unsigned cost=GPU[4]-prep_start;
    if (cost>prep_peak) prep_peak=cost;
  }
  /* Set up tile N while rasterizing N-1 and draining N-2. The CPU
   * selects the next dirty tile while setup is in flight. Never reuse
   * a raster bank before its copy has drained, even on skipped tiles. */
  int previous=-1;
  unsigned bank=0;
  int limit=end/TILE_H*8;
  int tile=first/TILE_H*8;
  while (tile<limit) {
    if (!(dirty[target][tile/8] & (1u<<(tile%8)))) {
      skipped++; tile++; continue;
    }
    unsigned dest=(unsigned)(uintptr_t)DESC + bank*32768;
    GEO[2]=dest;
    GEO[0]=(prior<<16)|tile;
    int next=tile+1;
    while (next<limit && !(dirty[target][next/8] & (1u<<(next%8)))) {
      skipped++; next++;
    }
    if (!wait_for(GPU,1,0) || !wait_for(VIDEO,1,0)) return 0;
    if (previous>=0) VIDEO[1]=(1-bank)*16384+previous;
    if (!wait_for(GEO,1,0)) return 0;
    unsigned status=GEO[0];
    if (status&2) return 0;
    unsigned n=status>>2;
    if (n>biggest_tile) biggest_tile=n;
    submitted+=n;
    GPU[1]=dest;
    GPU[0]=(bank<<16)|n;
    previous=target*8192 + tile/8*TILE_H*8 + tile%8;
    bank^=1;
    tile=next;
  }
  if (previous>=0) {
    if (!wait_for(GPU,1,0) || !wait_for(VIDEO,1,0)) return 0;
    VIDEO[1]=(1-bank)*16384+previous;
  }
  return 1;
}
#endif
