# docs/: a chronological record

Kind: index. Organized 2026-09-29 to match the FP-RISC documentation layout.
Prose pages use `YYYY-MM-DD-NAME.md` or `.txt`. Dates are approximate provenance,
usually the first-added Git date, not a claim that the entire current text existed
on that day. Each page records its last source update before this reorganization.
The August review uses its stated date; the archived README uses its split date.
Imported history can have non-monotonic commit dates, as noted in DISK.

Older accounts remain historical. Later pages may supersede them on the same
subject, but neither a filename nor a newer timestamp proves current behavior.
Specifications, proposals, measurements and working notes have different authority.
Use current source and fresh checks when deciding what works today.

## Adding and updating pages

Use today's date for a new page, identify its kind and applicable revision near
the top, and add it to the chronological table. Keep its filename when editing;
label later updates with their own dates. Substantial later records should become
new dated pages with links in both directions. Preserve old claims as history
rather than silently rewriting them into a current specification.

The Terra II additions of September 6 and 7 and image measurements added September
22 have been extracted into follow-up pages. Original section headings remain as
links so their anchors continue to lead to the moved material.

## Living references

- [Bounds](2026-09-19-BOUNDS.md): the host/loader limit register, with dated fixes.
- [HAL](2026-09-19-HAL.md): ownership and implementation backings.
- [Archive format](2026-07-19-QA-FORMAT.md): format reference; identify revisions
  explicitly when changing the contract.
- [Native instruction admission](2026-10-23-NATIVE-INSTRUCTION-ADMISSION.md): complete typed coverage and separate per-function instruction/runtime-call-site regression ceilings; timing and call/return composition limits.

A living reference keeps its original filename and dates later changes. Other
pages, including installation/versioning accounts, may describe older packaging
or semantics and are not automatically current because they remain indexed.

## Historical artifacts

`SPLIT-MANIFEST.json` and `history/monorepo-release.yml` retain their stable paths
and original contents as machine-readable split/archive evidence. They are not
active documentation pages or workflows. The dated README under `history/` is
an archived snapshot; its original monorepo-relative links are historical paths.
`programs/mods/docsdata.fpr`, which embedded historical help text with its
original paths, was removed on 1 December 2026 (`b8694bc`).
Source-adjacent READMEs under `tools/` stay beside the tools they explain.

## Pages

| date | page | what it is |
|---|---|---|
| 2026-07-19 | [QA-FORMAT.md](2026-07-19-QA-FORMAT.md) | QAR2 application archive and loader contract |
| 2026-08-25 | [NOTES.txt](2026-08-25-NOTES.txt) | Unreconciled ideas, commands and implementation notes |
| 2026-08-25 | [VERSIONING.md](2026-08-25-VERSIONING.md) | Module commits, stores, locks and releases |
| 2026-08-26 | [DISK.txt](2026-08-26-DISK.txt) | Disk partitions and the QLOG v2 format |
| 2026-08-26 | [SCHEDULER.txt](2026-08-26-SCHEDULER.txt) | Scheduling, timers, parked sleep and admission fixes |
| 2026-08-29 | [FPR-QOS-REVIEW.md](2026-08-29-FPR-QOS-REVIEW.md) | FP-RISC, Sol and QOS review at revision 614a9e9 |
| 2026-09-02 | [FPRLIVE.md](2026-09-02-FPRLIVE.md) | Websocket MVU sessions, load results and limits |
| 2026-09-02 | [VERIFICATION.md](2026-09-02-VERIFICATION.md) | C verification options and three historical probes |
| 2026-09-04 | [MESHES.md](2026-09-04-MESHES.md) | Application-provided meshes and scene text |
| 2026-09-04 | [SOUND.md](2026-09-04-SOUND.md) | Procedural audio and the MP3 music channel |
| 2026-09-04 | [TERRA2-V1.md](2026-09-04-TERRA2-V1.md) | Terra II V1 rules and scope |
| 2026-09-04 | [TERRA2.md](2026-09-04-TERRA2.md) | Terra II baseline, controls and verification |
| 2026-09-05 | [UI2D.md](2026-09-05-UI2D.md) | 2D scene layer, text and clipping |
| 2026-09-06 | [TERRA2-POLISH.md](2026-09-06-TERRA2-POLISH.md) | Terra II: polish and art pass |
| 2026-09-07 | [POS1-DESIGN.md](2026-09-07-POS1-DESIGN.md) | POS v1 model, persistence and multi-register design |
| 2026-09-07 | [POS1.md](2026-09-07-POS1.md) | POS v1 on QOS and its verification |
| 2026-09-07 | [TERRA2-LIFECYCLE.md](2026-09-07-TERRA2-LIFECYCLE.md) | Terra II: lifecycle, persistence, cards and terminal |
| 2026-09-08 | [DUNGEON.md](2026-09-08-DUNGEON.md) | Dungeon game as a pure MVU program |
| 2026-09-10 | [INSTALL.md](2026-09-10-INSTALL.md) | Toolchain installation and workspace layout; historical packaging context |
| 2026-09-18 | [REPOSITORY-SPLIT.md](2026-09-18-REPOSITORY-SPLIT.md) | Repository ownership, dependency and release split |
| 2026-09-18 | [MONOREPO-README.md](history/2026-09-18-MONOREPO-README.md) | Combined README preserved at the repository split |
| 2026-09-19 | [BOUNDS.md](2026-09-19-BOUNDS.md) | Host, loader and memory-layout bounds |
| 2026-09-19 | [HAL.md](2026-09-19-HAL.md) | QOS HAL ownership and host/virt backings |
| 2026-09-19 | [INPUT.md](2026-09-19-INPUT.md) | Portable input from terminals and evdev |
| 2026-09-21 | [IMAGE.md](2026-09-21-IMAGE.md) | Bootable QOS Portable with Buildroot |
| 2026-09-22 | [IMAGE-MEASUREMENTS.md](2026-09-22-IMAGE-MEASUREMENTS.md) | QOS Portable image: memory and speed measurements |
| 2026-09-29 | [QOS-ARCHITECTURE-AUDIT.md](2026-09-29-QOS-ARCHITECTURE-AUDIT.md) | Source audit against the minimalist actor OS ideal, with selected Portable checks; September 30 memory/image-slot and C migration follow-ups |
| 2026-09-30 | [FAILURE-HONESTY-ROUND.md](2026-09-30-FAILURE-HONESTY-ROUND.md) | Follow-up to the architecture audit: storage reply and pin honesty, and the next round of failure-path fixes |
| 2026-09-30 | [FAILURE-HONESTY.md](2026-09-30-FAILURE-HONESTY.md) | The audit's first step: RPC refusal/death/correlation, honest `fileWr` and loader persistence, the native slot guard and root-exit quiescence |
| 2026-10-01 | [LAUNCHER-IDLE.md](2026-10-01-LAUNCHER-IDLE.md) | The native launcher leaked while idle: an arena around the wait, and a 1 ms park |
| 2026-10-01 | [QOS-BASELINE.md](2026-10-01-QOS-BASELINE.md) | Fixed actor-runtime pin, explicit LiveView safety, graphics-independent compile and dynamic-slot failure gates |
| 2026-10-01 | [DISK-SUSPENSION.md](2026-10-01-DISK-SUSPENSION.md) | Native actor-parked completion, Portable copied worker requests, cancellation cleanup and single-hart progress regression |
| 2026-10-01 | [DISK-HARDENING.md](2026-10-01-DISK-HARDENING.md) | Disk deadlines, stalled-device reset, offline and overload refusal; device failures fail-stop the caller instead of halting the machine |
| 2026-10-01 | [DISPLAY-BUFFERS.md](2026-10-01-DISPLAY-BUFFERS.md) | The display in O(1) memory: front and back buffers as two halves of one linear Vector, the launcher a `Sys.loopWith` (it leaked ~236 KB per redraw) |
| 2026-10-01 | [PROCESS-IMAGES.md](2026-10-01-PROCESS-IMAGES.md) | Native process images are buddy blocks: linked at 0 with a RELOC list, any number at once, freed when their pid ends; data statics copied out of a dying image, functions refused; no slot |
| 2026-10-01 | [IMPORT-TABLE.md](2026-10-01-IMPORT-TABLE.md) | Portable plugins are relocatable and bind the app's runtime by name (stubs through slots, an export table); no PLUGSLOT, plugsyms, shell stamps or plugin window |

