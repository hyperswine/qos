/* kernel.c -- a QOS kernel's board hooks on the ESP32-P4, and its network.
 *
 * Intent: the same server kernel as the Spectre-SPU's (the program is the
 * kernel's program, its Os.* primitives are hal/os/os.c), on this board:
 * the console is UART0, time is SYSTIMER, and connections come over the
 * C6's Wi-Fi through hal/net/net.c instead of over a UART link.
 *
 * Nothing interrupts: the scheduler's idle wait (hal_wfi) and every Os.*
 * socket call service the Wi-Fi link by polling it, so the timer and
 * wake hooks the runtime arms do nothing here.
 *
 * Random numbers: the chip's generator register, read at the rate
 * Espressif tested it. Its SAR-ADC noise source is not switched on here
 * (ESP-IDF's bootloader_random_enable does that), so the seed rests on the
 * generator's clock-jitter source alone; when frames arrive is stirred in
 * and never counted. Treat it as weaker than a host's entropy until the
 * noise source is on.
 */
#include "fpr.h"
#include "../net/net.h"
#include "../os/csprng.h"
#include "../os/osnet.h"
#include "p4.h"
#include "wifi.h"
#include "wifi_secret.h"

extern char _heap_start[], _heap_end[], _memory_bytes[];

static void say(const char *text) { while (*text) hal_putc(*text++); }
static void dotted(uint32_t a) {
  for (int part = 3; part >= 0; part--) { p4_dec((a >> (8 * part)) & 255); if (part) p4_putc('.'); }
}

/* ---- the network ----------------------------------------------------------- */
static int net_started, announced;
static uint64_t retry_at;

static void frame(const uint8_t *p, uint32_t n) {
  csprng_stir((uint32_t)hal_mtime() + n);
  net_input(p, n);
}
static int send(const uint8_t *p, uint32_t n) { return wifi_send(p, n); }
static uint32_t now_ms(void) { return (uint32_t)(p4_now_us() / 1000); }
static void *take(uint32_t n) { return buddy_alloc(n); }
static void give(void *p) { buddy_free(p); }
static uint32_t dice(void) {
  uint32_t v = 0;
  /* before a seed there is nothing better than the clock; net.c asks only
   * for port and sequence numbers */
  if (!csprng_read((uint8_t *)&v, sizeof v)) v = (uint32_t)hal_mtime() * 2654435761u;
  return v;
}

static void join(void) {
  static const uint8_t ssid[] = WIFI_SSID_BYTES, pass[] = WIFI_PASSWORD_BYTES;
  if (wifi_start(ssid, sizeof ssid, pass, sizeof pass)) {
    say("P4 network: the Wi-Fi did not start; trying again in 10 s\n");
    retry_at = p4_now_us() + 10000000;
    return;
  }
  retry_at = 0;
  if (!net_started) {
    net_start(wifi_mac());
    net_started = 1;
  }
}

void osnet_poll(void) {
  if (retry_at) {
    if (p4_now_us() < retry_at) return;
    join();
    if (retry_at) return;
  }
  if (wifi_poll(frame) < 0 || wifi_state() == WIFI_DOWN) {
    say("P4 network: the Wi-Fi link is gone (reason ");
    p4_dec(wifi_reason());
    say("); joining again in 10 s\n");
    if (net_started) net_link_down();
    announced = 0;
    retry_at = p4_now_us() + 10000000;
    return;
  }
  if (wifi_state() != WIFI_UP) return;
  net_tick();
  if (!announced && net_address()) {
    announced = 1;
    say("P4 network: address "); dotted(net_address()); say(" gateway "); dotted(net_gateway()); say("\n");
  }
}
/* No clock on this board knows the date, and nothing here asks a time server. */
uint64_t osnet_epoch_ms(void) { return 0; }
int osnet_random(uint8_t *out, uint32_t n) { return csprng_read(out, n); }
int osnet_trace(void) { return wifi_state(); }

static void seed(void) {
  enum { RNG_DATA = 0x501101a4, WORDS = 16 };
  uint32_t w[WORDS], differ = 0;
  for (int i = 0; i < WORDS; i++) {
    p4_delay_us(60); /* 75,000 bytes a second is what the generator was tested at: four bytes take 54 us */
    w[i] = REG(RNG_DATA);
    differ |= w[i] ^ w[0];
  }
  if (!differ) { say("P4 entropy: the generator gave one value 16 times; no seed, so Os.random will refuse\n"); return; }
  csprng_seed((const uint8_t *)w, sizeof w);
  for (int i = 0; i < WORDS; i++) w[i] = 0;
}

/* ---- what the runtime asks of a board --------------------------------------- */
void p4_main(uint32_t memory_bytes) {
  p4_clock_init();
  say("\nQOS on ESP32-P4: memory "); p4_dec(memory_bytes >> 20); say(" MiB, heap "); p4_dec((uint32_t)(_heap_end - _heap_start) >> 10); say(" KiB\n");
  if (memory_bytes != (uint32_t)(uintptr_t)_memory_bytes) {
    say("P4 STOP: this kernel was linked for "); p4_dec((uint32_t)(uintptr_t)_memory_bytes >> 20); say(" MiB of PSRAM\n");
    return;
  }
  seed();
  static const net_host_t host = {send, now_ms, take, give, dice};
  net_init(&host);
  join();
  fpr_rt_init();
  fpr_hart_main(0);
  hal_poweroff(0);
}

void hal_putc(char c) {
  if (c == '\n') p4_putc('\r');
  p4_putc(c);
}
/* The program ended: give the last answers two seconds to leave, then stop. */
void hal_poweroff(int code) {
  say("P4 STOP: the program ended with "); p4_dec((uint32_t)code); say("\n");
  uint64_t end = p4_now_us() + 2000000;
  while (p4_now_us() < end) osnet_poll();
  for (;;) __asm__ volatile("wfi");
}
uint64_t hal_mtime(void) { return p4_now_us() * 10; } /* the runtime's 10 MHz timebase */
void hal_timer_arm(uw hart, uint64_t delta) { (void)hart; (void)delta; }
void hal_timer_park(uw hart) { (void)hart; }
void hal_ipi_send(uw hart) { (void)hart; }
void hal_ipi_clear(uw hart) { (void)hart; }
void hal_wfi_enable(void) {}
void hal_wfi(void) { osnet_poll(); }
/* no device raises an interrupt here */
void hal_irq_open(uw source) { (void)source; }
sw hal_irq_claim(void) { return 0; }
void hal_irq_ack(uw source) { (void)source; }
