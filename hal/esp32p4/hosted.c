/* hosted.c -- see hosted.h.
 *
 * The controller sequence (clock tree, pins, CMD0/5/3/7, CMD52, CMD53 with
 * the internal DMA) is the one qualified on the board in fprisc
 * machine/builtin/esp32p4/baremetal/sdio_probe.c. New here: frames longer
 * than one 512-byte transfer in both directions, the receive stream cut
 * into frames, transmit credit, and the faster bus.
 *
 * Wire facts, from Espressif's esp_hosted host driver (sdio_drv.c,
 * sdio_reg.h, esp_hosted_header.h):
 *   - function 1 register 0x60 counts the bytes the C6 has offered; what
 *     the host has not read yet is that count less its own, mod 2^20
 *   - a read or write of L remaining bytes addresses 0x1f800 - L, so a
 *     long one goes as several CMD53s whose address rises as L falls
 *   - register 0x44 bits 27:16 count the receive buffers the C6 has
 *     granted; a frame of S bytes uses ceil(S / 1536) of them
 *   - frames follow one another in the stream with no padding
 */
#include "hosted.h"
#include "p4.h"

enum {
  GPIO = 0x500e0000, IOMUX = 0x500e1000, GPIO_IN = GPIO + 0x158, GPIO_OUT = GPIO + 0x558,
  CLKRST = 0x500e6000, LP_RESET = 0x5011104c,
  SD = 0x50083000, CTRL = SD, DIV = SD + 8, SOURCE = SD + 12, CLOCK = SD + 16, TIMEOUT = SD + 20,
  WIDTH = SD + 24, BLKSIZ = SD + 0x1c, BYTCNT = SD + 0x20, IMASK = SD + 36, ARG = SD + 40, CMD = SD + 44,
  RESP = SD + 48, RAW = SD + 68, STATUS = SD + 0x48, FIFOTH = SD + 0x4c,
  BMOD = SD + 0x80, POLL = SD + 0x84, DESC = SD + 0x88, IDSTS = SD + 0x8c, IDINTEN = SD + 0x90,
  SLOT1 = BIT(16), SHORT_RESPONSE = BIT(6), CHECK_CRC = BIT(8), DATA_EXPECTED = BIT(9), WRITE_DATA = BIT(10),
  WAIT_DATA = BIT(13), INIT_CLOCKS = BIT(15), CLOCK_ONLY = BIT(21), USE_HOLD = BIT(29),
  COMMAND_DONE = BIT(2), TRANSFER_OVER = BIT(3),
  RESPONSE_ERRORS = BIT(1) | BIT(6) | BIT(8) | BIT(12),
  DATA_ERRORS = BIT(7) | BIT(9) | BIT(10) | BIT(11) | BIT(12) | BIT(13) | BIT(15),
  SDIO_FN1 = BIT(28), INCREMENT = BIT(26),
  REG_TOKEN = 0x44, REG_PACKET_LEN = 0x60, REG_OPEN_PATH = 0x8c, PACKET_END = 0x1f800,
  HEADER = 12, C6_BUFFER = 1536, CHUNK = 512,
  ENABLE_PIN = 54
};
#define START BIT(31)
#define R5_ERRORS 0xcb00u

hosted_stats_t hosted_stats;
static uint32_t read_count, write_count, credit;
static int linked;

static void say(const char *label, uint32_t value) { p4_puts(label); p4_hex(value); p4_puts("\n"); }

static int wait_clear(uint32_t address, uint32_t mask) {
  uint64_t end = p4_now_us() + 100000;
  while (REG(address) & mask) if (p4_now_us() > end) return 0;
  return 1;
}

static void pin(unsigned io, unsigned signal, int input) {
  uint32_t pad = IOMUX + (io + 1) * 4;
  REG(pad) = (REG(pad) & ~(7u << 12)) | BIT(12) | (input ? BIT(8) | BIT(9) : 0);
  REG(GPIO + 0x24) = BIT(io);
  REG(GPIO_OUT + io * 4) = signal;
  if (input) REG(GPIO_IN + signal * 4) = BIT(7) | io;
}

static int update_clock(void) {
  REG(CMD) = START | SLOT1 | WAIT_DATA | CLOCK_ONLY;
  return wait_clear(CMD, START);
}

