/* Host tests for the desktop volume guard. No disk or board access. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../bsp/spectre-mpu/desktop_card.h"

static uint8_t mbr[512];
static uint32_t bad=UINT32_MAX, fail=UINT32_MAX, reads;
static void word(unsigned pos,uint32_t x) {
  for (int i=0;i<4;i++) mbr[pos+i]=(uint8_t)(x>>(i*8));
}
static int read_sector(uint32_t lba,volatile uint32_t *dst) {
  if (!lba) {
    reads=0;
    for (int i=0;i<128;i++) dst[i]=card_le32(mbr+4*i);
  } else {
    assert(lba==DESKTOP_HEADER+reads && lba<DESKTOP_END);
    reads++;
    for (int i=0;i<128;i++) dst[i]=UINT32_MAX;
    if (lba==bad) dst[127]=0xfffffffeu;
  }
  return lba!=fail;
}
int main(void) {
  mbr[510]=85; mbr[511]=170;
  mbr[450]=0x83; word(454,8192); word(458,0x734e000);
  mbr[466]=6; word(470,0x7350000); word(474,32768);
  assert(desktop_erased(DESKTOP_LAST,read_sector));
  assert(reads==16392);
  assert(!desktop_erased(DESKTOP_LAST-1,read_sector));
  unsigned fields[]={446,450,454,458,462,466,470,474,478,509,510,511};
  for (unsigned i=0;i<sizeof fields/sizeof fields[0];i++) {
    mbr[fields[i]]^=1;
    assert(!desktop_erased(DESKTOP_LAST,read_sector) && !reads);
    mbr[fields[i]]^=1;
  }
  uint32_t sectors[]={DESKTOP_HEADER,DESKTOP_BLOCK-1,DESKTOP_BLOCK,DESKTOP_END-1};
  for (unsigned i=0;i<sizeof sectors/sizeof sectors[0];i++) {
    bad=sectors[i];
    assert(!desktop_erased(DESKTOP_LAST,read_sector));
    bad=UINT32_MAX;
    fail=sectors[i];
    assert(!desktop_erased(DESKTOP_LAST,read_sector));
    fail=UINT32_MAX;
  }
  uint32_t dest=0;
  for (uint32_t i=0;i<DESKTOP_BLOCKS;i++)
    assert(desktop_sector(i,&dest) && dest==120979464u+i);
  assert(!desktop_sector(DESKTOP_BLOCKS,&dest) && dest==120995847u);
  assert(!desktop_sector(UINT32_MAX,&dest) && dest==120995847u);
  puts("Desktop card guard HOLDS");
}
