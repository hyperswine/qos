# Tang Nano 20K Spectre-MPU

This profile defaults to the 72 MHz single-hart Spectre-MPU. Use
`sh boards/tangnano20k/spectre-mpu/build.sh qos` in HDL and its
`build/spectre-mpu/qos/scene.fs` with the UART loader from this build.
To use the 54 MHz fallback export `SPECTRE_MHZ=54` before both builds.
The separate world-space and SD ROM fabrics are fixed at 54 MHz, so
build QOS with the same override for those. Do not mix a loader, kernel
and FPGA image built for different clock rates.

Build from the QOS root with the locked compiler in FPRISC_ROOT,
the HDL checkout in
HDL_ROOT and a fresh absolute directory in OUT. The build also uses the
host's fpr for the HDL register generator and the GNU RISC-V bare-metal
tools on PATH. It creates files only.

```sh
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT"
```

The generated mpu.h comes from firmware/registers.fpr in HDL. The System
link script reserves the last MiB of SDRAM for the GPU. The device table
assigns QLink to the board UART. UART control bit 2 must remain set so
binary data containing Ctrl-C reaches the receiver.

* rom.bin is the read-only SD boot ROM. It checks the MPU1 header at LBA
  2048, loads up to 2 MiB starting at LBA 2049 into SDRAM, verifies CRC32
  and jumps to 0x80000000.
* system/fs.bin is the RV32 System kernel. Its normal boot updates QLog.
  The driver allows writes only to LBAs 6656 through 7167 on the surveyed
  development card. No installer is included. Do not use this profile on
  a different card without checking the entire layout.
* ram.bin is a fast-RAM development loader for the HDL UART ROM. It receives
  a kernel into SDRAM at 750000 baud and checks the CRC before entry.
* probe.bin runs under the UART ROM independently of System. It tests
  timer and UART interrupts in parallel with SDRAM traffic, WFI, software
  IRQ and exception return. Its twelve hexadecimal fields are elapsed
  cycles, loop iterations, timer IRQs, maximum timer lateness, claims,
  completions, bytes received, software IRQs, trap sequence, idle cycles,
  overrun bit and error flags.

See [qualification results](../../docs/2026-12-21-SPECTRE-MPU-QUALIFICATION.md).
The [Terra II handoff trial](../../docs/2026-12-22-SPECTRE-MPU-HANDOFF.md),
the [automatic paging trial](../../docs/2026-12-22-SPECTRE-MPU-PAGING.md),
the [HUD trial](../../docs/2026-12-22-SPECTRE-MPU-HUD-TRIAL.md)
and [windowed desktop trial](../../docs/2026-12-22-SPECTRE-MPU-WINDOWS.md)
cover the shared GUI Shell and concurrent Clock and Files processes.
See [retained rendering and measurements](../../docs/2026-12-22-SPECTRE-MPU-RESPONSIVENESS.md)
for the normal retained profile, test fixture, performance and limits.
[Desktop speed](../../docs/2026-12-22-SPECTRE-MPU-SPEED.md) covers cache
timings and the numbered card slots. The [slot 2 refresh](../../docs/2026-12-24-SPECTRE-MPU-SD-DESKTOP.md)
gives the matching runtime, boot commands and desktop replay. Its
`SPECTRE_MHZ=54` setting reproduces the original baseline. Omit it for
the new default. The slot and checksum are unchanged. Divide the input
cycle counter by 72,000 for milliseconds at 72 MHz, or 54,000 at 54 MHz.

Two 72 MHz runs on the Tang Nano 20K passed the nine desktop scripts
and four repeated navigation loops each. The median End/Home latency
fell from 282 ms at 54 MHz to 213 and 216 ms. Clock opened in 4.64 s
and Files in 5.95 s. All 148 presentation reports had zero scan misses.
The normal retained build also ran on the panel. The observer confirmed
that Clock and Files were both readable. At 81 MHz the desktop failed
to start.

On 2026-12-25, after three timing cuts in the HDL processor, `SPECTRE_MHZ=81`
builds were run on three 81 MHz placements. One passed the nine scripts
twice with zero scan misses in 192 reports and a median repaint latency of
191 ms. One booted to the desktop. One refused the first app image every
time. 81 MHz is accepted by the build but 72 MHz stays the default. See
HDL's `docs/2026-12-25-SPECTRE-MPU-CLOCK-CEILING.md`.

### GUI Shell verification map

