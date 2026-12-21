# Spectre-MPU screen-space acceleration trial

## Workload and bounds

Two physical Tang Nano 20K runs at 54 MHz used the same UART boot ROM,
QOS game kernel, Main archive, Terra II Classic RV32 package and QLink
key sequence. Only the ten unit banks changed. The FPGA used volatile
SRAM. QLog, packages and the save were in SDRAM. Neither run provisioned
SD or flash. Scan counters and serial logs establish completed flips.
No new human panel observation or framebuffer capture was made.

The application still runs the Classic simulation and greedy planner,
with projected meshes and a compact HUD. The older Blackpine benchmark
orbits static world geometry using a separate hardware profile. Its
refresh-rate result does not apply to this interactive program.

The driver recognizes QGS1 and keeps its commands outside process and
save memory. Model validation, projection scaling, face rejection,
shading and coarse group bounds remain on the CPU. The hardware walks
the groups for each dirty tile, clips individual primitives, computes
edges and writes ordered descriptors. The CPU selects the next tile
while the engine works. The frame queue itself is still built before
submission. Graphics.qa retains exact records and tracks damage per
page. There is no separate terrain pass in Classic.

The routed design used 10,307 LUT4s, 4,647 flip-flops, 39 of 46 BSRAMs
and 13 of 48 MULT18X18s. Six multipliers compute edge origins, three
serve the vector port and four implement CPU multiplication. The system
clock passed 54 MHz with a 93.32 MHz nextpnr estimate. The board ran
at 54 MHz. The estimate does not qualify a faster operating point.

The [driver instructions](../bsp/spectre-mpu/README.md) include the
cross-repository tests. Icarus compared all 20 words of every descriptor
across 80 tiles with the CPU reference, using synthetic geometry and
the original and Blender model banks. Tests included invalid DMA windows,
a 256th hit, zero commands and page-specific damage. Host descriptor,
mesh, slot and cache tests ran with ASan and UBSan. Legacy MPU, boot,
concurrent SDRAM and eight standalone camera comparisons passed.

## Physical replay

Enter launches Terra. F9, F10 and F11 show the same 20-unit board at
three detail levels. F12 restores the game. The keys 5, Enter, Enter
deploy Light Infantry. Space ends turn one. Escape at turn two saves,
Enter resumes, then Space on each ready turn lets the AI play. Escape
after the result returns to Main. The preview holds were shorter than
in the [earlier qualification](2026-12-21-SPECTRE-MPU-QUALIFICATION.md).
Refresh counts include idle time. Poll-to-present starts before the
input call and includes debug reporting. Render round trip excludes
model reads and initial scene construction. The maxima can come from
different frames.

| Launch through save, including previews | Original banks | Blender candidates |
|---|---:|---:|
| Peak visible faces | 830 | 875 |
| Peak commands in one tile | 58 | 65 |
| Peak emitted commands per frame | 1,799 | 1,869 |
| Skipped tile redraws | 222 | 222 |
| Flips | 12 | 12 |
| Maximum regular Render round trip, ms | 111 | 112 |
| Maximum paint including cold model loads, ms | 4,565 | 4,615 |
| Maximum poll to presentation, ms | 4,585 | 4,635 |
| Missed scan lines | 0 | 0 |

| Resume through finish | Earlier M7 | QGS1 original | QGS1 Blender |
|---|---:|---:|---:|
| Peak faces | 238 | 238 | 268 |
| Flips | 15 | 15 | 15 |
| Peak Render round trip, ms | unavailable | 140 | 144 |
| Peak Poll round trip, ms | unavailable | 69 | 68 |
| Peak poll to presentation, ms | 1,134 | 1,039 | 1,376 |
| Peak paint, ms | 1,199 | 1,143 | 1,141 |
| Worst simulation lag, ms | 10,492 | 9,608 | 11,154 |
| Worst AI step, ms | 28 | 28 | 28 |
| Missed scan lines | 0 | 0 | 0 |

All runs finished at 0/22 in turn six. The new runs skipped 169 of
1,200 possible tile redraws during resumed play. Both returned to Main.
These are individual trials. The Blender run had higher peak input
latency despite similar rendering times. There is insufficient evidence
to attribute the latency difference to the models. The optional bake
improved mean high-detail silhouette overlap from 80.74% to 86.46%.

The Blender run spent 5,524,925 raster busy cycles across 15 resumed
frames, averaging 6.82 ms per frame. Setup took 1,853,362 cycles,
1,620,311 overlapping scan. Another 1,401,856 copy cycles overlapped
scan. These are overlapping intervals. The maximum CPU preparation
interval was 53.33 ms and flip acknowledgement took up to 33.36 ms.
Even preparation alone can exceed the 40 ms tick period. The GPU is
active but the interactive game is still far from refresh-rate updates.
The next useful split is Files latency versus scene construction,
message delivery and time spent catching up logical ticks.

## Reproduction evidence

[UART reports](spectre-mpu/qgs-uart.txt) include both runs. The earlier
M7 baseline also differs in scheduling and instrumentation. The new
runs have no extra 200 ms animation hold.

| Input | SHA-256 |
|---|---|
| QGS1 SRAM | 1752be25d0b51aa797126121f1ae6c24290e10ddef9c0f01bfd612e12b1ecc94 |
| Game kernel | fd9f3ce7531a5cfc4916520bde512e18884a4a9d32ff3bb6cd174042039aa7bc |
| Main | b43429785322d2f5765fe2fbbe2f11ecbad283c60a03fb24edcaadf9befd29a2 |
| Terra | 4a9506fd7943d620c09b3ea1c3dcfee27d8e293b7902cd84197f3387eafd43a7 |
| Original unit banks concatenated in order | d71afb2e957f02f98ff01053954e88dcaa57660eb63388aa8d16859360dc1b6a |
| Blender candidate banks concatenated in order | 2321e0376f44c2e0b25f792adc91a207271baaa003a81289b61a8e35b342e523 |

The [actor paging trial](../tests/sdk-pager/README.md) used separate
disk-backed Portable and RV32 QEMU processes. The board game did not
swap actors to SD.
