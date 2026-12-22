#pragma once
/* Only the SD handoff profile can use this scanout tail. Two
 * consecutive painter lists fit below the end of the first page. */
enum { UI_LAYERS=10 };
typedef struct {
  uint16_t order[80][255];
  uint8_t count[80];
  ui_item items[UI_LIMIT];
} ui_scene;
typedef struct {
  ui_item items[UI_LIMIT];
  uint16_t start[UI_LAYERS];
  uint16_t len[UI_LAYERS];
  int16_t dx[UI_LAYERS], dy[UI_LAYERS];
  uint8_t order[UI_LAYERS];
  uint8_t order_len;
  uint16_t used;
  uint8_t active;
} ui_layers;
typedef struct {
  ui_scene scenes[2];
  ui_layers layers;
} ui_retained_mem;
_Static_assert(sizeof(ui_retained_mem)<=0x50000,"retained scene exceeds page tail");
#ifdef SURFACE_TEST
static ui_retained_mem retained_mem;
#define scenes (retained_mem.scenes)
#define layers (&retained_mem.layers)
#else
#define retained_mem (*(ui_retained_mem *)(MPU_SCAN_BASE-0x50000u))
#define scenes (retained_mem.scenes)
#define layers (&retained_mem.layers)
#endif
static unsigned current_scene, retained;
/* Decode directly into the unused scene. Leave the displayed list
 * immutable until admission and every tile capacity check succeed. */