- 2026-10-01: [CODE-PUBLICATION.md](2026-10-01-CODE-PUBLICATION.md) — Native loaded code is fenced on every hart before actor dispatch.
- 2026-10-01: [TYPED-VECTORS.md](2026-10-01-TYPED-VECTORS.md) — Element-typed buffers, updated TUI module and Portable A64/Native RV64 regression gate.
| 2026-10-02 | [ZERO-BASED.md](2026-10-02-ZERO-BASED.md) | QOS moved to 0-based positions with FP-RISC: QAR extents, coreutil, slice helpers, -1 for not found; five pins re-committed |
| 2026-10-02 | [QOS-AUDIT.md](2026-10-02-QOS-AUDIT.md) | Audit against the reference-OS ideal at b8821e6: what the September 30 to October 2 batches fixed, what contracts are still missing, eight findings, convergence order |
| 2026-10-02 | [AUDIT-FIXES.md](2026-10-02-AUDIT-FIXES.md) | The audit findings table closed: net TX parks, Portable launched images end with their pid, checked sends on the native plane, a bounded console, the scheduler model page; compiler re-pinned |
| 2026-10-02 | [ENDPOINTS.md](2026-10-02-ENDPOINTS.md) | The endpoint contract: open at the namespace, read/write/close with the owner directly, close as cancellation, refusal and death as messages, a listing as a read of "<prefix>/"; services claim their urls (no router, no vfs table); Sys.pidOf |
| 2026-10-02 | [GRAPHICS-SERVICE.md](2026-10-02-GRAPHICS-SERVICE.md) | Graphics.qa owns the display: programs are sessions keyed by pid, the focused one is drawn and gets the input, close/death/restart handled; GL.serve is the one-program case; tests/gfxshare.fpr headless |
| 2026-10-02 | [FAILURE-INJECTIONS.md](2026-10-02-FAILURE-INJECTIONS.md) | Native TX stall and killed sender, full console pipe, loaded-process storage refusal/death and routed fail-stop; legacy/modern virtio, one/two harts |
| 2026-10-02 | [SHARED-APPLICATIONS.md](2026-10-02-SHARED-APPLICATIONS.md) | Real Terra II + dungeon on one GL service, focused input and restart; system-owned Files, Terra/POS migration, two-boot refusal coverage and remaining ownership work |
| 2026-10-02 | [RELOCATABLE-APP.md](2026-10-02-RELOCATABLE-APP.md) | The Portable app image is linked at 0 with a relocation list and placed wherever the arena was reserved; the fixed slot and the macOS re-exec are gone; two load shapes of .qa, not three |
| 2026-10-03 | [MEMORY-ADMISSION.md](2026-10-03-MEMORY-ADMISSION.md) | Shared-plane fixed-heap admission, transactional refusal/cancellation, native runtime ABI compatibility, latest vector runtime integration and fresh baseline evidence |
| 2026-10-03 | [RESOURCE-ACCOUNTS.md](2026-10-03-RESOURCE-ACCOUNTS.md) | Draft resource accounts, hierarchical budgets, live configuration and optional common currency for memory, stack, messages, compute and I/O |
| 2026-10-03 | [GUI-SHELL.md](2026-10-03-GUI-SHELL.md) | Main Profile paged graphical shell, onboard appkit .qa discovery, pointer/keyboard input, boot-image wiring and prototype boundaries |
| 2026-10-03 | [PREEXISTING-FAILURES.md](2026-10-03-PREEXISTING-FAILURES.md) | Five check-all failures fixed: a log sink re-entering itself (panic record hang), RELOC/IMPORT now covered by LOAD's relsha (apps and plugins, checked before placement), Sol spawnHeap, mlpipe's Numeric, the dedup ratchet |
| 2026-10-03 | [NATIVE-INTEGRITY.md](2026-10-03-NATIVE-INTEGRITY.md) | ABI-2 SDK repin, signed recursion integration, native IMAGE/RELOC/IMPORT integrity gates and failure injections before image allocation |
| 2026-10-04 | [MVU-RELOAD.md](2026-10-04-MVU-RELOAD.md) | First object-level MVU reload integration, real plugins with scoped baseline checks, failure paths and remaining certification/replay work |
| 2026-10-04 | [VIRTIO-POLICY.md](2026-10-04-VIRTIO-POLICY.md) | Shared raw RV64 virtio initialization, exact block deadline policy and differential/failure-path verification |
| 2026-10-04 | [DEVELOPMENT-PUBLICATION.md](2026-10-04-DEVELOPMENT-PUBLICATION.md) | The Portable development loop joins the host compiler daemon to immutable QOS publication and the owned MVU runner |
| 2026-10-04 | [QOS-PUBLICATION.md](2026-10-04-QOS-PUBLICATION.md) | `std/qpublication`: the Files/qlog counterpart of host publication, with an owned MVU watcher |
| 2026-10-05 | [NETWORK-ACTOR.md](2026-10-05-NETWORK-ACTOR.md) | Frame HAL and network actor checkpoint: copied Ethernet frames, MAC bytes and transmit acknowledgement, no packet parsing |
| 2026-10-06 | [FP-RISC-QOS-Reliability-Draft.md](2026-10-06-FP-RISC-QOS-Reliability-Draft.md) | Draft 0.1 reliability contracts and explicit intermediate states across FP-RISC and QOS |
| 2026-10-08 | fprisc [2026-10-08-PLANE-TABLES.md](../../fprisc/docs/archive/2026-10-08-PLANE-TABLES.md) | The plane table split in two (actors, memory), carried by the boot block, their versions stamped in LOAD (`planeactors`, `planememory`) and refused before placement; native ABI 5; `tests/mailboxproc.fpr` + `tools/mailbox-process-check.sh`: the Base mailbox contract holds for a loaded process |
| 2026-10-08 | [STATES.md](2026-10-08-STATES.md) | Living register of intermediate states, the QOS half of fprisc's. Entry 1 one Files request end to end: client, Files owner, Qlog, block owner, worker and relay, the device claim (IDLE/HELD/ORPHAN/RECLAIMING/RESETTING/OFFLINE) and Portable's worker; the fail-stop chain, U1-U8, known gaps (three waits without a deadline, a serial owner, Ok is not durable). Entry 2 (2026-10-09) a process image: published, read, checked, granted, placed, entered, running, failing, ended, lingering, freed; grants outlive a failed launch, `error` in a process halts the machine (unverified), no budget on a process |
| 2026-10-10 | [PORTABLE-RELIABILITY.md](2026-10-10-PORTABLE-RELIABILITY.md) | Portable storage, bounded shutdown and supervision: flush acknowledgements, Qlog v3 recovery and appliance lifecycle |
| 2026-10-10 | fprisc [2026-10-10-UNIFORM-LOADING.md](../../fprisc/docs/archive/2026-10-10-UNIFORM-LOADING.md) | Direction: one `.qa` loaded by one primitive set and one supervisor actor (`Load`, `Run`, `Unload`, monitors, budget); System.qa and Loader.qa as compositions over URLs; what this deletes in QOS (the two placers, `loadMode`, the IMPORT refusal, the boot block, the plugin path) and the two prerequisites |
| 2026-10-10 | [POWERCUT-QEMU.md](2026-10-10-POWERCUT-QEMU.md) | The appliance image cut and restarted on QEMU: `tests/powercut.fpr` + `tools/buildroot/powercut-check.py`; 20 cuts (machine and in-guest) with flushes honored and ignored, no acknowledged record lost, every log contiguous; the default 8 MiB disk fills in minutes with no retention path; an application without `Sys.ready` bricks the box; what a QEMU cut does and does not prove |
| 2026-10-11 | [PI4-BUILDROOT-VALIDATION.md](2026-10-11-PI4-BUILDROOT-VALIDATION.md) | Physical Pi 4 boot of the customized Buildroot image, headless, on its original supply |
| 2026-10-11 | [PI4-DEPLOYMENT.md](2026-10-11-PI4-DEPLOYMENT.md) | Deployment of the Qlog and memory fixes to the Pi (later superseded by the scrolling update) |
| 2026-10-11 | [PI4-MEMORY-SOAK.md](2026-10-11-PI4-MEMORY-SOAK.md) | Main's per-frame retention reproduced and removed by scoped reclamation in measured Pi runs |
| 2026-10-11 | [PI4-RUNTIME-TESTS.md](2026-10-11-PI4-RUNTIME-TESTS.md) | Physical Pi 4 runtime tests for FP-RISC application development, with explicit appliance limits |
| 2026-10-11 | [QLOG-MEMORY.md](2026-10-11-QLOG-MEMORY.md) | Qlog reclaims boot-verification, index-scan and request temporaries while preserving its page source and index |
| 2026-10-11 | [UI-MEMORY.md](2026-10-11-UI-MEMORY.md) | Files/Logs memory investigation: growth measured across samples and the owner that retained it |
| 2026-10-11 | [UI-SCROLLING.md](2026-10-11-UI-SCROLLING.md) | Files and Logs as vertical panes instead of one proportional label per listing |
| 2026-10-11 | [BUILTIN-KERNEL.md](2026-10-11-BUILTIN-KERNEL.md) | Proposal: a builtin-only, multi-board QOS as an exokernel of actors; a small substrate (actors, mailboxes with per-actor overflow policies, non-blocking send, trap-to-message) and OS services that each own one resource; BSPs and board manifests; one message ABI for `riscv32-qos`/`riscv64-qos`; phases and fprisc prerequisites |
| 2026-10-11 | [APP-IMAGES-AS-URLS.md](2026-10-11-APP-IMAGES-AS-URLS.md) | First uniform-loading step: `/apps/<id>.qa` serves image bytes on Native and Portable through the shared `mods/appsep.fpr`; Native's launcher reads images by URL; what is not changed yet |
| 2026-10-12 | [PI4-DEFAULT-TURN-MEMORY.md](2026-10-12-PI4-DEFAULT-TURN-MEMORY.md) | Default receive-turn memory validated on the physical Pi 4 over Wi-Fi |
| 2026-10-12 | [RECEIVE-TURN-COVERAGE.md](2026-10-12-RECEIVE-TURN-COVERAGE.md) | Automatic receive-turn coverage gate and its Pi regression run at fprisc `27870ae` |
| 2026-10-12 | [STAR64-BUILDROOT.md](2026-10-12-STAR64-BUILDROOT.md) | First STAR64 Linux image: pinned vendor board support, modern Buildroot userspace, RV64 QEMU boot and software EGL checks; physical board validation pending |
| 2026-10-12 | [STAR64-FIRST-BOOT.md](2026-10-12-STAR64-FIRST-BOOT.md) | Public-key SSH and HDMI text login; authenticated SSH and USB keyboard console-login checks on the rebuilt RV64 image |
| 2026-10-12 | [STAR64-BOOT-DIAGNOSIS.md](2026-10-12-STAR64-BOOT-DIAGNOSIS.md) | Physical boot failure investigation: missing SD boot target fixed, firmware video error made nonfatal, rebuilt image and QEMU validation |
| 2026-10-13 | [BLOCK-REUSE-SERVICE-FAILURES.md](2026-10-13-BLOCK-REUSE-SERVICE-FAILURES.md) | Reusable block workers and service-call failure handling across Portable, RV64 Native and Main |
| 2026-10-13 | [LIVE-DEADLINES-TASK-JOINS.md](2026-10-13-LIVE-DEADLINES-TASK-JOINS.md) | Selective nonblocking receives, absolute-budget correlated calls and live-service deadlines |
| 2026-10-13 | [PI4-MAIN-REDEPLOY.md](2026-10-13-PI4-MAIN-REDEPLOY.md) | Normal Main profile redeployed to the Pi under the existing Buildroot supervisor |
| 2026-10-13 | [STORAGE-RELIABILITY.md](2026-10-13-STORAGE-RELIABILITY.md) | Correlated storage deadlines, missing-only fallbacks and finite service budgets, with the Pi campaign |
| 2026-10-13 | [STAR64-HARDWARE-BOOT.md](2026-10-13-STAR64-HARDWARE-BOOT.md) | Working UGREEN reader and microSD Express card; physical STAR64 boot, HDMI login, gigabit Ethernet, authenticated SSH and software EGL verified |
| 2026-10-13 | [STAR64-RUNTIME-TESTS.md](2026-10-13-STAR64-RUNTIME-TESTS.md) | Physical native C/C++, RAM, files, networking and EGL checks; 27 experimental FP-RISC Linux RV64 runs and measured memory usage |
| 2026-10-14 | [STAR64-PORTABLE.md](2026-10-14-STAR64-PORTABLE.md) | Linux RV64 compiler/runtime support and QOS Portable Main on the physical STAR64: cross-builds, plugins, storage, software EGL, HDMI and installed service |
| 2026-10-14 | [STAR64-POWERVR.md](2026-10-14-STAR64-POWERVR.md) | Matching GPU firmware and private vendor Mesa enable hardware EGL/GLES 3.2 on the installed STAR64; physical pixel, QOS shader and Main replay checks |
| 2026-10-14 | [STAR64-WIFI.md](2026-10-14-STAR64-WIFI.md) | Private local Wi-Fi provisioning, router DHCP and SSH verified with Ethernet disabled; existing wireless startup service reconnects |
| 2026-10-14 | [PI-BOOT-SPLASH.md](2026-10-14-PI-BOOT-SPLASH.md) | Pi-only vector splash, quiet HDMI boot, KMS handoff, recovery console and validation boundaries |
| 2026-10-14 | [PI-BOOT-TIMING.md](2026-10-14-PI-BOOT-TIMING.md) | Nonblocking DHCP and SD-first EEPROM boot; physical QOS readiness improves from 20.0 to 8.2 seconds; optional driver and service audit |
| 2026-10-14 | [RECURSIVE-MVU-SHELL.md](2026-10-14-RECURSIVE-MVU-SHELL.md) | Recursive MVU and explicit message/effect contracts; first Files/Logs pane migration, visible retry, persistent reader ownership, host GL and isolated Pi validation |
| 2026-10-14 | [RESPONSIVE-MVU-INPUT.md](2026-10-14-RESPONSIVE-MVU-INPUT.md) | Viewport-derived shell/app geometry, explicit focus/capture, keyboard, wheel and primary touch input; host GL and isolated Pi acceptance |
| 2026-10-14 | [GUI-PERFORMANCE.md](2026-10-14-GUI-PERFORMANCE.md) | Correlated MVU input/frame timing, temporary CPU policy, receive-root leak regression and physical Pi memory profiling |

