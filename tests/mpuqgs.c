/* Write inputs and independent CPU reference descriptors for qos_stream_tb.
 * Compile with the generated mpu.h and run in a scratch directory. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define SURFACE_TEST 1
#define MPU_GAME 1
#include "../bsp/spectre-mpu/surface.c"

static primitive records[1536];
static uint32_t mirror[CAP],headers[CAP],out[256*32];
static void clean(void) { memset(dirty,0,sizeof dirty); }
static void cache(void) {
  invalidate();
  begin_frame();
  assert(enqueue(256,127,59,2,2,NULL,0));
  assert(prepare(records,mirror,headers)==1);
  clean();
  prepare(records,mirror,headers);
  for (int i=0;i<10;i++) assert(!dirty[0][i] && !dirty[1][i]);
  items[0].x=1023;
  prepare(records,mirror,headers);
  assert(dirty[0][0]==131 && dirty[1][1]==131);
  memset(dirty[0],0,10);
  prepare(records,mirror,headers);
  assert(!dirty[0][0] && dirty[1][0]==131);
  items[0].layer++;
  prepare(records,mirror,headers);
  assert(dirty[0][0]==128);
  clean();
  begin_frame();
  prepare(records,mirror,headers);
  assert(dirty[0][0]==128 && dirty[1][1]==128);
  clean();
  assert(enqueue(3,0,0,1,1,(const uint8_t *)"0",1));
  prepare(records,mirror,headers);
  clean();
  prepare(records,mirror,headers);
  assert(dirty[0][0]==1 && dirty[1][0]==1);
}
int main(int argc, char **argv) {
  cache();
  invalidate();
  begin_frame();
  assert(enqueue(427,0,0,1024,600,NULL,0));
  assert(enqueue(271,-5,-2,11,12,NULL,0));
  assert(enqueue(2,117,56,0,0,(const uint8_t *)"QGS1 tile",9));
  assert(enqueue(2,-3,594,0,0,(const uint8_t *)"End",3));
  assert(enqueue(3,1021,598,2,2,(const uint8_t *)"0123",4));
  uint8_t model[]={4,2,0,0,4,63,11,50,9,63,17,56,50,63,0,1,2,1,3,2};
  for(int i=0;i<20;i++)
    if (argc==1) {
      assert(enqueue(6,(i%5)*213-17,(i/5)*171+22,112,196,model,sizeof model));
    } else {
      uint8_t bytes[1024];
      FILE *fp=fopen(argv[1+i%(argc-1)],"rb");
      assert(fp);
      unsigned size=fread(bytes,1,sizeof bytes,fp);
      assert(feof(fp) && !ferror(fp));
      fclose(fp);
      unsigned offset=0;
      for(int j=0;j<2;j++) {
        assert(offset+2<=size);
        offset+=2+3*(bytes[offset]+bytes[offset+1]);
      }
      assert(offset<size);
      assert(enqueue(6,(i%5)*213-17,(i/5)*171+22,112,196,bytes+offset,size-offset));
    }
  unsigned n=prepare(records,mirror,headers);
  printf("%x\n",n);
  for(unsigned i=0;i<n;i++) printf("%08x\n",headers[i]);
  for(unsigned i=0;i<1536;i++)
    printf("%x %x %x %x\n",records[i].a,records[i].b,records[i].c,records[i].style);
  for(int tile=0;tile<80;tile++) {
    int size=directory(out,tile%8*128,tile/8*60);
    assert(size>0);
    printf("%x\n",size);
    for(int i=0;i<size;i++)
      for(int j=0;j<20;j++) printf("%x\n",out[i*32+j]);
  }
}
