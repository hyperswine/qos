/* psram.c -- see psram.h.
 *
 * The sequence and every register address and bit position are ESP-IDF
 * v5.4's for chip revisions below 3 (esp_psram_impl_ap_hex.c,
 * psram_ctrlr_ll.h, clk_tree_ll.h, ldo_ll.h, mmu_ll.h, cache_hal.c, and for
 * the strobe timing mspi_timing_by_dqs.c, mspi_timing_tuning.c and
 * mspi_timing_tuning_ll.h; the numbers were printed from
 * soc/esp32p4/register/hw_ver1 by the host compiler, not copied by hand).
 *
 * Two ways to run the bus, chosen by PSRAM_BUS_DIVIDER (the 400 MHz memory
 * PLL over it):
 *
 *   6 or more (66.7 MHz and slower): the memory's latency code 2, which its
 *   maker gives for clocks up to 66 MHz, and no measuring. ESP-IDF offers
 *   20 MHz this way; on the board the whole-memory test also passed at 40,
 *   50 and 66.7 MHz (30 December 2026, one board, room temperature).
 *
 *   2 or 4 (200 or 100 MHz): ESP-IDF's 200 MHz setting, latency code 4, and
 *   its measurement of the data strobe on this board at every start
 *   (tune(), below). At these speeds the window in which a read samples
 *   right is a fraction of a nanosecond wide and sits in a different place
 *   on each board, so a fixed setting is not enough.
 *
 * Whatever the final speed, the mode registers, the first word and the
 * tuning pattern are written at 20 MHz, where no timing is in doubt.
 */
#include "psram.h"
#include "p4.h"

/* The wire runs at the 400 MHz memory PLL over this, which must be even
 * (the clock's two halves are equal). */
#ifndef PSRAM_BUS_DIVIDER
#define PSRAM_BUS_DIVIDER 2
#endif
_Static_assert(PSRAM_BUS_DIVIDER >= 2 && PSRAM_BUS_DIVIDER % 2 == 0 && PSRAM_BUS_DIVIDER <= 256, "PSRAM_BUS_DIVIDER must be even, 2 to 256");
#define TUNED (PSRAM_BUS_DIVIDER < 6)

