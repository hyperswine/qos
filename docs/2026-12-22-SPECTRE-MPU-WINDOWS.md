# Native Clock and Files on the Tang Nano desktop

This trial follows the [HUD trial](2026-12-22-SPECTRE-MPU-HUD-TRIAL.md).
The target is a single 54 MHz RV32 hart, 8 MiB SDRAM and 1024 × 600
HDMI. Main, Clock and Files are three separately built Native process
images. They run concurrently under the existing actor scheduler. The
input script uses the QLink host on macOS.

## How it works

* `QOS_RV32_WINDOWED=1` selects the Native window adapter for a desktop
  project. The default RV32 build retains the foreground adapter. The
  tested app sources and manifests matched the local qos-clock and
  qos-files checkouts byte for byte.
* The supervisor loads each installed archive once. It checks the app
  identity, process mode and requested rights before placement. Clock
  has no service grants. Files has read access to its own export. Main
  can read its index and owns the only graphics session.
* A kernel-only staging allocation becomes the process image after
  validation. The loader preserves RELOC before moving IMAGE down over
  the archive header and clearing BSS. The block must hold the aligned
  image and its complete resident footprint. Window builds cap archives
  at 992 KiB and relocation tables at 32 KiB.
* Main receives the two root actor addresses. A shortcut creates a real
  HUD window. Launch, focus, input, resize and close are sent to the
  corresponding process. The window adapter uses the app's init, update
  and view and reuses the foreground adapter's job dispatch. The response
  is an AppWire frame. The shared HUD clips it inside the window body.
  Closing resets the model. The process remains loaded.
* This is a cooperative runtime. The namespace grants restrict services.
  The images share the machine's physical address space.
* The GPU still composites tiled, indexed sprites. Window builds allow
  2,560 decoded items and retain the bound of 255 commands per tile.

## Sizes and checks

| Image | Archive bytes | Linked resident bytes | Dynamic budget bytes |
| --- | ---: | ---: | ---: |
| Main | 922,764 | 963,904 | 786,432 |
| Clock | 357,652 | 407,744 | 196,608 |
| Files | 440,877 | 487,808 | 262,144 |

These are admission ceilings for each process. The shared arena can run
out before all ceilings are reached. A process image also needs alignment,
a header and a backing block rounded up by the buddy allocator.

The 8 MiB virt32 test placed all three images and ran the interaction.
It reported 3,338,240 peak allocator bytes out of 3,682,304. The observer
checks geometry, application glyph sequences, clipping across four tiles,
overflow rejection, and five idle polls with Files focused. The observer
replays the actual descriptors in software. Its scan counter is a stub.

The test-only observer accumulates two masks after successful presentation.
For live state, bits 0 through 6 respectively mean a paused stopwatch, a
running stopwatch with one lap, that lap alongside the Files directory,
a Readme preview in front of Clock, the same preview behind a resized
Clock, a second lap while the preview persists, and a return to the Files
directory with both laps intact. Geometry bits 0 through 5 cover desktop
labels, the first window, the second in front, focus reversal, drag and
resize. The expected final values are 127 and 63. The observer inspects
decoded items, including items occluded by other windows. A matching mask
does not verify every HDMI pixel.

## Reproduction

Use fresh output paths. Set FPRISC_ROOT and HDL_ROOT to compatible
checkouts, RVBIN to the directory containing riscv64-unknown-elf-gcc,
CLOCK_ROOT and FILES_ROOT to the two desktop projects and SDK to a new
development prefix. Use the installed command from that prefix. Run from
the QOS checkout. The FPGA build in the HUD instructions supplies the
palette and SRAM file.

```sh
export QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=54
"$FPRISC_ROOT/fpr" sol tools/stage-portable-sdk.sol --fprisc "$FPRISC_ROOT" \
  --rv32-bin "$RVBIN" --output "$SDK"
shell="$PWD/external/qos-guishell/spectre/windows"
for app in "$CLOCK_ROOT" "$FILES_ROOT" "$shell"; do
  (cd "$app" && QOS_RV32_WINDOWED=1 "$SDK/bin/qos" build --target riscv32-qos --board tangnano20k)
done
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" windows-test
printf '/Notes\n/Readme\n' > "$OUT/entries"
printf 'Window test note' > "$OUT/notes"
printf 'Readme alive' > "$OUT/readme"
qa=build/riscv32-qos/tangnano20k
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol --record files/index "$OUT/entries" \
  --record files/Notes "$OUT/notes" --record files/Readme "$OUT/readme" "$OUT/windows.img" 2 \
  "$shell/$qa/main.qa" "$CLOCK_ROOT/$qa/clock.qa" "$FILES_ROOT/$qa/files.qa"
fabric="$HDL_ROOT/build/spectre-mpu/qos"
awk '{ print "0x"$1"," }' "$fabric/palette.hex" > "$OUT/hud-palette.h"
slabs="-DFPR_BUDDY_MIN=4096 -DFPR_STACK_SZ=16376 -DFPR_SLAB_SZ=32760 -DFPR_SLAB_MIN=4088 -DFPR_MSG_SLAB_SZ=4088"
wrap="-Wl,--wrap=buddy_alloc,--wrap=buddy_alloc_try,--wrap=buddy_realloc"
NATIVE_LINK_SCRIPT="$OUT/src/machine/tangnano20k/link.ld" \
SYSTEM="$PWD/bsp/spectre-mpu/windows.fpr" BUILD="$OUT/virt" HARTS=1 QOS_BOARD=virt32 XLEN=32 \
FPR_HOME="$PWD" FPR_PATH="$FPRISC_ROOT" NATIVE_TEST_SRC="$PWD/tests/mpuhud.c" \
NATIVE_CFLAGS_EXTRA="$slabs -DMPU_DESKTOP -DMPU_HUD -DMPU_WINDOWS -DFPR_PROCESS_HANDLES -I$OUT $wrap" \
  "$FPRISC_ROOT/fpr" sol tools/build-native.sol "$OUT/windows.elf" rv32
qemu-system-riscv32 -machine virt -smp 1 -m 8M -snapshot -nographic -bios none \
  -kernel "$OUT/windows.elf" -drive "file=$OUT/windows.img,if=none,format=raw,id=hd0" \
  -device virtio-blk-device,drive=hd0
```

