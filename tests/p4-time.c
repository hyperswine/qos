#include <assert.h>
#include <stdio.h>
#include "../hal/net/net.c"

static uint32_t ms;
static uint32_t ticks(void) { return ms; }
static int emit(const uint8_t *f, uint32_t n) { (void)f; (void)n; return 1; }
static void reply(unsigned peer, int nonce, int status, int bad) {
  uint8_t u[56]={0};
  wr16(u,123); wr16(u+2,nt.port); wr16(u+4,56);
  u[8]=status; u[9]=2;
  wr32(u+32,nonce); wr32(u+36,2);
  wr32(u+48,10); wr32(u+52,0x80000000);
  wr16(u+6,fold(sum(u,56,(ip>>16)+(ip&65535)+(peer>>16)+(peer&65535)+17+56)) ^ bad);
  time_input(peer,u,55);
  assert(!net_epoch_ms());
  time_input(peer,u,56);
}
int main(void) {
  net_host_t ops={emit,ticks,0,0,ticks};
  net_init(&ops);
  ip=0xc0a80002; gateway=0xc0a80001; mask=0xffffff00;
  net_time_server(123);
  ms=UINT32_MAX-100;
  time_tick();
  assert(nt.state==TIME_ARP && nt.hop==gateway);
  nt.nonce[0]=1; nt.nonce[1]=2; nt.port=53001;
  time_wait(TIME_REPLY,3000);
  reply(124,1,36,0); reply(123,0,36,0); reply(123,1,228,0); reply(123,1,36,1);
  assert(!net_epoch_ms());
  ms+=3000; reply(123,1,36,0); time_tick();
  assert(nt.state==TIME_SLEEP && !net_epoch_ms());
  ms=UINT32_MAX-100;
  time_wait(TIME_REPLY,3000);
  ms+=20;
  reply(123,1,36,0);
  assert(net_epoch_ms()==2085978506510ULL);
  ms+=120; net_link_down();
  assert(net_epoch_ms()==2085978506630ULL && nt.state==TIME_IDLE);
  puts("P4 time passed");
}