/* The card clock is 80 MHz / (2 * divider). */
static int set_divider(unsigned divider) {
  REG(CLOCK) = 0;
  if (!update_clock()) return 0;
  REG(SOURCE) = 1u << 2; /* slot 1 uses the controller's divider 1 */
  REG(DIV) = divider << 8;
  if (!update_clock()) return 0;
  REG(CLOCK) = BIT(1);
  return update_clock();
}

static int init_host(void) {
  pin(18, 0, 0);
  pin(19, 1, 1);
  for (unsigned lane = 0; lane < 4; ++lane) pin(14 + lane, 2 + lane, 1);
  REG(CLKRST + 0x18) |= BIT(14);
  REG(LP_RESET) |= BIT(28);
  REG(LP_RESET) &= ~BIT(28);
  REG(CLKRST + 0x34) = (REG(CLKRST + 0x34) & ~BIT(23)) | BIT(24);
  /* PLL160M / 2 feeds the controller */
  uint32_t edges = REG(CLKRST + 0x38) & ~((0xfffu << 9) | BIT(8));
  edges |= BIT(9) | BIT(17) | BIT(23) | BIT(27) | BIT(28) | BIT(29);
  REG(CLKRST + 0x38) = edges;
  REG(CLKRST + 0x38) = edges | BIT(8);
  REG(CLKRST + 0x38) = edges;

  REG(CTRL) = 7;
  if (!wait_clear(CTRL, 7)) return 1;
  REG(IMASK) = 0;
  REG(RAW) = UINT32_MAX;
  REG(TIMEOUT) = UINT32_MAX;
  REG(WIDTH) = 0;
  REG(CLOCK) = 0;
  if (!update_clock()) return 2;
  return set_divider(100) ? 0 : 3; /* 400 kHz for identification */
}

static int command(unsigned index, uint32_t arg, uint32_t flags, uint32_t *response) {
  REG(RAW) = UINT32_MAX;
  REG(ARG) = arg;
  /* USE_HOLD: bits leave through the controller's hold register, so they
   * change after the clock edge the C6 samples on, not with it. Without
   * it one data line still worked (every bit slipped the same way) but
   * four lines slipped apart and the C6 refused each written block's CRC,
   * at any clock speed. */
  REG(CMD) = START | SLOT1 | USE_HOLD | flags | index;
  uint64_t end = p4_now_us() + 100000;
  for (;;) {
    uint32_t status = REG(RAW);
    if (status & RESPONSE_ERRORS) return 0;
    if (status & COMMAND_DONE) {
      if (response) *response = REG(RESP);
      return 1;
    }
    if (p4_now_us() > end) return 0;
  }
}

/* CMD52: one register byte of a function */
static int read_byte(unsigned function, unsigned address, uint32_t *value) {
  uint32_t r;
  if (!command(52, (function << 28) | (address << 9), SHORT_RESPONSE | CHECK_CRC | WAIT_DATA, &r) || (r & R5_ERRORS)) return 0;
  *value = r & 255u;
  return 1;
}
static int write_byte(unsigned function, unsigned address, uint8_t value) {
  uint32_t r;
  return command(52, START | (function << 28) | (address << 9) | value, SHORT_RESPONSE | CHECK_CRC | WAIT_DATA, &r) && !(r & R5_ERRORS);
}
static int read_register(unsigned address, uint32_t *value) {
  *value = 0;
  for (unsigned i = 0; i < 4; ++i) {
    uint32_t b;
    if (!read_byte(1, address + i, &b)) return 0;
    *value |= b << (8 * i);
  }
  return 1;
}

static _Alignas(64) volatile uint32_t dma_desc[16];
static _Alignas(64) volatile uint8_t dma_data[CHUNK];

/* ROM cache calls: the controller's DMA reads and writes SRAM behind the cache. */
typedef int (*CacheRange)(uint32_t cache_mask, uint32_t address, uint32_t bytes);
enum { DCACHE_AND_L2 = BIT(4) | BIT(5), CACHE_WB = 0x4fc003f4, CACHE_INV = 0x4fc003e4 };
static void sync_dma(uintptr_t operation) {
  CacheRange sync = (CacheRange)operation;
  sync(DCACHE_AND_L2, (uintptr_t)dma_desc, sizeof dma_desc);
  sync(DCACHE_AND_L2, (uintptr_t)dma_data, sizeof dma_data);
}

