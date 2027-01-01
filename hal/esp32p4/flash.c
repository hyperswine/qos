#include "p4.h"
#include "psram.h"
#include "store.h"
#include "unpack.h"
#include <stdint.h>

/* The existing ROM and second-stage bootloader set up SPI flash and caches.
   The Builtin program takes over the boot watchdog when it enters SRAM. */
void p4_flash_init(void) {
    enum { RTC_WDT = 0x50116000, PROTECT = RTC_WDT + 0x18 };
    REG(PROTECT) = 0x50d83aa1;
    REG(RTC_WDT) &= ~(1u << 31);
    REG(PROTECT) = 0;
}

struct app_descriptor {
    uint32_t magic, secure_version, reserved[2];
    char version[32], project[32], time[16], date[16], framework[32];
    uint8_t elf_sha256[32];
    uint16_t min_efuse_revision, max_efuse_revision;
    uint32_t reserved_tail[19];
};
_Static_assert(sizeof(struct app_descriptor) == 256, "ESP image descriptor layout");
__attribute__((section(".appdesc"), used))
static const struct app_descriptor descriptor = {
    .magic = 0xabcd5432u,
    .version = "1",
    .project = "qos-server",
    .framework = "fp-risc-builtin",
    .max_efuse_revision = UINT16_MAX,
};

extern int p4_rom_flash_read(uint32_t, uint32_t *, int);
extern int p4_rom_flash_write(uint32_t, const uint32_t *, int);
extern int p4_rom_flash_unlock(void);
extern int p4_rom_flash_erase(uint32_t);
extern uint32_t p4_rom_cache_suspend(void);
extern void p4_rom_cache_resume(uint32_t);
extern int flash_io(unsigned, uint32_t, void *, uint32_t);
extern const uint8_t payload[], payload_end[];

/* Both stack and code must remain accessible with external memory paused.
 * Only the ROM sees this partition. Never discard dirty PSRAM cache lines. */
int flash_worker(unsigned op, uint32_t at, void *buf, uint32_t n) {
    uint32_t bounce[64];
    uint8_t *p = buf, *tmp = (uint8_t *)bounce;
    if (at >= P4_CAPACITY || n > P4_CAPACITY - at || ((at | n) & 3)) return -1;
    if (op == P4_ERASE) {
        if (n != P4_SECTOR || at % P4_SECTOR) return -1;
    } else if (op > P4_WRITE || !p || !n || n > sizeof bounce) return -1;
    if (op == P4_WRITE) for (unsigned i=0; i<n; i++) tmp[i]=p[i];
    at += 0xf00000;
    uint32_t token = p4_rom_cache_suspend();
    int rc = op == P4_READ ? p4_rom_flash_read(at, bounce, n) : p4_rom_flash_unlock();
    if (!rc && op == P4_WRITE) rc = p4_rom_flash_write(at, bounce, n);
    if (!rc && op == P4_ERASE) rc = p4_rom_flash_erase(at/P4_SECTOR);
    p4_rom_cache_resume(token);
    if (!rc && op == P4_READ) for (unsigned i=0; i<n; i++) p[i]=tmp[i];
    return rc;
}

/* Never expose the writable service on an unrecognised partition map. */
extern const uint32_t expected[];
static int layout_ok(void) {
    uint32_t words[64];
    for (unsigned i=0; i<4096; i+=sizeof words) {
        uint32_t token = p4_rom_cache_suspend();
        int rc = p4_rom_flash_read(0x8000+i,words,sizeof words);
        p4_rom_cache_resume(token);
        if (rc) return 0;
        for (unsigned j=0; j<64; j++)
            if (words[j]!=expected[i/4+j]) return 0;
    }
    return 1;
}

void p4_main(void) {
    p4_flash_init();
    p4_clock_init();
    p4_puts("QOS flash boot\n");
    if (!layout_ok()) { p4_puts("QOS partition mismatch\n"); return; }
    p4_cpu_fast();
    /* The kernel is stored packed (tools/p4-layout.c) and expanded into the
     * PSRAM it runs from. IMAGE_BYTES and IMAGE_CRC are the kernel's own. */
    uint32_t bytes = psram_start(), n = IMAGE_BYTES;
    volatile uint8_t *dest = (void *)PSRAM_BASE;
    if (!n || n > bytes || unpack(dest, bytes, payload, payload_end - payload) != n) {
        p4_puts("QOS flash image does not expand\n");
        return;
    }
    psram_code_written();
    uint32_t crc = ~0u;
    for (unsigned i=0; i<n; i++) {
        crc ^= dest[i];
        for (unsigned j=0; j<8; j++) crc = (crc>>1) ^ ((0u-(crc&1)) & 0xedb88320u);
    }
    if (~crc != IMAGE_CRC) { p4_puts("QOS flash CRC failure\n"); return; }
    ((void (*)(uint32_t,p4_io))PSRAM_BASE)(bytes,flash_io);
}
