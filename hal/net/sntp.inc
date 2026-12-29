#ifndef NET_SNTP_PORT
#define NET_SNTP_PORT 123
#endif
/* Single unicast SNTP peer, IPv4. The caller supplies a numeric address.
 * No DNS, broadcast time or unsolicited clock updates. A nonce binds a
 * reply to one exchange. This is unauthenticated network time. */
static struct {
  uint32_t peer, hop, sent, delay, nonce[2], stamp;
  uint64_t utc;
  uint16_t port;
  uint8_t state, mac[6];
} nt;
enum { TIME_IDLE, TIME_ARP, TIME_REPLY, TIME_SLEEP };
void net_time_server(uint32_t peer) {
  nt.peer = peer;
  nt.state = TIME_IDLE;
}
uint64_t net_epoch_ms(void) {
  uint32_t now = host.now_ms();
  if (nt.utc) nt.utc += (uint32_t)(now - nt.stamp);
  nt.stamp = now;
  return nt.utc;
}
static void time_wait(uint8_t state, uint32_t ms) {
  nt.sent = host.now_ms();
  nt.delay = ms;
  nt.state = state;
}
static void time_tick(void) {
  net_epoch_ms(); /* extend the wrapping 32-bit millisecond clock */
  if (!ip || !nt.peer || (nt.state && !since(nt.sent, nt.delay))) return;
  if (nt.state == TIME_REPLY) { time_wait(TIME_SLEEP, 60000); return; }
  nt.hop = ((ip ^ nt.peer) & mask) ? gateway : nt.peer;
  if (!nt.hop) return;
  uint8_t *a = out + ETH;
  static const uint8_t all[6] = {255,255,255,255,255,255};
  zero(a,28);
  wr16(a,1); wr16(a+2,0x800); a[4]=6; a[5]=4; wr16(a+6,1);
  copy(a+8,mac,6); wr32(a+14,ip); wr32(a+24,nt.hop);
  time_wait(TIME_ARP, 15000);
  eth_send(all,0x806,28);
}
static void time_arp(const uint8_t *f) {
  const uint8_t *a = f + ETH;
  if (nt.state != TIME_ARP || a[4]!=6 || a[5]!=4 || rd32(a+14)!=nt.hop) return;
  for (unsigned i=0;i<6;i++) if (a[8+i]!=f[6+i] || a[18+i]!=mac[i]) return;
  copy(nt.mac,a+8,6);
  uint8_t *u=out+ETH+IPH;
  zero(u,56);
  nt.port=49152u+(host.entropy() & 16383u);
  wr16(u,nt.port); wr16(u+2,NET_SNTP_PORT); wr16(u+4,56);
  u[8]=0x23;
  for (unsigned i=0;i<2;i++) wr32(u+48+i*4,nt.nonce[i]=host.entropy());
  uint16_t ck=fold(sum(u,56,(ip>>16)+(ip&65535)+(nt.peer>>16)+(nt.peer&65535)+17+56));
  wr16(u+6, ck ? ck : 65535);
  time_wait(TIME_REPLY, 3000);
  ip_send(nt.mac,ip,nt.peer,17,56);
}
static void time_input(uint32_t from,const uint8_t *u,uint32_t n) {
  if (nt.state!=TIME_REPLY || since(nt.sent,3000) || from!=nt.peer || n!=56 ||
      rd16(u)!=NET_SNTP_PORT || rd16(u+2)!=nt.port || rd16(u+4)!=n || !rd16(u+6) ||
      fold(sum(u,n,(ip>>16)+(ip&65535)+(from>>16)+(from&65535)+17+n))) return;
  const uint8_t *p=u+8;
  if ((p[0]>>6)==3 || ((p[0]&63)!=36 && (p[0]&63)!=28) || !p[1] || p[1]>15 ||
      rd32(p+24)!=nt.nonce[0] || rd32(p+28)!=nt.nonce[1] ||
      !(rd32(p+40)|rd32(p+44))) return;
  /* Unsigned subtraction unfolds the 2036 wrap into Unix era 1970..2106. */
  uint32_t sec=rd32(p+40)-2208988800u;
  if (sec<1704067200u) return;
  nt.stamp=host.now_ms();
  nt.utc=(uint64_t)sec*1000+(((uint64_t)rd32(p+44)*1000)>>32)+(uint32_t)(nt.stamp-nt.sent)/2;
  time_wait(TIME_SLEEP,3600000);
}
