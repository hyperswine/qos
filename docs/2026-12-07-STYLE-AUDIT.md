# Style and safety audit · 7 December 2026

Kind: catalogue only. No code was changed in the audit, and this pull request adds documentation only. It is the per-repo extract of a survey of the hyperswine fpr/Sol trees (ARI-53), measured against fprisc's own style docs.

Scanned from this repo's origin default branch at `406693a6c557` (`406693a6c557fbaec5bc3207d72457f308d195d0`), 6–7 December 2026, Australia/Sydney (AEDT, UTC+11).

## Summary

QOS is the largest application tree in the scan: **826** findings (109 high, 267 med, 450 low) across 333 `.fpr` and 92 `.sol` files.

Unsafety dominates the library and the desktop apps. There are **1,559** explicit `: unsafe` signatures and **178** blanket headers, against only **68** measures and **73** preconditions. Only **8** of 333 `.fpr` files opt into `profile base, effects.`, and the scanner found **no** `| effect`, `| coeffect` or `| pure` annotations.

Several items are cheap to fix and already refused by the toolchain: **24** uses of `intMax` (which `fpr commit` rejects), and **18** in-tree pins of `epservice` v4.0 (`#436f6063`) while `versions.db` already has v5.0 (`7d698506`). The Linux SDK workflow at `.github/workflows/linux-sdk.yml:49` still downloads the fprisc **0.17.0** release, although `fprisc.lock.json` pins 0.18.0 (`84102710…`). `core/trusted-modules.txt` still has **16** path entries (including `svc`, which has no importers, and a pinned `std/actor` store blob).

Helpers are copied rather than shared: `and2` is defined in 12 files, `strEq` and `or2` in 10 each, even though `programs/mods/coreutil.fpr` exists. There are 60 hand-rolled list walks (for example `appkit.fpr`'s `withKind`, which is `List.map`, and `clockapp.fpr`'s `count` / `take`) and 69 counting loops. Twelve hand-recursive receive loops live in tests and benches.

| severity | findings |
|---|---|
| high | 109 |
| med | 267 |
| low | 450 |
| **total** | **826** |

| category | high | med | low | total |
|---|---|---|---|---|
| `deprecated` | 24 | 0 | 0 | 24 |
| `stale-pin` | 1 | 4 | 14 | 19 |
| `trusted-reliance` | 0 | 1 | 0 | 1 |
| `unsafe-blanket` | 42 | 7 | 129 | 178 |
| `unsafe-sig` | 0 | 63 | 55 | 118 |
| `actor-loop` | 0 | 0 | 12 | 12 |
| `hand-recursion` | 0 | 46 | 14 | 60 |
| `hand-loop` | 0 | 0 | 69 | 69 |
| `effects-coverage` | 0 | 1 | 0 | 1 |
| `duplicate-helper` | 42 | 141 | 0 | 183 |
| `dead-code` | 0 | 0 | 74 | 74 |
| `long-function` | 0 | 4 | 14 | 18 |
| `hal-names` | 0 | 0 | 51 | 51 |
| `bool-case` | 0 | 0 | 17 | 17 |
| `naming` | 0 | 0 | 1 | 1 |

Scanner totals for this repo (line or file counts, not finding rows):

| measure | count |
|---|---|
| `.fpr` files | 333 |
| `.sol` files | 92 |
| Explicit `: unsafe` signatures | 1559 |
| Files on `profile base, effects.` | 8 |
| `measure` lines | 68 |
| Precondition lines | 73 |
| `|>` pipeline lines | 400 |
| `error` calls | 529 |
| Bare HAL name lines | 1104 |
| Two-arm Bool `case` lines | 204 |
| Headerless `.fpr` files | 148 |

## Style basis

The ideal style is taken from fprisc's own docs and from its best-written modules (`core/prelude.fpr`'s blessed list schemes, `std/list.fpr`'s measured range schemes). These pages live in [hyperswine/fprisc](https://github.com/hyperswine/fprisc):

