# QOS and GUI Shell desktop performance - 2026-12-25

Kind: measurement, 25 December 2026, 21:08 to 21:16 AEDT.

This page records startup time, memory, CPU use and redraw timing for three
desktop builds on one x86-64 Linux machine, using software rendering:

- **SDK 0.9.8**: the Portable SDK 0.9.8 release (`desktop-v0.9.8`), started
  with `qos run`, which runs the SDK's bundled Main profile. The SDK records
  QOS revision `b410a7d`.
- **QOS main `f00f6ae`**: the Main profile built from the QOS checkout at
  `f00f6ae`, whose `external/qos-guishell` submodule is pinned at
  `725271c`. It was started by running the checkout's `qosp-gl` host on
  `build/profiles/Main/main.qa`.
- **GUI Shell `c798b40`**: the standalone `qos-guishell` repository at
  `c798b40`, built from source with the app builder of the QOS `main`
  checkout, and started with the same `qosp-gl` host from that checkout.
  The x86-64 SDK was not used for this build, because it refuses a project
  with `kind = "app"`.

QOS `main` and the SDK pin the same FP-RISC revision, `d8fd5d31`.

| Artifact | SHA-256 |
| --- | --- |
| SDK 0.9.8 `runtime/qosp-gl` | `18784c67254e6988c62578dd5dc7241c44ab82b903416abaed98394882d7367c` |
| SDK 0.9.8 bundled `profile/main.qa` | `0a881ff9cb7ff21e6137033a3f380c346f32764494be83ba8727bed07805705a` |
| QOS `main` `qos/qosp-gl` (also hosts GUI Shell `c798b40`) | `698d65f761f75ee2c353d3cbb393c09f18bc43f93e0865722b029d4fd9cdf276` |
| QOS `main` `build/profiles/Main/main.qa` | `f27acfa6c867dc519e2ce805097419cd87783faffc5c1f476e52562121d6f115` |
| GUI Shell `c798b40` `qos-guishell.qa` | `afadb0e9f48b72f9ce5a0346f254b308be670fd92919d0d0115b4d0e145b300b` |

## Summary

All three desktops were drawn within about 0.2 to 0.35 seconds of process
start. The host process settled at about 165 to 167 MiB of resident memory and
used about 1.1% to 1.4% of one core while idle. A redraw caused by F2, which
toggles the launcher grid, took about 16 ms from the start of the frame to the
end of submission in most runs. Two of the nine profiled runs were slower, at
23.8 ms and 20.8 ms. The three builds are close on every measure except
startup, where the SDK is slower because its `qos` launcher runs first.

| Build | Ready, median | Desktop drawn, median | Steady memory | Idle CPU | CPU with F2 every 0.5 s |
| --- | ---: | ---: | ---: | ---: | ---: |
| SDK 0.9.8 bundled Main | 0.259 s | 0.344 s | 166.5 MiB | 1.36% of one core | 12.19% |
| QOS `main` `f00f6ae` | 0.138 s | 0.215 s | 165.1 MiB | 1.30% | 11.83% |
| GUI Shell `c798b40` | 0.151 s | 0.208 s | 165.1 MiB | 1.11% | 11.08% |

## Machine and method

The machine is an x86-64 Linux virtual machine running Debian 13, with 4 Intel
Xeon cores (one thread each), 7.8 GiB of RAM and no swap. It is shared with
other work. There is no GPU, so graphics use Mesa 25.0.7 llvmpipe (LLVM
19.1.7), which reported OpenGL 4.5 core profile. The display was a private
Xvfb server on `:77`, and each desktop opened a 1280x720 window, logged as
`logical 1280x720, display 1280x720, render 1280x720`.

Keyboard input came from a FIFO named by `FPR_EVDEV`, and F2 was sent as
evdev key code 60. Each run started from a fresh copy of that build's disk
image. The SDK and GUI Shell images are byte-identical; the QOS `main` image
differs from them. Every measured run exited 0 after `qosp: shutdown
complete`.

The runs were interleaved by build, one build after another, so that a change
in machine load would not fall on one build alone. Startup, memory and CPU
come from four runs per build without profiling, started between 21:08 and
21:12. Frame timing comes from three runs per build with
`FPR_GFX_PROFILE=1`, started between 21:12 and 21:15. The back-to-back
redraw runs followed, between 21:15 and 21:16. Two earlier SDK runs at 21:07,
one without profiling and one with it, came before the interleaved series and
are not included in the tables.

