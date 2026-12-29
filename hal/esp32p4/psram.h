/* psram.h -- the ESP32-P4's in-package 32 MiB PSRAM, from bare metal.
 *
 * Intent: a QOS kernel needs megabytes; the P4's own RAM is 768 KiB. This
 * switches on the memory's supply and clock, sets the chip's mode
 * registers, maps it at PSRAM_BASE and turns on the cache in front of it.
 *
 * Owns: regulator channel 2, the memory PLL, the PSRAM controllers (MSPI 2
 * and 3), the PSRAM MMU table and the second-level cache, whose own storage
 * is the top 256 KiB of internal RAM (0x4ff80000 to 0x4ffc0000 on chip
 * revisions below 3): nothing else may live there once psram_start has run.
 */
#ifndef QOS_P4_PSRAM_H
#define QOS_P4_PSRAM_H
#include <stdint.h>
#define PSRAM_BASE 0x48000000u
/* Bring the memory up and map all of it: its size in bytes, or 0 after
 * printing what failed. */
uint32_t psram_start(void);
/* Call after writing instructions into the memory and before running them. */
void psram_code_written(void);
#endif
