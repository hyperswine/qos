#pragma once
#include "spi.h"
/* CSD v2. Return the last sector index so a 2 TiB device fits. */
static unsigned last_sector(void) {
  uint8_t csd[16];
  unsigned token=255, last=0;
  SPI_CTRL=CARD_RATE | 1u;
  if (!command(9,0,1))
    for (unsigned i=0;i<200000 && token==255;i++) token=spi(255);
  if (token==254) {
    for (unsigned i=0;i<16;i++) csd[i]=spi(255);
    spi(255);
    spi(255);
    if ((csd[0]>>6)==1)
      last=(((csd[7]&63u)<<16 | csd[8]<<8 | csd[9])<<10) | 1023u;
  }
  SPI_CTRL=CARD_RATE;
  spi(255);
  return last;
}
