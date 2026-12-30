/* Compare every decoded byte with the source volume. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../bsp/spectre-mpu/handoff_store.h"
static FILE *pack;
static handoff_disk disk;
static uint8_t cache[4096];
static int get(uint32_t lba,volatile uint32_t *data) {
  assert(lba-HANDOFF_START<disk.sectors);
  return !fseek(pack,512L*(lba-HANDOFF_START),SEEK_SET) && fread((void *)data,512,1,pack)==1;
}
int main(int argc,char **argv) {
  assert(argc==3);
  pack=fopen(argv[1],"rb");
  FILE *source=fopen(argv[2],"rb");
  assert(pack && source && fread(disk.index,sizeof disk.index,1,pack)==1);
  assert(!fseek(pack,0,SEEK_END));
  disk.sectors=ftell(pack)/512;
  uint8_t data[512],ref[512],direct[4097];
  for (unsigned i=0;i<HANDOFF_PAGES*8;i++) {
    assert(fread(ref,512,1,source)==1 && handoff_read(&disk,cache,get,i,data));
    if (!(i%8)) assert(handoff_page(&disk,get,i/8,direct+1));
    assert(!memcmp(direct+1+(i%8)*512,data,512));
    if (!i) {
      assert(!memcmp(data,ref,12));
      assert(strstr((char *)data," d1280 s1280 m0\n"));
    } else assert(!memcmp(ref,data,512));
  }
  assert(!handoff_read(&disk,cache,get,HANDOFF_PAGES*8,data));
  disk.index[0]=0x1000ffffu;
  assert(!handoff_read(&disk,cache,get,0,data));
  assert(!unpack_page(cache,(const uint8_t *)"\0\0\0",3));
  assert(!unpack_page(cache,(const uint8_t *)"\xf0\xff",2));
  assert(!unpack_page(cache,(const uint8_t *)"\0\1\0",3));
  puts("Packed handoff volume HOLDS");
}
