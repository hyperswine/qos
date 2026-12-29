/* Rev 1.x Function EV. Register sequence from ESP-IDF v5.5.2
 * bootloader_random_esp32p4.c and adc_ll.h. ADC1 belongs to the seed
 * collector during startup, before Wi-Fi or application code runs. */
#include "p4.h"
#include "../os/csprng.h"
enum { ADC=0x500de000, CLK=0x500e6000, PMU_RF=0x5011515c,
       RTC_ADC=0x50127000, RANDOM_WORD=0x501101a4 };
static int sar(unsigned reg,unsigned mask,unsigned bits) {
  uint8_t v;
  return p4_ana_read(0x69,BIT(7),reg,&v) &&
         p4_ana_write(0x69,BIT(7),reg,(v & ~mask)|bits) &&
         p4_ana_read(0x69,BIT(7),reg,&v) && (v & mask)==bits;
}
static int enable(void) {
  REG(CLK+0xc8)|=BIT(10);
  REG(CLK+0xc8)&=~BIT(10);
  REG(CLK+0x1c)|=BIT(5);
  REG(CLK+0x9c)&=~(3u<<30);
  REG(CLK+0xa0)=(REG(CLK+0xa0)&~0x1ffffffu)|1;
  REG(ADC)|=BIT(5);
  REG(PMU_RF)&=~BIT(26);
  p4_delay_us(1);
  REG(PMU_RF)|=BIT(27);
  REG(PMU_RF)|=BIT(26);
  if (!sar(9,31,16) || !sar(1,15,2166>>8) || !sar(0,255,2166&255)) return 0;
  REG(ADC+0x18)=43u*0x41041u; /* channel 10, attenuation 3 */
  REG(RTC_ADC+0x10)|=BIT(31);
  REG(RTC_ADC+12)|=BIT(18)|BIT(31);
  REG(ADC)=(REG(ADC)&~(0xfffu<<6))|(3u<<26)|(15u<<6);
  REG(ADC+0x5c)=BIT(31);
  REG(ADC+4)=(REG(ADC+4)&~(4095u<<12))|(100u<<12)|BIT(11)|BIT(24);
  p4_delay_us(1000);
  return (REG(ADC+0x54)&BIT(31))!=0;
}
int p4_seed(void) {
  volatile uint32_t words[16];
  int ok=enable();
  if (ok) for (unsigned i=0;i<16;i++) {
    REG(ADC+0x5c)=BIT(31);
    p4_delay_us(60);
    words[i]=REG(RANDOM_WORD);
    if (!(REG(ADC+0x54)&BIT(31)) || (i && words[i]==words[i-1])) ok=0;
  }
  REG(ADC+4)&=~BIT(24);
  if (!sar(9,31,0)) ok=0;
  REG(ADC)&=~(3u<<26);
  REG(RTC_ADC+0x10)&=~BIT(31);
  if (ok) csprng_seed((const uint8_t *)words,sizeof words);
  for (unsigned i=0;i<16;i++) words[i]=0;
  return ok;
}