- **Ready** is the time from starting the process until `Main Profile ready`
  appeared in its log. The harness checked the log every 5 ms.
- **Drawn** is the time until a screenshot of the 1280x720 area first showed
  the desktop, judged by more than half of the sampled pixels being
  non-black. Screenshots were taken in the same loop, so this time is
  slightly late.
- **Memory** is the resident set size (`VmRSS`) of the `qosp-gl` host,
  sampled every 0.25 s over 8 s of idle, and the peak (`VmHWM`) read after
  the F2 activity. Values are converted from KiB to MiB by dividing by 1024.
- **CPU** is the host's user plus system time, from `/proc/<pid>/stat`,
  divided by the wall time of the window, as a percentage of one core.
- **Frame timing** uses the `[gfx-profile]` lines. A frame's total is
  `end_us - start_us`, drawing is `drawn_us - start_us`, and submission is
  `submitted_us - drawn_us`. Input-to-submitted is the time from an F2 press
  (`kind=4`, value 1) to the first frame submitted at or after it.

## Startup

Four runs per build, without profiling. Times are seconds from process start.

| Build | Ready, each run | Ready, median | Drawn, each run | Drawn, median |
| --- | --- | ---: | --- | ---: |
| SDK 0.9.8 | 0.267, 0.282, 0.251, 0.252 | 0.259 | 0.349, 0.354, 0.339, 0.325 | 0.344 |
| QOS `main` `f00f6ae` | 0.139, 0.138, 0.135, 0.147 | 0.138 | 0.212, 0.197, 0.217, 0.220 | 0.215 |
| GUI Shell `c798b40` | 0.156, 0.147, 0.159, 0.131 | 0.151 | 0.238, 0.201, 0.214, 0.198 | 0.208 |

The SDK's ready median is 0.121 s later than QOS `main` and 0.108 s later
than GUI Shell `c798b40`, and its drawn median is 0.129 s and 0.136 s later.
The SDK is started through `qos run`, which launches the host and a separate
`qos-fprd` daemon, while the other two builds start `qosp-gl` directly.
The gap between ready and drawn was similar for all three builds: 0.072 to
0.088 s for the SDK, 0.059 to 0.082 s for QOS `main`, and 0.054 to 0.082 s
for the GUI Shell.

## Memory and CPU

Four unprofiled runs per build. Memory is for the `qosp-gl` host process.

| Build | Steady RSS, median of runs | Peak RSS (`VmHWM`), median of runs | Idle CPU, each run | Idle CPU, median | F2 every 0.5 s, each run | F2 every 0.5 s, median |
| --- | ---: | ---: | --- | ---: | --- | ---: |
| SDK 0.9.8 | 166.5 MiB | 167.5 MiB | 1.48, 0.99, 1.24, 1.48% | 1.36% | 13.32, 12.08, 12.19, 12.20% | 12.19% |
| QOS `main` `f00f6ae` | 165.1 MiB | 166.0 MiB | 1.48, 1.61, 0.87, 1.11% | 1.30% | 11.33, 12.45, 11.83, 11.83% | 11.83% |
| GUI Shell `c798b40` | 165.1 MiB | 166.0 MiB | 1.36, 1.11, 1.11, 0.87% | 1.11% | 10.71, 12.45, 11.33, 10.83% | 11.08% |

The SDK also ran a `qos-fprd` daemon, whose median resident size over the
idle window was 10.8 MiB. The other two builds ran the host directly and had
no such daemon.

The F2 window lasted 8 s and contained 16 presses, one every 0.5 s. CPU use
during the back-to-back redraw runs was much higher, 187% to 275% of one core
across the ten runs.

## Frame timing

Three profiled runs per build, 16 F2 presses each. The desktop draws only
when something changes: before the first F2 press, each profiled run recorded
one frame, except GUI Shell run 3, which recorded two. There is therefore no
idle frame rate to report.

Each cell gives the median for that run. "Frame total" runs from the start of
the frame to the end of the frame record, which follows submission within a
few microseconds.

