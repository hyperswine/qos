#pragma once
/* G transfer order is QLog, shell, game. Both framebuffers keep their
 * visible 600 KiB. The descriptor directory is in the second page only. */
#define GAME_BASE 0x802c0000u
#define GAME_BYTES 0x340000u
#define SHELL_BASE 0x80698000u
#define SHELL_BYTES 0x68000u
#define SAVE_BASE 0x807b0000u
#define SAVE_BYTES 0x50000u
#define GAME_TRANSFER (SAVE_BYTES + SHELL_BYTES + GAME_BYTES)
static inline unsigned game_address(unsigned off) {
  if (off < SAVE_BYTES) return SAVE_BASE + off;
  off -= SAVE_BYTES;
  if (off < SHELL_BYTES) return SHELL_BASE + off;
  return GAME_BASE + off - SHELL_BYTES;
}
