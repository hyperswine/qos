/* A slow frame may leave the link idle much longer than its ACK timeout. */
#include "qlink_port.h"
#include <stdio.h>
static uint32_t ms;
static int rx(void *ctx) { (void)ctx; return -1; }
static int ready(void *ctx) { (void)ctx; return 1; }
static void tx(void *ctx,uint8_t byte) { (void)ctx; (void)byte; }
static uint32_t clock_ms(void *ctx) { (void)ctx; return ms; }

int main(void) {
  static qport_t port;
  qport_serial uart={rx,ready,tx,0,clock_ms,0};
  qport_init(&port,&uart);
  port.session=1;
  ms=6000;
  const uint8_t text[]="HUD\n";
  qport_con_write(&port,text,sizeof text-1);
  qport_poll(&port);
  if (!qport_session(&port) || port.link.in_flight!=1) {
    puts("failed: idle before send counted as missing ACK");
    return 1;
  }
  ms+=QPORT_PEER_LOST_MS-10;
  qport_con_write(&port,text,sizeof text-1);
  if (port.link.in_flight!=2) return 2;
  ms+=11;
  qport_poll(&port);
  if (qport_session(&port)) return 3;
  puts("QLink idle and unacknowledged windows: HOLDS");
  return 0;
}
