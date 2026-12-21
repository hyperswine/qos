#pragma once
#include "game_volume.h"
/* One foreground process owns this window between successful validation
 * and image_quiet. Store the QAR2 prefix, relocation table and original
 * mutable data separately. The next launch checks the restored image and
 * relocation hashes again. The normal shell still uses buddy placement. */
#define GAME_IMG ((unsigned char *)(GAME_BASE + 4096u))
#define GAME_SAVE 32768u
static struct {
  unsigned prefix, bytes, reloc;
  unsigned char *backup;
} slot;
static uint32_t slot_word(const unsigned char *p) {
  return (uint32_t)p[0] | (uint32_t)p[1]<<8 | (uint32_t)p[2]<<16 | (uint32_t)p[3]<<24;
}
static int slot_prepare(str_t *qa, uw off, uw bytes, uw roff, uw rel, uw mem) {
  if (slot.bytes || off < 4 || off > 2048 || bytes < GAME_SAVE ||
      roff != off + bytes || roff + rel != qa->len || (rel & 3) ||
      rel > 65536 || mem < bytes || mem > GAME_BYTES - 4096 - rel - GAME_SAVE ||
      qa->len > GAME_BYTES - 4092 - rel - GAME_SAVE) return 0;
  for (unsigned i=0; i<rel; i+=4)
    if (slot_word(qa->bytes+roff+i) > bytes - 4) return 0;
  slot.prefix = off;
  slot.bytes = bytes;
  slot.reloc = rel;
  slot.backup = (unsigned char *)(GAME_BASE + GAME_BYTES - rel - GAME_SAVE);
  __builtin_memcpy((void *)(GAME_BASE + 16),qa->bytes,off);
  __builtin_memcpy(slot.backup,qa->bytes+roff,rel);
  __builtin_memcpy(slot.backup+rel,qa->bytes+roff-GAME_SAVE,GAME_SAVE);
  return 1;
}
static void slot_restore(void) {
  for (unsigned i=slot.reloc; i; i-=4) {
    unsigned char *p = GAME_IMG + slot_word(slot.backup+i-4);
    uint32_t w = slot_word(p) - (uint32_t)(uintptr_t)GAME_IMG;
    for (int j=0;j<4;j++) p[j]=(unsigned char)(w>>(8*j));
  }
  __builtin_memcpy(GAME_IMG + slot.bytes - GAME_SAVE, slot.backup + slot.reloc, GAME_SAVE);
  unsigned char *qa = (unsigned char *)(GAME_BASE + 4092);
  __builtin_memmove(qa+slot.prefix,GAME_IMG,slot.bytes);
  __builtin_memcpy(qa,(const void *)(GAME_BASE + 16),slot.prefix);
  __builtin_memcpy(qa+slot.prefix+slot.bytes,slot.backup,slot.reloc);
  slot.bytes = 0;
}
