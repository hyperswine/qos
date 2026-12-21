/* The MPU writes raw diagnostics between complete QLink frames. Other
 * boards can use one delimiter as both the end and the next start. */
#include <assert.h>
#include <string.h>
#include "../hal/link/qlink.h"

static uint8_t encoded[64];
static const uint8_t payload[] = {0x7e,0x7d,0x03,0x00};
static size_t length;
static unsigned frames, raw;
static uint32_t now(void *ctx) { (void)ctx; return 0; }
static void write_bytes(void *ctx, const uint8_t *data, size_t len) {
  (void)ctx;
  assert(len <= sizeof encoded);
  memcpy(encoded,data,len);
  length=len;
}
static int received(void *ctx, uint8_t ch, const uint8_t *data, size_t len) {
  (void)ctx;
  assert(ch == QLINK_CH_CONSOLE && len == sizeof payload);
  assert(!memcmp(data,payload,len));
  ++frames;
  return 0;
}
static void outside(void *ctx, uint8_t byte) {
  (void)ctx;
  assert(byte == 'x');
  ++raw;
}
int main(void) {
  static qlink_t peer, host;
  qlink_config_t cfg={write_bytes,now,received,outside,NULL,1,32,300};
  qlink_init(&peer,&cfg);
  assert(!qlink_send_unreliable(&peer,QLINK_CH_CONSOLE,payload,sizeof payload));
  assert(length>2 && encoded[0]==0x7e && encoded[length-1]==0x7e);
  for (unsigned separate=0;separate<=1;separate++) {
    frames=raw=0;
    qlink_init(&host,&cfg);
    host.separate_flags=separate;
    qlink_reset(&host);
    for (size_t i=0;i<length;i++) qlink_input(&host,encoded+i,1);
    if (separate) qlink_input(&host,(const uint8_t *)"xx",2);
    qlink_input(&host,encoded+1-separate,length-1+separate);
    assert(frames==2 && raw==2*separate && host.stats.crc_errors==0);
  }
}