| 2026-10-14 | [PI-MAIN-DEPLOYMENT.md](2026-10-14-PI-MAIN-DEPLOYMENT.md) | Matching production Main/app deployment, preserved disk history, KMS captures, remote interaction acceptance and rollback |
| 2026-10-15 | [GUI-IDLE-CPU.md](2026-10-15-GUI-IDLE-CPU.md) | Retained MVU frames, real worker wakeups and physical Pi idle CPU validation |
| 2026-10-15 | [STAR64-BOOT-TIMING.md](2026-10-15-STAR64-BOOT-TIMING.md) | Nonblocking networking, physical boot times and RISC-V module loader delay |
| 2026-10-15 | [STAR64-LOADER-FIX.md](2026-10-15-STAR64-LOADER-FIX.md) | Vendor-kernel RISC-V loader backports, sanitizer/QEMU checks and physical Wi-Fi boot improvement |
| 2026-10-16 | [STAR64-FPRISC-UPGRADE.md](2026-10-16-STAR64-FPRISC-UPGRADE.md) | Current FP-RISC with retained rendering, matching Portable v20 bundle, physical RV64 tests, preserved disk and reboot acceptance |
| 2026-10-16 | [FPRISC-CLIENT-STATE-REPIN.md](2026-10-16-FPRISC-CLIENT-STATE-REPIN.md) | FP-RISC 1d4309b: the frozen std/actor trusted (QOS builds again), deaths carry their reason, liveboard and uiapp on std/ui with typed client state; then 9699dbd: the five check-all legs red since 573cfd3 green |
| 2026-10-16 | [MAIN-SHELL-APPS.md](2026-10-16-MAIN-SHELL-APPS.md) | Main Profile apps: a Terminal archive with qsh, a small pipeline language over the URL namespace (ls, cat, write, append, mkdir, rm, ps, logs, let/$var); Files browsing the namespace as directories; a Clock stopwatch; Logs severity legend and pause; the file manager able to delete; a typed space reaching apps |
| 2026-10-16 | [EDITOR.md](2026-10-16-EDITOR.md) | Editor: a minimalist text editor (find, undo, session recovery, safe saves) that builds and runs FP-RISC through the host compiler; the compile bridge worker-backed so it holds no hart (ABI v21); a run's console captured per process; files remembered across boots by an index; Tab inside an app is the app's |
| 2026-10-17 | [PROGRAMS.md](2026-10-17-PROGRAMS.md) | Programs the Editor runs: confined (a memory budget of a quarter of the machine, devices and the system refused, a stop ends every actor; fprisc 2026-10-17 confined processes, ABI v22 `Sys.memTotal`); apps in the Elm shape over `std/hosted` (effects as data, typed results, keys as values, files under /home asked of the Editor), refinement- and linearity-typed Run; live checks with gutter marks and a package cache in fprd; the namespace authorization finding |
| 2026-10-18 | [WORKERS-DEPLOYMENT.md](2026-10-18-WORKERS-DEPLOYMENT.md) | Private-worker compiler repin, matching codegen-49 Pi/STAR64 bundles, native Pi Editor SDK, preserved disk history and physical acceptance |
| 2026-10-17 | [PI-MAIN-V22-DEPLOYMENT.md](2026-10-17-PI-MAIN-V22-DEPLOYMENT.md) | Main and six onboard apps (v22) built, deployed and accepted on the physical Pi |
| 2026-10-18 | [ALLOCATION-DEPLOYMENT.md](2026-10-18-ALLOCATION-DEPLOYMENT.md) | Byte-string and CSS allocation deployment to the Pi 4 and STAR64 |
| 2026-10-18 | [RECENT-ADDITIONS-AUDIT.md](2026-10-18-RECENT-ADDITIONS-AUDIT.md) | Focused Main/Editor/Pi SDK audit: reproduced subscription retention, retained file actors, entry heuristics and remaining native-library migration |
| 2026-10-18 | [QOS-DESIGN-ALIGNMENT.md](2026-10-18-QOS-DESIGN-ALIGNMENT.md) | Design/style work queue and first implementation: linear hosted timer ownership, refinement contracts, checked arithmetic bounds and lifecycle tests |
| 2026-10-18 | [FREEBSD-PORTABLE.md](2026-10-18-FREEBSD-PORTABLE.md) | Portable v22 on FreeBSD QEMU, networking-header fixes, storage/lifecycle/network checks and measured native-server concurrency limit |
| 2026-10-20 | [RUNTIME-POLICY.md](2026-10-20-RUNTIME-POLICY.md) | Typed policy roadmap and live, revisioned file-service configuration |
| 2026-10-20 | [CONSUMING-WORKERS-VALIDATION.md](2026-10-20-CONSUMING-WORKERS-VALIDATION.md) | Compiler `4c16996` (codegen 55): 302 resolvable pins, 16/16 smoke, matched Pi/STAR64 host, Main and onboard-app bundles, with scope and evidence |
| 2026-10-20 | [HIGH-VALUE-NEXT.md](2026-10-20-HIGH-VALUE-NEXT.md) | Assessment after the runtime-preference work: atomic replacement, compile-versus-save scheduling, compiler-provided Editor facts, qsh argument boundaries and a policy catalogue, ranked with acceptance criteria |
| 2026-10-21 | [TYPED-IR-COMPILER-PIN.md](2026-10-21-TYPED-IR-COMPILER-PIN.md) | Pin to FP-RISC with the typed-IR merge (codegen revision 67); check-all on macOS with three red legs that also fail on the previous pin |
| 2026-10-22 | [MERGE-REGRESSIONS-FIXED.md](2026-10-22-MERGE-REGRESSIONS-FIXED.md) | The three red check-all legs fixed (policy parser signatures, the module registry and plugin detach, Sol NN); pin FP-RISC 0c9c8b7; 162 legs green |
| 2026-10-23 | [NATIVE-INSTRUCTION-ADMISSION.md](2026-10-23-NATIVE-INSTRUCTION-ADMISSION.md) | Living native-insns-v1 regression contract: complete linked closure, separate instruction/call-site ceilings, and explicit timing/composition limits |
| 2026-10-25 | [PARALLEL-SERVICE-CHECKS.md](2026-10-25-PARALLEL-SERVICE-CHECKS.md) | isolated service workspaces, bounded workers, process cleanup and per-leg sweep verdicts |
| 2026-10-27 | [PI-TYPED-IR-UPGRADE.md](2026-10-27-PI-TYPED-IR-UPGRADE.md) | Codegen-135 Pi bundle, matching Editor SDK, physical runtime/UI acceptance, preserved configuration and stopped-disk rollback |
| 2026-10-28 | [PORTABLE-APP-WORKFLOW.md](2026-10-28-PORTABLE-APP-WORKFLOW.md) | Intended binary-installed developer workflow: Homebrew runtime/SDK, external app projects, native builds, recoverable disk installation and Main desktop launch; implementation gaps and acceptance criteria |
| 2026-10-29 | [INSTALLED-DESKTOP-SDK.md](2026-10-29-INSTALLED-DESKTOP-SDK.md) | Historical slice-1 SDK contract and source-denied external app acceptance; later v2 updates linked |
| 2026-10-29 | [DESKTOP-DISK-INSTALL.md](2026-10-29-DESKTOP-DISK-INSTALL.md) | Offline disk creation, atomic app/catalogue installation and shared disk ownership |
| 2026-10-29 | [DESKTOP-APP-STORAGE.md](2026-10-29-DESKTOP-APP-STORAGE.md) | SDK v2 stable-ID storage, acknowledgements, bounded failures and persistence acceptance |
| 2026-10-29 | [DESKTOP-RELEASE.md](2026-10-29-DESKTOP-RELEASE.md) | Published macOS ARM64 binary SDK/Homebrew package and actual upgrade preserving app state |
| 2026-10-30 | [DESKTOP-RELEASE-0.2.md](2026-10-30-DESKTOP-RELEASE-0.2.md) | QOS Portable 0.2.0: exports only `qos` (`qos build` replaces `fpr build --target=qos-portable`); same compiler and runtime bytes as 0.1.0; 0.1.0 to 0.2.0 upgrade and both acceptances qualified locally; not yet published |
| 2026-11-01 | [SDK-PROCESS-APPS.md](2026-11-01-SDK-PROCESS-APPS.md) | Proposal: `kind = "app"` standalone process apps in `qos build`/`qos run`; the app-side HAL, loader and runtime become private SDK inputs (no vendored `support/`); explicit, recorded overrides only; ends the mixed fprisc/QOS release build in terra-ii and dungeon |
| 2026-11-01 | [SDK-PROCESS-APPS-STEPS-1-2.md](2026-11-01-SDK-PROCESS-APPS-STEPS-1-2.md) | Steps 1-2 done: private `platform/` files and runtime hashed in `sdk.json`, `qos.toml` v2 (`kind = "app"`, `[run]`, `[sdk] version`, compiler settings), `qos build`/`qos run` for process apps; terra-ii and dungeon migrated; sandboxed acceptance and v1 byte-identity |
| 2026-11-01 | [SDK-PLATFORM-OVERRIDES.md](2026-11-01-SDK-PLATFORM-OVERRIDES.md) | Step 3 done: explicit `[platform.override]` (inventory names only; headers and linker script refused) and `c-sources`, built from an SDK overlay, printed by `qos build`/`qos run` and recorded as `[[platformOverrides]]`; stray copies change nothing |
| 2026-11-02 | [SDK-NATIVE-COMMAND.md](2026-11-02-SDK-NATIVE-COMMAND.md) | Step 4 done: `qos` rewritten in FP-RISC (tools/qos/, byte-identical archives and disks to the Python builder) and a static ELF-only `ld.lld` 23.1.4 shipped as toolchain/ld.lld (tools/build-sdk-lld.sh); the SDK ships no Python and needs only Clang |
| 2026-11-03 | [FPRISC-PIN-TRIAL.md](2026-11-03-FPRISC-PIN-TRIAL.md) | Pin trial 1a09f01 -> 2d3b9d6 (and 15bad00), not adopted: two new compiler failures, pathnotes (typed case tests unsound on `receive`, 78000b8, FPR_NO_TYPED_CASE) and Main Profile (Interval discharge blowup on guishell `main`, bd45ece, FPR_NO_INTERVAL); repro, bisect and three-column table |
| 2026-11-04 | [COMPACT-RUNTIME.md](2026-11-04-COMPACT-RUNTIME.md) | Compact managed cells, opaque-buffer separation, constructor metadata registration, ABI coordination and host/QEMU qualification |
| 2026-11-05 | [FPRISC-PIN-TRIAL-43F02DC.md](2026-11-05-FPRISC-PIN-TRIAL-43F02DC.md) | Pin trial 1a09f01 -> 43f02dc (codegen 204), no-go: 3 Nov compiler bugs fixed, one new failure (qsysfail check 12 at 4 harts: spawn admission refused after dead holders, from the compact-runtime pair a7f4fd6/6a273c6, no rollback flag avoids it); QOS main does not build with its lock (since 6a273c6) and aac3edc does not compile system.fpr |
| 2026-11-06 | [EPSERVICE-REVERT.md](2026-11-06-EPSERVICE-REVERT.md) | Reverted untested ba8b176: its edit made the trusted epservice source drift from pin e8bce05a, so builds loaded the untrusted store copy and system.fpr failed 7 safety-line checks; why finishing needs re-frozen std/actor + ep first; system and qlog-routing green at fprisc 43f02dc |
| 2026-11-06 | [ZERO-OVERHEAD-OS.md](2026-11-06-ZERO-OVERHEAD-OS.md) | Assessment and ranked proposal for the OS layer: copy-on-send, per-send inbox charge, Portable doorbell syscalls, open-per-operation, per-request lease sweeps, O(n) admission, reserved-but-unused spawn memory, launch re-hashing; each mapped to a contract-preserving fix with acceptance and message-count gates |
| 2026-11-06 | [FPRISC-PIN-TRIAL-E138E65.md](2026-11-06-FPRISC-PIN-TRIAL-E138E65.md) | Pin trial 1a09f01 -> e138e65 (codegen 204), go: no new failures (146/8/9 vs baseline 145/9/9), qsysfail check 12 fixed (A64 app contexts now save d8..d15; 10/10 at 4 harts), system.fpr compiles after the epservice revert; deployed to the Pi 4B (2286 physical runtime cases, isolated preflight, install + fresh-SSH verify + HDMI + 600 s soak; rollback kept) |
| 2026-11-06 | [ZERO-OVERHEAD-OS-AMENDED.md](2026-11-06-ZERO-OVERHEAD-OS-AMENDED.md) | Amends the zero-overhead OS assessment with measurements on QOS Portable (`tests/ipcbench.fpr`, `tests/epbench.fpr`): cross-hart round trip 4,380 ns against 446 with an actor block-spin hook (QOS defines no `hal_block_spin_ns`), open-write-close 2,251 ns against 553 on a held handle, copy only matters for large payloads, `sendLinear` moves received roots only; re-ranked order (block spin, blocking C receive, descriptor table, lease sweep), Moves 2 and 7 merged into one-slab-per-message, proof-based inbox bounds deferred; call-site counts corrected |
| 2026-11-07 | [ZERO-OVERHEAD-OS-REVIEW-NOTE.md](2026-11-07-ZERO-OVERHEAD-OS-REVIEW-NOTE.md) | Corrections to the second-review addendum (b7425d5): the IPC floor, plane-dispatch check and held-handles-first hold; the same-hart round trip is wrongly compared to a cross-core floor (its floor is a context-switch pair), C1 and C10 were softened past the measurements, the original page was rewritten in place, chunked fuel was deferred without evidence, gates outgrew the two-line hook; order from here |
| 2026-11-07 | [PORTABLE-BLOCK-SPIN.md](2026-11-07-PORTABLE-BLOCK-SPIN.md) | `hal_block_spin_ns` defined for Portable images (2 µs, `QOSCFLAGS_EXTRA=-DQOS_BLOCK_SPIN_NS=0` is the comparison arm): cross-hart round trip 5,209 -> 394 ns, same-hart and idle CPU unchanged; epbench placement variance noted; doorbell, Pi and contended runs not done |
| 2026-11-08 | [C-TO-FPRISC.md](2026-11-08-C-TO-FPRISC.md) | C inventory (17,026 lines: 5,273 deps/data, 9,995 own, 1,758 tests), the mechanism/policy rule applied per file, ~3,000 lines portable now (~30%), the raw-library-unit recipe with differential tests, three prerequisite primitives for the virtio drivers, and why syscalls, EGL, UAPI constants and minimp3 stay C |
| 2026-11-09 | [PORTABLE-MESSAGE-PASSING-TARGETS.md](2026-11-09-PORTABLE-MESSAGE-PASSING-TARGETS.md) | Historical IPC/endpoint benches and a proposal to get high-volume held service operations into syscall-beating range: confirm the landed block spin, adopt held handles at hot `Svc` sites, measure then replace storage poll/sleep, then profile the remaining bookkeeping |
| 2026-11-12 | [OVERHEAD-IMPLEMENTATION.md](2026-11-12-OVERHEAD-IMPLEMENTATION.md) | Working implementation status and native storage receive checks |
| 2026-11-10 | [NATIVE-RATCHET-CEILINGS.md](2026-11-10-NATIVE-RATCHET-CEILINGS.md) | Owner decision: the `system.fpr` native instruction ratchet ceilings go from 312/67 to the measured 474 segment and 95 runtime call sites (FP-RISC `e138e65`); a known failure at every pin since 23 October, hidden in CI until the pinned compiler built again; no headroom, growth not investigated |
| 2026-11-12 | [Tang Nano QOS Native port proposal](2026-11-12-TANG-NANO-QOS-NATIVE.md) | Single-hart RV32IM boot, scheduler and atomic operations, board devices, and separately loaded applications with physical acceptance tests |
| 2026-11-09 | [ACTOR-ROUND-TRIP.md](2026-11-09-ACTOR-ROUND-TRIP.md) | Actor round trip against a null syscall (75-98 ns on M4): the Portable-hosted same-hart gap was the `$receiveLoop` trampoline that QOS app images kept on a premise that only applies to plane images (closure, apply and sized state copy per message); fprisc `qosapp-receive-loops` (3484418 loop form, afcb0a0 live-hart drain scan) takes Portable same hart 305-363 -> 168-171 ns and cross hart 448 -> 325-337 ns; check-all 145/9/9 (new failure is the pre-existing `fpr.lock` epbench pins); plan for the rest (direct handoff, small-message fast path) and why cross hart cannot meet the bar |
| 2026-11-10 | [ACTOR-ROUND-TRIP-STEPS-2-3.md](2026-11-10-ACTOR-ROUND-TRIP-STEPS-2-3.md) | Steps 2-3 of the round-trip plan on fprisc `qosapp-receive-loops`: direct handoff (e3b6c7d, same hart 168-171 -> 135-139 ns) and small flat messages carried in the ring slot (fa36d06, same hart 95-98 ns, at the null-syscall bar; cross hart 325-337 -> 203-214 ns); check-all 143/11/9, ARC.qa failed because its leaked `(Int, Int)` now rides inline (test now sends a nested pair), liveboard timeout and memory growth predate the change; open: mailbox ARC-growth coverage, bounded inboxes, cross-hart floor |
| 2026-11-10 | [BOUNDED-INBOX-INLINE.md](2026-11-10-BOUNDED-INBOX-INLINE.md) | fprisc 20ad433: bounded inboxes take the inline path, charged exactly what the ordinary path charges (same bounded 161-164 -> 112-113 ns, cross bounded 329-349 -> 287-297 ns); fprisc tests/mailbox.fpr's 3000-message leg sends nested pairs and checks arcLive held them; check-all back to 145/9/9 with ARC.qa and liveboard passing |
| 2026-11-10 | [PI-20AD433-UPGRADE.md](2026-11-10-PI-20AD433-UPGRADE.md) | Pi 4B upgraded to qos 93004f8 + fprisc 20ad433 (receive-loop form, handoff, inline small messages; ABI 22 / codegen 204 unchanged): export overlay regenerates fpr.lock (the three missing epbench pins); 2286 physical runtime cases, disk preflight (46 kept, gen 62->64), A/B Main preflight against e138e65 on the same device, install + fresh-SSH verify + HDMI + 600 s soak (RSS flat 45,124 KiB, 7.4% CPU); rollback to the 6 Nov install kept |
| 2026-11-09 | [GL-DRAWLIST-BLOCKED.md](2026-11-09-GL-DRAWLIST-BLOCKED.md) | Slice 1 of C-TO-FPRISC (GL walk/sort/stage) is blocked: raw library units (`--arc --raw --lib --export`) are RV64/RV32 only and `gfx.c` only runs on arm64/x86-64 posix hosts; a hosted FP-RISC walker would run on the app's x28 hart; `F32.sin`/`F32.cos` differ from libm on ~0.03% of yaw inputs, so byte identity needs a decision; slices 2 and 3 are host-side and share blocker 1; three ways forward ranked |
| 2026-11-10 | [LINEAR-ENDPOINTS.md](2026-11-10-LINEAR-ENDPOINTS.md) | `mods/epclient`: a linear `Endpoint` over ep v3's messages (read/write hand it back, close consumes it) plus a plain `Route` for long-lived holders; an ep v4 failed because constructor tags are per module version. `system.fpr`'s launch now closes the launcher's five endpoints, graphics attach/meshes, dungeon, terra2, Main and five tests moved; raw `ep` kept for owners and misuse tests; the lock gains the missing epbench pins; Main Profile, epproc, native boot and the endpoint legs pass, epbench unchanged |
| 2026-11-12 | [HOT-SVC-SITES.md](2026-11-12-HOT-SVC-SITES.md) | Step 3 survey: the only open-per-operation loop is the std/fs forwarder; holding its endpoints (epclient v2.0 deadline forms) saves ~2 us against ms of storage work, so not recommended; the launcher already holds its endpoints |
| 2026-11-12 | [QLOG-PAYLOAD-CACHE.md](2026-11-12-QLOG-PAYLOAD-CACHE.md) | Qlog v11: single-page payloads cached in the index (filled at append or first read), latest reads only the last match, one superblock read per read request keeps device-failure behaviour; Portable `tests/fsbench`: replay of 200 records 69.6 -> 1.16 ms, latest 69.8 -> 1.0 ms, appends unchanged; std modules recorded by hand because `fpr commit` refuses their store copies |
| 2026-11-12 | [FPRISC-PIN-TRIAL-E56633AF.md](2026-11-12-FPRISC-PIN-TRIAL-E56633AF.md) | Pin trial for FP-RISC `e56633af` (the round-trip runtime rebased onto FP-RISC main): go; `-ffixed-x27` on every RISC-V C compile for register fuel; check-all 145/9/9 (ratchet and versions now pass; failure honesty and a liveboard segfault in `g_region_cycle` reproduce on plain FP-RISC main); Portable held write 0.53x a `/dev/null` write, same-hart round trip 105-108 ns |
| 2026-11-12 | [ARCHIVED-BRANCHES-LANDED.md](2026-11-12-ARCHIVED-BRANCHES-LANDED.md) | The three archived branches applied to main (linear endpoints, register-fuel build flags, Qlog v22 payload cache) at FP-RISC pin `94efae2b`; epclient pins moved to v2.0 because a stale pin resolves from the store under strict rules; two checks stale since `81bb25c` fixed; sweep 137/17/9 before the fixes with the eight extras explained; the native instruction ratchet (490/173 against 474/95) is main's own and still red |
| 2026-11-12 | [PARALLEL-SWEEP.md](2026-11-12-PARALLEL-SWEEP.md) | `tools/sweep.py` runs check-all.sh's legs in private trees, 6 at a time: 70-75 min serial to 27.7 min with the ten red legs re-run alone (about 18 min green), same verdicts; `--since REF` runs only the legs a change can reach; an object cache (`tools/ccobj.py`) takes a warm app build from 23 s to 9-10 s with identical bytes; the compiler's own 9 s per warm build is what is left |
| 2026-11-12 | [SWEEP-MANIFEST-AND-SOL-RUNNER.md](2026-11-12-SWEEP-MANIFEST-AND-SOL-RUNNER.md) | The legs move to one manifest, `checks/legs`, with tags and `@ expect fail -- why` for the ten red legs; the runner is `checks/sweep.sol` under a pinned released Sol 0.13.1 (`./sweep`), replacing `tools/sweep.py`; `check-all.sh` is a shim for the serial form; 18.3 min at 6 workers, failures reported as expected or new; leg bodies are still bash and no check script was removed |
| 2026-11-12 | [Exokernels, microkernels, and capability-bounded memory](https://github.com/hyperswine/fprisc/blob/main/docs/research/2026-11-12-EXOKERNELS-MICROKERNELS-AND-CAPABILITY-BOUNDED-MEMORY.md) | Shared FP-RISC/QOS research and proposed file-service placement, accounting and restart experiment |
| 2026-12-21 | [QOS Native for ExtBase on RV32](2026-12-21-RISCV32-QOS-PROPOSAL.md) | Proposal for an installed SDK target, the Tang Nano 20K HDL board, Main and Terra II, with staged acceptance tests and an 8 MiB memory budget |
| 2026-12-22 | [Making the Spectre-MPU desktop respond](2026-12-22-SPECTRE-MPU-SPEED.md) | Measurement: input events from 11 s to 0.75 s on the Tang Nano 20K with a one-pass layout, word copies and an 8 KiB cache; what was tried and left out; card slots |
| 2026-12-22 | [riscv32-qos and riscv64-qos as ordinary targets](2026-12-22-NATIVE-TARGETS.md) | How it works: build and run an app on QEMU at either word size from the installed SDK; one image and kernel contract; what the SDK carries; what is left |
| 2026-12-23 | [SDK developer workflow](2026-12-23-DEVELOPER-WORKFLOW.md) | Diagnostics, typed services, asynchronous commands, reproducible tests and desktop previews |
| 2026-12-23 | [FP-RISC pin d8fd5d31](2026-12-23-FPRISC-PIN-D8FD5D31.md) | Change record: the edits the new compiler asked for, why the next SDK rebuilds every app, and what was run |
| 2026-12-25 | [Where a Spectre-MPU desktop event spends its time](2026-12-25-SPECTRE-MPU-STAGE-TIMES.md) | Measurement: clocks per instruction and time per actor for a key event, launches and idle at 72 MHz on the Tang Nano 20K |
| 2026-12-25 | [QOS release stages](2026-12-25-RELEASE-STAGES-INTENT.md) | Intent for dev through release, with evidence for SDKs, desktop builds and Native images. |
| 2026-12-25 | [Composable QOS system profiles](2026-12-25-SYSTEM-PROFILES-INTENT.md) | Resolve board features into an inspectable build plan with explicit requirements. |
| 2026-12-25 | [QOS and GUI Shell desktop performance](2026-12-25-GUI-PERFORMANCE-REPORT.md) | Measurement: startup, memory, CPU and F2 redraw timing for SDK 0.9.8, QOS main f00f6ae and GUI Shell c798b40 on x86-64 Linux with software rendering. |
| 2026-12-26 | [QOS inefficiency review](2026-12-26-QOS-INEFFICIENCY-REPORT.md) | Review: idle input polling, Spectre MPU frame and launch cost from the 25 December record, and smaller storage and host-timer items, at QOS main 0d29105c. No code changed. |
| 2026-12-26 | [A start on a disk with many files](2026-12-26-START-WITH-MANY-FILES.md) | Change record and measurement: a start with 2,000 files from 5.6 s to 0.18 s; `coreutil` v4.0 compares and splits text with the runtime, and the namespace in `epservice` v14.0 compares names with `==` |
| 2026-12-30 | [FP-RISC pin 05678455](2026-12-30-FPRISC-PIN-05678455.md) | Change record: the edits the new compiler asked for, the casts module and its trust entry, the new storage ABI baseline, why the next SDK rebuilds every app, and what was run |
| 2026-12-31 | [Native runner effects without copies](2026-12-31-NATIVE-RUNNER-EFFECTS.md) | Change record and measurement: a sound or log line in a native game copied the whole model (16 ms in Terra II); effects are folded over instead; what the frame loop still copies |
| 2027-01-01 | [ESP32-P4 on both fast cores](2027-01-01-ESP32-P4-TWO-CORES-PROPOSAL.md) | Proposal: measured concurrency today (eight fetches at once, seven take 3.5 s), what assumes one core, a design for the second core (start, atomics, one hosted lock, flash saves), the cheaper interrupt-only step, order of work and open questions |
| 2027-01-03 | [Actors for everything above the HAL](2027-01-03-ACTORS-ABOVE-HAL-INTENT.md) | Intent: one symmetric typed-actor system above the HAL, the HAL boundary, sound, log, compile and clock owners, priorities for services, polling replaced by wakes, supervision, WCET prerequisites, and rollout with open questions. Amended the same day: the ESP32-P4 server kernel is in scope, with network, files, time and board-monitor owners over the existing C and steps P1 to P4 |
| 2026-12-18 | [Real apps](2026-12-18-REAL-APPS.md) | Direction: each desktop app is its own repository and SDK project with public imports and declared grants; the API the six onboard apps need, the order of the work, and developing apps on QOS itself |
| 2026-12-16 | [WSL 2 x86-64 actor messaging](2026-12-16-WSL-X64-IPC.md) | Two-hart round trips and 16 KiB relays on Ubuntu |
| 2026-12-15 | [Linux x86-64 actor messaging](2026-12-15-LINUX-X64-IPC.md) | Two-hart QOS Portable round trips and 16 KiB relays, with five samples and tested revisions |

- [Core builds and packages in Sol](2026-11-13-CORE-SOL-BUILDS.md) documents the contributor command, Main builder, native bundles and optional Pi daemon.
- [Pi 4B candidate on FP-RISC 0.14.0](2026-11-15-PI-FPRISC-0.14.0-CANDIDATE.md): pin 566870c3 and the weak-reference fix build and pass isolated checks on the device; install held, with the steps a full migration needs.
- [Native compiler daemon and the Sol-only Pi SDK](2026-11-15-NATIVE-COMPILER-DAEMON.md): `qos-fprd` (tools/fprd/QosFprd.hs) replaces fprd.py and the Python runner with the same protocol and service commands; the SDK packages it (`--daemon`, `compiler_daemon: true`) and strips by rename; debian:trixie is the builder; steps 1-3 of the 0.14.0 migration, checked on macOS and in the container, not on the Pi.
- [Pi 4B on FP-RISC 0.14.0: installed](2026-11-15-PI-FPRISC-0.14.0-INSTALL.md): ABI 24 host, Main and six apps, the native-daemon SDK and the migrated disk installed with rollback; Sol qualification drivers (127 passed, 12 skipped, 0 failed), Main soak with keys, installed soak, identical HDMI frames; SDK library-name, rpath and PATH faults fixed; portableshutdown and qsys left out (std safety rot at this pin).
- [Spectre Native application parity and timing](SPECTRE-NATIVE-PARITY-AND-TIMING.md) covers the Notes milestone, version triple and first cycle-bound experiment.
- [Portable Sol sessions and Spectre bring-up](2026-11-15-PORTABLE-SOL-AND-SPECTRE.md): app defaults, guest filesystem contract and first RV32 timer probe.
- [Device classes: plugging a driver into any backend](2026-11-18-DEVICE-CLASSES.md): proposal. Block storage is implemented four times (virt, Portable, two Spectre images) and a new class touches five places; it proposes one declaration per class (generated C ops, FP-RISC signatures, conformance test), instance-addressed device-table entries, Portable `qos_hal_t` members generated per class, and a `board.toml` per board, in six checked steps starting with block.
- [Spectre-84: the four first spikes](2026-11-18-SPECTRE-84-SPIKES.md): System.qa builds for RV32 unchanged (1.36 MB FP-RISC + 0.27 MB C before linking, under the 2 MiB SD slot); the 31-bit hazard is time (`Sys.mtime` wraps every 107 s); on fprisc-84 the BL616 drops board-to-host bytes only when a single host write is large (writes of at most 24 B, 3 ms apart, are clean at full board rate); the SD boot ROM patches into the qualified bitstream (identity patch byte-identical, new build id answered).
- [The BLOCK class and board manifests](2026-11-18-BLOCK-CLASS-AND-BOARDS.md): one set of block primitives over per-driver ops (virtio, SD-over-SPI, a RAM reference driver), device tables generated from `bsp/BOARD/board.json` by `tools/board.sol` (devices.c gone); found `blkFlush 0` in QLog, missing libgcc in native links, and no runner for native fixtures (`tools/native-fixtures.sol` added); checked on QEMU virt (fixtures, System.qa launcher, a process image) and on Spectre-84 (warm, check-two).
- [qlink: the UART link to the host](2026-11-18-QLINK.md): one framed, CRC-checked, escaped stream with channels and go-back-N (hal/link), `tools/qhost` (attach, script), Spectre-84 console over it (`SPECTRE_CONSOLE=qlink`); lossy-wire unit test passes; board soak 996,890 bytes at 8,541 B/s with no loss or errors, a raw 03 in a command does not reset the core; the RV32 `Sys.mtime` wrap panics storage calls after about 107 s (M5).
- [Millisecond deadlines](2026-11-18-MILLISECOND-DEADLINES.md): FP-RISC `Sys.uptimeMs` and `std/actor` deadlines in milliseconds (RV32 microseconds wrapped after 107 s); 19 frozen store modules re-versioned above it, `blkWaitInbox` in milliseconds, `fprisc.lock.json` at `b8a29c82`; a lock-driven cascade missed three versions only reachable through older pins (re-pin from reachability); Portable, QEMU fixtures and a Spectre-84 session past 2 minutes check; qlink sessions gained a HELLO nonce, the board drains its receive FIFO while sending, and it stops sending when no host is listening while qhost says BYE and waits for silence before closing (the documented BL616 wedge: reopening the UART while the FPGA transmits); reconnects after abandoned or killed streams pass on the board.
- [qlink devices](2026-11-18-QLINK-DEVICES.md): M4. UART.qa over a console class (16550 driver shared by virt and Portable); input, clock, host-file and audio classes; qlink as a transport (`qlink_port`, Simple-Risc and 16550 backends) carrying all five, with flow control by refusal instead of drops; `bsp/virt-qlink`; qhost serves clock, files and audio. Checked on QEMU (`tools/qlink-qemu-check.sol`: devices kernel, System.qa launcher over qlink) and on Spectre-84 (date, host files, refusal of `..`, beep, keys).
- [System.qa on RV32](2026-11-18-RV32-SYSTEM.md): M5. `make native XLEN=32 QOS_BOARD=virt32` boots System.qa unchanged on qemu-system-riscv32 (1.20 MB); C stand-ins for the rv64-only raw units; FP-RISC software sqrt; RV32 process images (ELF32 relocations, 4-byte words) with the word size in the native ABI identity so a wrong-width image is refused; Timer.qa, `/services/clock` and app clocks in milliseconds (the launcher clock went negative after 107 s); QLog hashes RV32-safe in the pinned versions; a missed microsecond literal in leaseslots. `tools/native-image-check.sol` passes on rv32 and rv64.
- [System.qa on Spectre-84](2026-11-19-SPECTRE-SYSTEM.md): M6, first part. System.qa boots from SD on the Tang Nano (fprisc-84), opens the SD QLog, takes its permission answers over qlink and runs the TUI launcher; `SPECTRE_IMAGE=system`, `system/hal.c`, `nonet` driver, qlink console backlog. The memory: a small-memory runtime profile for 8 MiB; UART.qa and the keyboard endpoint kept every turn's garbage as hand-written receive loops (about 100 KB/s idle, on every platform) and now run as `Sys.loop`; idle network and launcher polling slowed or stopped. Open: batched message-slab release, process images on the board, power-cycle boot. 2026-12-24: the image outgrew its 2 MiB slot, why, and the fix.
- [MVU alignment pointer](2026-11-26-MVU-ALIGNMENT-INTENT.md): points to FP-RISC's 26 November MVU review and intent; for QOS, SDK 0.7.0 with `D.Log` and key names, shared `std/keys`, `AS.run` without callbacks, and typed commands for process, policy and runtime stats. Not implemented yet.
- [The shared app loop takes application callbacks](2026-11-26-APP-LOOP-CALLBACKS.md): owner decision for MVU step 3: `AS.run` keeps its `update`/`view` arguments and the "never accepts an application callback" rule is changed; first-Resize commands are issued and the status comes from `view`, as in the SDK adapter; `tests/apprun.fpr` holds; `tests/appsession.fpr` panics on unmodified `main` at FP-RISC `f607eb59`.
- [Pi 4B runs the Main GUI shell from the SDK 0.6.1 app](2026-11-27-PI-GUISHELL-SDK-0.6.1-INSTALL.md): host, `qos-guishell` app, onboard apps and Editor compiler SDK all at the SDK 0.6.1 pair (ABI 24.262), installed with rollback after a full SD-card image backup; four compiler-SDK faults fixed (stale selftest pin, `$(FPRC) sol` on the Editor entry, `-O1`, bundled-library runpaths).
- [Pi 4B: the rest of the SD card becomes /data](2026-11-27-PI-DATA-PARTITION.md): the installed Pi got a 57 GB `/data` (QOS state moved there, root 83% -> 34%); the image now does the same on first boot (`S05qosp-data`, e2fsprogs, fstab bind mount). **Untested on a fresh card: test with a spare SD card first.**
- [Pi 4B: the Files freeze fixed by an SDK 0.6.1 runtime hotfix (28 November)](2026-11-28-PI-DROP-PARK-HOTFIX.md): the freeze was an FP-RISC runtime double free (`fpr_drop_park`, fixed in fprisc `e5639cef`); the Pi's host and shell were rebuilt from the SDK 0.6.1 pair with only that fix (ABI unchanged) and installed with rollback after a full image backup.
- [Opening the Editor no longer panics the shell (28 November)](2026-11-28-QSYS-ACTOR-COMPARISONS.md): `qsys` compared actor handles with `> 0`, which FP-RISC's exact `Int` refuses ("Int: expected Int or BigInt"); handles are now compared with `==`/`!=` only (the `qsys` part of `1802d24`).
- [Pi 4B: the shell with the Editor fix (28 November)](2026-11-28-PI-EDITOR-FIX-INSTALL.md): only `app.qa` moved (`72d216fe…` -> `c5e9897f…`), the drop-park hotfix build plus the `qsys` actor-comparison fix; installed with rollback, ready and idle after a restart.
- [Desktop apps as files: /apps/<Name>.qa](2026-11-27-APPS-AS-FILES.md): the SDK ships no app archives. Each app is `desktop/<Name>/`, built on its own by `tools/desktop-apps.sol` and added to a new disk one at a time as an ordinary file (`tools/desktop-disk.sol`, SDK `qos disk add`). The GUI shell lists `/apps/` and launches an app by reading its file over the namespace and attaching the image. Files is now the app `/apps/Files.qa`. Also fixes qsys file actors comparing opaque actor handles with `> 0`, which panicked the host on the first file close.
- [Apps as files, ported onto main (29 November)](2026-11-29-APPS-AS-FILES-PORT.md): the `apps-as-files` branches (qos, qos-guishell) take main; the SDK `qos` tool's disk add/create/install rewritten in main's pipeline style and tested on new and legacy disks; main's `scanGo` lost its head stop (fixed on main, 70cecc4); the profile build is blocked by the `sol/lib/json` breakage, so the GUI path was not rerun.
- [qos's Sol tools run on the fprisc checkout's Sol (29 November)](2026-11-29-SOL-TOOLS-ON-FPRISC-MAIN.md): `./qsol` runs any qos Sol script (and its child steps) with the checkout's `fpr` as Sol; `./qbuild` and `./sweep` go through it; 63 statements become `>!`, prelude-name clashes renamed, the JSON library vendored and made safe, `mkmesh` strict-F64; `fpr check` clean on all 91 non-buildroot scripts.
- [The Sol tools without shell launchers (29 November)](2026-11-29-NO-SCRIPT-LAUNCHERS.md): `./qsol`, `./qbuild` and `./sweep` are gone (the Sol-only policy refuses shell); run `$FPRISC_ROOT/fpr sol tools/qbuild.sol`; child steps use `K.solCommand` (`$SOL`, else the checkout's `fpr sol`); the Pi's `S05qosp-data` hook is the one file the policy still refuses.
- [QOS Native builds again: the HAL without Word (30 November)](2026-11-30-NATIVE-WORD.md): the four raw rv64 HAL units move from FP-RISC's retired `Word` to `I64`/`I32`; `hal/virt/rtshim.c` supplies the I32 adapters and `strlen` fprisc 0.17.0's `machine/virt` lacks; `plic`, `virtio` and `netpolicy` are native fixtures and CI builds and boots rv64 kernels. rv32 builds but stops at storage admission (older fault).
- [A native runner for std/game apps (2 December)](2026-12-02-NATIVE-GAME-RUNNER.md): `tools/native-game.sol` builds a std/game app as a plain executable with no QOS; `native/mods/gamerun.fpr` is the runner (one frame loop, file-backed storage) over the host gfx and sound tiers; Dungeon runs unchanged; Linux, sound and Terra II not done.
- [Capabilities, effects and linear handles for QOS drivers (4 December)](2026-12-04-DRIVER-CAPABILITIES-INTENT.md): intent, no code. MVU apps keep their `Cmd` model; drivers adopt FP-RISC capability coeffects: register windows as `Cap.Mmio` (no `Addr.ofI64` literals), IRQ lines claimed into linear handles, phase-typed DMA buffers (`DmaBuf Cpu`/`DmaBuf Device`), device faults as an effect whose policy System.qa installs, and an `Mmio` effect for fixture-tested and traced builds. Boards supply named hardware via `bsp/<board>/board.json`. Depends on fprisc #144/#145, profile gating and typed actors, plus zero-cost handlers in Builtin (not yet proposed). First target: a virtio-blk actor over `hal/virt/virtio.fpr`.
- [QOS cleanup backlog (6 December)](2026-12-06-QOS-CLEANUP-BACKLOG.md): working note. Survey items with paths and counts (blanket `unsafe`, compatibility layers, pin sprawl, stale references, small items), the decisions taken, and which cleanup PR (A-E) addresses each.
- [HAL table generation plan (6 December)](2026-12-06-HAL-TABLE-GENERATION-PLAN.md): plan only. Generating `qos_hal_t`'s device members from the driver declarations; options, the recommended order and the Mac and Pi checks. A versioned ABI change, so no code yet.
- [Pi 4B Main on HDMI and resource check (7 December)](2026-12-07-PI-MAIN-RESOURCE-CHECK.md): owner-confirmed display, app launches, CPU, memory, I/O and remaining boot issues.
- [Functional qsh proposal (15 December)](2026-12-15-QSH-FUNCTIONAL-SHELL-PROPOSAL.md) covers pure pipelines, explicit system operations, scoped grants and shared Terminal, Editor and WASI semantics.
- [qsh to wasm32 WASI on Portable (7 December)](2026-12-07-QSH-WASM32-WASI.md): compiler, bounded FP-RISC interpreter host and Mac/Pi execution parity.

Pages that were added without an index entry (indexed 6 December 2026):

- [qos.toml: the project manifest (29 October)](2026-10-29-QOS-TOML.md): the implemented subset of `qos.toml`.
- [Pi 4 string-scan compiler upgrade (31 October)](2026-10-31-PI-STRING-SCAN-UPGRADE.md): deployment record.
- [QOS Portable SDK 0.3.1 release (2 November)](2026-11-02-PORTABLE-SDK-0.3.1-RELEASE.md): release record.
- [QOS Portable SDK 0.4.0 (2 November)](2026-11-02-PORTABLE-SDK-0.4.0-RELEASE.md): release record.
- [Pi 4 compact-runtime compiler upgrade (4 November)](2026-11-04-PI-COMPACT-RUNTIME-UPGRADE.md): deployment record.
- [Replaced-script cleanup (13 November)](2026-11-13-REPLACED-SCRIPT-CLEANUP.md): superseded by the Sol-only cutover below; keeps the removed-script to replacement table.
- [Sol-only main branch (13 November)](2026-11-13-SOL-ONLY.md): the cutover that removed every repository Python and shell script, and what has no Sol replacement yet.
- [QOS overhead elimination plan (24 November)](2026-11-24-OVERHEAD-CLEANUP-PLAN.md): the plan behind the overhead cleanup passes.
- [Deadline receives for QOS (24 November)](2026-11-24-TIMED-RECEIVE.md): `Sys.receiveUntil`, `Sys.receiveFromUntil` and `Sys.waitInbox`.
- [Release modules commit cleanly again (25 November)](2026-11-25-FPR-COMMIT-CLEAN.md): `tools/release-modules.sol` and the CI check.
- [QOS simplification review (27 November)](2026-11-27-SIMPLIFICATION-REVIEW.md): architectural review and batches; batch 1 landed.

## 6 December follow-up: outstanding work

- [Native Main, Shell.qa, Editor.qa and Server.qa intent](2026-12-06-NATIVE-MAIN-SHELL-AND-SERVER-INTENT.md)
- [App paths and v1.0 use intent](2026-12-06-APP-PATHS-AND-RELEASE-USE-INTENT.md)
- [Remaining consolidation review](2026-12-06-REMAINING-CONSOLIDATION-REVIEW.md)

## 7 December

- [Style and safety audit](2026-12-07-STYLE-AUDIT.md): catalogue of pre-v1 style, safety and staleness findings in this tree; no code was changed.

## 10 December

- [The native runner reconciled with Terra II's copy](2026-12-10-NATIVE-RUNNER-RECONCILED.md): Terra II's safety edits to `native/mods/gamerun`, `sfx` and `gamehost` merged into QOS (QOS kept for coreutil, scene2d, fontm and the host C); the runner names `mods/gameclock` through `FPR_PATH`, so `sync-native` works again.

## 11 December

- [QOS Files contract review](2026-12-11-FILES-CONTRACT-REVIEW.md): conditional saves, bounded reads and scoped listings, typed outcomes, and shared Editor/Shell acceptance tests.

## 13 December

- [Typed actor handles in QOS and the shell](2026-12-13-TYPED-ACTOR-HANDLES.md): requests that carry their own Reply, which timed call to use, why older app images are refused, and the new module versions.

## 15 December

- [QOS architectural constitution and review](2026-12-15-QOS-ARCHITECTURAL-CONSTITUTION.md) records the intent to build on actors, URL-addressed files and `.qa` packages, with seven steps and an independent service test.

## 18 December

- [Real apps: every desktop app is its own SDK project](2026-12-18-REAL-APPS.md): the owner's direction that apps live in their own repositories and build with the SDK alone; Clock moved first (`qos-clock`, SDK 0.7.0); `qos/ui`, URL grants and a compilation service come next.

## 19 December

- [Folder-independent desktop builds](2026-12-19-FOLDER-INDEPENDENT-BUILDS.md): why `qos build` gave different `.qa` bytes in different folders (the generated adapter imported the app by absolute path, and the adapter's hash is the image's module hash), the relative-path fix, and `tools/reproducible-build-check.sol`.
- [Typed resource sessions across local and remote providers](2026-12-19-RESOURCE-SESSIONS-PROPOSAL.md) — proposal for direct sessions, FPRLive mounts and storage providers.
- [Every program and test compiles in CI](2026-12-19-QA64-CORPUS-CHECK.md): `tools/corpus-check.sol` and the `qa64-corpus` job compile all of `programs/` and `tests/` for QOS Portable; before it, CI checked only the SDK modules and a few services.
- [Linux SDKs again](2026-12-19-LINUX-SDK.md): `linux-sdk.yml` builds the pinned compiler itself (fprisc packaging/linux, libraries bundled) and then the arm64 and x86-64 SDKs; the stager ships the compiler's `lib/`, and the runtime packages to install on Debian.