enum {
  /* regulator channel 2 (PMU ext_ldo[3]): supplies the PSRAM and the memory PLL */
  LDO_CTL = 0x501151d0, LDO_ANA = 0x501151d4,
  LDO_FORCE_TIEH_SEL = BIT(7), LDO_XPD = BIT(8), LDO_TIEH_SEL = BIT(9), LDO_TIEH = BIT(14),
  LDO_MUL_S = 23, LDO_EN_VDET = BIT(26), LDO_DREF_S = 28,
  /* the memory PLL and its analog bus */
  PMU_RF_PWC = 0x5011515c, MSPI_PHY_XPD = BIT(24),
  LP_HP_CLK_CTRL = 0x50111040, MPLL_500M_CLK_EN = BIT(28),
  ANA_SELECT_MSPI = BIT(9),
  MPLL_BLOCK = 0x63, MPLL_RSTB = 1, MPLL_DIV = 2, MPLL_DHREF = 3,
  ANA_PLL_CTRL0 = 0x500e60bc, MSPI_CAL_END = BIT(8), MSPI_CAL_STOP = BIT(9),
  /* clocks and reset of the two PSRAM controllers */
  SOC_CLK_CTRL0 = 0x500e6014,
  PERI_CLK_CTRL00 = 0x500e6030, PSRAM_PLL_CLK_EN = BIT(14), PSRAM_CORE_CLK_EN = BIT(15),
  PSRAM_CLK_SRC_S = 12, PSRAM_CLK_SRC_M = 0x3000, PSRAM_CORE_DIV_M = 0x00ff0000,
  HP_RST_EN0 = 0x500e60c0, RST_DUAL_MSPI_AXI = BIT(23), RST_DUAL_MSPI_APB = BIT(25),
  /* pads */
  PAD_FIRST = 0x500e121c, PAD_DQS_0 = 0x500e123c, PAD_DQS_1 = 0x500e1268,
  /* controller 2: the cache's way to the memory */
  M2_CTRL1 = 0x5008e00c, AR_SPLICE_EN = BIT(25), AW_SPLICE_EN = BIT(26),
  M2_CACHE_FCTRL = 0x5008e03c, AXI_REQ_EN = BIT(0),
  M2_CACHE_SCTRL = 0x5008e040, SADDR_4BYTE = BIT(0), USR_WR_DUMMY = BIT(3), USR_RD_DUMMY = BIT(4), USR_RCMD = BIT(5),
  RDUMMY_S = 6, RDUMMY_M = 0xfc0, ADDR_BITLEN_S = 14, ADDR_BITLEN_M = 0xfc000, USR_WCMD = BIT(20), SRAM_OCT = BIT(21),
  WDUMMY_S = 22, WDUMMY_M = 0x0fc00000,
  M2_SRAM_CMD = 0x5008e044, SDIN_OCT = BIT(18), SDOUT_OCT = BIT(19), SADDR_OCT = BIT(20), SCMD_OCT = BIT(21),
  SDUMMY_WOUT = BIT(23), SDIN_HEX = BIT(26), SDOUT_HEX = BIT(27),
  M2_DRD_CMD = 0x5008e048, M2_DWR_CMD = 0x5008e04c, M2_SRAM_CLK = 0x5008e050,
  M2_DDR = 0x5008e0d8, DDR_EN = BIT(0), VAR_DUMMY = BIT(1), DDR_RDAT_SWP = BIT(2), DDR_WDAT_SWP = BIT(3),
  M2_PMS0_ATTR = 0x5008e130, PMS_ECC = BIT(2),
  M2_ECC_CTRL = 0x5008e174, ECC_ADDR_EN = BIT(20),
  M2_TIMING_CALI = 0x5008e180, M2_SMEM_TIMING_CALI = 0x5008e190, DLL_TIMING_CALI = BIT(5),
  M2_SMEM_AC = 0x5008e1a0, CS_SETUP = BIT(0), CS_HOLD = BIT(1), CS_SETUP_TIME_S = 2, CS_SETUP_TIME_M = 0x7c,
  CS_HOLD_TIME_S = 7, CS_HOLD_TIME_M = 0xf80, ECC_16TO18 = BIT(16), CS_HOLD_DELAY_S = 25, CS_HOLD_DELAY_M = 0x7e000000,
  M2_MMU_CONTENT = 0x5008e37c, M2_MMU_INDEX = 0x5008e380, MMU_VALID = BIT(11), MMU_IS_PSRAM = BIT(10),
  /* controller 3: single commands (mode registers) */
  M3_CLOCK = 0x5008f014, M3_DDR = 0x5008f0d4,
  /* the memory's commands: each opcode byte goes out twice, once per clock edge */
  CMD_READ = 0x0000, CMD_WRITE = 0x8080, CMD_REG_READ = 0x4040, CMD_REG_WRITE = 0xc0c0,
  /* latency, as cycles less one, two edges each: the memory's codes for
   * clocks up to 200 MHz when the strobe is tuned, up to 66 MHz otherwise */
#if TUNED
  RD_DUMMY = 2 * (14 - 1), RD_REG_DUMMY = 2 * (7 - 1), WR_DUMMY = 2 * (7 - 1), RD_LATENCY = 4, WR_LATENCY = 1,
#else
  RD_DUMMY = 2 * (10 - 1), RD_REG_DUMMY = 2 * (5 - 1), WR_DUMMY = 2 * (5 - 1), RD_LATENCY = 2, WR_LATENCY = 2,
#endif
  MPLL_MHZ = 400, BUS_DIVIDER = PSRAM_BUS_DIVIDER, SLOW_DIVIDER = 20,
  /* pad fields: the strobes' phase and their two delay lines, the other pads' delay line */
  DQS_PHASE_S = 1, DQS_PHASE_M = 3u << 1, DQS_DELAY_90_S = 7, DQS_DELAY_90_M = 15u << 7,
  DQS_DELAY_270_S = 17, DQS_DELAY_270_M = 15u << 17, PIN_DELAY_S = 4, PIN_DELAY_M = 15u << 4,
  FIFO_BYTES = 64, /* the most one command carries */
  PAGE = 0x10000,
};
#define SOC_CLK_PSRAM_SYS_EN BIT(31)


