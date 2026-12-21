# GUI Shell on Spectre-MPU

For the follow-up with live applications, see
[Native Clock and Files](2026-12-22-SPECTRE-MPU-WINDOWS.md).

## Scope

The HUD build targets one RV32 hart at 54 MHz and two indexed 1024 × 600
scanout pages in 8 MiB SDRAM. It uses the existing GPU and loads a volatile
2 MiB QLog image. Neither the uploader nor this volume driver writes SD.
The regular desktop and game builds retain their own loading limits.

The original Portable shell reached the RV32 linker with 13 missing
symbols across GL, input, plugin attachment, console, memory reporting
and compilation. The new entry in external/qos-guishell/spectre reuses
the real HUD state machine, layout, input adapter and Scene2D layer list.
The original perspective path wraps the same layers in Art.aligned.
The Spectre path retains their integer desktop coordinates.

Main reads the installed index through its Files grant. A frame uses
Graphics.qa and a board-local distance of -1. The service decodes up to
1,200 entities, copies scalar fields into at most 1,536 drawing items,
and intersects at most 15 nested clips. Each 128 × 60 tile can submit
255 commands. Overflow fails the frame before presentation. The regular
192-item Surface protocol is still available.

A 640 KiB archive slot was too small. The HUD build reserves 896 KiB.
Main retains the 768 KiB process budget. With the default Graphics loop,
borrowed frame slabs exhausted that budget during the second launch.
The HUD service now takes an actor boundary after each request, keeping
session state while releasing received messages. This has a cost on polls.

## Measured sizes

| Measurement | Bytes |
| --- | ---: |
| Main archive | 881,092 |
| Main resident before placement and dynamic allocation | 922,944 |
| Board kernel binary, unpacked | 1,036,700 |
| Board kernel BSS including scratch and draw queue | 1,028,128 |
| virt32 allocator arena under the board linker script | 2,818,048 |
| virt32 allocator high water across the interaction | 2,117,632 |

The allocator figures include services, caches and the relocated process.
They exclude static storage, scanout, the disk volume and the boot stack.
The virt32 kernel has different drivers and a different static footprint.

## Reproduction

Use an SDK staged with QOS_PROCESS_HANDLES=1 and the corresponding
development compiler. Build the shell from external/qos-guishell/spectre
using the installed qos command. Build Clock and Files with the same SDK.
Set MAIN, CLOCK and FILES to the absolute paths of their archives, OUT to
a new directory, and HDL_ROOT and FPRISC_ROOT to their source trees.
Start the remaining commands from the QOS checkout.

```sh
export QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=54
(cd external/qos-guishell/spectre && qos build --target riscv32-qos --board tangnano20k)
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" hud
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol "$OUT/live.img" 2 "$MAIN" "$CLOCK" "$FILES"
(cd "$HDL_ROOT" && sh boards/tangnano20k/spectre-mpu/build.sh qos)
fabric="$HDL_ROOT/build/spectre-mpu/qos"
awk '{print "0x"$1","}' "$fabric/palette.hex" > "$OUT/hud-palette.h"
slabs="-DFPR_BUDDY_MIN=4096 -DFPR_STACK_SZ=16376 -DFPR_SLAB_SZ=32760 -DFPR_SLAB_MIN=4088 -DFPR_MSG_SLAB_SZ=4088"
wrap="-Wl,--wrap=buddy_alloc,--wrap=buddy_alloc_try,--wrap=buddy_realloc"
NATIVE_LINK_SCRIPT="$OUT/src/machine/tangnano20k/link.ld" \
SYSTEM="$PWD/bsp/spectre-mpu/hud.fpr" BUILD="$OUT/virt" HARTS=1 QOS_BOARD=virt32 XLEN=32 \
FPR_HOME="$PWD" FPR_PATH="$FPRISC_ROOT" NATIVE_TEST_SRC="$PWD/tests/mpuhud.c" \
NATIVE_CFLAGS_EXTRA="$slabs -DMPU_DESKTOP -DMPU_HUD -DFPR_PROCESS_HANDLES -I$OUT $wrap" \
  "$FPRISC_ROOT/fpr" sol tools/build-native.sol "$OUT/hud.elf" rv32
qemu-system-riscv32 -machine virt -smp 1 -m 8M -snapshot -nographic -bios none \
  -kernel "$OUT/hud.elf" -drive "file=$OUT/live.img,if=none,format=raw,id=hd0" \
  -device virtio-blk-device,drive=hd0
```