| Build | Run | F2 frames | Frame total, median (min to max), ms | Drawing, median, ms | Submission, median, ms | F2 press to submitted, median, ms |
| --- | ---: | ---: | --- | ---: | ---: | ---: |
| SDK 0.9.8 | 1 | 16 | 16.03 (14.00 to 19.80) | 9.20 | 6.35 | 16.43 |
| SDK 0.9.8 | 2 | 16 | 16.74 (13.26 to 20.68) | 10.06 | 6.85 | 17.12 |
| SDK 0.9.8 | 3 | 16 | 23.83 (15.85 to 55.94) | 14.27 | 9.70 | 24.24 |
| QOS `main` `f00f6ae` | 1 | 17 | 16.18 (13.67 to 19.34) | 9.76 | 6.26 | 16.45 |
| QOS `main` `f00f6ae` | 2 | 16 | 16.78 (12.89 to 19.55) | 9.09 | 6.62 | 17.30 |
| QOS `main` `f00f6ae` | 3 | 16 | 15.96 (13.38 to 20.39) | 9.13 | 7.39 | 16.48 |
| GUI Shell `c798b40` | 1 | 16 | 15.98 (14.02 to 20.19) | 10.07 | 6.30 | 16.43 |
| GUI Shell `c798b40` | 2 | 16 | 20.82 (15.24 to 34.16) | 11.61 | 7.90 | 21.34 |
| GUI Shell `c798b40` | 3 | 16 | 16.14 (14.54 to 17.68) | 10.29 | 6.26 | 16.50 |

In seven of the nine runs the median F2 frame took 15.96 to 16.78 ms, of
which drawing took about 9 to 10 ms and submission about 6.3 to 7.4 ms. SDK
run 3 and GUI Shell run 2 were slower, with single frames up to 55.94 ms and
34.16 ms. Since the slower runs are spread across builds, and the machine is
shared, they look like contention on the machine rather than a difference
between the builds. QOS `main` run 1 recorded 17 frames after the first F2
press for 16 presses.

The first startup frame took 56.73 to 72.18 ms in total across the nine runs,
of which drawing took 48.90 to 59.37 ms. The second startup frame in GUI
Shell run 3 took 19.07 ms.

These times stop when the frame is submitted. They do not include display
scanout, and on this machine there is no physical display.

## Back-to-back redraws

In these runs, with profiling on, F2 was pressed again as soon as the frame
from the previous press appeared in the log, for 60 presses. The rate is the
number of frames recorded during the burst divided by its wall time.

| Build | Redraws per second, each run | Frames recorded for 60 presses | Presses without a frame within 2 s |
| --- | --- | --- | --- |
| SDK 0.9.8 | 41.4, 45.0, 51.0, 56.0 | 60 in each run | 0 |
| QOS `main` `f00f6ae` | 59.7, 52.1, 36.6 | 60 in each run | 0 |
| GUI Shell `c798b40` | 41.0, 53.3, 56.6 | 60 in each run | 0 |

The SDK has four runs. The first, at 41.4 redraws per second, recorded two
frames before the burst instead of one, but during the burst it recorded 60
frames for 60 presses, the same as the others, so it is included.

Every press produced one frame. The rate includes the time the harness takes
to notice each frame in the log, whose median per press was 16.9 to 19.9 ms
across these runs, so it is a lower bound on how fast the desktop can redraw,
not a refresh rate.

## Caveats

- The numbers describe software rendering on a shared virtual machine. They
  are not measurements of a physical display or a GPU.
- Drawn times are slightly late because the screen was checked in a polling
  loop.
- Frame times end at submission, not when pixels would appear on a screen.
- The back-to-back rate includes the harness's observation delay.
- Four runs per build for startup and three for frame timing are enough to
  show the spread, not to separate small differences between builds.

## Not measured

- Latency to a physical display.
- An idle frame rate, since the desktop does not redraw while idle.
- The desktop with the six distribution apps installed.
- Other machines, architectures, window sizes or renderers.

The earlier [Main GUI timing and memory record](2026-10-14-GUI-PERFORMANCE.md)
and the [Main idle CPU record](2026-10-15-GUI-IDLE-CPU.md) describe the
profiling output and the retained-frame change on the Pi.