| Source | Rule |
|---|---|
| [`docs/archive/2026-09-02-DESIGN_PATTERNS.md`](https://github.com/hyperswine/fprisc/blob/main/docs/archive/2026-09-02-DESIGN_PATTERNS.md) §5 | Recursion schemes and `\|>` wherever possible. Explicit recursion is the exception and should be justifiable on the spot. Prefer builtin composition; do not spam helpers. |
| DESIGN_PATTERNS §2–§4, §6 | Data-last argument order so values pipe; one config record with `Module.defaults`; MVU, with effects as data returned from `update`; `Str.*` over bare HAL names (D1, proposed); one spelling per operation (D2). |
| [`docs/2026-11-29-STYLE-SWEEP.md`](https://github.com/hyperswine/fprisc/blob/main/docs/2026-11-29-STYLE-SWEEP.md) | Receive loops belong on `Sys.loop`; two-arm Bool `case` becomes `if`; drop blanket `unsafe module.` headers; replace prelude aliases with std. |
| [`docs/2026-09-19-PROFILES.md`](https://github.com/hyperswine/fprisc/blob/main/docs/2026-09-19-PROFILES.md) | `unsafe base.` is the blanket marker; `profile base, effects.` turns on effects and coeffects; a file with no header is Base. |
| [`docs/2026-11-29-PRECONDITIONS-SWEEP.md`](https://github.com/hyperswine/fprisc/blob/main/docs/2026-11-29-PRECONDITIONS-SWEEP.md) | Turn argument-validation `Err` into preconditions; replace `unsafe` structural walks with `measure`. |
| [`docs/2026-12-02-SURFACE-ERGONOMICS-IMPACT-ANALYSIS.md`](https://github.com/hyperswine/fprisc/blob/main/docs/2026-12-02-SURFACE-ERGONOMICS-IMPACT-ANALYSIS.md) | Prefer measured `List.foldRange` / `mapRange` / `buildRange` (and the planned `Int.foldRange` / `Int.times`) over hand loops. |
| [`docs/2026-11-25-STDLIB-DEPRECATIONS.md`](https://github.com/hyperswine/fprisc/blob/main/docs/2026-11-25-STDLIB-DEPRECATIONS.md), `compiler/Infer/Builtins.hs:86` | Deprecated std module aliases were removed in v0.17.0. `intMax` / `intMin` are refused in new commits (Int is arbitrary-precision in v1.0). |

## Findings

Findings are grouped by category, then by severity. A category with 40 or fewer rows is shown in full; larger ones give the count and the highest-severity examples. Every count below was taken from the audit tables; nothing was invented.

### `deprecated` (24: 24 high)

Constructs `fpr commit` refuses, or std aliases removed in v0.17.0 (see fprisc `docs/2026-11-25-STDLIB-DEPRECATIONS.md`).

Default suggested fix: Import the replacement named in STDLIB-DEPRECATIONS

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `programs/mods/appclient.fpr:132` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/apppolicy.fpr:36` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/apppolicy.fpr:88` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/appsession.fpr:71` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/editapp.fpr:811` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/editorpolicy.fpr:35` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/filepolicy.fpr:21` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/filepolicy.fpr:26` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/policytext.fpr:8` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/preferencecontrol.fpr:81` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/preferencestore.fpr:50` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/qsys.fpr:483` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/timer.fpr:45` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `programs/mods/timer.fpr:89` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/editorstate.fpr:100` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/filepolicy.fpr:51` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/leaseslots.fpr:32` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/leaseslots.fpr:50` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/leaseslots.fpr:52` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/leaseslots.fpr:53` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/leaseslots.fpr:58` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/leaseslots.fpr:61` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/leaseslots.fpr:62` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |
| `tests/preferences.fpr:98` | high | `intMax` is deprecated (Int is arbitrary-precision in v1.0); `fpr commit` refuses it | Name the bound the code means (or drop it: Int no longer overflows) | S |

### `stale-pin` (19: 1 high, 4 med, 14 low)

A pin or toolchain version older than the one the repo (or versions.db) already knows about.

Default suggested fix: Repin to the newest version with tools/fpr-lock.sol (cascade)

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `.github/workflows/linux-sdk.yml:49` | high | Linux SDK job downloads the fprisc 0.17.0 release while fprisc.lock.json / qrepo pin 0.18.0 (841027…) | Move the job to the 0.18.0 release (and its COMPILER_SHA) or derive the version from the lock | S |
| `programs/mods/qsys.fpr:56` | med | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `programs/mods/services.fpr:5` | med | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `programs/mods/sysep.fpr:40` | med | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `programs/system.fpr:81` | med | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/apppolicy.fpr:9` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/editorpolicy.fpr:11` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/editorpolicyprocess.fpr:11` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/editorstate.fpr:11` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/epbench.fpr:16` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/epecho.fpr:22` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/epmemory.fpr:5` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/filelazy.fpr:4` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/filepolicy.fpr:7` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/nativesave.fpr:8` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/preferences.fpr:14` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/storagebudgets.fpr:8` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/storagedeadlines.fpr:10` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |
| `tests/storageprotocol.fpr:14` | low | pins `epservice` v4.0 (#436f6063) while versions.db has v5.0 | Repin to the newest version with tools/fpr-lock.sol (cascade) | S |

### `trusted-reliance` (1: 1 med)

The file or list is trusted by path, not by proof. A root check under fpr 0.18 reports unsafety that the trust list currently hides.

Default suggested fix: Add measures/preconditions so they are proved, or explicit `: unsafe` signatures; then drop the module from approvedLibraries

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `core/trusted-modules.txt:1` | med | 16 path entries still give import trust (fontm, svc, ep, timefmt, timer, tui, uart, std/fs, manifest, qaimg, qar, qlog, std/loader, std/storage, epservice, a pinned std/actor store blob) | Prove each module (measures/explicit unsafe sigs) and delete its entry; retire svc first (no importers) | L |

### `unsafe-blanket` (178: 42 high, 7 med, 129 low)

A file-level `unsafe program/module/base/extbase` header marks every binding unsafe and hides real unsafety (STYLE-SWEEP, PROFILES).

Default suggested fix: Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures

This category is too large for a full table here. Showing 32 examples (20 of 42 high, 7 of 7 med, 5 of 129 low). 146 further sites are counted in the summary table.

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `desktop/Clock/clock.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `desktop/Disk/disk.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `desktop/Editor/editor.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `desktop/Files/files.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `desktop/Logs/logs.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `desktop/Terminal/terminal.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/app.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/build-integrated.sol:14` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/wcet-leaf/analyse.sol:4` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/wcet-leaf/board.sol:4` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/wcet-leaf/build.sol:8` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/wcet-leaf/leaf-lib.sol:2` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/wcet-leaf/stress/board.sol:4` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/wcet-leaf/stress/progress/analyse.sol:4` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/boot/wcet-leaf/stress/summary.sol:4` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `hal/spectre/actors/vfs/app.fpr:1` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `native/gamehost.fpr:2` | high | Blanket `unsafe base.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `native/mods/gamerun.fpr:36` | high | Blanket `unsafe module.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `native/mods/sfx.fpr:22` | high | Blanket `unsafe module.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `programs/main.fpr:3` | high | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tools/desktop-counter.fpr:2` | med | Blanket `unsafe module.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tools/native-fixtures.sol:13` | med | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tools/pi4/main-soak.sol:13` | med | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tools/pi4/soak.sol:9` | med | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tools/qos/host.fpr:2` | med | Blanket `unsafe base.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tools/qsh-wasi/compile.fpr:2` | med | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tools/qsh-wasi/portable.fpr:2` | med | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `native/tests/sound.fpr:6` | low | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `native/tests/storage.fpr:5` | low | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tests/appa.fpr:5` | low | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tests/appb.fpr:4` | low | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |
| `tests/appidnative.fpr:1` | low | Blanket `unsafe program.` marks every binding unsafe and hides real unsafety | Move to `profile base, effects.` and give only the genuinely unsafe functions explicit signatures | M |

### `unsafe-sig` (118: 63 med, 55 low)

Functions that carry an explicit `: unsafe` signature. Prefer a `measure` or precondition so the checker can prove the function, or a measured std scheme.

Default suggested fix: Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme

This category is too large for a full table here. Showing 15 examples (, 10 of 63 med, 5 of 55 low). 103 further sites are counted in the summary table.

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `apps/cli.fpr:3` | med | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `apps/hello.fpr:3` | med | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `apps/hello_proc.fpr:11` | med | 9 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `apps/monitor.fpr:3` | med | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `hal/spectre/actors/boot/apps/pendulum.fpr:2` | med | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `hal/spectre/actors/boot/apps/ping.fpr:2` | med | 2 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `hal/spectre/actors/boot/apps/pong.fpr:2` | med | 2 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `hal/spectre/actors/boot/apps/spin.fpr:2` | med | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `hal/spectre/actors/boot/wcet-leaf/leaf.fpr:2` | med | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `hal/virt/netpolicy.fpr:22` | med | 6 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `tests/admissionnative.fpr:47` | low | 2 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `tests/arcaudit.fpr:10` | low | 10 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `tests/blockservice.fpr:24` | low | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `tests/disknative.fpr:3` | low | 2 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |
| `tests/diskstallp.fpr:24` | low | 1 function(s) carry explicit `: unsafe` signatures (first at this line) | Give each a `measure`/precondition so the checker proves it, or move it behind a measured std scheme | M |

### `actor-loop` (12: 12 low)

A hand-recursive `receive` loop. STYLE-SWEEP puts the turn function on `Sys.loop`.

Default suggested fix: Put the turn function on `Sys.loop` (STYLE-SWEEP)

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `tests/bench-saturate.fpr:19` | low | `ponger` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/bench-sparse.fpr:16` | low | `ponger` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/bench-unrelated.fpr:15` | low | `ponger` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/ipcbench.fpr:29` | low | `ponger` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/ipcbench.fpr:40` | low | `sink` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/ipcbench.fpr:41` | low | `relayCopy` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/ipcbench.fpr:42` | low | `relayMove` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/mainreliability.fpr:12` | low | `hung` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/qsysfail.fpr:143` | low | `collectN` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/storagedeadlines.fpr:18` | low | `hung` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/storageprotocol.fpr:36` | low | `hung` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |
| `tests/storerace.fpr:27` | low | `collect` is a hand-recursive receive loop | Put the turn function on `Sys.loop` (STYLE-SWEEP) | S |

### `hand-recursion` (60: 46 med, 14 low)

A list walked by explicit recursion (`Nil` / `::`) where a fold, map, filter or measured scheme fits (DESIGN_PATTERNS §5).

Default suggested fix: Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified

This category is too large for a full table here. Showing 15 examples (, 10 of 46 med, 5 of 14 low). 45 further sites are counted in the summary table.

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `apps/hello_proc.fpr:41` | med | `lenAcc` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/dungeon.fpr:399` | med | `slotRow` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/appkit.fpr:80` | med | `withKind` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/appkit.fpr:91` | med | `lnRev` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/clockapp.fpr:29` | med | `take` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/coreutil.fpr:98` | med | `listAppend` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/coreutil.fpr:100` | med | `listLen` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/editbuf.fpr:36` | med | `take` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/editbuf.fpr:38` | med | `dropN` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `programs/mods/ep.fpr:247` | med | `cat` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `tests/bigarena.fpr:4` | low | `sum` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `tests/blocklifecycle.fpr:32` | low | `fill` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `tests/deep.fpr:3` | low | `build` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `tests/deep.fpr:4` | low | `sum` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |
| `tests/matrixkpd.fpr:10` | low | `range` walks a list by explicit recursion (Nil / ::) | Express as `List.fold`/`List.map`/`filter` (or a measured scheme); keep explicit recursion only when justified | S |

### `hand-loop` (69: 69 low)

A hand-rolled counting loop (`i + 1` against a bound). Prefer measured `List.foldRange`/`mapRange` or the planned `Int.foldRange`.

Default suggested fix: Use `List.foldRange`/`mapRange` (measured) or the planned `Int.foldRange`

This category is too large for a full table here. Showing 5 examples (, 5 of 69 low). 64 further sites are counted in the summary table.

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `apps/hello_proc.fpr:24` | low | `lineEnd` is a hand-rolled counting loop (i + 1 against a bound) | Use `List.foldRange`/`mapRange` (measured) or the planned `Int.foldRange` | S |
| `hal/spectre/actors/boot/app.fpr:9` | low | `space` is a hand-rolled counting loop (i + 1 against a bound) | Use `List.foldRange`/`mapRange` (measured) or the planned `Int.foldRange` | S |
| `hal/spectre/actors/boot/app.fpr:14` | low | `soakRun` is a hand-rolled counting loop (i + 1 against a bound) | Use `List.foldRange`/`mapRange` (measured) or the planned `Int.foldRange` | S |
| `hal/spectre/actors/boot/app.fpr:64` | low | `leadDigits` is a hand-rolled counting loop (i + 1 against a bound) | Use `List.foldRange`/`mapRange` (measured) or the planned `Int.foldRange` | S |
| `hal/spectre/actors/boot/build-integrated.sol:56` | low | `leading` is a hand-rolled counting loop (i + 1 against a bound) | Use `List.foldRange`/`mapRange` (measured) or the planned `Int.foldRange` | S |

### `effects-coverage` (1: 1 med)

How many files opt into `profile base, effects.` and how many effect, coeffect or pure annotations exist.

Default suggested fix: Move libraries to the effects profile and annotate effects/coeffects, narrowest first

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| (repo) | med | 8 of 333 .fpr files are on `profile base, effects.`; 0 effect/coeffect/pure annotations in total | Move libraries to the effects profile and annotate effects/coeffects, narrowest first | L |

### `duplicate-helper` (183: 42 high, 141 med)

The same top-level name is defined in three or more non-test files. Some hits are sibling modules that share an API name (`open`, `stop`); treat the raw count as an upper bound.

Default suggested fix: Keep one definition in a shared module (or use the std/prelude one) and import it

This category is too large for a full table here. Showing 30 examples (20 of 42 high, 10 of 141 med). 153 further sites are counted in the summary table.

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `apps/hello_proc.fpr` | high | `and2` is defined in 12 files: apps/hello_proc.fpr, programs/mods/coreutil.fpr, programs/mods/ep.fpr, programs/mods/fprlive.fpr, programs/mods/graphics.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `desktop/Clock/clock.fpr` | high | `appMain` is defined in 6 files: desktop/Clock/clock.fpr, desktop/Disk/disk.fpr, desktop/Editor/editor.fpr, desktop/Files/files.fpr, desktop/Logs/logs.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/app.fpr` | high | `command` is defined in 11 files: hal/spectre/actors/boot/app.fpr, hal/spectre/actors/boot/board-lib.sol, tools/buildroot/board/qosp/post-build.sol, tools/native-rt.sol, tools/pi4/build-programs.sol … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/board-lib.sol` | high | `frame` is defined in 6 files: hal/spectre/actors/boot/board-lib.sol, native/mods/gamerun.fpr, programs/mods/appview.fpr, programs/mods/fprlive.fpr, programs/mods/graphics.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/build-integrated.sol` | high | `poll` is defined in 9 files: hal/spectre/actors/boot/build-integrated.sol, hal/virt/netpolicy.fpr, native/gamehost.fpr, programs/mods/editapp.fpr, programs/mods/graphics.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/timing-inputs.sol` | high | `words` is defined in 8 files: hal/spectre/actors/boot/timing-inputs.sol, hal/spectre/actors/boot/wcet-leaf/leaf-lib.sol, hal/spectre/actors/spectre-build.sol, programs/mods/qshsyntax.fpr, programs/pos1.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/wcet-leaf/build.sol` | high | `finish` is defined in 8 files: hal/spectre/actors/boot/wcet-leaf/build.sol, programs/mods/appsession.fpr, programs/mods/manifest.fpr, programs/mods/termapp.fpr, std/blockio.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/wcet-leaf/stress/progress/analyse.sol` | high | `number` is defined in 7 files: hal/spectre/actors/boot/wcet-leaf/stress/progress/analyse.sol, programs/mods/filepolicy.fpr, programs/mods/policytext.fpr, tools/lib/json.sol, tools/mkmesh.sol … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/wcet-leaf/stress/progress/analyse.sol` | high | `without` is defined in 7 files: hal/spectre/actors/boot/wcet-leaf/stress/progress/analyse.sol, programs/mods/blockep.fpr, programs/mods/dungeonrules.fpr, programs/mods/ep.fpr, programs/mods/graphics.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/virt/netpolicy.fpr` | high | `close` is defined in 9 files: hal/virt/netpolicy.fpr, native/mods/sfx.fpr, programs/mods/appsession.fpr, programs/mods/ep.fpr, programs/mods/epclient.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/virt/netpolicy.fpr` | high | `load` is defined in 7 files: hal/virt/netpolicy.fpr, programs/mods/preferencestore.fpr, programs/mods/qaimg.fpr, std/livereload.fpr, std/loader.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/virt/virtio.fpr` | high | `read` is defined in 9 files: hal/virt/virtio.fpr, programs/mods/appsep.fpr, programs/mods/editorcontrol.fpr, programs/mods/ep.fpr, programs/mods/epclient.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/virt/virtio.fpr` | high | `write` is defined in 9 files: hal/virt/virtio.fpr, programs/mods/editorcontrol.fpr, programs/mods/ep.fpr, programs/mods/epclient.fpr, programs/mods/preferencecontrol.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `native/gamehost.fpr` | high | `append` is defined in 11 files: native/gamehost.fpr, programs/mods/browserapp.fpr, programs/mods/editbuf.fpr, programs/mods/qlog.fpr, programs/mods/scrolltext.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `native/mods/sfx.fpr` | high | `call` is defined in 9 files: native/mods/sfx.fpr, programs/mods/appclient.fpr, programs/mods/appkit.fpr, programs/mods/qsys.fpr, std/block.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `native/mods/sfx.fpr` | high | `open` is defined in 7 files: native/mods/sfx.fpr, programs/mods/browserapp.fpr, programs/mods/ep.fpr, programs/mods/epclient.fpr, programs/mods/runprog.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `programs/mods/appclient.fpr` | high | `launch` is defined in 6 files: programs/mods/appclient.fpr, programs/mods/editapp.fpr, programs/mods/services.fpr, programs/system.fpr, qos/portable/qosp.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `programs/mods/appclient.fpr` | high | `stop` is defined in 9 files: programs/mods/appclient.fpr, programs/mods/editorcontrol.fpr, programs/mods/panejobs.fpr, programs/mods/preferencecontrol.fpr, programs/mods/qlog.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `programs/mods/appkit.fpr` | high | `lines` is defined in 8 files: programs/mods/appkit.fpr, programs/mods/coreutil.fpr, programs/mods/qsys.fpr, programs/mods/scrolltext.fpr, programs/system.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `programs/mods/apppolicy.fpr` | high | `claim` is defined in 7 files: programs/mods/apppolicy.fpr, programs/mods/editorcontrol.fpr, programs/mods/editorpolicy.fpr, programs/mods/preferencecontrol.fpr, programs/mods/qsys.fpr … | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `apps/hello_proc.fpr` | med | `lineEnd` is defined in 3 files: apps/hello_proc.fpr, programs/mods/qar.fpr, programs/mods/runprog.fpr | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/app.fpr` | med | `create` is defined in 4 files: hal/spectre/actors/boot/app.fpr, tools/desktop-disk.sol, tools/qos/disk.fpr, tools/qos/install.fpr | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/app.fpr` | med | `leadDigits` is defined in 3 files: hal/spectre/actors/boot/app.fpr, programs/mods/qshsyntax.fpr, programs/mods/qsys.fpr | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/app.fpr` | med | `leadInt` is defined in 4 files: hal/spectre/actors/boot/app.fpr, programs/mods/editapp.fpr, programs/mods/qshsyntax.fpr, programs/mods/qsys.fpr | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/app.fpr` | med | `turn` is defined in 3 files: hal/spectre/actors/boot/app.fpr, programs/mods/timer.fpr, programs/mods/uart.fpr | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/apps/check-two.sol` | med | `image` is defined in 3 files: hal/spectre/actors/boot/apps/check-two.sol, tools/buildroot/br.sol, tools/native-image-check.sol | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/board-lib.sol` | med | `ensure` is defined in 4 files: hal/spectre/actors/boot/board-lib.sol, hal/spectre/actors/rom-lib.sol, programs/mods/graphics.fpr, programs/mods/qlog.fpr | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/board-lib.sol` | med | `has` is defined in 4 files: hal/spectre/actors/boot/board-lib.sol, hal/spectre/actors/boot/wcet-leaf/stress/progress/analyse.sol, tools/qos/project.fpr, tools/sdk/sdk.sol | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/board-lib.sol` | med | `install` is defined in 3 files: hal/spectre/actors/boot/board-lib.sol, std/net.fpr, tools/qos/install.fpr | Keep one definition in a shared module (or use the std/prelude one) and import it | M |
| `hal/spectre/actors/boot/build-integrated.sol` | med | `isDigit` is defined in 3 files: hal/spectre/actors/boot/build-integrated.sol, programs/mods/qaimg.fpr, tools/lib/json.sol | Keep one definition in a shared module (or use the std/prelude one) and import it | M |

### `dead-code` (74: 74 low)

A top-level name that is never referenced elsewhere in this repo. Confirm there is no out-of-repo importer before deleting.

Default suggested fix: Delete it (verify no out-of-repo importer first)

This category is too large for a full table here. Showing 5 examples (, 5 of 74 low). 69 further sites are counted in the summary table.

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `programs/mods/dungeonrules.fpr:88` | low | `charAtOf` is defined but never referenced anywhere else in the repo | Delete it (verify no out-of-repo importer first) | S |
| `programs/mods/dungeonrules.fpr:267` | low | `stepDir` is defined but never referenced anywhere else in the repo | Delete it (verify no out-of-repo importer first) | S |
| `programs/mods/editapp.fpr:452` | low | `runBudget` is defined but never referenced anywhere else in the repo | Delete it (verify no out-of-repo importer first) | S |
| `programs/mods/editbuf.fpr:85` | low | `indentOf` is defined but never referenced anywhere else in the repo | Delete it (verify no out-of-repo importer first) | S |
| `programs/mods/epclient.fpr:138` | low | `openUntil` is defined but never referenced anywhere else in the repo | Delete it (verify no out-of-repo importer first) | S |

### `long-function` (18: 4 med, 14 low)

A function whose definition spans 60 lines or more.

Default suggested fix: Split into named steps / a `|>` pipeline of smaller functions

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `programs/mods/appjobs.fpr:53` | med | `executeWith` spans 73 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `programs/mods/fontm.fpr:10` | med | `adv` spans 96 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `programs/mods/scene2d.fpr:596` | med | `font` spans 96 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tools/package-portable-sdk.sol:85` | med | `package` spans 65 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/apppolicy.fpr:75` | low | `main` spans 85 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/appsession.fpr:41` | low | `main` spans 223 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/editbuf.fpr:12` | low | `main` spans 70 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/editorpolicy.fpr:34` | low | `main` spans 68 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/editorstate.fpr:43` | low | `main` spans 107 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/filepolicy.fpr:39` | low | `main` spans 90 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/guishell.fpr:55` | low | `main` spans 65 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/hostedtimers.fpr:87` | low | `main` spans 138 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/panemvu.fpr:39` | low | `main` spans 96 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/preferences.fpr:50` | low | `main` spans 98 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/qdisk2.fpr:66` | low | `run` spans 66 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/qsysfail.fpr:160` | low | `main` spans 107 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/runprog.fpr:107` | low | `main` spans 65 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |
| `tests/storageprotocol.fpr:46` | low | `main` spans 72 lines | Split into named steps / a `\|>` pipeline of smaller functions | M |

### `hal-names` (51: 51 low)

Bare HAL string names (`strlen`, `charAt`, `substr`, `chr`, `strcat`) instead of `Str.*` (DESIGN_PATTERNS §6 D1, proposed).

Default suggested fix: Use `Str.*` (DESIGN_PATTERNS §6 D1, proposed)

This category is too large for a full table here. Showing 5 examples (, 5 of 51 low). 46 further sites are counted in the summary table.

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `hal/spectre/actors/boot/app.fpr` | low | 17 lines use bare HAL string names (strlen/charAt/substr/chr/strcat) | Use `Str.*` (DESIGN_PATTERNS §6 D1, proposed) | S |
| `programs/mods/appsep.fpr` | low | 7 lines use bare HAL string names (strlen/charAt/substr/chr/strcat) | Use `Str.*` (DESIGN_PATTERNS §6 D1, proposed) | S |
| `programs/mods/browserapp.fpr` | low | 10 lines use bare HAL string names (strlen/charAt/substr/chr/strcat) | Use `Str.*` (DESIGN_PATTERNS §6 D1, proposed) | S |
| `programs/mods/cliapp.fpr` | low | 17 lines use bare HAL string names (strlen/charAt/substr/chr/strcat) | Use `Str.*` (DESIGN_PATTERNS §6 D1, proposed) | S |
| `programs/mods/coreutil.fpr` | low | 18 lines use bare HAL string names (strlen/charAt/substr/chr/strcat) | Use `Str.*` (DESIGN_PATTERNS §6 D1, proposed) | S |

### `bool-case` (17: 17 low)

A two-arm `case … of True/False` that STYLE-SWEEP writes as `if`.

Default suggested fix: Write `if … then … else` (STYLE-SWEEP)

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `programs/mods/coreutil.fpr` | low | 4 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `programs/mods/ep.fpr` | low | 14 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `programs/mods/fprlive.fpr` | low | 4 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `programs/mods/qlog.fpr` | low | 51 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `programs/mods/tui.fpr` | low | 10 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `programs/mods/uart.fpr` | low | 3 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/devpublication.fpr` | low | 5 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/epecho.fpr` | low | 4 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/epproc.fpr` | low | 3 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/gfxapps.fpr` | low | 6 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/gfxshare.fpr` | low | 3 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/livereload.fpr` | low | 7 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/mvulat.fpr` | low | 3 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/nativerefusal.fpr` | low | 3 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/qpublication.fpr` | low | 12 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tests/timer.fpr` | low | 3 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |
| `tools/lib/json.sol` | low | 12 two-arm `case … of True/False` matches | Write `if … then … else` (STYLE-SWEEP) | S |

### `naming` (1: 1 low)

A snake_case function name; the corpus uses camelCase.

Default suggested fix: Rename to camelCase

| file:line | severity | what's wrong | suggested fix | effort |
|---|---|---|---|---|
| `programs/system.fpr:821` | low | `launcher_main` is snake_case; the corpus names functions in camelCase | Rename to camelCase | S |

## Cross-repo items that affect this repo

- **terra-ii** carries a diverged fork of `programs/mods/coreutil.fpr` at `native/mods/coreutil.fpr`. A single shared module (or prelude/std List) would retire both copies of `and2` / `or2` / `listAppend` / `listLen`.
- **qos-guishell** is a sibling tree with the same blanket-`unsafe program.` pattern on its `src/main.fpr`.
- **dungeon** (standalone) has the same `slotRow` hand-rolled list walk as `programs/dungeon.fpr`.
- **fprisc 0.18.0** is what `fprisc.lock.json` pins, but `.github/workflows/linux-sdk.yml` still fetches the 0.17.0 release. qrepo is already on 0.18.0.
- **`core/trusted-modules.txt` (16 entries)** is this repo's analogue of fprisc `approvedLibraries`. Trust is still by canonical path, including a pinned `std/actor` store blob that is not the same path as fprisc's `std/actor.fpr`.

## Suggested pre-v1 fix order

This is a suggested order only. Nothing in this pull request implements it.

1. **Unpin and align the toolchain (S).** Move `.github/workflows/linux-sdk.yml` from the fprisc 0.17.0 release to 0.18.0 (or derive it from `fprisc.lock.json`). Repin the 18 `epservice` v4.0 sites to v5.0 with `tools/fpr-lock.sol`.
2. **Remove `intMax` (S).** 24 sites (apppolicy, filepolicy, timer, appclient, appsession, editapp, editorpolicy, policytext, preference*, qsys, and `tests/leaseslots.fpr`). `fpr commit` already refuses them.
3. **Shrink the trust list (L).** Prove each of the 16 `core/trusted-modules.txt` entries (measures or explicit `: unsafe` signatures) and delete the line. Retire `svc` first (no importers).
4. **Replace blanket headers (M).** Desktop apps and `programs/mods` first; tests and benches last.
5. **Recursion schemes and `Sys.loop` (S, many).** 60 list walks (start with `appkit.fpr` `withKind` / `lnRev` and `clockapp.fpr` `count` / `take`) and 69 counting loops. Put the 12 test/bench receive loops on `Sys.loop` when those tests are next touched.
6. **Consolidate helpers (M).** `and2` (12 files), `or2` (10), `strEq` (10), `lines` (8), `words` (8) should live in `coreutil` or std and be imported. Coordinate with the terra-ii coreutil fork.
7. **Start effects coverage (L).** Move `programs/mods` and `std/` to `profile base, effects.` and add the missing annotations (currently 0).
8. **Cosmetic sweep (S).** Bool `case` → `if` (204 sites), bare HAL → `Str.*` (1,104 lines), confirm and delete unreferenced defs (74 candidates in mods), split long functions (18).

## What was not checked

This catalogue is a mechanical scan plus a sampled fpr 0.18.0 (`84102710`) `--editor-json` pass, and a read of the sites that scan highlighted. It is not a proof, and it is not a runtime test.

**Out of scope for every repo in the survey**

- Mac-only code paths and macOS launchers.
- Native, QEMU and hardware runtime behaviour.
- The Playground archive (652 files, counted only, not catalogued).
- Haskell sources (the fprisc compiler, neomusic, NeoProlog, simple-risc) and other non-fpr/Sol languages.
- Docs snapshots and generated store blobs under `.fpr/`.

**Limits of the scan itself**

- `duplicate-helper` counts any name defined in three or more non-test files, so sibling modules that share an API name (`open`, `stop`, `build`) inflate the total. Treat it as an upper bound.
- List-walk and counting-loop checks match code patterns (a self-recursive definition with `Nil`/`::`, or `+ 1` against a bound). They do not understand when a function is the scheme layer itself (prelude primitives are marked as such where they appeared).
- Dead-code sampling looked only at qos `programs/mods` + `std/` and terra-ii `src/`. A name used from another repo would show up as unreferenced here.
- Compiler type errors from the audit harness were discarded as unreliable (`fpr --stdcheck` still passes those std modules). Only SafetyError results from a root check of fprisc `std/` are reported, and only 53 of 86 std modules returned results in that pass.

- Mac-only desktop launchers and native/QEMU runtime behaviour were not exercised.
- Dead-code candidates are from `programs/mods` and `std/` only.

---

Effort key used in the tables: **S** = minutes to an hour, **M** = a focused session, **L** = a multi-PR change. Severity is scaled by file role (library and app code higher; tests, benches and examples lower).
