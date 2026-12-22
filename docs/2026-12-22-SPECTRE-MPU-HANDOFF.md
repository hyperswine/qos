# From the windowed desktop to Terra II Classic

This is the next step after [window paging](2026-12-22-SPECTRE-MPU-PAGING.md).
The target remains one 54 MHz RV32 hart, 8 MiB SDRAM, the existing QGS1
GPU and two 1024 × 600 indexed scanout pages. The game is the silent
Classic profile with ten model banks. Its F9 preview is a synthetic
populated board inside the real game.

## Handoff contract

Main offers Terra II using the real HUD shortcut and recents paths.
It returns a tagged, bounded std/wire layout through the normal surface
session exit. The layout preserves back-to-front order, window IDs,
bounds and saved bounds, minimization, maximization, focus, recents,
wallpaper and chrome preferences. Hover, transient menus, pointer
capture and open gestures reset. No view, closure or native address
is serialized.

The supervisor waits for Main's own image to disappear. Each gateway
parks its live window model in the checkpoint log and verifies readback
before terminating the client. A failed checkpoint cancels the launch.
Only after the image count reaches zero can Terra occupy the combined
region. The game receives graphics and its own Files export. Its match
record maps to the writable journal, while models and other assets
come from the immutable volume. Main is launched again after the
foreground process exits. It recreates the views by asking each
gateway for the saved model under a fresh PID. The layout lives in
supervisor memory for this run only.

The windows and game share a statically reserved region. The first
4 KiB of each reservation hold process metadata. The loader verifies
the archive, copies its relocation table, moves the image into place
and clears BSS. The single-hart runtime checks disjoint image ranges.
The board chooses a partition by rounded archive size, then rejects
any resident image that overflows its reservation. These are fixed
sizes for these builds. New archives must be checked again.

| SDRAM interval, end exclusive | Use |
| --- | --- |
| 80000000–80360000 | Kernel, buddy heap and 64 KiB stack |
| 80360000–804a0000 | Main |
| 804a0000–80520000 | Clock |
| 80520000–80600000 | Files |
| 80360000–80600000 | Alternative exclusive owner, Terra |
| 80600000–80800000 | Scanout, descriptors and geometry scratch |

A parked process frees its dynamic allocations. The fixed window
does not return to buddy. The handoff profile uses a lower 384 KiB
pressure threshold because image placement no longer draws on buddy.
The separate paged profile retains its original 1.5 MiB policy.
Desktop presentations invalidate both cached game pages. Only game
frames use the QGS1 mesh stream.

## Offline and emulator checks

Use the matching SDK and patched FP-RISC runtime from the earlier
[window trial](2026-12-22-SPECTRE-MPU-WINDOWS.md). Build Main from
external/qos-guishell/spectre/handoff with the sibling windows and
shared HUD modules available. Keep the two paged clients and their
schemas. Supply absolute paths for the four packages, ten baked
model banks and an empty scratch directory. Run from QOS.

```sh
printf '/Notes\n/Readme\n' > "$OUT/entries"
printf 'Window test note' > "$OUT/notes"
printf 'Readme alive' > "$OUT/readme"
set --
for i in 0 1 2 3 4 5 6 7 8 9; do
  set -- "$@" --record "terra/units$i" "$MODELS/units$i"
done
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol "$@" \
  --record files/index "$OUT/entries" --record files/Notes "$OUT/notes" \
  --record files/Readme "$OUT/readme" "$OUT/handoff.img" 8 \
  "$MAIN" "$CLOCK" "$FILES" "$TERRA"
cc -std=c11 -O2 tools/pack-handoff.c $(pkg-config --cflags --libs liblz4) -o "$OUT/pack-handoff"
"$OUT/pack-handoff" "$OUT/handoff.img" "$OUT/handoff.pack"
cc -std=c11 -Wall -Wextra -Werror -O2 tests/mpupack.c -o "$OUT/mpupack"
"$OUT/mpupack" "$OUT/handoff.pack" "$OUT/handoff.img"
cc -std=c11 -Wall -Wextra -Werror -O2 tests/mpuinstall.c -o "$OUT/mpuinstall"
"$OUT/mpuinstall"
```

The packer requires liblz4. It creates a read-only 1,536-page view
with the QLog data limit at page 1,280. Each 4 KiB block is independent.
The first twelve sectors index stored lengths and sector offsets.
Empty tail entries read as zeroes. The host tests compare the expanded
volume with the source, reject malformed blocks and exercise a memory-only
card with wrong geometry, nonblank sectors, failed readback and retries.

For a matching emulator kernel and palette, use the existing 54 MHz HDL
build from the HUD trial. The board build also emits the linker script
and register header. These build commands have no device I/O.