/* One CMD53 in byte mode: up to 512 bytes of function 1 at `address`. */
static int transfer(int write, unsigned address, uint8_t *bytes, unsigned size) {
  if (!size || size > CHUNK) return 0;
  REG(CTRL) |= BIT(1) | BIT(2);
  if (!wait_clear(CTRL, BIT(1) | BIT(2))) return 0;
  REG(BMOD) = 1;
  if (!wait_clear(BMOD, 1)) return 0;
  for (unsigned i = 0; i < size; ++i) dma_data[i] = write ? bytes[i] : 0;
  dma_desc[0] = START | BIT(4) | BIT(3) | BIT(2);
  dma_desc[1] = size;
  dma_desc[2] = (uintptr_t)dma_data;
  dma_desc[3] = 0;
  __asm__ volatile("fence iorw, iorw" ::: "memory");
  sync_dma(CACHE_WB);
  REG(FIFOTH) = 1; /* ask for DMA with one word in the FIFO, so short transfers move too */
  REG(BLKSIZ) = size;
  REG(BYTCNT) = size;
  REG(IDSTS) = UINT32_MAX;
  REG(IDINTEN) = 0x337;
  REG(DESC) = (uintptr_t)dma_desc;
  REG(CTRL) |= BIT(5) | BIT(25);
  REG(BMOD) = BIT(7) | BIT(1);
  REG(POLL) = 1;
  uint32_t arg = SDIO_FN1 | INCREMENT | (address << 9) | (size & 0x1ffu);
  uint32_t flags = SHORT_RESPONSE | CHECK_CRC | WAIT_DATA | DATA_EXPECTED;
  if (write) { arg |= START; flags |= WRITE_DATA; }
  uint32_t response;
  if (!command(53, arg, flags, &response) || (response & R5_ERRORS)) return 0;
  uint64_t end = p4_now_us() + 300000;
  for (;;) {
    uint32_t dma = REG(IDSTS), raw = REG(RAW);
    if ((raw & DATA_ERRORS) || (dma & (BIT(2) | BIT(4) | BIT(5)))) break;
    if ((raw & TRANSFER_OVER) && !(dma & (15u << 13))) sync_dma(CACHE_INV);
    if ((raw & TRANSFER_OVER) && !(dma_desc[0] & START)) {
      __asm__ volatile("fence iorw, iorw" ::: "memory");
      if (!write) for (unsigned j = 0; j < size; ++j) bytes[j] = dma_data[j];
      return 1;
    }
    if (p4_now_us() > end) break;
  }
  say("hosted: transfer failed, RAW ", REG(RAW));
  say("hosted: DMA status ", REG(IDSTS));
  return 0;
}

/* `size` bytes that end the C6's current offer or the host's current frame:
 * the address of each piece says how much is still to come. The last piece
 * is rounded up to a whole word, which the C6 pads or ignores. */
static int stream(int write, uint8_t *bytes, uint32_t size) {
  uint32_t left = size;
  while (left) {
    uint32_t k = left > CHUNK ? CHUNK : left;
    if (!transfer(write, PACKET_END - left, bytes, (k + 3u) & ~3u)) return 0;
    bytes += k;
    left -= k;
  }
  return 1;
}

static void pulse_companion(void) {
  uint32_t pad = IOMUX + (ENABLE_PIN + 1) * 4;
  REG(pad) = (REG(pad) & ~(7u << 12)) | BIT(12);
  REG(GPIO_OUT + 4 * ENABLE_PIN) = 256 | BIT(10);
  REG(GPIO + 0x14) = BIT(ENABLE_PIN - 32);
  REG(GPIO + 0x30) = BIT(ENABLE_PIN - 32);
  p4_delay_us(10000);
  REG(GPIO + 0x18) = BIT(ENABLE_PIN - 32);
  p4_delay_us(10000);
  REG(GPIO + 0x14) = BIT(ENABLE_PIN - 32);
  p4_delay_us(1500000); /* the C6 boots its firmware */
}

/* the receive stream: frames are cut from here */
static uint8_t rx[4 * C6_BUFFER + 4];
static uint32_t rx_have, rx_at;

