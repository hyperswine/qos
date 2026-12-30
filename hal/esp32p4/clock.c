/* clock.c -- the analog control bus and the CPU's fast clock (see p4.h).
 *
 * The ROM downloader leaves the CPU on the 40 MHz crystal. p4_cpu_fast
 * raises the core supply and moves it to the CPU PLL at 360 MHz, the speed ESP-IDF runs chip
 * revisions below 3 at, with the memory and system buses at 180 MHz and
 * the peripheral bus at 90 MHz. The sequence, register addresses and PLL
 * settings are ESP-IDF v5.4's (rtc_clk.c, clk_tree_ll.h, regi2c_cpll.h,
 * esp_rom_regi2c_esp32p4.c). The console UART, SYSTIMER, the SD host and
 * the PSRAM take their clocks from the crystal or their own PLLs, so their
 * speeds do not move.
 */
#include "p4.h"

enum {
  LPPERI_CLK_EN = 0x50120000, CK_EN_LP_I2CMST = BIT(27),
  ANA_I2C_CTRL = 0x50124000, ANA_CONF1 = 0x5012401c, ANA_CONF2 = 0x50124020, ANA_CONF_MASK = 0x00ffffff,
  ANA_BUSY = BIT(25), ANA_WRITE = BIT(24),
};

static int ana_idle(void) {
  uint64_t end = p4_now_us() + 100000;
  while (REG(ANA_I2C_CTRL) & ANA_BUSY) if (p4_now_us() > end) return 0;
  return 1;
}
static int ana_select(uint32_t select) {
  REG(LPPERI_CLK_EN) |= CK_EN_LP_I2CMST;
  REG(ANA_CONF2) &= ~(uint32_t)ANA_CONF_MASK;
  REG(ANA_CONF1) &= ~(uint32_t)ANA_CONF_MASK;
  REG(ANA_CONF2) |= select;
  return ana_idle();
}
int p4_ana_read(uint8_t block, uint32_t select, uint8_t reg, uint8_t *value) {
  if (!ana_select(select)) return 0;
  REG(ANA_I2C_CTRL) = block | (uint32_t)reg << 8;
  if (!ana_idle()) return 0;
  *value = (uint8_t)(REG(ANA_I2C_CTRL) >> 16);
  return 1;
}
int p4_ana_write(uint8_t block, uint32_t select, uint8_t reg, uint8_t value) {
  if (!ana_select(select)) return 0;
  REG(ANA_I2C_CTRL) = block | (uint32_t)reg << 8 | ANA_WRITE | (uint32_t)value << 16;
  return ana_idle();
}

enum {
  CK_POWER = 0x501150cc, XPD_CPLL = BIT(27), XPD_CPLL_I2C = BIT(23), CPLL_ICG = BIT(17),
  HP_CLK_CTRL = 0x50111040, ROOT_SRC_MASK = 3, ROOT_XTAL = 0, ROOT_CPLL = 1,
  ROOT0 = 0x500e6004, CPU_DIV_S = 5, CPU_DIV_M = 0x1fe0, CPU_FRACTION_M = 0x1fffe000, DIV_UPDATE = BIT(4),
  ROOT1 = 0x500e6008, MEM_DIV_M = 0xff, SYS_DIV_S = 24, SYS_DIV_M = 0xff000000u,
  ROOT2 = 0x500e600c, APB_DIV_S = 16, APB_DIV_M = 0x00ff0000,
  PLL_CTRL0 = 0x500e60bc, CPU_CAL_END = BIT(2), CPU_CAL_STOP = BIT(3),
  CPLL_BLOCK = 0x67, CPLL_SELECT = BIT(11), CPLL_REF_DIV = 2, CPLL_DIV = 3, CPLL_DCUR = 6,
};

static void update(void) {
  REG(ROOT0) |= DIV_UPDATE;
  while (REG(ROOT0) & DIV_UPDATE) {}
}
static void dividers_up(uint32_t cpu, uint32_t mem, uint32_t sys, uint32_t apb) {
  /* going faster: the slow buses' dividers first, so none is ever over its limit */
  REG(ROOT2) = (REG(ROOT2) & ~(uint32_t)APB_DIV_M) | (apb - 1) << APB_DIV_S; update();
  REG(ROOT1) = (REG(ROOT1) & ~SYS_DIV_M) | (sys - 1) << SYS_DIV_S; update();
  REG(ROOT1) = (REG(ROOT1) & ~(uint32_t)MEM_DIV_M) | (mem - 1); update();
  REG(ROOT0) = (REG(ROOT0) & ~(uint32_t)(CPU_DIV_M | CPU_FRACTION_M)) | (cpu - 1) << CPU_DIV_S; update();
}

/* The core supply for the fast clock, as ESP-IDF's rtc_clk_init sets it
 * before it leaves the crystal. The ROM runs the core from the internal
 * regulator at about 1.15 V, which is enough for 40 MHz; at 360 MHz on
 * that supply the PSRAM's bus answered with errors and wrong bytes
 * whenever accesses came spaced apart (measured 2026-12-30). ESP-IDF
 * moves the core to the board's DC-DC converter at about 1.25 V (setting
 * 27) and then turns the internal regulator off; the regulator codes come
 * from the chip's calibration fuses when they are burnt. */