/* ROM entry points, chip revision 1 */
typedef struct {
  uint16_t cmd, cmd_bits;
  uint32_t *addr;
  uint32_t addr_bits;
  uint32_t *tx;
  uint32_t tx_bits;
  uint32_t *rx;
  uint32_t rx_bits;
  uint32_t dummy_bits;
} rom_spi_cmd_t;
#define rom_spi_cmd_config ((void (*)(int, rom_spi_cmd_t *))0x4fc00108)
#define rom_spi_cmd_start ((void (*)(int, uint8_t *, uint16_t, uint8_t, int))0x4fc0010c)
#define rom_spi_set_op_mode ((void (*)(int, int))0x4fc00110)
#define rom_cache_set_l2_mode ((void (*)(int, int, int))0x4fc003d4)
#define rom_cache_invalidate_all ((int (*)(uint32_t))0x4fc00404)
#define rom_cache_disable_l2 ((void (*)(void))0x4fc00500)
#define rom_cache_enable_l2 ((void (*)(uint32_t))0x4fc00504)
enum { OPI_DTR_MODE = 7, CACHE_SIZE_256K = 10, CACHE_LINE_64B = 3, CACHE_MAP_L2 = BIT(5) };

static void field(uint32_t reg, uint32_t mask, unsigned shift, uint32_t value) {
  REG(reg) = (REG(reg) & ~mask) | ((value << shift) & mask);
}

/* ---- the memory PLL --------------------------------------------------------- */
static int ana_read(uint8_t reg, uint8_t *value) { return p4_ana_read(MPLL_BLOCK, ANA_SELECT_MSPI, reg, value); }
static int ana_write(uint8_t reg, uint8_t value) { return p4_ana_write(MPLL_BLOCK, ANA_SELECT_MSPI, reg, value); }

static int mpll_start(void) {
  REG(PMU_RF_PWC) |= MSPI_PHY_XPD;
  REG(LP_HP_CLK_CTRL) |= MPLL_500M_CLK_EN;
  REG(ANA_PLL_CTRL0) &= ~(uint32_t)MSPI_CAL_STOP; /* calibration runs */
  uint8_t dhref, rstb;
  if (!ana_read(MPLL_DHREF, &dhref) || !ana_write(MPLL_DHREF, dhref | 3 << 4)) return 0;
  if (!ana_read(MPLL_RSTB, &rstb) || !ana_write(MPLL_RSTB, rstb & 0xdf) || !ana_write(MPLL_RSTB, rstb | 1 << 5)) return 0;
  /* f = 40 MHz crystal * (div + 1) / (ref_div + 1), ref_div 1 */
  if (!ana_write(MPLL_DIV, (uint8_t)((MPLL_MHZ / 20 - 1) << 3 | 1))) return 0;
  uint64_t end = p4_now_us() + 100000;
  while (!(REG(ANA_PLL_CTRL0) & MSPI_CAL_END)) if (p4_now_us() > end) return 0;
  REG(ANA_PLL_CTRL0) |= MSPI_CAL_STOP;
  return 1;
}

/* ---- single commands, through the ROM's driver on controller 3 ------------- */
static void command(uint16_t cmd, uint32_t addr, uint32_t dummy, uint8_t *tx, uint32_t tx_bits, uint8_t *rx, uint32_t rx_bits) {
  /* the ROM reads and writes whole words */
  static uint32_t out[FIFO_BYTES / 4], in[FIFO_BYTES / 4];
  for (uint32_t i = 0; i < FIFO_BYTES / 4; i++) out[i] = in[i] = 0;
  for (uint32_t i = 0; i < tx_bits / 8; i++) out[i / 4] |= (uint32_t)tx[i] << (8 * (i % 4));
  rom_spi_set_op_mode(3, OPI_DTR_MODE);
  rom_spi_cmd_t c = {cmd, 16, &addr, 32, tx_bits ? out : 0, tx_bits, rx_bits ? in : 0, rx_bits, dummy};
  rom_spi_cmd_config(3, &c);
  rom_spi_cmd_start(3, (uint8_t *)in, (uint16_t)(rx_bits / 8), 1 << 1, 0);
  for (uint32_t i = 0; i < rx_bits / 8; i++) rx[i] = (uint8_t)(in[i / 4] >> (8 * (i % 4)));
}
static void reg_read(uint32_t number, uint8_t *two) { command(CMD_REG_READ, number, RD_REG_DUMMY, 0, 0, two, 16); }
static void reg_write(uint32_t number, uint8_t value, uint8_t next) {
  uint8_t two[2] = {value, next};
  command(CMD_REG_WRITE, number, 0, two, 16, 0, 0);
}

