/* Intent: Freestanding QAR2 flat-image placement and relocation (`fpr_qaimg_place`,
 * `fpr_qaimg_relocate`) shared by qosp host, portable plugin loader, and native
 * kernel loader. Checks window bounds, copies IMAGE bytes, zeroes BSS tail, and
 * adds placement base to each u32 LE RELOC offset. LOAD text parsing lives in
 * `programs/mods/qaimg.fpr`. */

#include "fpr.h"

static fpr_elf_load_t qfail(const char *why);

fpr_elf_load_t fpr_qaimg_place(const fpr_qaimg_t *q, const unsigned char *img, uw img_len,
                               void *window, uw window_size) {
  if (img_len > q->memsz) return qfail("IMAGE larger than the memory it claims");
  uw wlo = (uw)window, whi = wlo + window_size;
  if (q->base < wlo || q->base + q->memsz > whi || q->base + q->memsz < q->base)
    return qfail("image outside the load window");

  unsigned char *dst = (unsigned char *)q->base;
  for (uw i = 0; i < img_len; i++) dst[i] = img[i];
  for (uw i = img_len; i < q->memsz; i++) dst[i] = 0;

  fpr_elf_load_t r;
  r.ok = 1;
  r.err = 0;
  r.entry = (void *)(q->base + q->entry);
  r.image_end = (void *)(q->base + q->memsz);
  r.exec_end = (void *)(q->base + q->execsz);
  r.rw_start = q->rwoff < q->memsz ? (void *)(q->base + q->rwoff) : (void *)~(uw)0;
  return r;
}

const char *fpr_qaimg_relocate(unsigned char *dst, uw img_len,
                               const unsigned char *rel, uw rel_len) {
  if (rel_len % 4) return "RELOC is not a whole number of entries";
  uw delta = (uw)dst;
  for (uw i = 0; i < rel_len; i += 4) {
    uw off = (uw)rel[i] | (uw)rel[i + 1] << 8 | (uw)rel[i + 2] << 16 | (uw)rel[i + 3] << 24;
    if (off + sizeof(uw) > img_len || off + sizeof(uw) < off) return "a RELOC entry outside the image";
    uw w = 0;
    for (int k = (int)sizeof(uw) - 1; k >= 0; k--) w = w << 8 | dst[off + (uw)k];
    w += delta;
    for (uw k = 0; k < sizeof(uw); k++) { dst[off + k] = (unsigned char)w; w >>= 8; }
  }
  return 0;
}

/* ---- Helpers ---- */

static fpr_elf_load_t qfail(const char *why) {
  fpr_elf_load_t r = {0, 0, 0, why, 0, (void *)~(uw)0};
  return r;
}