Expect `hud: HOLDS`. Keep the QEMU snapshot flag so the durable virtio
driver cannot migrate the buffered v2 disk used by the board.

## Board test

The first run reached Clock but the host lost its session after a slow
render. Reconnecting recovered the buffered Clock updates. A focused
test reproduced the issue. A newly sent frame could already exceed the
1,500 ms timeout because the timer included the idle interval before
transmission. QLink now measures from the first send into an empty window.
Further sends and retries cannot extend that deadline.

With that fix, the board completed the interaction across multiple host
connections without restarting Main or either app. The 50 reports peaked
at 3,350,528 out of 3,575,808 allocator bytes. Every report had zero scan
misses. The session still timed out once during Clock input. The window
renderer now polls QLink between tiles. The instrumented build also
allows up to one second for trace acknowledgements after a report.
The normal windows build omits this wait.

```sh
cc -std=c11 -Wall -Wextra -Werror -Ihal/link tests/qlink_idle.c \
  hal/link/qlink.c hal/link/qlink_port.c -o "$OUT/qlink-idle"
"$OUT/qlink-idle"
```

Only run the following on an available board with the verified Sipeed
debugger serial and UART. The loader replaces volatile SRAM and SDRAM.
The `windows-test` build additionally reports test masks. The `windows`
build omits the fixture observer.

```sh
cc -O2 -Ihal/link -o "$OUT/qhost" tools/qhost/qhost.c hal/link/qlink.c -lm
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" "$OUT/system/fs.bin" \
  --sram "$fabric/scene.fs" --display --volume "$OUT/windows.img" --until 'Spectre windows ready'
"$OUT/qhost" script "$PORT" --spectre-mpu --wait 60 delay 600 \
  click 46 115 expect 'live=1 geometry=3' 85 key 57 key 38 expect 'live=3 geometry=3' 85 \
  click 46 182 expect 'live=7 geometry=7' 85 key 108 key 57 expect 'live=15 geometry=7' 85 \
  drag 250 90 302 111 expect 'live=15 geometry=31' 85 drag 731 472 775 504 expect 'live=31 geometry=63' 85 \
  key 38 expect 'live=63 geometry=63' 85 click 154 125 delay 600 key 14 expect 'live=127 geometry=63' 85 delay 6000
```

### Uninterrupted hardware run

The [board trace](spectre-mpu/windows-uart.txt) covers a fresh SRAM load
and a single qhost session using the commands above. Transfer CRC32 was
`f2e7b192`. Main, Clock and Files were PIDs 1, 2 and 3. The script
started Clock, recorded a lap, selected and previewed Readme, raised
Clock, moved its header by (52,21), widened it by 44 pixels, recorded
another lap and returned to the Files listing. The final observation
was `live=127 geometry=63`. All 22 reports had zero scan misses.

The kernel binary was 1,040,956 bytes with 163,872 bytes of BSS. Peak
allocator use was 3,346,432 out of 3,575,808 bytes, leaving 224 KiB.
The allocator excludes the kernel, boot stack, volume and display pages.
This headroom is a total across free blocks, with no guarantee of one
contiguous allocation.

The two initial frames, two directory frames, two preview frames and
last two Files frames matched the virt32 replay signatures in order.
Clock values change with elapsed time, so signatures with the stopwatch
visible can differ. The observer checked those frames by their decoded
content and geometry. No independent panel inspection was made.

With both windows open, adjacent reports were 500 to 557 scans apart
at 59.36 scans per second, about 8.4 to 9.4 seconds. These intervals
include input, application logic, composition and test reporting. They
are an interaction baseline, not isolated GPU timings. The repeated
signature at scans 11146 and 11653 is an example of redundant rendering.

| Artifact | SHA-256 |
| --- | --- |
| windows-test System | `bc4a385abadbdc0ecb39eea2c915a2a4af376346831dbcf72c6237ec16afae51` |
| Volatile volume | `5b2defe20fe5345811acea980fb1431ef0c105db2b3b0c05db30f0ae1d9002d6` |
| SRAM configuration | `1752be25d0b51aa797126121f1ae6c24290e10ddef9c0f01bfd612e12b1ecc94` |

After the [read-only SD survey](2026-12-22-SPECTRE-MPU-DESKTOP-STORAGE.md)
the board booted the normal `windows` profile with the same volume.
Transfer CRC32 was `e1660461`. All three images loaded. The first
presentation matched the initial replay signature `8d92b5d7` with
zero misses. The full interaction above used `windows-test`.

## Remaining limits

The app list is fixed at boot. These tests use a volatile QLog and
synthetic Files records. The job adapter handles one clock or read-only
file operation per update. Focused windows receive periodic ticks.
There is no SD-backed eviction, Terra handoff or responsiveness
qualification yet. The shared Portable entry still depends on host APIs.
The Spectre entry reuses the HUD and SDK through a Native supervisor.