/* both controllers' bus clocks: the PLL over the divider, even duty */
static void bus_clock(uint32_t divider) {
  uint32_t clock = (divider - 1) << 16 | (divider / 2 - 1) << 8 | (divider - 1);
  REG(M2_SRAM_CLK) = clock;
  REG(M3_CLOCK) = clock;
}

/* ---- strobe timing ----------------------------------------------------------
 * The memory sends a strobe beside its data; the pads can shift that strobe
 * by one of four phases and delay it, or the data, by one of sixteen steps.
 * tune() finds the settings at which reads come back right, as ESP-IDF
 * does: a known pattern is written at 20 MHz, then read at full speed under
 * each phase, and then, with the phase chosen, under each of 31 delay
 * settings a hundred times each. The phase taken is the first of the
 * longest run that read right; the delay taken is the middle of the longest
 * run of settings that read right every time.
 *
 * Nothing here falls back: if no setting reads right, or only one delay
 * step does (no margin either side), the memory is not started and the line
 * says what was found. The choice is made once, at this temperature. */
#if TUNED
enum { TUNE_ADDR = 0x80, TUNE_BYTES = 128, PHASES = 4, DELAYS = 31, DELAY_READS = 100 };
static const uint32_t tune_pattern[TUNE_BYTES / 4] = {
  0x7f786655, 0xa5ff005a, 0x3f3c33aa, 0xa5ff5a00, 0x1f1e9955, 0xa5005aff, 0x0f0fccaa, 0xa55a00ff,
  0x07876655, 0xffa55a00, 0x03c333aa, 0xff00a55a, 0x01e19955, 0xff005aa5, 0x00f0ccaa, 0xff5a00a5,
  0x80786655, 0x00a5ff5a, 0xc03c33aa, 0x00a55aff, 0xe01e9355, 0x00ff5aa5, 0xf00fccaa, 0x005affa5,
  0xf8876655, 0x5aa5ff00, 0xfcc333aa, 0x5affa500, 0xfee19955, 0x5a00a5ff, 0x11f0ccaa, 0x5a00ffa5};

static void strobe_phase(unsigned phase) {
  field(PAD_DQS_0, DQS_PHASE_M, DQS_PHASE_S, phase);
  field(PAD_DQS_1, DQS_PHASE_M, DQS_PHASE_S, phase);
}
/* setting 0..14 delays the strobes by 15..1 steps, 15 delays nothing,
 * 16..30 delay every other pad by 1..15 steps */
static void pad_delays(unsigned setting) {
  unsigned strobe = setting < 15 ? 15 - setting : 0, others = setting > 15 ? setting - 15 : 0;
  for (uint32_t pad = PAD_FIRST; pad <= PAD_DQS_1; pad += 4) {
    if (pad == PAD_DQS_0 || pad == PAD_DQS_1) {
      field(pad, DQS_DELAY_90_M, DQS_DELAY_90_S, strobe);
      field(pad, DQS_DELAY_270_M, DQS_DELAY_270_S, strobe);
    } else field(pad, PIN_DELAY_M, PIN_DELAY_S, others);
  }
}
static int pattern_reads_right(void) {
  uint8_t back[FIFO_BYTES];
  const uint8_t *want = (const uint8_t *)tune_pattern;
  int right = 1;
  for (uint32_t at = 0; at < TUNE_BYTES; at += FIFO_BYTES) {
    command(CMD_READ, TUNE_ADDR + at, RD_DUMMY, 0, 0, back, FIFO_BYTES * 8);
    for (uint32_t i = 0; i < FIFO_BYTES; i++) if (back[i] != want[at + i]) right = 0;
  }
  return right;
}
/* the longest run of nonzero entries: its length, and through *end its last index */
static unsigned longest_run(const uint8_t *good, unsigned n, unsigned *end) {
  unsigned best = 0, run = 0;
  for (unsigned i = 0; i < n; i++) {
    run = good[i] ? run + 1 : 0;
    if (run > best) { best = run; *end = i; }
  }
  return best;
}
static void say_marks(const uint8_t *good, unsigned n) {
  for (unsigned i = 0; i < n; i++) p4_putc(good[i] ? '+' : '.');
}