static int pull(void) {
  uint32_t published;
  if (!read_register(REG_PACKET_LEN, &published)) { say("hosted: the C6 stopped answering register reads, RAW ", REG(RAW)); return -1; }
  uint32_t pending = (published - read_count) & 0xfffffu;
  if (!pending) return 0;
  /* what is left of a cut frame moves to the front */
  if (rx_at) {
    for (uint32_t i = 0; i < rx_have - rx_at; i++) rx[i] = rx[rx_at + i];
    rx_have -= rx_at;
    rx_at = 0;
  }
  uint32_t room = (uint32_t)sizeof rx - 4 - rx_have;
  uint32_t take = pending;
  if (take > room) take = room & ~(CHUNK - 1); /* whole pieces only: the rest waits its turn */
  if (!take) return 0;
  /* the pieces of this read end where the C6's offer ends only when all of
   * it is taken; otherwise each is addressed by what remains of the offer */
  uint32_t left = take;
  uint8_t *to = rx + rx_have;
  while (left) {
    uint32_t k = left > CHUNK ? CHUNK : left;
    uint32_t remaining = pending - (take - left);
    if (!transfer(0, PACKET_END - remaining, to, (k + 3u) & ~3u)) return -1;
    to += k;
    left -= k;
  }
  rx_have += take;
  read_count = (read_count + take) & 0xfffffu;
  hosted_stats.bytes_in += take;
  return 1;
}

int hosted_receive(uint8_t *if_type, uint8_t *flags, const uint8_t **payload, uint32_t *n) {
  if (!linked) return -1;
  for (int round = 0; round < 2; round++) {
    uint32_t have = rx_have - rx_at;
    if (have >= HEADER) {
      const uint8_t *h = rx + rx_at;
      uint32_t len = h[2] | (uint32_t)h[3] << 8, offset = h[4] | (uint32_t)h[5] << 8;
      if (offset < HEADER || offset + len > sizeof rx - 4) {
        /* Not a header. Frames follow one another with nothing between
         * them to find the next by, so the rest of the stream cannot be
         * read either: the link has failed, and the caller starts it again
         * (which resets the C6 and both counts). */
        hosted_stats.resyncs++;
        say("hosted: the frame stream lost its place, header word ", h[0] | (uint32_t)h[1] << 8 | (uint32_t)h[2] << 16 | (uint32_t)h[3] << 24);
        rx_have = rx_at = 0;
        linked = 0;
        return -1;
      } else if (offset + len <= have) {
        *if_type = h[0] & 15;
        *flags = h[1];
        *payload = h + offset;
        *n = len;
        /* the HCI interface carries its packet type in the header's last byte */
        rx_at += offset + len;
        if (rx_at == rx_have) rx_have = rx_at = 0;
        hosted_stats.frames_in++;
        return 1;
      }
    }
    if (round) break;
    int r = pull();
    if (r < 0) return -1;
    if (!r) break;
  }
  return 0;
}

static uint8_t frame[HEADER + HOSTED_PAYLOAD_MAX + 3];
void hosted_forget(void) {
  for (unsigned i = 0; i < sizeof frame; i++) frame[i] = 0;
  for (unsigned i = 0; i < sizeof dma_data; i++) dma_data[i] = 0;
}

int hosted_send(uint8_t if_type, int more, const uint8_t *payload, uint32_t n) {
  if (!linked || n > HOSTED_PAYLOAD_MAX) return -1;
  uint32_t size = HEADER + n, need = (size + C6_BUFFER - 1) / C6_BUFFER;
  if (credit < need) {
    uint32_t token;
    if (!read_register(REG_TOKEN, &token)) return -1;
    credit = (((token >> 16) & 0xfffu) + 0x1000u - write_count) & 0xfffu;
    if (credit < need) { hosted_stats.no_credit++; return 0; }
  }
  for (unsigned i = 0; i < HEADER; i++) frame[i] = 0;
  frame[0] = if_type;
  frame[1] = more ? 1 : 0;
  frame[2] = (uint8_t)n;
  frame[3] = (uint8_t)(n >> 8);
  frame[4] = HEADER;
  for (uint32_t i = 0; i < n; i++) frame[HEADER + i] = payload[i];
  if (!stream(1, frame, size)) return -1;
  credit -= need;
  write_count = (write_count + need) & 0xfffu;
  hosted_stats.frames_out++;
  hosted_stats.bytes_out += size;
  return 1;
}

