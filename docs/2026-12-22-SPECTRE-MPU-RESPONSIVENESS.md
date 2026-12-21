# Retained desktop rendering and responsiveness

Later the same day the input latency here was cut about 14 times. See
[Making the Spectre-MPU desktop respond](2026-12-22-SPECTRE-MPU-SPEED.md).

The target is the [windowed desktop with game handoff](2026-12-22-SPECTRE-MPU-HANDOFF.md)
on the Tang Nano 20K. The trial keeps the core and SDRAM at 54 MHz and
uses the existing 1024 × 600 HDMI and QGS1 bitstream. A display scan
is independent of an application update. The panel can repeatedly
scan the same page while the shell is processing an event.

## What changed

* The compositor bins each visible primitive into intersected tiles in
  painter order. Two scenes occupy 184,160 bytes in the unused first
  scanout page tail. Each holds 2,560 items and 80 ordered lists of up
  to 255 indices. It compares exact decoded fields and order, avoiding
  false matches from hashes or changes to unrelated item indices.
* A change dirties the tile on both pages. Only a completed flip clears
  the target page's bits. Motion invalidates both the old and new
  crosshair bounds. A pointer-only presentation can reuse the last
  admitted scene, even when the HUD itself sees no hover change.
  Each tile needs four spare commands for the crosshair. A tile with
  more than 251 scene commands omits the pointer overlay there.
* The HUD and game invalidate each other's tile history. The game
  keeps its own QGS1 path. Only SD profiles can use these cache
  locations. The RAM development volume occupies the same space.
* The first hardware benchmark used a separate 51,200-byte decoding
  buffer. The follow-up decodes directly into the inactive scene.
  This removes the extra copy and storage. A failed admission cannot
  overwrite the previously admitted list. Full shell layout, actor
  messages and Scene2D decoding still run on a visual change.

## Correctness checks

Repeat the handoff document's emulator test with both
`-DMPU_HANDOFF_REPEAT` and `-DMPU_RETAINED`. The observer renders a
full reference and independently updates alternating back pages.
It compares all 614,400 pixel indices after every desktop presentation,
including game returns. The cursor check moves across four adjacent
tiles, both display corners and two more locations. It compares the
full page after each move, including the exposed pixels.

The [direct-decode emulator run](spectre-mpu/retained-virt32.txt)
passed. Across 23 desktop frames 1,201 tiles were painted and 639
of 1,840 skipped (34.7%). Both game launches, two returns, cursor
checks and the existing clipping and overflow tests passed. The
emulator reserves additional test storage and has no physical timing.

## Measurement method

Use the handoff instructions with the installed volume and the
`retained-test` mode. The test kernel supplies a synthetic 24-row
directory to the real Files client. F6 arms a single high watermark
for the next loss of focus. It exercises checkpoint writes, actual
process removal and a subsequent reload. The production `retained`
mode omits the synthetic listing, forced eviction and trial output.

The trial prints hardware counters after each completed flip. Divide
paint, input and raster cycles by 54,000 for milliseconds. Paint
begins after Scene2D decoding and includes binning, comparisons,
descriptor generation, rasterization, transfer and waiting for scan.
Raster is GPU busy time. Input begins when the input driver consumes
the event, excluding time in the UART or input queue. Fields are
unsigned differences, limited to one 32-bit wrap (about 79.5 seconds).
Use scan deltas for consecutive pointer frames. Test logging and the
QLink host can perturb the cadence.

Use the handoff build variables with the same FPGA and installed
pack. Build the current qhost to include absolute motion. This
benchmark loads the test kernel into SRAM and writes a checkpoint
to the existing journal. No application or directory installation
is required.

```sh
export DESKTOP_CRC32=687d4922 QOS_PROCESS_HANDLES=1 SPECTRE_MHZ=54
"$FPRISC_ROOT/fpr" sol tools/build-spectre-mpu.sol "$HDL_ROOT" "$OUT/rt" retained-test
cc -O2 -Ihal/link -o "$OUT/qhost" tools/qhost/qhost.c hal/link/qlink.c -lm
python3 "$HDL_ROOT/tools/spectre-mpu/ram.py" "$SERIAL" \
  "$OUT/rt/ram.bin" "$OUT/rt/system/fs.bin" --sram "$FABRIC" \
  --until 'Spectre windows ready'
"$OUT/qhost" script "$PORT" --spectre-mpu --wait 60 delay 4500 \
  move 860 330 move 870 330 move 880 330 move 890 330 move 900 330 move 910 330 delay 6000 \
  click 46 115 expect 'live=1 geometry=3' 155 click 46 182 expect 'rows first' 175 \
  key 107 expect 'rows last' 120 key 102 expect 'rows first' 120 \
  drag 250 90 302 111 expect 'geometry=31' 185 delay 16000 \
  click 154 125 delay 36000 key 64 delay 500 click 250 100 expect 'evicted files' 170 delay 24000 \
  click 154 125 expect 'restored files' 175 expect 'rows first' 145 delay 8000
```