/* Called with the bus at 20 MHz, the strobes at phase 0 and no pad delayed;
 * leaves the bus at full speed with the chosen settings, or answers 0. */
static int tune(void) {
  uint8_t good[DELAYS];
  unsigned end = 0, run;
  for (uint32_t at = 0; at < TUNE_BYTES; at += FIFO_BYTES)
    command(CMD_WRITE, TUNE_ADDR + at, WR_DUMMY, (uint8_t *)tune_pattern + at, FIFO_BYTES * 8, 0, 0);
  if (!pattern_reads_right()) { p4_puts("psram: the tuning pattern did not read back at 20 MHz\n"); return 0; }
  bus_clock(BUS_DIVIDER);

  for (unsigned phase = 0; phase < PHASES; phase++) {
    strobe_phase(phase);
    good[phase] = (uint8_t)pattern_reads_right();
  }
  run = longest_run(good, PHASES, &end);
  p4_puts("psram: strobe phases that read right "); say_marks(good, PHASES);
  if (!run) { p4_puts(": none, so the memory cannot run at this speed\n"); return 0; }
  unsigned phase = end - run + 1;
  p4_puts(", taking "); p4_dec(phase); p4_puts("\n");
  strobe_phase(phase);

  for (unsigned setting = 0; setting < DELAYS; setting++) {
    pad_delays(setting);
    good[setting] = 1;
    for (unsigned i = 0; i < DELAY_READS && good[setting]; i++) good[setting] = (uint8_t)pattern_reads_right();
  }
  run = longest_run(good, DELAYS, &end);
  p4_puts("psram: pad delays that read right "); say_marks(good, DELAYS);
  if (run < 2) { p4_puts(": no two together, so there is no margin at this speed\n"); pad_delays(15); return 0; }
  unsigned setting = end - run / 2;
  p4_puts(", taking "); p4_dec(setting); p4_puts(" of a run of "); p4_dec(run); p4_puts("\n");
  pad_delays(setting);
  return 1;
}
#endif

