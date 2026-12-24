# Spectre-MPU desktop on SD slot 2

The Tang Nano 20K passed nine desktop scripts and a separate Terra II preview
at 54 MHz and 1024 × 600. The panel observer confirmed that Clock and Files
were both readable after restoring Files from the taskbar. All 58 desktop
presentation reports and the additional one during game launch recorded
zero scan misses. See the [UART excerpts](spectre-mpu/slot2-uart.txt) for
slot checks, title bars, timing counters and the preview result.

## Runtime and card

The [previous slot](2026-12-22-SPECTRE-MPU-SPEED.md) uses actor ABI 8.
Keep it with a compatible kernel. Slot 2 pairs four rebuilt RV32 packages
with a kernel using the same FP-RISC runtime as `3b9ebdbb` (0.24.0).
The ABIs are native 500003023, actor 9, memory 6 and message 3.
[Package sizes and SHA-256 hashes](spectre-mpu/slot2-apps.csv) identify
the installed versions.

| Package | Source | Build detail |
| --- | --- | --- |
| Main | qos-guishell `725271c` | Spectre handoff shell |
| Clock | qos-clock `267f388` | Paged window with `tests/mpupages/clockpage.fpr` |
| Files | qos-files `eb46414` | Paged window with `tests/mpupages/filespage.fpr` |
| Terra II | terra-ii `3325cad` | Classic with ten model banks |

Classic takes 2,589,344 bytes including placement overhead. The newer gameplay
build exceeded its 2,752,512-byte region by 27,744 bytes. The preview below
uses Classic.

On the surveyed development card, the installer verified the original
volumes and erased destination, wrote 5,184 sectors at LBAs
121002504–121007687 and committed the marker last. A separate read-only
load verified CRC32 `b2b8629e`, all four package entries and the app index.
Slot 0 and 1 markers were unchanged. The kernel still selects a slot and
checksum at build time.

## Replay on the installed card

Use the QOS root, the matching FP-RISC checkout in `FPRISC_ROOT` and HDL
`427e09a` in `HDL_ROOT`. Set `FABRIC` to the cached QOS profile's
`build/spectre-mpu/qos/scene.fs` in HDL, `SERIAL` to the board identifier
and `PORT` to its UART path. Use a fresh absolute output path in `OUT`
for each kernel. See the [board prerequisites](../bsp/spectre-mpu/README.md).
Loading uses volatile FPGA memory. These commands assume slot 2 is already
installed. Running apps can write to the card's journal.

```sh
export HANDOFF_SLOT=2 DESKTOP_CRC32=b2b8629e QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=54
mode=retained-test
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT" "$mode"
cc -O2 -Ihal/link -o "$OUT/qhost" tools/qhost/qhost.c hal/link/qlink.c -lm
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" "$OUT/ram.bin" \
  "$OUT/system/fs.bin" --sram "$FABRIC" --until 'Spectre windows ready'
"$FPRISC_ROOT/fpr" sol tools/replay-spectre-mpu.sol "$OUT/qhost" "$PORT" "$mode"
```

1. Start `retained-test` from a fresh boot. Four scripts launch Clock and
   Files, jump between rows 1 and 24 of the synthetic directory, raise,
   move and widen Clock, then drag Files out and back.
2. Optionally run the following command immediately afterwards. Main
   checkpoints both windows, then Classic opens and renders nine groups
   on F9. The board trial reloaded the FPGA without sending a game save.

   ```sh
   "$FPRISC_ROOT/fpr" sol tools/replay-spectre-mpu.sol "$OUT/qhost" "$PORT" terra-preview
   ```

3. Repeat the first command block with a new `OUT` and `mode=handoff-test`.
   Five scripts use Notes and Readme on SD, record two stopwatch laps,
   preview Readme, change focus and geometry, and minimize and restore
   Files. The last drag leaves Clock at (164, 93) and Files at (398, 146).
   The final masks are `live=127 geometry=63`.

The [Sol replay](../tools/replay-spectre-mpu.sol) groups the original
hardware inputs. Its ten qhost invocations were compared offline with
the board run. Only window test kernels print the `headers` trace, which
lists candidate title bars as x,y,width in paint order. For ordinary use
build `retained` and skip the replay. All three kernel builds matched the
recorded binaries byte for byte. The two test kernels ran on the board.

## Timing and memory limits

These retained-test times run from input consumption to the first flip
showing the change. They exclude input queuing and any later drag updates.
Divide the scene input counter by 54,000 for milliseconds. Both runs used
the same cached FPGA design. The kernel, runtime and apps changed together.

| Event | Slot 1 | Slot 2 |
| --- | ---: | ---: |
| First Clock launch | 6.56 s | 6.17 s |
| First Files launch | 8.32 s | 7.91 s |
| Median of four End/Home events | 747 ms | 289 ms |
| Move Clock | 770 ms | 190 ms |
| Resize Clock | 743 ms | 250 ms |
| Move Files outward | 703 ms | 409 ms |

Peak allocation on the board was 1,839,104 of 2,150,400 bytes in
`retained-test` and 1,859,584 of 2,093,056 in `handoff-test`.

**Returning from Terra II was tested only in the emulator.** On a disposable
snapshot, restoring both windows failed with Main capped at 896 KiB and
again at 1 MiB. Raising its dynamic allocation limit to 1,280 KiB allowed
the save, return and directory restore to finish. The image regions are
unchanged. Peak use in that run reached 2,117,632 bytes, above the board's
`handoff-test` arena. A complete game return still needs a hardware check.