```sh
export DESKTOP_CRC32=687d4922 QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=54
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT/board" handoff-test
awk '{print "0x"$1","}' "$HDL_ROOT/build/spectre-mpu/qos/palette.hex" > "$OUT/hud-palette.h"
slabs="-DFPR_BUDDY_MIN=4096 -DFPR_STACK_SZ=16376 -DFPR_SLAB_SZ=32760 -DFPR_SLAB_MIN=4088 -DFPR_MSG_SLAB_SZ=4088"
wrap="-Wl,--wrap=buddy_alloc,--wrap=buddy_alloc_try,--wrap=buddy_realloc"
region="-DFPR_IMAGE_WINDOW_START=0x80360000u -DFPR_IMAGE_WINDOW_END=0x80600000u"
profile="-DMPU_DESKTOP -DMPU_HUD -DMPU_WINDOWS -DMPU_PAGED -DMPU_GAME -DMPU_HANDOFF"
NATIVE_LINK_SCRIPT="$OUT/board/src/machine/tangnano20k/link.ld" \
SYSTEM="$PWD/bsp/spectre-mpu/handoff.fpr" BUILD="$OUT/virt" HARTS=1 QOS_BOARD=virt32 XLEN=32 \
FPR_HOME="$PWD" FPR_PATH="$FPRISC_ROOT" NATIVE_TEST_SRC="$PWD/tests/mpuhud.c" \
NATIVE_CFLAGS_EXTRA="$slabs $profile $region -DFPR_PROCESS_HANDLES -I$OUT/board -I$OUT $wrap" \
  "$FPRISC_ROOT/fpr" sol tools/build-native.sol "$OUT/handoff.elf" rv32
qemu-system-riscv32 -machine virt -smp 1 -m 8M -snapshot -nographic -bios none \
  -kernel "$OUT/handoff.elf" -drive "file=$OUT/handoff.img,if=none,format=raw,id=hd0" \
  -device virtio-blk-device,drive=hd0
```

[virt32 log](spectre-mpu/handoff-virt32.txt). The snapshot test shares
a single QLog for packages, saves and checkpoint data. It decodes game
commands in software and replays desktop descriptors. It checks both
restored apps, a moved and widened Clock above Files, both laps, the
Readme preview and a subsequent Backspace returning to the directory.
The final mask was 15 and the low detail preview reached 201 faces.
The peak was 1,654,784 bytes of 2,293,760 buddy bytes, in addition to
the image reservation and the display pages. These are software checks
without HDMI timing. A separate negative run flipped a byte inside the
Terra IMAGE in a scratch volume with a fresh record checksum. The
loader rejected the image digest before placement. Both models returned
and Backspace still worked. This deliberately fails the positive test's
game-render assertion.

## Installed card

The host staging transfer uses the G protocol. Its layout is 0x50000
bytes for the journal, 0x68000 for a shell, then 0x340000 for a game.
Only the last segment held the packed volume during provisioning.
The other segments were zero padding in RAM. The one-time installer
checked the card geometry, both previous markers and both previous
volume CRCs, then checked the remaining header and game sectors for FF.
It verified each sector and published the marker last. No installer
is linked into a normal kernel. CRCs guard against accidental errors
on this trusted development card.

| Contents | Inclusive LBA range |
| --- | --- |
| Slot C marker | 120979458 |
| Immutable compressed volume | 120987656–120992885 |
| Unused remainder of game extent | 120992886–120994311 |
| Existing checkpoint and match log | 120994312–120995847 |

The installed pack uses 5,230 sectors, CRC32 687d4922. It contains
the 1,033,469-byte Main build, 452,316-byte Clock, 549,994-byte Files,
2,677,198-byte Terra and the ten original model banks. The handoff
entry was subsequently separated from spectre/windows so the smaller
profile can still be built without the layout codec. The split Main
build is 1,042,177 bytes and was verified separately under virt32.
It does not replace the installed archive. The pin identifies the
installed bytes and is independent of any fresh offline fixture.

## Hardware replay

The following commands require the already provisioned development
card, the matching FPGA design and an idle debugger. Use the QLink
serial port and the matching FTDI serial. This loads SRAM, opens
the game, writes two window checkpoints and saves the current match.
It cannot install a card image. Use the trial profile for the output
markers. The regular handoff profile omits the window observer.

