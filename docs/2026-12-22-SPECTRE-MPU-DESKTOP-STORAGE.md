# Desktop storage on Spectre-MPU

## Read-only hardware survey

The 54 MHz Tang Nano ran a standalone RAM probe after the
[Clock and Files trial](2026-12-22-SPECTRE-MPU-WINDOWS.md). The existing
64-page QLog is 256 KiB. The three application archives alone total
1,721,293 bytes. The trial used a 2 MiB volatile volume.

The probe read the CSD, MBR and FAT boot geometry. The card reported
122,152,960 sectors of 512 bytes. The last partition ends 589 MiB
before the end of the card. The candidate begins 16 MiB beyond that
partition. The survey read every sector in the candidate and found
only FF bytes. It made no writes to SD or flash.

| Area | First LBA | Last LBA inclusive |
| --- | ---: | ---: |
| Existing boot slot with maximum payload | 2,048 | 6,144 |
| Existing QLog | 6,656 | 7,167 |
| MBR type 83 hex | 8,192 | 120,913,919 |
| MBR type 06 hex | 120,913,920 | 120,946,687 |
| Proposed ownership header | 120,979,456 | 120,979,463 |
| Proposed 8 MiB application and paging volume | 120,979,464 | 120,995,847 |

Matching capacity and a partition map do not establish ownership. Raw
unpartitioned space can be reused by another system. The read-only
survey grants no write access. Use a separately authorised range, repeat
the complete preflight immediately before initial provisioning and
reject an unrecognised or incomplete volume on later boots. Keep the
ownership header outside the block driver's logical sector range.

## Reproduction

Use the generated mpu.h, ram.bin and SRAM configuration from the desktop
trial. Run from QOS with an idle board. This replaces the running program
in volatile memory. Padding the small probe gives the host time to
restore its UART baud rate before receiving the CRC.

```sh
b=bsp/spectre-mpu
riscv64-unknown-elf-gcc -march=rv32im_zicsr_zifencei -mabi=ilp32 -Os \
  -ffreestanding -nostdlib -mno-relax -msmall-data-limit=0 -I"$OUT" \
  -T"$b/boot.ld" -Wl,--defsym=ORIGIN_ADDR=0x80000000,--defsym=LIMIT=12288 \
  "$b/entry.S" "$b/card_layout.c" -o "$OUT/layout.elf"
riscv64-unknown-elf-objcopy -O binary -j .text --pad-to=0x80020000 \
  "$OUT/layout.elf" "$OUT/layout.bin"
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" \
  "$OUT/layout.bin" --sram "$fabric/scene.fs" --until 'layout end'
cc -std=c11 -Wall -Wextra -Werror -O2 tests/mpucard.c -o "$OUT/mpucard"
"$OUT/mpucard"
```

The hardware survey reported last LBA `0747e7ff` and `uniform FF`.
The subsequent host test passed with `Desktop card guard HOLDS`.
It covers changed MBR fields and capacity, failed reads, single-bit
changes in the first and last sectors of both regions, every legal
logical sector, the first illegal sector and unsigned wraparound.
The stricter boot-flag validation was added after the survey. The
host test runs on a synthetic card. Neither check exercises writes,
process eviction or restoration.

## Installation and physical replay

The owner approved exactly LBAs 120979456 through 120995847 inclusive.
This trial wrote one ownership sector at 120979456 and one 2 MiB slot at
120979464 through 120983559. The installer cannot write the MBR, either
partition, the original boot slot, the existing QLog or any of the other
sectors in the reservation. It checks the transfer and the CRC32 of the
full source, checks capacity, validates the partition map and re-reads
all 16,392 sectors for FF before making any write. Each write has a
readback. The installer reads and compares each application sector
again before publishing the ownership marker last. A failed installation
requires inspection. Never repeat it automatically. The marker and
checksums detect accidents on this trusted development card. They do
not authenticate a card.

The [installation and desktop trace](spectre-mpu/windows-sd-uart.txt)
shows a verified installation (transfer CRC32 59613a10), then a new
volatile load of the kernel alone (aca9b6ad). The SD driver verified the
marker and all 2 MiB against CRC32 3c1f2969. The normal boot path has
no provisioning code. Its write operation always fails.

The 54 MHz physical board completed all 22 presentations with no scan
misses and reached live 127 and geometry 63 in one QLink session. The
same eight signatures matched the earlier QEMU replay. The allocator
grew from 3,575,808 to 5,017,600 bytes. Use peaked at 3,346,432 bytes,
leaving 1,671,168 bytes of total headroom. The test loaded Main, Clock
and Files from SD. It did not boot the FPGA or the kernel from SD.
This run used the original unpaged applications.

| Artifact | SHA-256 |
| --- | --- |
| Initial application slot | `5b2defe20fe5345811acea980fb1431ef0c105db2b3b0c05db30f0ae1d9002d6` |
| One-time installer | `c440c132b5befda324751df5b00bc231afa3be716063d76c5bc877f67762125d` |
| SD test kernel | `9bf1e9f0542ef27b294a05ba12e720887927e3cd61ce99ed18cfeedd29e3cf2c` |

To reproduce the read-only application test on the already installed
card, use the environment and qhost script from the window trial. Use a
new output directory. Omit both --display and --volume on the kernel
upload. Use windows-sd for normal operation without the test observer.

```sh
cc -std=c11 -Wall -Wextra -Werror -O2 tests/mpuinstall.c -o "$TMPDIR/mpuinstall"
"$TMPDIR/mpuinstall"
export DESKTOP_CRC32=3c1f2969 SPECTRE_MHZ=54 QOS_PROCESS_HANDLES=1
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" windows-sd-test
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" \
  "$OUT/system/fs.bin" --sram "$fabric/scene.fs" --until 'Spectre windows ready'
```

The host installer test simulates the exact address range with RAM. It
checks rejection of a changed capacity, an occupied last word, an
interrupted data write, a corrupt readback, a failed commit, a repeat
install and a damaged marker. It verifies every sector of the simulated
range, including the untouched space.

The [automatic paging trial](2026-12-22-SPECTRE-MPU-PAGING.md)
subsequently added a second application slot and a dedicated paging log
in the approved reservation. Slot A remains read-only.
