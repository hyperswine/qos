/* Exercise the fail-closed startup path with simulated ADC registers. */
#include <assert.h>
#include <stdio.h>
#include "../hal/esp32p4/p4.h"
#undef REG
static uint32_t *reg(uint32_t addr);
#define REG(a) (*reg(a))
#include "../hal/esp32p4/entropy.c"

static uint32_t done, word, regs[256];
static uint8_t analog[256];
static int stuck, busy, seeds;
static uint32_t *reg(uint32_t addr) {
  if (addr==ADC+0x54) return &done;
  if (addr==RANDOM_WORD) return &word;
  return &regs[(addr>>2)&255];
}
int p4_ana_read(uint8_t block,uint32_t mask,uint8_t r,uint8_t *v) {
  assert(block==0x69 && mask==BIT(7));
  *v=analog[r];
  return !busy;
}
int p4_ana_write(uint8_t block,uint32_t mask,uint8_t r,uint8_t v) {
  assert(block==0x69 && mask==BIT(7));
  analog[r]=v;
  return 1;
}
void p4_delay_us(uint32_t us) { if (us==60 && !stuck) word++; }
void csprng_seed(const uint8_t *p,uint32_t n) { assert(p && n==64); seeds++; }
int main(void) {
  assert(!p4_seed());
  done=BIT(31); busy=1;
  assert(!p4_seed());
  busy=0; stuck=1;
  assert(!p4_seed() && !seeds);
  stuck=0;
  assert(p4_seed() && seeds==1);
  assert(!(REG(ADC+4)&BIT(24)));
  puts("P4 ADC startup checks passed");
}
