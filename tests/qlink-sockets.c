/* Exercise OS socket calls and actual wire frames with an always-ready link. */
#include "../hal/link/qlink_sock.h"
#include "../hal/os/osnet.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

qport_t qlink_board_port;
static unsigned writes[256], closes[256];
uint64_t hal_mtime(void) { return 0; }
void *buddy_alloc(unsigned long n) { return malloc(n); }
void *buddy_realloc(void *p, unsigned long n) { return realloc(p, n); }
void buddy_free(void *p) { free(p); }
void qport_poll(qport_t *p) { (void)p; }
int qport_session(const qport_t *p) { return p->session; }
uint32_t qport_clock(qport_t *p, char *buf, uint32_t n) { return 0; }
int qport_send(qport_t *p, uint8_t ch, const uint8_t *msg, uint32_t n) {
  assert(ch == QLINK_CH_SOCKETS);
  if (msg[0] == QSOCK_DATA) writes[msg[1]] += n - 4;
  if (msg[0] == QSOCK_CLOSE) closes[msg[1]]++;
  return 0;
}

static void receive(uint8_t op, uint8_t id, uint8_t lo, uint8_t hi) {
  uint8_t frame[] = {op, id, 2, 0, lo, hi};
  qlink_board_port.other(NULL, QLINK_CH_SOCKETS, frame, sizeof frame);
}
static int connect_to_server(uint8_t wire) {
  receive(QSOCK_OPEN, wire, 80, 0);
  int fd = osnet_accept(80, NULL, 0);
  assert(fd > 0);
  return fd;
}

int main(void) {
  qport_t *p = &qlink_board_port;
  p->session = p->link.cfg.window = 1;
  qsock_init(p);
  const char *why;
  assert(osnet_listen(80, &why) == 0);
  int old = connect_to_server(1);
  receive(QSOCK_DATA, 1, 'A', 'B');
  p->session++;
  int slow = connect_to_server(1);
  int fast = connect_to_server(2);
  uint8_t data[QSOCK_WINDOW] = {0};
  assert(old != slow && osnet_read(old, data, 2) == 2 && !memcmp(data, "AB", 2));
  assert(osnet_read(old, data, 2) < 0 && osnet_write(old, data, 1) < 0);
  osnet_close(old);
  assert(closes[1] == 0);
  assert(osnet_write(slow, data, sizeof data) == sizeof data);
  assert(!osnet_writable(slow) && osnet_write(slow, data, 1) == 0);
  assert(osnet_write(fast, data, 12) == 12 && writes[2] == 12);
  receive(QSOCK_DRAIN, 1, 3, 0);
  assert(osnet_writable(slow) && osnet_write(slow, data, 8) == 3);
  assert(writes[1] == QSOCK_WINDOW + 3 && !osnet_writable(slow));
  receive(QSOCK_ABORT, 1, 0, 0);
  assert(osnet_write(slow, data, 1) < 0);
  osnet_close(slow);
  osnet_close(fast);
  receive(QSOCK_DRAIN, 2, 12, 0); /* already closed locally */
  assert(closes[1] == 1 && closes[2] == 1 && qsock_faults() == 0);
  puts("qlink sockets: PASS");
}
