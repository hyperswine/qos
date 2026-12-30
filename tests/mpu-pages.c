/* Host regression for the read-only Spectre desktop. No SD card required. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../bsp/spectre-mpu/desktop_crc.h"
#include "../bsp/spectre-mpu/handoff_store.h"

static void crc_test(void) {
  uint32_t fast=~0u, slow=~0u;
  for (unsigned i=0;i<65536;i++) {
    uint32_t w=i*2654435761u;
    fast=desktop_crc_word(fast,w);
    slow^=w;
    for (unsigned j=0;j<32;j++)
      slow=(slow>>1)^((0u-(slow&1))&0xedb88320u);
    assert(fast==slow);
  }
}

/* Form a page from a short pattern, one forward-overlapping match and
 * five trailing literals. Vary the offset, destination alignment and tail. */
static void overlap_test(void) {
  uint8_t block[128], buf[4104];
  for (unsigned offset=1;offset<=32;offset++) {
    for (unsigned tail=5;tail<=8;tail++) {
      unsigned n=0;
      block[n++]=(offset<15 ? offset : 15)*16+15;
      if (offset>=15) block[n++]=offset-15;
      for (unsigned i=0;i<offset;i++) block[n++]=i+1;
      block[n++]=offset; block[n++]=0;
      unsigned extra=4096-offset-tail-19;
      while (extra>=255) { block[n++]=255; extra-=255; }
      block[n++]=extra;
      block[n++]=tail*16;
      for (unsigned i=0;i<tail;i++) block[n++]=0xf0+i;
      for (unsigned align=0;align<4;align++) {
        memset(buf,0xcc,sizeof buf);
        uint8_t *dst=buf+1+align;
        assert(unpack_page(dst,block,n));
        for (unsigned i=0;i<4096-tail;i++) assert(dst[i]==i%offset+1);
        assert(!memcmp(dst+4096-tail,block+n-tail,tail));
        assert(dst[-1]==0xcc && dst[4096]==0xcc);
        assert(!unpack_page(dst,block,n-1));
      }
    }
  }
}

/* Straddle the 12-byte fast-path threshold with an overlapping match,
 * then take a zero-literal token and finish the same repeating pattern. */
static void short_match_test(void) {
  uint8_t block[64], buf[4104];
  for (unsigned len=4;len<=18;len++) {
    unsigned n=0;
    block[n++]=0x40+(len-4);
    memcpy(block+n,"abcd",4); n+=4;
    block[n++]=4; block[n++]=0;
    block[n++]=15;
    block[n++]=4; block[n++]=0;
    unsigned extra=4096-4-len-5-19;
    while (extra>=255) { block[n++]=255; extra-=255; }
    block[n++]=extra;
    block[n++]=0x50;
    memcpy(block+n,"12345",5); n+=5;
    for (unsigned align=0;align<4;align++) {
      uint8_t *dst=buf+1+align;
      memset(buf,0xcc,sizeof buf);
      assert(unpack_page(dst,block,n));
      for (unsigned i=0;i<4091;i++) assert(dst[i]=="abcd"[i%4]);
      assert(!memcmp(dst+4091,"12345",5));
      assert(dst[-1]==0xcc && dst[4096]==0xcc);
    }
  }
}

static unsigned reads,fail_at;
static int read_sector(uint32_t lba,volatile uint32_t *out) {
  assert(lba>=HANDOFF_START+HANDOFF_INDEX && lba<HANDOFF_START+HANDOFF_INDEX+16);
  if (++reads==fail_at) return 0;
  memset((void *)out,lba-HANDOFF_START-HANDOFF_INDEX+1,512);
  return 1;
}
static void page_test(void) {
  static handoff_disk disk;
  static uint8_t cache[4096];
  uint8_t buf[4097], sector[512];
  disk.sectors=HANDOFF_INDEX+16;
  disk.index[0]=(4096u<<16)|HANDOFF_INDEX;
  disk.index[1]=disk.index[0]+8;
  assert(handoff_read(&disk,cache,read_sector,0,sector) && reads==8);
  assert(handoff_page(&disk,read_sector,1,buf+1) && reads==16);
  for (unsigned i=0;i<4096;i++) assert(buf[1+i]==9+i/512);
  assert(handoff_read(&disk,cache,read_sector,7,sector) && reads==16 && sector[0]==8);
  assert(handoff_page(&disk,read_sector,2,buf) && reads==16);
  for (unsigned i=0;i<4096;i++) assert(!buf[i]);
  fail_at=reads+3;
  assert(!handoff_page(&disk,read_sector,1,buf));
  assert(handoff_page(&disk,read_sector,1,buf));
  assert(!handoff_page(&disk,read_sector,HANDOFF_PAGES,buf));
  disk.index[1]++;
  assert(!handoff_page(&disk,read_sector,1,buf));
  disk.index[1]=4097u<<16 | HANDOFF_INDEX;
  assert(!handoff_page(&disk,read_sector,1,buf));
  disk.index[1]=1u<<16 | (HANDOFF_INDEX-1);
  assert(!handoff_page(&disk,read_sector,1,buf));
}
int main(void) {
  crc_test();
  overlap_test();
  short_match_test();
  page_test();
  puts("Spectre CRC, direct page and overlapping LZ4 matches passed");
}
