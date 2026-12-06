# Pi 4B Main profile on HDMI and resource check

Hardware observation, 7 December 2026. Raspberry Pi 4 Model B Rev 1.4, four ARM cores, Linux 6.6.28-v8. The running trial used QOS `c1c1901`, GUI shell `4352c01`, FP-RISC `4baad99e`, four harts and a separate profile disk. The subsequent QOS update through `d3037dd` changed documentation only.

## Physical display and app use

The owner confirmed a visible, working desktop after Main restarted on HDMI-A-2 at 1024×600, 60 Hz. Earlier, VC4 had deferred because the HDMI DDC adapter was missing. Loading the installed `i2c-brcmstb` module registered the connectors. After the monitor changed ports, the shell continued driving the disconnected HDMI-A-1 until it restarted. A framebuffer readback alone did not establish which physical port reached the monitor. The boot image and startup policy were not changed.

Main reported nine shortcuts across two pages. The session log recorded the Terminal, Editor and Files archives attaching, followed by returns to Home. This covers launch and return, not every feature of each app.

## Live sample after returning Home

Seven samples ten seconds apart used the same PID, 20241, over 60.19 seconds of device uptime. CPU is the change in process user and system ticks (176 ticks at 100 Hz, verified from AT_CLKTCK). Whole-board busy time uses the aggregate CPU counters across four cores. The sample included the SSH observer.

| Measure | Result |
|---|---|
| Shell CPU | 2.92% of one core |
| Whole-board CPU | 5.75% of total four-core capacity |
| Shell RSS | 58,816 KiB (57.44 MiB) at every sample |
| Threads and open descriptors | 8 threads and 17 descriptors at every sample |
| Process storage I/O | No change in read_bytes or write_bytes |
| Temperature | 55.5–56.5 °C |
| Memory headroom | 7.22 GiB available at the initial reading, zero process swap in a separate reading |
| Disk headroom | 296.9 MiB free on root, 53.1 GiB free on data |
| Supervisor | Zero automatic shell restarts |

The approximately 384 GiB virtual size is mostly two large anonymous mappings. Resident memory stayed flat; the Portable host deliberately reserves virtual address space and backs it as pages are touched. The two shell-script supervisor processes have separate logs and duties (compiler daemon and GUI). This short Home sample shows no sustained CPU saturation, storage churn or rising RSS. Leak behavior over repeated app launches and GPU utilization were not measured.

## Follow-up

- Cold-boot the Pi with HDMI attached and qualify the DDC dependency in the Pi kernel fragment. Exercise unplug/replug and moving the cable between ports while Main runs. Check both physical visibility and the connector driving the active display.
- Main still logs a storage deadline when checking the legacy apps/index record on the modern profile disk. The six app files are discovered independently. Measure this lookup during cold startup and distinguish a missing legacy record from a genuinely stalled storage service before changing error handling.