int hosted_speed(unsigned divider, int four_lines) {
  uint32_t width = 0;
  if (four_lines) {
    /* CCCR bus interface control: 2 selects four data lines */
    if (!read_byte(0, 7, &width) || !write_byte(0, 7, (uint8_t)((width & ~3u) | 2u))) return 1;
    REG(WIDTH) = BIT(1); /* slot 1 */
  }
  if (!set_divider(divider)) return 2;
  /* one register read each way of looking: a command, and a data transfer */
  uint32_t ready;
  uint8_t probe[4];
  if (read_byte(0, 3, &ready) && (ready & 2) && transfer(0, REG_PACKET_LEN, probe, 4)) return 0;
  /* back to what worked */
  REG(WIDTH) = 0;
  set_divider(100);
  if (four_lines) write_byte(0, 7, (uint8_t)(width & ~3u));
  return 3;
}

int hosted_start(void) {
  linked = 0;
  if (!p4_revision_known()) return 9; /* the ROM's cache calls above are at this revision's addresses */
  read_count = write_count = credit = rx_have = rx_at = 0;
  pulse_companion();
  int step = init_host();
  if (step) { say("hosted: controller set-up failed at step ", (uint32_t)step); return step; }
  if (!command(0, 0, INIT_CLOCKS, 0)) { say("hosted: CMD0 failed, RAW ", REG(RAW)); return 10; }
  uint32_t ocr;
  if (!command(5, 0, SHORT_RESPONSE, &ocr)) { say("hosted: CMD5 failed, RAW ", REG(RAW)); return 11; }
  uint32_t voltage = ocr & 0x00ff8000u;
  for (unsigned tries = 0; tries < 100 && !(ocr & BIT(31)); ++tries) {
    p4_delay_us(10000);
    if (!command(5, voltage, SHORT_RESPONSE, &ocr)) break;
  }
  if (!(ocr & BIT(31))) { say("hosted: the card never became ready, OCR ", ocr); return 12; }
  uint32_t rca, v;
  if (!command(3, 0, SHORT_RESPONSE | CHECK_CRC, &rca) ||
      !command(7, rca & 0xffff0000u, SHORT_RESPONSE | CHECK_CRC | WAIT_DATA, 0) || !read_byte(0, 0, &v)) {
    say("hosted: select failed, RAW ", REG(RAW));
    return 13;
  }
  /* enable function 1 and wait for it */
  if (!write_byte(0, 2, 2)) return 14;
  int ready = 0;
  for (unsigned i = 0; i < 100 && !ready; ++i) {
    if (!read_byte(0, 3, &v)) return 15;
    ready = (v & 2) != 0;
    if (!ready) p4_delay_us(10000);
  }
  if (!ready) { p4_puts("hosted: function 1 never became ready\n"); return 16; }
  /* tell the firmware the host is listening */
  if (!write_byte(1, REG_OPEN_PATH, 1)) return 17;
  linked = 1;
  /* its first frame says who it is */
  uint64_t end = p4_now_us() + 2000000;
  while (p4_now_us() < end) {
    uint8_t type, flags;
    const uint8_t *p;
    uint32_t n;
    int r = hosted_receive(&type, &flags, &p, &n);
    if (r < 0) { linked = 0; return 18; }
    if (!r) { p4_delay_us(5000); continue; }
    if (type != HOSTED_PRIVATE) continue;
    /* an event of type 0x22 (init) with tag-length-value fields; tag 0x12 is the chip */
    if (n < 2 || p[0] != 0x22 || 2u + p[1] > n) { linked = 0; return 19; }
    for (uint32_t i = 2; i + 2 <= 2u + p[1];) {
      uint32_t tag = p[i], len = p[i + 1];
      if (i + 2 + len > 2u + p[1]) break;
      if (tag == 0x12 && len == 1) {
        if (p[i + 2] == 0x0d) return 0; /* ESP32-C6 */
        say("hosted: the companion is not an ESP32-C6, chip id ", p[i + 2]);
        linked = 0;
        return 20;
      }
      i += 2 + len;
    }
    linked = 0;
    return 21;
  }
  p4_puts("hosted: the C6 sent no start-up frame\n");
  linked = 0;
  return 22;
}
