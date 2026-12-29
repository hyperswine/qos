/* wifi_test.c -- a RAM-loaded check of the bare-metal Wi-Fi station:
 * join the network whose name and passphrase the build compiled in
 * (wifi_secret.h, generated from the owner's wifi.env and never printed),
 * report the result, then list the Ethernet frames that arrive for a while.
 */
#include "hosted.h"
#include "p4.h"
#include "wifi.h"
#include "wifi_secret.h"

static uint32_t frames, bytes;
static void frame(const uint8_t *p, uint32_t n) { (void)p; frames++; bytes += n; }

void p4_main(void) {
  static const uint8_t ssid[] = WIFI_SSID_BYTES, pass[] = WIFI_PASSWORD_BYTES;
  p4_clock_init();
  p4_puts("\nP4 WIFI test\n");
  uint64_t t0 = p4_now_us();
  int r = wifi_start(ssid, sizeof ssid, pass, sizeof pass);
  if (r) { p4_puts("P4 WIFI start failed, step "); p4_dec((uint32_t)-r); p4_puts("\nP4 WIFI FAIL\n"); return; }
  p4_puts("P4 WIFI configured in ms "); p4_dec((uint32_t)((p4_now_us() - t0) / 1000)); p4_puts(", mac ");
  for (int i = 0; i < 6; i++) { p4_hex8(wifi_mac()[i]); if (i < 5) p4_putc(':'); }
  p4_puts("\n");
  uint64_t end = p4_now_us() + 20000000;
  while (wifi_state() == WIFI_JOINING && p4_now_us() < end) if (wifi_poll(frame) < 0) { p4_puts("P4 WIFI link failed\nP4 WIFI FAIL\n"); return; }
  if (wifi_state() != WIFI_UP) {
    p4_puts(wifi_state() == WIFI_JOINING ? "P4 WIFI join timed out" : "P4 WIFI join refused, reason ");
    if (wifi_state() != WIFI_JOINING) p4_dec(wifi_reason());
    p4_puts("\nP4 WIFI FAIL\n");
    return;
  }
  p4_puts("P4 WIFI joined in ms "); p4_dec((uint32_t)((p4_now_us() - t0) / 1000)); p4_puts("\n");
  end = p4_now_us() + 5000000;
  while (p4_now_us() < end) if (wifi_poll(frame) < 0) { p4_puts("P4 WIFI link failed\nP4 WIFI FAIL\n"); return; }
  p4_puts("P4 WIFI frames in 5 s: "); p4_dec(frames); p4_puts(", bytes "); p4_dec(bytes);
  p4_puts(", resyncs "); p4_dec(hosted_stats.resyncs); p4_puts("\nP4 WIFI PASS\n");
}