```sh
cc -O2 -Ihal/link -o "$OUT/qhost" tools/qhost/qhost.c hal/link/qlink.c -lm
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" \
  "$OUT/board/ram.bin" "$OUT/board/system/fs.bin" --sram "$FABRIC" \
  --until 'Spectre windows ready'
"$OUT/qhost" script "$PORT" --spectre-mpu --wait 60 delay 600 \
  click 46 115 expect 'live=1 geometry=3' 145 key 57 key 38 expect 'live=3 geometry=3' 145 \
  click 46 182 expect 'live=7 geometry=7' 145 key 108 key 57 expect 'live=15 geometry=7' 145 \
  drag 250 90 302 111 expect 'live=15 geometry=31' 145 \
  drag 731 472 775 504 expect 'live=31 geometry=63' 145 key 38 expect 'live=63 geometry=63' 145 \
  click 46 249 expect 'ready=True' 300 key 67 expect 'preview requested=0 actual=0 groups=9' 180 \
  key 16 expect 'exit terra saved' 180 expect 'live=191 geometry=63' 300 delay 600 \
  click 154 125 delay 600 key 14 expect 'live=255 geometry=63' 145 delay 6000
```

## Further checks

Rebuild the emulator kernel with `-DMPU_HANDOFF_REPEAT` in the profile
flags to run [two handoffs](spectre-mpu/handoff-repeat-virt32.txt)
without resetting QEMU. The second game loaded turn 1 from its previous
save. Files restored under PIDs 6 and 10, Clock under 7 and 11. The
two-trip peak was 1,667,072 bytes. A rebuilt spectre/windows Main
(911,196 bytes packaged) also passed the earlier paged profile under
QEMU, including automatic Files eviction and recovery.

## Board build identity

| Input | SHA-256 |
| --- | --- |
| QGS1 SRAM | 1752be25d0b51aa797126121f1ae6c24290e10ddef9c0f01bfd612e12b1ecc94 |
| Trial kernel | 2a2cd10d755957f064dd2a2d221254dccd8ab4b3fdcb0e036204537897c07090 |
| Installed pack | 34fcbfa1c4cb0ada8f08e67bebbacbce455ad0394056a443e3027d97559e6503 |
| Installed Main | 0691986022329a5650998799fc302bcc0f039ab88d62ba29424532b364af2e3a |
| Terra II Classic | 1cdf6fb54edf9aa586961006f2291958baf06ac2da0c4baa157fb6710cd2af6e |
| Unit banks 0 through 9 concatenated | d71afb2e957f02f98ff01053954e88dcaa57660eb63388aa8d16859360dc1b6a |

The board used the original models from the [GPU comparison](2026-12-22-SPECTRE-MPU-GPU-TRIAL.md).
The installed Main has the layout codec inline. The later split entry
and explicit supervisor pool reset between trips were exercised by
the two-trip emulator test. Check the board kernel hash when comparing
measurements. The pack decoder, desktop card guard, installer and
legacy game slot also passed host AddressSanitizer and UndefinedBehaviorSanitizer
checks.

## Physical result

[UART evidence](spectre-mpu/handoff-uart.txt). The QLink script exited
successfully on the 54 MHz Tang Nano 20K. The loader reported 2,146,304
buddy bytes. Main suspended with a 448-byte tagged layout. The gateways
parked PIDs 2 and 3 before loading the game. Terra II Classic started
a new match, accepted F9, submitted nine model groups and saved turn 1
on Q. QGS1 reported 201 faces, a peak of 26 commands per tile, 956
commands in the largest submission, three flips and 16 skipped tiles.
The preview includes an asset load. The 4,896 ms maximum input time
is unsuitable for interactive play.

Main restarted as PID 5. Files restored 285 bytes at revision 7 under
PID 6. Clock restored 210 bytes at revision 11 under PID 7. The first
restored flip passed the geometry, stacking order, two laps and Readme
checks (191/63). Refocusing Files and pressing Backspace returned to
the directory (255/63). The last two frame signatures matched virt32.
All 24 desktop presentation reports and game exit showed zero scan
misses. Peak buddy usage was 1,810,432 bytes, leaving 335,872 bytes.
Scan 16,950 to 27,876 spans about 184 seconds at 59.36 Hz, including
both loading phases and the time spent in the game. The active desktop
was still taking about nine seconds to update both windows. These are
scanout, UART and application-state observations. There was no separate
visual inspection of the panel.

### Shell size check

QAR2 IMAGE length and LOAD memsz are independent of the kernel's
allocator telemetry. The installed Main contains a 1,016,280-byte
linked image and needs 1,073,152 bytes before placement overhead and
dynamic memory. The split entry has a 1,024,920-byte linked image
and a 1,081,792-byte resident footprint. Both fit the 1.25 MiB
partition. Main's dynamic budget is 917,504 bytes. This profile
uses the shared shell HUD and application code with a board-specific
bootstrap. The original Portable GL host and dynamic plugins are
outside this profile.

See the [compositor and responsiveness measurements](2026-12-22-SPECTRE-MPU-RESPONSIVENESS.md)
for the subsequent performance trial.