| Milestone | Entry or check |
| --- | --- |
| M1 RV32 footprint | spectre/handoff Main, QAR2 IMAGE and LOAD, allocator peak |
| M2 Scene2D | hud.fpr, hud.h, tests/mpuhud.c reference pixels |
| M3 Desktop | Shared HUD, wallpaper, shortcut and recent tiles |
| M4 Windows | tests/mpuwindow_probe.h geometry and stacking checks |
| M5 Clock and Files | WindowWire, independent models and event routing |
| M6 SD loading and paging | paged profile, real eviction under pressure, QEMU failure tests |
| M7 Terra II | handoff profile, exclusive image overlay, saved layout and model restore |
| M8 Compositing | retained profile, tile comparison and cursor, measured input latency |

The native entry runs the shared FP-RISC HUD with a board-specific
session and loader. Portable host GL and general plugin attachment
are not available on this target. The refresh rate is independent
of UI responsiveness. Interactive latency remains in seconds.

Build qhost and select the MPU UART explicitly. The legacy Spectre-84
baud calculation does not match this board.

```sh
cc -O2 -Ihal/link tools/qhost/qhost.c hal/link/qlink.c -lm -o "$OUT/qhost"
"$OUT/qhost" attach "$PORT" --spectre-mpu --wait 50
```

### Switch HDMI from the host

With the matching FPGA image and GUI Shell kernel running, close any
interactive qhost session first. On the machine connected to the board,
use the same serial port as above.

```sh
"$OUT/qhost" hdmi "$PORT" off
"$OUT/qhost" hdmi "$PORT" status
"$OUT/qhost" hdmi "$PORT" on
```

The shortcut selects Spectre-MPU automatically. It prints `hdmi on` or
`hdmi off` on success. Repeating a setting is safe. In a desktop script
use e.g. `"$OUT/qhost" script "$PORT" --spectre-mpu hdmi off delay 3000 hdmi on`.

The shell processes the request while polling input. It replies with
the FPGA's applied state after vertical blanking. A long-running app
that stops polling can delay a reply. An older FPGA reports unsupported
with this kernel. An older kernel can time out. Check `status` after
a lost reply. The command checks the transmitter, so panel standby and
the time to reacquire video depend on the display.

HDMI starts on at FPGA reset. Switching off stops the external video
signal while the desktop, rendering, page flips and QLink keep running.
The setting survives a host disconnect. It is never saved to SD.

## Headless application test

For an independently replaceable process package, build the optional
counter kernel instead of System. It uses a volatile QLog in the unused
scanout MiB. Its sector backend has no access to the physical SD card.
Use the same SDK and source revisions for the kernel and process.

```sh
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$TEST_OUT" counter
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol "$TEST_OUT/test.img" 1 "$APP_DIR/build/riscv32-qos/tangnano20k/counter.qa"
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$TEST_OUT/ram.bin" "$TEST_OUT/system/fs.bin" --volume "$TEST_OUT/test.img" --sram "$HDL_ROOT/build/spectre-mpu/qos/scene.fs" --until nativecounter
```

The host sends the kernel and test volume separately from the FPGA
configuration. The fast-RAM loader checks a CRC over their concatenation.
The volume survives killing an app and starting another one within that
session. Loss of board power discards it. Use a new test output directory
and a fresh volume for the recovery fixture.

### Repeated launches and replacement

The optional `soak` and `upgrade` profiles use a 2 MiB test volume at
0x80600000 and disable video. Build each profile in a new directory. The
larger volume holds the append history or the staged version plus its
installed copy. Run with the same SRAM configuration as the counter.
Set APP to the path of the installed SDK build of counter.qa.

```sh
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$SOAK" soak
printf 1 > "$SOAK/one"
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol --record counter/value "$SOAK/one" "$SOAK/test.img" 2 "$APP"
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$SOAK/ram.bin" "$SOAK/system/fs.bin" --sram "$SRAM" --volume "$SOAK/test.img" --until 'countersoak: 110 replies HOLDS'
```

The nonzero seed skips the first-save hold. The supervisor checks every
reply, revokes grants and waits for image reclamation on each exit.
Record all 110 readings. Compare the 100 consecutive exits after ten warm-up launches. A correct final value
alone is insufficient for qualification. The memory meter counts bytes
reserved by the buddy allocator, including caches. Stack watermarks are
per guarded actor stack and exclude the 64 KiB boot stack.

To build the update, copy tests/sdk-counter to a new app directory.
Change only version 1.0.0 to 1.0.1 in qos.toml and the returned
`counter: recovered` prefix to `counter-v2: recovered` in main.fpr.
Build it with the same SDK and flags and set NEXT to the resulting archive.

```sh
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$UPGRADE" upgrade
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol --record staging/update.qa "$NEXT" "$UPGRADE/test.img" 2 "$APP"
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$UPGRADE/ram.bin" "$UPGRADE/system/fs.bin" --sram "$SRAM" --volume "$UPGRADE/test.img" --until 'counterupgrade: HOLDS'
```

The replacement supervisor runs version 1.0.0 until its save is visible,
kills that PID, installs the staged archive under the original name and
loads it again by name, without rebuilding or rebooting the kernel.

