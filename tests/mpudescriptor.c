/* Exercise the hardware command encoder without issuing MMIO. */
#include <assert.h>
#define SURFACE_TEST
#include "../bsp/spectre-mpu/surface.c"
int main(void) {
  uint32_t p[32];
  assert(begin_frame());
  assert(enqueue(256+171,113,57,24,12,0,0));
  assert(!descriptor(p,items,256,0,1));
  assert(descriptor(p,items,0,0,1));
  assert(p[0]==22 && (p[1]&255)==112 && (p[1]>>24)==59);
  assert(p[2]==UINT32_MAX && p[3]==1 && p[5]==15 && p[6]==UINT32_MAX);
  assert(descriptor(p,items,128,60,1));
  assert(p[5]==8 && p[1]==0x08080000);
  assert(enqueue(2,-3,-1,0,0,(const uint8_t *)"A",1));
  assert(descriptor(p,items+1,0,0,2));
  assert(p[11]==512 && p[14]==8*256+3*128 && p[17]==128);
  assert(!enqueue(3,0,0,33,1,0,0));
  assert(!enqueue(3,0,0,1,1,(const uint8_t *)"A",1));
  assert(enqueue(3,0,0,1,1,(const uint8_t *)"!",1));
  assert(!enqueue(3,0,0,1,1,(const uint8_t *)"!",1));
  assert(begin_frame());
  for (int j=0;j<CAP;j++) assert(enqueue(256,0,0,1,1,0,0));
  assert(!enqueue(256,0,0,1,1,0,0));
  assert(count==CAP && begin_frame() && count==0);
}
