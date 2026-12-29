/* Host-only ESP32-P4 provisioning. Prepare files, never access a device. */
#include <openssl/evp.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <zlib.h>

enum { TABLE=0x8000, APP=0xd10000, SELECT=0xee0000, FILES=0xf00000,
       END=0x1000000, CAP=32<<20, SECTOR=4096 };
typedef unsigned char byte;
static byte backup[CAP], image[SELECT-APP];
static const struct { unsigned type, sub, at, size; char name[16]; } rows[] = {
  {1,2,0x9000,0x6000,"nvs"}, {1,1,0xf000,4096,"phy_init"},
  {0,0,0x10000,0x400000,"factory"}, {1,129,0x410000,0x800000,"storage"},
  {0,16,APP,SELECT-APP,"qos"}, {1,0,SELECT,8192,"otadata"},
  {1,64,FILES,END-FILES,"qosfiles"}
};
static void require(int ok, const char *why) {
  if (!ok) { fprintf(stderr,"p4-layout: %s\n",why); exit(1); }
}
static void put(byte *p, uint32_t x) {
  for (unsigned i=0;i<4;i++) p[i]=(byte)(x>>(8*i));
}
static void table(byte *out, unsigned count) {
  memset(out,255,SECTOR);
  for (unsigned i=0;i<count;i++) {
    byte *p=out+i*32;
    p[0]=0xaa; p[1]=0x50; p[2]=rows[i].type; p[3]=rows[i].sub;
    put(p+4,rows[i].at); put(p+8,rows[i].size);
    memcpy(p+12,rows[i].name,16); put(p+28,0);
  }
  unsigned n=count*32;
  out[n]=out[n+1]=0xeb;
  require(EVP_Digest(out,n,out+n+16,NULL,EVP_md5(),NULL)==1,"partition digest");
}
static void selector(byte *out) {
  memset(out,255,SECTOR);
  put(out,1); memset(out+4,0,20);
  put(out+28,crc32(0xffffffffu,out,4));
}
static int valid(size_t n) {
  byte factory[SECTOR], sha[32];
  table(factory,4);
  if (memcmp(backup+TABLE,factory,SECTOR)) return 0;
  for (unsigned i=APP;i<END;i++) if (backup[i]!=255) return 0;
  return n>0x10020 && n<=sizeof image && image[0]==0xe9 && image[23]==1 &&
    image[12]==18 && image[13]==0 && !memcmp(image+4,"\x00\x00\xf1\x4f",4) &&
    EVP_Digest(image,n-32,sha,NULL,EVP_sha256(),NULL)==1 && !memcmp(sha,image+n-32,32);
}
#ifndef P4_LAYOUT_TEST
static size_t load(const char *path, byte *buf, size_t cap) {
  FILE *f=fopen(path,"rb");
  require(f!=NULL,path);
  size_t n=fread(buf,1,cap,f);
  require(n && fgetc(f)==EOF && !ferror(f) && !fclose(f),path);
  return n;
}
static void save(const char *path, const byte *buf, size_t n) {
  FILE *f=fopen(path,"wbx");
  require(f && fwrite(buf,1,n,f)==n && !fclose(f),path);
}
int main(int argc,char **argv) {
  byte out[SECTOR];
  if (argc==1) {
    size_t n=load("kernel.bin",image,sizeof image);
    char header[64];
    int len=snprintf(header,sizeof header,"#define IMAGE_CRC 0x%08lxu\n",crc32(0,image,n));
    save("crc.h",(byte *)header,len);
    table(out,7); save("layout.bin",out,SECTOR);
  } else {
    require(argc==2 && load(argv[1],backup,CAP)==CAP,"expected full 32 MiB backup");
    require(valid(load("flash.bin",image,sizeof image)),"unexpected layout, occupied space or invalid image");
    table(out,7); save("qos-table.bin",out,SECTOR);
    selector(out); save("selector.bin",out,SECTOR);
    table(out,4); save("factory-table.bin",out,SECTOR);
  }
}
#endif