### Graphics test

The `graphics` profile owns both fixed 1 MiB HDMI pages. It has no mounted
disk. The SD probe only reads the boot slot header. Supply the synthesis
palette to the independent CPU reference and use qhost to send evdev Enter
on the input channel after the first frame.

```sh
cc -std=c11 -Wall -Wextra -Werror tests/mpusurface.c -o "$OUT/reference"
"$OUT/reference" < "$PALETTE"
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$GFX" graphics
cc -std=c11 -Wall -Wextra -Werror -I"$GFX" tests/mpudescriptor.c -o "$OUT/check-descriptor"
"$OUT/check-descriptor"
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$GFX/ram.bin" "$GFX/system/fs.bin" --sram "$SRAM"
"$OUT/qhost" script "$PORT" --spectre-mpu --wait 15 expect 'waiting for Enter' 10 delay 450 key 28 expect 'waiting for F1' 10 key 59 expect 'mpugraphics: HOLDS' 10 delay 500
```

### Standalone graphical application

Build both qosp and qosp-gl with tools/build-host.sol and add
`--surface-host gl` to the SDK staging command in the qualification
document. Use a fresh APP directory containing main.fpr and display.fpr
from tests/sdk-counter, with display.toml copied to qos.toml. The app asks
for its own Files and graphics session URLs only. On Portable the GL
host accepts Enter or the standard FPR_EVDEV keyboard replay.

```sh
(cd "$APP" && "$SDK/bin/qos" build && "$SDK/bin/qos" build --target riscv32-qos --board tangnano20k)
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$UI" display
printf 1 > "$UI/one"
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol --record counter/value "$UI/one" "$UI/test.img" 1 "$APP/build/riscv32-qos/tangnano20k/counter.qa"
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$UI/ram.bin" "$UI/system/fs.bin" --sram "$SRAM" --display --volume "$UI/test.img" --until 'display counter value=1'
"$OUT/qhost" script "$PORT" --spectre-mpu --wait 15 delay 700 key 28 expect 'display app HOLDS' 20 delay 200
```

Use the display profile and uploader flag together. This places the
1 MiB test volume below both scanout pages at 80500000. The boot stack
ends at the volume base. The ordinary counter test uses 80700000 for
its archive and must leave scanout disabled.

### Single-foreground Native desktop

Point FPRISC_ROOT to the compiler that fprisc.lock.json names before
staging the SDK and building the kernel. Rebuild every Native package with
the matching installed SDK. An image built for another plane ABI is refused
when it starts.

Build the native project under external/qos-guishell/native and the
standalone qos-clock and qos-files projects with the installed command
in each project root. Both desktop manifests retain their existing
entry points. Main uses a separate single-foreground profile.

```sh
qos build --target riscv32-qos --board tangnano20k
```

For the windowed desktop add `--window hosted`, or `--window paged` when the
project has the save codec beside its entry (tests/mpupages).

Point MAIN, CLOCK and FILES to the three archives under
build/riscv32-qos/tangnano20k. From QOS, build into a fresh OUT.

```sh
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" desktop
printf '/Notes\n/Readme\n' > "$OUT/list"
printf 'Native note saved' > "$OUT/note"
printf 'QOS on the Tang Nano' > "$OUT/intro"
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol --record files/index "$OUT/list" --record files/Notes "$OUT/note" --record files/Readme "$OUT/intro" "$OUT/desktop.img" 2 "$CLOCK" "$FILES" "$MAIN"
cc -O2 -Ihal/link -o "$OUT/qhost" tools/qhost/qhost.c hal/link/qlink.c -lm
cc -I"$OUT" -o "$OUT/check-volume" tests/mpuvolume.c && "$OUT/check-volume"
```

This test loads only SRAM and SDRAM. The 2 MiB desktop volume uses the
M protocol. Use the matching RAM stage and HDL uploader together.
The desktop reserves a 640 KiB input buffer, accepts individually
framed QLog packages and supports one foreground session.

```sh
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" "$OUT/system/fs.bin" --sram "$SRAM" --display --volume "$OUT/desktop.img" --until 'Main ready'
"$OUT/qhost" script "$PORT" --spectre-mpu --wait 60 delay 600 key 28 expect 'foreground clock ready' 95 key 57 expect 'foreground clock Key 57' 15 click 200 180 expect 'foreground clock Up 200 180' 20 key 1 expect 'exit clock closed clock' 20 expect 'Main ready' 95 click 410 200 expect 'foreground files ready' 95 key 108 expect 'foreground files Key 108' 20 click 140 102 expect 'foreground files Up 140 102' 25 key 1 expect 'exit files closed files' 20 expect 'Main ready' 95
```

## Terra II