enum {
  HP_ACTIVE_BIAS = 0x50115018, DCM_VSET_S = 18, DCM_VSET_M = 0x1f << 18, DCM_VSET_FAST = 27,
  HP_ACTIVE_REGULATOR = 0x50115028, LP_ACTIVE_REGULATOR = 0x5011509c,
  REGULATOR_DBIAS_S = 27, REGULATOR_DBIAS_M = (int)0xf8000000u, HP_REGULATOR_XPD = BIT(18),
  HP_DBIAS_VOL_S = 9, HP_DBIAS_VOL_M = 0x1f << 9, HP_DBIAS_SEL = BIT(14),
  DCDC_SWITCH = 0x5011510c, DCDC_FORCE_PU = BIT(0), DCDC_FORCE_PD = BIT(1),
  DCM_CTRL = 0x50115204, DCDC_ON_REQ = BIT(0), DCDC_DONE_FORCE = BIT(7),
  FUSE_SYS4 = 0x5012d054, FUSE_HP_DBIAS_S = 16, FUSE_LP_DBIAS_S = 20,
};
static void core_supply_fast(void) {
  uint32_t fuse_hp = REG(FUSE_SYS4) >> FUSE_HP_DBIAS_S & 0xf, fuse_lp = REG(FUSE_SYS4) >> FUSE_LP_DBIAS_S & 0xf;
  uint32_t hp = fuse_hp ? fuse_hp + 16 : 24, lp = fuse_lp ? fuse_lp + 20 : 29;
  if (hp > 31) hp = 31;
  if (lp > 31) lp = 31;
  REG(HP_ACTIVE_REGULATOR) |= HP_REGULATOR_XPD;
  REG(HP_ACTIVE_REGULATOR) = (REG(HP_ACTIVE_REGULATOR) & ~(uint32_t)REGULATOR_DBIAS_M) | hp << REGULATOR_DBIAS_S;
  REG(LP_ACTIVE_REGULATOR) = (REG(LP_ACTIVE_REGULATOR) & ~(uint32_t)REGULATOR_DBIAS_M) | lp << REGULATOR_DBIAS_S;
  uint32_t vset = (REG(HP_ACTIVE_REGULATOR) & HP_DBIAS_VOL_M) >> HP_DBIAS_VOL_S;
  if (vset < DCM_VSET_FAST) vset = DCM_VSET_FAST;
  REG(DCM_CTRL) &= ~(uint32_t)DCDC_DONE_FORCE;
  REG(DCM_CTRL) |= DCDC_ON_REQ;
  REG(DCDC_SWITCH) &= ~(uint32_t)(DCDC_FORCE_PU | DCDC_FORCE_PD);
  REG(HP_ACTIVE_BIAS) = (REG(HP_ACTIVE_BIAS) & ~(uint32_t)DCM_VSET_M) | vset << DCM_VSET_S;
  REG(HP_ACTIVE_REGULATOR) |= HP_DBIAS_SEL;
  p4_delay_us(1000);
  REG(HP_ACTIVE_REGULATOR) &= ~(uint32_t)HP_REGULATOR_XPD;
}

int p4_cpu_fast(void) {
  if (!p4_revision_known()) return 0;
  core_supply_fast();
  REG(CK_POWER) |= XPD_CPLL | XPD_CPLL_I2C;
  REG(CK_POWER) |= CPLL_ICG;
  /* on the crystal, every bus at 40 MHz, while the PLL is set */
  REG(HP_CLK_CTRL) = (REG(HP_CLK_CTRL) & ~(uint32_t)ROOT_SRC_MASK) | ROOT_XTAL;
  REG(ROOT0) = (REG(ROOT0) & ~(uint32_t)(CPU_DIV_M | CPU_FRACTION_M));
  REG(ROOT1) &= ~(uint32_t)MEM_DIV_M;
  REG(ROOT1) &= ~SYS_DIV_M;
  REG(ROOT2) &= ~(uint32_t)APB_DIV_M;
  update();
  /* 360 MHz: feedback divider code 9 on revisions from 0.1 (bits 2 and 3
   * of the code changed places there), charge pump 5, current 3 */
  REG(PLL_CTRL0) &= ~(uint32_t)CPU_CAL_STOP;
  if (!p4_ana_write(CPLL_BLOCK, CPLL_SELECT, CPLL_REF_DIV, 5 << 4) || !p4_ana_write(CPLL_BLOCK, CPLL_SELECT, CPLL_DIV, 9) ||
      !p4_ana_write(CPLL_BLOCK, CPLL_SELECT, CPLL_DCUR, 1 << 6 | 3 << 4 | 3)) return 0;
  uint64_t end = p4_now_us() + 100000;
  while (!(REG(PLL_CTRL0) & CPU_CAL_END)) if (p4_now_us() > end) return 0;
  p4_delay_us(10);
  REG(PLL_CTRL0) |= CPU_CAL_STOP;
  /* PLL 360 -> CPU 360, memory 180, system 180, peripherals 90 */
  dividers_up(1, 2, 1, 2);
  REG(HP_CLK_CTRL) = (REG(HP_CLK_CTRL) & ~(uint32_t)ROOT_SRC_MASK) | ROOT_CPLL;
  update();
  return 1;
}

/* How fast the CPU runs a fixed loop, in thousands of rounds a
 * millisecond: a number to compare before and after, not a frequency. */
uint32_t p4_cpu_pace(void) {
  uint64_t t0 = p4_now_us();
  volatile uint32_t n = 0;
  for (uint32_t i = 0; i < 200000; i++) n += i;
  uint64_t us = p4_now_us() - t0;
  return us ? (uint32_t)(200000ull * 1000 / us) : 0;
}
