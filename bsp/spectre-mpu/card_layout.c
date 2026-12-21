/* Standalone, read-only check for desktop storage planning. Only emit
 * geometry and a blank check. No file contents, format or write commands. */
#include "card_size.h"
#include "desktop_card.h"
static void field(unsigned n) {
  put(' ');
  hex(n);
}

static void geometry(void) {
  uint32_t sector[128], boot[128];
  unsigned last=last_sector();
  say("last LBA"); field(last); put(10);
  if (!last || !read_block(0,sector) || (sector[127]>>16)!=0xaa55) {
    say("missing CSD or MBR\n");
    return;
  }
  for (unsigned i=0;i<4;i++) {
    const uint8_t *p=(const uint8_t *)sector+446+i*16;
    unsigned type=p[4], start=card_le32(p+8), blocks=card_le32(p+12);
    say("partition type start sectors"); field(type); field(start); field(blocks); put(10);
    if ((type!=6 && type!=14) || !start || start>last || !blocks ||
        blocks-1>last-start || !read_block(start,boot) || (boot[127]>>16)!=0xaa55)
      continue;
    const uint8_t *b=(const uint8_t *)boot;
    say("BPB bytes cluster reserved copies root sectors fat");
    field(card_le16(b+11)); field(b[13]); field(card_le16(b+14)); field(b[16]);
    field(card_le16(b+17)); field(card_le16(b+19) ? card_le16(b+19) : card_le32(b+32));
    field(card_le16(b+22)); put(10);
  }
  if (!desktop_layout((const uint8_t *)sector,last)) {
    say("layout mismatch\n");
    return;
  }
  uint32_t fill=0;
  for (unsigned lba=DESKTOP_HEADER;lba<DESKTOP_END;lba++) {
    if (!read_block(lba,boot)) { say("sector read error\n"); return; }
    if (lba==DESKTOP_HEADER) fill=boot[0];
    for (unsigned i=0;i<128;i++)
      if ((fill!=0 && fill!=~0u) || boot[i]!=fill) {
        say("candidate occupied\n");
        return;
      }
    if ((lba&2047)==2047) { say("checked through"); field(lba); put(10); }
  }
  say(fill ? "uniform FF\n" : "uniform zero\n");
}

void rom_main(void) {
  UART_CTRL=4;
  int err=init_card();
  if (!err) geometry();
  else { say("card error"); field(err); put(10); }
  say("layout end\n");
  for (;;) {}
}
