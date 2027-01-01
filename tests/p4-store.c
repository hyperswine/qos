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
  /* Writeback: an append to a file held open, never synced or closed (how
   * std/store writes under Logbook). A regression here is an entry that
   * is gone after a reset however long the board ran: the change must
   * reach the flash once it has waited P4_WRITEBACK_MS, not before, and
   * a clock that wraps must not hold it back. */
  /* (the emulated reset needs every handle closed first; rf_close alone
   * saves nothing, only Os.close above it does) */
  { uint32_t t = 0xffffff00u; /* about to wrap */
    int fd = rf_open("log","a");
    assert(fd>=0 && !p4_save());
    assert(!p4_writeback(t) && !p4_writeback(t+60000));       /* nothing changed: nothing due */
    assert(rf_write(fd,"entry",5)==5);
    assert(!p4_writeback(t) && !p4_writeback(t+P4_WRITEBACK_MS-1));
    assert(!rf_close(fd) && reboot()==1);
    check("log","",0);                                        /* a reset inside the wait loses it */
    fd = rf_open("log","a");
    assert(fd>=0 && rf_write(fd,"entry",5)==5);
    assert(!p4_writeback(t) && !p4_writeback(t+P4_WRITEBACK_MS));  /* t + 5000 is past the wrap */
    assert(!rf_close(fd) && reboot()==1);
    check("log","entry",5);
    /* a second change starts its own wait */
    fd = rf_open("log","a");
    assert(fd>=0 && rf_write(fd,"+more",5)==5);
    assert(!p4_writeback(100) && !p4_writeback(100+P4_WRITEBACK_MS-1));
    assert(!rf_close(fd) && reboot()==1);
    check("log","entry",5);
    fd = rf_open("log","a");
    assert(fd>=0 && rf_write(fd,"+more",5)==5);
    assert(!p4_writeback(100) && !p4_writeback(100+P4_WRITEBACK_MS));
    assert(!rf_close(fd) && reboot()==1);
    check("log","entry+more",10);
    /* a save that fails is reported, and so is every later one */
    fd = rf_open("log","a");
    assert(fd>=0 && rf_write(fd,"!",1)==1 && !p4_writeback(7));
    budget = 0;
    assert(p4_writeback(7+P4_WRITEBACK_MS)==RF_EIO);
    budget = -1;
    assert(!p4_writeback(9) && p4_writeback(9+P4_WRITEBACK_MS)==RF_EIO);
    assert(!rf_close(fd) && reboot()==1 && !rf_remove("log") && !p4_save()); }
  disk[4]^=1; disk[BANK+4]^=1;
  assert(reboot()==RF_EIO);
  printf("P4 snapshots passed, %d simulated interruptions\n",cut);
}