Build Main in external/qos-guishell/native with that installed SDK.
Build Classic and bake the models as described in Terra II classic/README.md.
Set MAIN and TERRA to the corresponding RV32 .qa archives, MODELS to
the bank directory, and GAME to a fresh absolute output path.

```sh
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$GAME" game
cc -O2 -Ihal/link tools/qhost/qhost.c hal/link/qlink.c -lm -o "$GAME/qhost"
python3 "$HDL_ROOT/tools/spectre-mpu/game.py" "$MAIN" "$TERRA" "$GAME/game.vol" --models "$MODELS"
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$GAME/ram.bin" "$GAME/system/fs.bin" --sram "$SRAM" --display --volume "$GAME/game.vol" --until 'Main ready'
"$GAME/qhost" script "$PORT" --spectre-mpu --wait 60 delay 600 key 28 expect 'ready=True' 155
```

The G transfer sends a 320 KiB QLog, a 416 KiB Main slot, then a
3328 KiB game slot. Each slot starts with a little-endian length.
Its QAR2 starts at offset 4092. The kernel checks the same archive
and relocation digests on every launch. It places the game at
0x802c1000 and restores the relocation table, header and last 32 KiB
of initialized bytes on exit. The SDK enforces that initialized
writable data fits this snapshot. Use only trusted SDK-built images.
The region is executable without PMP protection. Only one foreground
application may be active. QLog lives at 0x807b0000 in unused scanout
space. The session survives process replacement, but loses saves on
FPGA reconfiguration. This development profile never writes the SD.

For a headless parity test use the parity build mode with the installed
RV32 tests/riscv32 match archive. The W volume is exactly 2 MiB. Write
the little-endian archive byte count, 24 zero bytes, then the archive
and pad the rest with zeros. Use ram.py with --volume and --until
'parity done', omitting --display. Capture complete lines for each
step and result.

To exercise the actual binner and archive restoration off board, use
the generated mpu.h from the same build. Pass only individual model
files to the mesh test.

```sh
cc -std=c11 -I"$GAME" tests/mpumesh.c -o "$GAME/mesh"
"$GAME/mesh" "$MODELS"/emp_* "$MODELS"/rep_* "$MODELS"/truck "$MODELS"/tank_hull "$MODELS"/infantry "$MODELS"/fuel_barrel
cc -std=c11 tests/mpuslot.c -o "$GAME/slot"
"$GAME/slot"
```

### Accelerated Classic trial

Use the HDL `build.sh qos` UART image as SRAM in the game instructions
above. The game kernel checks the QGS1 signature before touching the new
registers. A legacy image retains CPU setup. This is a single-foreground,
trusted development profile. The app continues to send Surface values
to Graphics.qa and has no device addresses in its drawing protocol.

* The CPU validates, scales, culls and shades the indexed models.
  Graphics.qa keeps one exact packed stream at 0x80796000 and a mirror
  of the group headers at 0x8079c000. It rewrites changed records and
  invalidates both pages at old and new tile bounds. Icons always dirty
  their footprint because their texels can change independently.
* QGS1 performs group filtering and face setup for each dirty tile.
  Two descriptor banks alternate at 0x807a0000 and 0x807a8000. The CPU
  selects the next tile during setup. Rasterization and copy use opposite
  colour banks. Both engines drain at the mid-frame actor checkpoint.
  Only a completed flip clears the destination page's dirty bits.
  A rejected frame can be retried at a cheaper level of detail.
* The GPU report uses system clock cycles modulo 2^30 per launch. prepMax is
  the longest elapsed interval from queue start through record preparation,
  including validation and any scheduling. flipMax covers request through
  acknowledgement. skipped counts back-page tile reuses. busy and fetchWait
  come from raster, setup and setupWait from geometry. parallel and
  copyOverlap count overlap with raster scan. These intervals overlap and
  should not be summed. The application reports Poll and Render round trips
  separately in milliseconds. Render includes service work and presentation.

To compare every emitted word with the CPU reference, start in QOS with
absolute paths to HDL_ROOT and GAME. MODELS can be omitted by running
vectors without arguments for the built-in clipping and ordering fixture.

```sh
cc -std=c11 -I"$GAME" tests/mpuqgs.c -o "$GAME/vectors"
cd "$GAME"
gpu="$HDL_ROOT/boards/tangnano20k/spectre-mpu/gpu"
tb="$HDL_ROOT/tests/spectre-mpu"
iverilog -g2012 -s qos_stream_tb -o qgs-sim "$tb/mult18x18.v" "$tb/qos_stream_tb.v" "$gpu/scene_mul.v" "$gpu/qos_stream.v"
./vectors >qgs.txt && vvp qgs-sim
./vectors "$MODELS"/emp_* "$MODELS"/rep_* >qgs.txt && vvp qgs-sim
```
