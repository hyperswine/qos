#pragma once
/* Only the SD handoff profile can use this scanout tail. Two
 * consecutive painter lists fit below the end of the first page. */
typedef struct {
  uint16_t order[80][255];
  uint8_t count[80];
  ui_item items[UI_LIMIT];
} ui_scene;
_Static_assert(2*sizeof(ui_scene)<=0x50000,"retained scene exceeds page tail");
#ifdef SURFACE_TEST
static ui_scene scenes[2];
#else
#define scenes ((ui_scene *)(MPU_SCAN_BASE-0x50000u))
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