uint32_t psram_start(void) {
  if (!p4_revision_known()) return 0;
  /* supply: 1.9 V nominal (dref 7, mul 5 is the nearest step to it), owned
   * by software, with ripple suppression, as ESP-IDF sets channel 2 */
  REG(LDO_CTL) &= ~(uint32_t)LDO_TIEH;
  REG(LDO_ANA) = (REG(LDO_ANA) & ~(15u << LDO_DREF_S | 7u << LDO_MUL_S)) | 7u << LDO_DREF_S | 5u << LDO_MUL_S;
  REG(LDO_CTL) = (REG(LDO_CTL) | LDO_FORCE_TIEH_SEL) & ~(uint32_t)LDO_TIEH_SEL;
  REG(LDO_ANA) |= LDO_EN_VDET;
  REG(LDO_CTL) |= LDO_XPD;
  p4_delay_us(2000); /* the rail and the memory's own power-up (150 us in its data sheet) */

  if (!mpll_start()) { p4_puts("psram: the memory PLL did not calibrate\n"); return 0; }

  REG(SOC_CLK_CTRL0) |= SOC_CLK_PSRAM_SYS_EN;
  REG(PERI_CLK_CTRL00) |= PSRAM_PLL_CLK_EN | PSRAM_CORE_CLK_EN;
  REG(HP_RST_EN0) |= RST_DUAL_MSPI_AXI;
  REG(HP_RST_EN0) |= RST_DUAL_MSPI_APB;
  REG(HP_RST_EN0) &= ~(uint32_t)RST_DUAL_MSPI_APB;
  REG(HP_RST_EN0) &= ~(uint32_t)RST_DUAL_MSPI_AXI;
  field(PERI_CLK_CTRL00, PSRAM_CLK_SRC_M, PSRAM_CLK_SRC_S, 1); /* the memory PLL */
  field(PERI_CLK_CTRL00, PSRAM_CORE_DIV_M, 16, 0);             /* undivided into the controller */

  /* pads: drive strength 2 on the data, clock and select pads, the two
   * strobes powered, and no strobe shifted or pad delayed */
  for (uint32_t pad = PAD_FIRST; pad <= PAD_DQS_1; pad += 4) {
    if (pad == PAD_DQS_0 || pad == PAD_DQS_1) {
      field(pad, 3u << 15, 15, 2);
      REG(pad) = (REG(pad) | 1) & ~(uint32_t)(DQS_PHASE_M | DQS_DELAY_90_M | DQS_DELAY_270_M);
    } else { field(pad, 3u << 12, 12, 2); field(pad, PIN_DELAY_M, PIN_DELAY_S, 0); }
  }
  /* chip select timing; no error-correcting layout */
  REG(M2_SMEM_AC) |= CS_SETUP | CS_HOLD;
  field(M2_SMEM_AC, CS_SETUP_TIME_M, CS_SETUP_TIME_S, 4 - 1);
  field(M2_SMEM_AC, CS_HOLD_TIME_M, CS_HOLD_TIME_S, 4 - 1);
  field(M2_SMEM_AC, CS_HOLD_DELAY_M, CS_HOLD_DELAY_S, 3 - 1);
  REG(M2_SMEM_AC) &= ~(uint32_t)ECC_16TO18;
  REG(M2_ECC_CTRL) &= ~(uint32_t)ECC_ADDR_EN;
  REG(M2_PMS0_ATTR) &= ~(uint32_t)PMS_ECC;
  /* both controllers' bus clocks, slow while the memory is set up */
  bus_clock(SLOW_DIVIDER);
  REG(M2_SMEM_TIMING_CALI) |= DLL_TIMING_CALI;
  REG(M2_TIMING_CALI) |= DLL_TIMING_CALI;

  /* the memory's mode registers: fixed latency, 16 data lines, 2 KiB wrap
   * with row crossing. Register 0 is written before anything is read: a
   * register read waits by the latency code the memory holds, and after a
   * restart without a power cut that is whatever the last program set, so
   * only once it is written is a read's timing known. Its other bits are
   * the drive strength (0, full) and two the data sheet reserves as 0;
   * register 1, sent with it, cannot be written. */
  uint8_t mr[2];
  uint8_t mr0 = (uint8_t)(1 << 5 | RD_LATENCY << 2 | 0);
  reg_write(0, mr0, 0);
  reg_read(4, mr);
  uint8_t mr4 = (uint8_t)((mr[0] & 0x1f) | WR_LATENCY << 5);
  reg_write(4, mr4, 0);
  reg_read(8, mr);
  uint8_t mr8 = (uint8_t)((mr[0] & 0xb0) | 1 << 6 | 1 << 3 | 3);
  reg_write(8, mr8, 0);
  /* and they must read back as set, or nothing after this means anything */
  uint8_t now0[2], now4[2], now8[2];
  reg_read(0, now0); reg_read(4, now4); reg_read(8, now8);
  if ((now0[0] & 0x3f) != mr0 || now4[0] != mr4 || (now8[0] & 0x4f) != (mr8 & 0x4f)) {
    p4_puts("psram: mode registers 0, 4, 8 wrote "); p4_hex8(mr0); p4_putc(' '); p4_hex8(mr4); p4_putc(' '); p4_hex8(mr8);
    p4_puts(" and read "); p4_hex8(now0[0]); p4_putc(' '); p4_hex8(now4[0]); p4_putc(' '); p4_hex8(now8[0]); p4_puts("\n");
    return 0;
  }

  /* is anything there: one word written and read back through the command path */
  uint8_t ref[4] = {0x8d, 0x7c, 0x6b, 0x5a}, back[4] = {0};
  command(CMD_WRITE, 0, WR_DUMMY, ref, 32, 0, 0);
  command(CMD_READ, 0, RD_DUMMY, 0, 0, back, 32);
  if (back[0] != ref[0] || back[1] != ref[1] || back[2] != ref[2] || back[3] != ref[3]) {
    p4_puts("psram: no memory answered: wrote 5a6b7c8d, read ");
    for (int i = 3; i >= 0; i--) p4_hex8(back[i]);
    p4_puts("\n");
    return 0;
  }
  reg_read(2, mr);
  unsigned density = mr[0] & 7;
  uint32_t bytes = density == 1 ? 4u << 20 : density == 3 ? 8u << 20 : density == 5 ? 16u << 20 : density == 7 ? 32u << 20 : density == 6 ? 64u << 20 : 0;
  if (!bytes) { p4_puts("psram: unknown density code "); p4_dec(density); p4_puts("\n"); return 0; }

#if TUNED
  if (!tune()) return 0;
#else
  bus_clock(BUS_DIVIDER);
#endif

  /* how the cache reads and writes it */
  REG(M2_CACHE_SCTRL) |= USR_WCMD | USR_RCMD | SADDR_4BYTE | USR_WR_DUMMY | USR_RD_DUMMY;
  REG(M2_DWR_CMD) = 15u << 28 | CMD_WRITE;
  REG(M2_DRD_CMD) = 15u << 28 | CMD_READ;
  field(M2_CACHE_SCTRL, ADDR_BITLEN_M, ADDR_BITLEN_S, 32 - 1);
  field(M2_CACHE_SCTRL, WDUMMY_M, WDUMMY_S, WR_DUMMY - 1);
  field(M2_CACHE_SCTRL, RDUMMY_M, RDUMMY_S, RD_DUMMY - 1);
  REG(M2_DDR) |= VAR_DUMMY;
  REG(M2_SRAM_CMD) |= SDUMMY_WOUT;
  REG(M2_DDR) &= ~(uint32_t)(DDR_WDAT_SWP | DDR_RDAT_SWP);
  REG(M2_DDR) |= DDR_EN;
  REG(M2_CACHE_SCTRL) |= SRAM_OCT;
  REG(M2_SRAM_CMD) |= SCMD_OCT | SADDR_OCT | SDOUT_OCT | SDIN_OCT | SDIN_HEX | SDOUT_HEX;
  REG(M2_CACHE_FCTRL) = (REG(M2_CACHE_FCTRL) | AXI_REQ_EN) & ~BIT(31);
  REG(M2_CTRL1) |= AW_SPLICE_EN | AR_SPLICE_EN;
  REG(M3_DDR) |= VAR_DUMMY;

  /* the second-level cache in front of it, at the largest size this
   * chip revision's ROM sets up (a line fetched from the memory costs about a
   * microsecond, so every line kept counts; asked for 512 KiB, the memory test
   * reads back wrong words from 32 KiB on), then the map: page n of the memory at PSRAM_BASE + n * 64 KiB */
  rom_cache_disable_l2();
  rom_cache_set_l2_mode(CACHE_SIZE_256K, 8, CACHE_LINE_64B);
  rom_cache_invalidate_all(CACHE_MAP_L2);
  for (uint32_t page = 0; page < 1024; page++) {
    REG(M2_MMU_INDEX) = page;
    REG(M2_MMU_CONTENT) = page < bytes / PAGE ? page | MMU_VALID | MMU_IS_PSRAM : 0;
  }
  rom_cache_enable_l2(0);
  return bytes;
}

/* Data and instructions reach the memory through separate first-level
 * caches. After writing code into it: push the written lines down, and
 * make the instruction side forget what it held. */
#define rom_cache_writeback_all ((int (*)(uint32_t))0x4fc00414)
void psram_code_written(void) {
  rom_cache_writeback_all(BIT(4));          /* first-level data cache */
  rom_cache_invalidate_all(BIT(0) | BIT(1)); /* both cores' instruction caches */
}
