/* Prove every word of the split test volume is distinct and disjoint
 * from the kernel, scanout pixels and descriptor lists. */
#include <assert.h>
#include "../bsp/spectre-mpu/desktop_volume.h"
#include "../bsp/spectre-mpu/game_volume.h"
int main(void) {
  assert(GAME_BASE == MPU_RAM + 0x2c0000u);
  assert(GAME_BASE + GAME_BYTES == MPU_SCAN_BASE - 0x100000u);
  assert(SHELL_BASE >= MPU_SCAN_BASE - 0x100000u + 614400);
  assert(SHELL_BASE + SHELL_BYTES == MPU_SCAN_BASE);
  assert(SAVE_BASE >= MPU_SCAN_BASE + DESKTOP_TAIL);
  assert(SAVE_BASE + SAVE_BYTES == MPU_RAM + 0x800000u);
  for (unsigned i=0;i<GAME_TRANSFER;i+=4) {
    unsigned p=game_address(i);
    if (i<SAVE_BYTES) assert(p==SAVE_BASE+i);
    else if (i<SAVE_BYTES+SHELL_BYTES) assert(p==SHELL_BASE+i-SAVE_BYTES);
    else assert(p==GAME_BASE+(i-SAVE_BYTES-SHELL_BYTES));
  }
  assert(DESKTOP_BASE == MPU_RAM + 0x4a0000u);
  uintptr_t last = 0;
  for (unsigned i = 0; i < 0x200000; i += 4) {
    uintptr_t addr = desktop_address(i);
    assert(addr > last && !(addr & 3));
    if (i % 512) assert(addr == last + 4);
    assert(addr >= DESKTOP_BASE && addr < MPU_RAM + 0x800000u);
    assert(addr < MPU_RAM + 0x600000u || (addr & 0xfffffu) >= DESKTOP_TAIL);
    last = addr;
  }
  assert(last + 4 == MPU_RAM + 0x800000u);
}
