/* A fragment at the receive budget boundary must survive to the next turn. */
#include <assert.h>
#include <stdio.h>
#include "../hal/esp32p4/wifi.c"

static int count, frames;
int hosted_receive(uint8_t *type, uint8_t *flags, const uint8_t **p, uint32_t *n) {
  static const uint8_t b[] = {42};
  ++count;
  if (count >= 10) return count == 10 ? 0 : -1;
  *type = count <= 7 ? HOSTED_STA : HOSTED_SERIAL;
  *flags = count == 8;
  *p = b;
  *n = 1;
  return 1;
}
static void frame(const uint8_t *p, uint32_t n) {
  assert(n == 1 && *p == 42);
  frames++;
}
int main(void) {
  assert(wifi_poll(frame) == 1 && frames == 7 && count == 8);
  assert(whole_n == 1 && whole[0] == 42);
  assert(wifi_poll(frame) == 0 && whole_n == 0 && count == 10);
  assert(wifi_poll(frame) == -1 && count == 11);
  puts("p4-poll: PASS");
}
