/* Host NOR emulator. Cut power at each successive IO in a multi-sector save. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#define RAMFS_HOST
#define P4_PERSIST
#include "../hal/os/ramfs.c"

static uint8_t disk[P4_CAPACITY], original[P4_CAPACITY], large[BANK];
static int budget = -1;
static int io(unsigned op, uint32_t at, void *data, uint32_t size) {
  assert(at<P4_CAPACITY && size<=P4_CAPACITY-at && !((at|size)&3));
  if (!budget) return -1;
  if (budget>0) budget--;
  if (op==P4_ERASE) {
    assert(size==4096 && !(at%4096));
    memset(disk+at,255,size);
  } else if (op==P4_WRITE) {
    assert(at%256+size<=256);
    for (unsigned i=0;i<size;i++) disk[at+i] &= ((uint8_t *)data)[i];
  } else memcpy(data,disk+at,size);
  return 0;
}
static int reboot(void) {
  while (node_n) unlink_node(nodes[0]);
  failed = mounted = current = generation = 0;
  budget = -1;
  return p4_mount();
}
static void put(const char *name, const void *data, int size) {
  int fd = rf_open(name,"w");
  assert(fd>=0 && rf_write(fd,data,size)==size && !rf_close(fd));
}
static void check(const char *name, const void *want, int size) {
  unsigned char buf[6000];
  int fd = rf_open(name,"r");
  assert(fd>=0 && rf_read(fd,buf,sizeof buf)==size && !memcmp(buf,want,size));
  assert(!rf_checkpoint(fd) && !rf_close(fd));
}
int main(void) {
  memset(disk,255,sizeof disk);
  memset(large,17,sizeof large);
  p4_bind(io);
  assert(!p4_mount());
  assert(!rf_mkdir("d"));
  put("d/a","old",3);
  assert(!p4_save());
  assert(!rf_rename("d/a","d/b") && !p4_save());
  memcpy(original,disk,sizeof disk);
  int cut;
  for (cut=0;cut<100;cut++) {
    memcpy(disk,original,sizeof disk);
    assert(reboot()==1);
    check("d/b","old",3);
    put("d/b",large,5017);
    budget=cut;
    int rc=p4_save();
    assert(reboot()==1);
    if (generation==2) { assert(rc==RF_EIO); check("d/b","old",3); }
    else { assert(generation==3); check("d/b",large,5017); }
    if (!rc) break;
  }
  assert(cut>40 && cut<100);
  disk[current+40]^=1;
  assert(reboot()==1 && generation==2);
  put("huge",large,BANK);
  assert(p4_save()==RF_ENOSPC && reboot()==1);
  assert(!rf_remove("d/b") && !rf_remove("d") && !p4_save());
  assert(reboot()==1 && !node_n);
  disk[4]^=1; disk[BANK+4]^=1;
  assert(reboot()==RF_EIO);
  printf("P4 snapshots passed, %d simulated interruptions\n",cut);
}