static ui_item *next_items(void) {
  return scenes[1-current_scene].items;
}
static uint8_t repaint[2][80];
static int pointer_x=-1,pointer_y;
static void forget_scene(void) {
  retained=0;
  pointer_x=-1;
  layers->active=0;
  layers->used=0;
  layers->order_len=0;
}
static int layer_reset(void) {
  __builtin_memset(layers->len,0,sizeof layers->len);
  __builtin_memset(layers->dx,0,sizeof layers->dx);
  __builtin_memset(layers->dy,0,sizeof layers->dy);
  layers->order_len=0;
  layers->used=0;
  layers->active=1;
  return 1;
}
static int layer_begin(int slot) {
  if (slot<0 || slot>=UI_LAYERS) return 0;
  ui_reset();
  return 1;
}
static int layer_clear(int slot) {
  if (slot<0 || slot>=UI_LAYERS) return 0;
  unsigned old_len=layers->len[slot];
  if (old_len) {
    unsigned old_start=layers->start[slot];
    unsigned tail=layers->used-(old_start+old_len);
    if (tail)
      __builtin_memmove(layers->items+old_start,layers->items+old_start+old_len,tail*sizeof(ui_item));
    for (int k=0;k<UI_LAYERS;k++)
      if (layers->len[k] && layers->start[k]>old_start) layers->start[k]-=old_len;
    layers->used-=old_len;
    layers->len[slot]=0;
  }
  layers->dx[slot]=0;
  layers->dy[slot]=0;
  return 1;
}
static int layer_commit(int slot) {
  if (slot<0 || slot>=UI_LAYERS || ui_depth) return 0;
  if (!layer_clear(slot)) return 0;
  if (layers->used+ui_used>UI_LIMIT) return 0;
  if (ui_used) {
    __builtin_memcpy(layers->items+layers->used,ui_list,ui_used*sizeof(ui_item));
    layers->start[slot]=layers->used;
    layers->len[slot]=ui_used;
    layers->used+=ui_used;
  }
  layers->active=1;
  return 1;
}
static int layer_move(int slot,int dx,int dy) {
  if (slot<0 || slot>=UI_LAYERS || !layers->active || ui_abs(dx)>1024 || ui_abs(dy)>600) return 0;
  layers->dx[slot]+=dx;
  layers->dy[slot]+=dy;
  return 1;
}
static int layer_order(int idx,int slot) {
  if (slot<0 || slot>=UI_LAYERS || idx<0 || idx>=UI_LAYERS) return 0;
  if (idx==0) layers->order_len=0;
  if ((unsigned)idx!=layers->order_len) return 0;
  layers->order[layers->order_len++]=slot;
  return 1;
}
static int layer_flatten(void) {
  if (!layers->active) return 0;
  ui_reset();
  ui_box screen={0,0,1024,600};
  for (unsigned o=0;o<layers->order_len;o++) {
    unsigned slot=layers->order[o];
    unsigned st=layers->start[slot], n=layers->len[slot];
    int ox=layers->dx[slot], oy=layers->dy[slot];
    if (!n) continue;
    if (ui_used+n>UI_LIMIT) return 0;
    if (!ox && !oy) {
      __builtin_memcpy(ui_list+ui_used,layers->items+st,n*sizeof(ui_item));
      ui_used+=n;
    } else {
      for (unsigned j=0;j<n;j++) {
        ui_item it=layers->items[st+j];
        it.box.l+=ox; it.box.r+=ox; it.box.t+=oy; it.box.b+=oy;
        it.box=ui_cut(it.box,screen);
        if (it.box.l<it.box.r && it.box.t<it.box.b) {
          it.x+=ox; it.y+=oy;
          ui_list[ui_used++]=it;
        }
      }
    }
  }
  return 1;
}
static int same_tile(const ui_scene *a,const ui_scene *b,unsigned t) {
  if (a->count[t]!=b->count[t]) return 0;
  for (unsigned j=0;j<a->count[t];j++) {
    const ui_item *x=a->items+a->order[t][j], *y=b->items+b->order[t][j];
    if (x->box.l!=y->box.l || x->box.t!=y->box.t || x->box.r!=y->box.r ||
        x->box.b!=y->box.b || x->x!=y->x || x->y!=y->y || x->dx!=y->dx ||
        x->dy!=y->dy || x->width!=y->width || x->ink!=y->ink || x->glyph!=y->glyph) return 0;
  }
  return 1;
}
static int retain_scene(void) {
  if (ui_depth || !ui_used) return 0;
  ui_scene *s=scenes+(1-current_scene);
  __builtin_memset(s->count,0,sizeof s->count);
  if (ui_list!=s->items) return 0;
  for (unsigned i=0;i<ui_used;i++) {
    ui_box b=ui_list[i].box;
    for (int y=b.t/TILE_H;y<=(b.b-1)/TILE_H;y++)
      for (int x=b.l/TILE_W;x<=(b.r-1)/TILE_W;x++) {
        int t=y*8+x;
        if (s->count[t]==255) return 0;
        s->order[t][s->count[t]++]=i;
      }
  }
  for (int t=0;t<80;t++)
    if (!retained || !same_tile(s,scenes+current_scene,t))
      repaint[0][t]=repaint[1][t]=1;
  current_scene=1-current_scene;
  retained=1;
  return 1;
}
static void pointer_damage(int x,int y) {
  if (x<0) return;
  for (int j=ui_max(y-6,0)/TILE_H;j<=ui_min(y+6,599)/TILE_H;j++)
    for (int i=ui_max(x-6,0)/TILE_W;i<=ui_min(x+6,1023)/TILE_W;i++)
      repaint[0][8*j+i]=repaint[1][8*j+i]=1;
}
static void move_pointer(int x,int y) {
  pointer_damage(pointer_x,pointer_y);
  pointer_x=x; pointer_y=y;
  pointer_damage(x,y);
}
static int retained_directory(volatile uint32_t *out,int ox,int oy) {
  const ui_scene *s=scenes+current_scene;
  unsigned t=oy/TILE_H*8+ox/TILE_W;
  int n=ui_emit(out,ox,oy,s->items,s->order[t],s->count[t],0);
  if (n<0 || pointer_x<0 || n>251) return n;
  int x=pointer_x,y=pointer_y;
  ui_item cross[]={
    {.box={x-6,y-1,x+7,y+2},.ink=0},
    {.box={x-1,y-6,x+2,y+7},.ink=0},
    {.box={x-5,y,x+6,y+1},.ink=199},
    {.box={x,y-5,x+1,y+6},.ink=199}
  };
  return ui_emit(out,ox,oy,cross,0,4,n);
}
static void scene_presented(unsigned page) {
  __builtin_memset(repaint[page],0,80);
}
