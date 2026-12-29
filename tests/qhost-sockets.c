/* Drive qhost's actual parser and TCP writes with two local socket pairs. */
#define main qhost_main
#include "../tools/qhost/qhost.c"
#undef main
#include <assert.h>

int main(void) {
  int slow[2], fast[2];
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, slow) == 0);
  assert(socketpair(AF_UNIX, SOCK_STREAM, 0, fast) == 0);
  assert(fcntl(slow[0], F_SETFL, O_NONBLOCK) == 0);
  uint8_t data[QSOCK_WINDOW] = {0};
  while (write(slow[0], data, sizeof data) > 0) {}
  assert(errno == EAGAIN || errno == EWOULDBLOCK);
  sc[1].fd = slow[0];
  sc[2].fd = fast[0];
  uint8_t header[] = {QSOCK_DATA, 1, 0, QSOCK_WINDOW >> 8};
  sock_bytes(header, sizeof header);
  sock_bytes(data, sizeof data);
  flush_socket(&sc[1]);
  assert(sc[1].out_n == QSOCK_WINDOW && sc[1].drained == 0);
  uint8_t message[] = {QSOCK_DATA, 2, 1, 0, 'X'};
  sock_bytes(message, sizeof message);
  flush_socket(&sc[2]);
  assert(sc[2].out_n == 0 && sc[2].drained == 1);
  assert(read(fast[1], data, 1) == 1 && data[0] == 'X');
  /* Even an older sender exceeding the negotiated window stays bounded. */
  message[1] = 1;
  sock_bytes(message, sizeof message);
  assert(sc[1].aborted && sc[1].out_n == 0 && !sc[2].aborted);
  sock_free(&sc[1]);
  sock_free(&sc[2]);
  close(slow[1]);
  close(fast[1]);
  puts("qhost slow reader: PASS");
}
