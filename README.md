# QOS

QOS is the FP-RISC operating system and Portable application runtime. The compiler
and language libraries live in the sibling `fprisc` repository, selected through
`FPRISC_ROOT` or `fprisc.path`; `fprisc.lock.json` records the qualified source pin.

The [SDK developer guide](docs/2026-12-23-DEVELOPER-WORKFLOW.md) covers
project diagnostics, typed services, seeded tests and automatic previews
in development builds. The [property testing guide](docs/2026-12-23-PROPERTY-TESTING.md)
explains how to reproduce a failing edit, storage recovery or runtime trace.
The [reliability guide](docs/2026-12-24-RELIABILITY.md) covers buffered
saves, nightly seeds and booting Main with all six extracted apps.

## Sol-based contributor workflow

From this checkout, with a built FP-RISC checkout (fprisc main from
27 November 2026 on: the scripts use `>!` statements and `sol/lib/build`'s
`testPath`). The checkout's own `fpr` runs the scripts as Sol:

```sh
export FPRISC_ROOT=/path/to/fprisc        # or ../fprisc, or fprisc.path
SOL_RUN="$FPRISC_ROOT/fpr sol"
$SOL_RUN tools/qbuild.sol build host
$SOL_RUN tools/qbuild.sol app tests/sol-hello.fpr
$SOL_RUN tools/qbuild.sol pack tests/sol-hello.fpr --out dist/hello --bundle
./dist/hello/run
$SOL_RUN tools/qbuild.sol profile --out build/profiles/Main
$SOL_RUN tools/sweep.sol
```

`tools/qbuild.sol` provides build, app, plugin, profile and pack commands.
Bundles use a native executable launcher. Core builders, archive/disk
generation and packaging are Sol programs under `tools/`; the installed SDK
also has a native `qos` CLI. A step that starts another Sol script uses
`$SOL` when set (one executable), else the same checkout's `fpr sol`
(`K.solCommand` in `tools/sdk/sdk.sol`; the checkout is `FPRISC_ROOT`, else
`toolchain/` when `.installed` exists, else `fprisc.path`, else `../fprisc`).

## Comments are part of the source

Every file opens with an `Intent:` header, and the code below it carries its own
comments. Keep both when you edit, move, split or reformat code:

- The **`Intent:` header** says what the file is for, the invariants it holds and
  its neighbours. Update it when those change; do not drop it.
- The **comments beside the code** hold what the code cannot show: why it is done
  this way, what breaks otherwise, the contract with the other side, measurements
  and past failures. A header summarises them and does not replace them.
- A refactor moves a comment with the code it explains. Shorten one only when no
  reason, constraint or contract is lost. Delete one only when it is no longer
  true, and say so in the commit.
- Before pushing a refactor, read the comment lines the diff removes
  (`git diff --color-moved=dimmed-zebra`) and account for each.

Module pins follow this too: adding or removing comment lines can change the hash
of a pinned module, so run `tools/release-modules.sol check` and
`tools/fpr-lock.sol check` after editing one.

## Sol-only main

All repository-owned Python and shell script files have been removed from `main`,
including tests, benchmarks, daemon services and extensionless boot hooks. This
is an intentional cutover, not a completed port of every old feature.

[Transition and restoration work](docs/2026-11-13-SOL-ONLY.md) lists the gaps.
The [final legacy source release](https://github.com/hyperswine/qos/releases/tag/legacy-scripts-final-2026-11-13)
preserves the old tools and test suites. Older design documents describe that
historical implementation where they refer to Python/Bash commands.

The current sweep builds the host and a native hello bundle and checks the
Sol-only script policy. It does not run the retired Bash leg manifest or claim
its regression coverage. Compiler-daemon/editor integration and appliance boot
supervision await Sol replacements. Buildroot autostart/splash configurations
fail explicitly while those service implementations are absent.

Native C/Haskell code, FP-RISC application and test fixtures, Makefiles and
upstream vendor toolchains remain. Removing repository scripts does not remove
all external toolchain dependencies.

The Main profile builds its GUI shell from the pinned
[`external/qos-guishell`](https://github.com/hyperswine/qos-guishell) submodule.
After cloning QOS, run `git submodule update --init` before building the Main
profile or staging the Portable SDK. Make shell changes in the standalone
repository first, then advance the submodule pin and test the Main build.

See the [QOS brand kit](assets/brand/README.md) and
[Main GUI shell HUD intent](docs/2026-12-14-MAIN-GUI-SHELL-HUD-INTENT.md)
for the proposed desktop, mobile, and embedded visual direction.

The ELF reader, relocation rules and QAR2 writer used by `tools/qos` and the
Sol packaging tools (`tools/qa-pack.sol`, `mkimports.sol`, `mkexports.sol`)
are the [`elfqar`](https://github.com/hyperswine/elfqar) package, pinned in
`fpr-pkg.lock`. After cloning, run `fpr pkg install` (it fills `.fpr/deps/`,
which is not committed) before building or packaging apps. elfqar 0.2.0
uses the pre-1.0 String API, so it needs FP-RISC 0.24.0-dev or newer. Use the
same FP-RISC checkout for the compiler and Sol.

## Scripting

Scripts around this project (build, test, release and other tooling) are written in [Sol](https://github.com/hyperswine/fprisc), the scripting language of the FP-RISC toolchain, and run with `sol script.sol`. Write new scripts in Sol only: no new Bash or Python scripts.