## Physical results

The [instrumented UART run](spectre-mpu/retained-uart.txt) completed
on the physical board with QLink. The input figures below describe
the indicated event and its corresponding flip. The test sends a
single intermediate drag position and two scroll jumps. Reciprocals
are estimates of serial throughput, not sustained animation tests.

| Measurement | Initial target | Observed |
| --- | --- | --- |
| HDMI | 59.36 Hz | 59.36 Hz by scan counter |
| Pointer | 60 Hz | 11.87 updates/s over six consecutive moves |
| Drag | 30–60 FPS | 11.05 s to move the window, about 0.09 updates/s |
| Scroll | 30 FPS | End 11.22 s, Home 11.12 s, about 0.09 updates/s |
| Focus resident Files | Under 100 ms | 11.33 s |
| Focus paged Files | Under 1 s | 32.55 s |
| Idle redraws | None when unchanged | None during the six-second pointer pause |
| Scan underruns | Zero | Zero reported across 33 measured flips |

* Scan 11,702 to 22,812 took 187.15736 seconds measured by a host
  monotonic clock polling the UART log every 25 ms. See the [sample
  times](spectre-mpu/retained-times.txt). Transport adds uncertainty.
  This agrees with 48.6 MHz divided by 1,312 × 624. It does not
  measure light emitted by the display.
* Pointer flips at scans 6,168 through 6,193 span five intervals.
  The first updated all 80 tiles of the other page and took 96.84 ms.
  The next five took 19.97 to 35.23 ms from dequeue to completion,
  drawing one or two tiles each. The next move arrived 362 scans
  later. Idle hover dwell can still cause a visible control change,
  as at scans 15,171 and 20,180. Tick processing continues at idle.
* The drag moved the header from (112,72) to (164,93). Geometry
  mask 31 arrived on scan 13,769. The measured motion includes an
  intermediate pointer presentation. The hardware drew 47 tiles,
  spending 235.66 ms in paint and 11.59 ms in GPU raster work.
* Files reported the last and then the first row at scans 10,995
  and 11,702. Home drew eight tiles in 185.68 ms including 2.09 ms
  of raster work. The full input interval was 11,119 ms. Most of
  this latency occurs before the compositor starts binning.
* Resident focus reached scan 16,528. F6 then caused Files PID 3 to
  be evicted on focus loss. Its fixed image partition remains reserved.
  Free buddy bytes rose by 20,480. PID 4 restored 668 bytes at revision
  20. The restored page at scan 22,812 matched the resident signature
  (61730,37299). Both focus changes drew 42 tiles. Reloading added about
  21.2 seconds in this sample.
* The hardware trial painted 845 tiles of a possible 2,640 across
  20 scene and 13 cursor presentations. These are different workloads
  from the emulator replay. Peak buddy use was 1,683,456 of 2,138,112
  bytes. Two additional scene buffers were in the unused display tail.
  The benchmark kernel SHA-256 was
  `fc6bdbec858300ac4e4ef5d114aab6bbcaa1e2f47d4fc2e9e1ab0f04b521bcec`.
  The follow-up test build places decoded items directly in the
  inactive scene and checks the test watermark only on focus loss.
  Its BSS fell from 202,208 to 151,008 bytes. The timings above are
  for the original benchmark build.

## Interpretation

The scan clock and underrun measurements meet the display objectives.
The interaction targets are still far away. The GPU can rasterize many
of these small changes within a scan, while the rest of the system
takes seconds to produce their commands. The next useful measurements
are per-stage times for actor messaging, HUD layer construction, model
updates, scene decoding and image verification. The current counters
cannot assign the pre-binning time to an individual stage. Sending
changes to persistent window surfaces could avoid regenerating the
entire HUD and both apps for each movement. That path remains untested.

## Final normal boot

After the benchmark the [normal retained build](spectre-mpu/retained-normal-uart.txt)
booted with SHA-256
`b33a842fd0cf919a8e3f00eb0fe518043006d7ede325a9c17158644c045bc0b4`.
The loaded kernel was 1,138,176 bytes with 150,976 bytes of BSS.
It exposed 2,183,168 buddy bytes. Main presented the same initial
signature (57133,27744) as the reference. A pointer move and a click
at (46,182) loaded the real Files client under PID 2 and produced a
new frame with no scan misses. This short smoke check used the
installed card and normal directory. It did not repeat the entire
test sequence or independently verify the panel visually.