Keep `-snapshot` on the QEMU invocation. Without it, virtio can migrate
the seeded v2 disk to durable v3 in place. The volatile board backend
correctly refuses to mount such a disk. Generate a fresh v2 image with
mkdisk for the board if the test was run without a snapshot.

The observer requires the Clock, Files and OPEN glyph sequences, both
headers in the correct order, a focus reversal, movement from (112,72)
to (164,93), width changing from 573 to 617, and five idle polls with
no redraws. Look for `hud: HOLDS`. It also checks a clipped glyph across four tiles, unmatched clips and
rejection of a 256-command tile. The test generated 11 frames, at most
132 commands in one tile, and 1,972 commands on the resized frame.
The software replay evaluates the descriptor planes and accumulates the
same 32-bit colour signature as wide_scanout.v. QEMU scan and miss fields
are stubs. They provide no hardware performance evidence.

## Physical result

The Sipeed Tang Nano 20K booted from volatile SRAM through the UART
loader. The transfer CRC was `6aefc06c`. The board reported a 2,715,648-byte
allocator arena, 1,011,712 bytes free just after placement and a measured
high water of 2,125,824 bytes. All ten completed hardware frames matched
the software replay in order. QEMU also sent one extra pointer move after
the resize. The panel was not independently observed during this run.

| State | Scan | Signature high | Signature low |
| --- | ---: | ---: | ---: |
| Initial desktop | 4472 | 36242 | 46551 |
| Clock shortcut hover | 5682 | 46939 | 18989 |
| Clock window | 5902 | 24114 | 62821 |
| Files shortcut hover | 6139 | 53884 | 33749 |
| Both windows | 6448 | 13512 | 4341 |
| Pointer on first header | 6773 | 53946 | 30578 |
| First window raised | 7081 | 21015 | 60541 |
| Moved | 7388 | 18655 | 29520 |
| Resize grip | 7714 | 18655 | 29520 |
| Resized | 8024 | 38819 | 36236 |

All ten reports had zero scan misses. The pixel clock of 48.6 MHz and
1312 × 624 timing give 59.36 scans per second. With both windows present,
consecutive reports were separated by 307 to 326 scans, about 5.17 to
5.49 seconds. This includes input delivery and logging. It measures
presentation intervals for this script, not isolated GPU throughput.
The mouse moving to the resize grip produced an identical frame. Future
work should measure time spent building and copying the scene, generating
tile descriptors and waiting for the GPU, and suppress redundant work.

The FPGA used 10,307 LUT4s, 39 BSRAMs and 13 MULT18X18s. The design ran
at 54 MHz. The SRAM file SHA256 was
`1752be25d0b51aa797126121f1ae6c24290e10ddef9c0f01bfd612e12b1ecc94`.
The kernel SHA256 was
`347186529da5c715674ffe1c580970036b0984c6816a9e919dc835e030f407cb`.
The Main archive SHA256 was
`5062b6433a28729a80513469ba046a9305f6c8999f39902dcd36a13bbdd2602b`.

## Physical reproduction

Confirm the Sipeed USB serial, the GW2A(R)-18(C) FPGA and an idle UART.
On macOS, set SERIAL to the numeric FTDI serial and PORT to its UART
device. This command replaces the current volatile FPGA configuration.
Run it only on an available board.

```sh
cc -O2 -Ihal/link -o "$OUT/qhost" tools/qhost/qhost.c hal/link/qlink.c -lm
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" "$OUT/system/fs.bin" \
  --sram "$fabric/scene.fs" --display --volume "$OUT/live.img" --until 'Spectre HUD ready'
"$OUT/qhost" script "$PORT" --spectre-mpu --wait 60 delay 600 \
  click 46 115 expect 'hi=24114 lo=62821' 90 \
  click 46 182 expect 'hi=13512 lo=4341' 90 \
  drag 250 90 302 111 expect 'hi=18655 lo=29520' 90 \
  drag 731 472 775 504 expect 'hi=38819 lo=36236' 90 delay 2500
```

## Limits

Clock and Files currently open shell windows with placeholder content.
App effects are discarded. The clock label is a placeholder. There is no
visible pointer yet. Text uses the bitmap atlas and proportional advances.
The font is opaque, non-ASCII glyphs use a fallback, the colour palette is
quantized and translucent fills are approximations. Mesh strokes use a
fixed-point band. Every changed frame still visits all 80 tiles. Automatic
paging, game handoff and performance qualification remain open.
