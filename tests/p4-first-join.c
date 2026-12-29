/* Hardware fixture: link the P4 kernel with -Wl,--wrap=wifi_start and this
 * object's path in SERVER_CFLAGS. The real C6 starts on the first retry. */
#include "../hal/esp32p4/wifi.h"

int __real_wifi_start(const uint8_t *, uint32_t, const uint8_t *, uint32_t);
int __wrap_wifi_start(const uint8_t *ssid, uint32_t n, const uint8_t *pass, uint32_t m) {
  static int attempted;
  if (!attempted) { attempted = 1; return -1; }
  return __real_wifi_start(ssid, n, pass, m);
}
