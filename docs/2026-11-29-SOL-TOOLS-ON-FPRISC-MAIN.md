# qos's Sol tools run on the fprisc checkout's Sol (29 November 2026)

Kind: delivery record. On main.

## The problem

qos's Sol scripts were half on Sol 0.13 and half on fprisc main:

- `./qbuild` and `./sweep` were pinned to `sol +0.13.1`, but the build steps
  they start (`build-checkout-app.sol`, `ccobj.sol`) run with the fprisc
  checkout's `fpr sol`, and `sol/lib/...` is read from the checkout
  (`FPR_HOME`, `FPR_PATH`). fprisc main has since changed three things qos
  depended on: `sol/lib/json` was replaced by `std/jsondoc`; `build.exists`
  became `build.testPath` (7902bea1); and a `>` statement that does immediate
  I/O is refused unless written `>!` (1be3047c). No released Sol has both
  `>!` and `testPath` (0.16.0 predates the rename), and the installed
  `sol +0.13.1` can parse neither.
- Result: `./qbuild`, `tools/main-profile.sol`, the SDK stager and packager,
  and the object-file worker all failed against fprisc main.

## The fix

- **`./qsol SCRIPT.sol [ARGS]`** runs a script with the checkout's Sol: it
  links `build/bin/sol` to the checkout's `fpr` (which runs as Sol under that
  name) and puts it in `SOL` and on `PATH`, so every child step uses the same
  one. The checkout is `--fprisc DIR`, else `FPRISC_ROOT`, else `toolchain/`
  when `.installed` exists, else `fprisc.path`, else `../fprisc`.
  `./qbuild` and `./sweep` are now shell wrappers over it; their bodies are
  `tools/qbuild.sol` and `tools/sweep.sol`.
- **63 statements** that do immediate I/O are `>!` (exactly those fprisc's
  `fpr check` flags); `stage-portable-sdk.sol` and `package-portable-sdk.sol`
  run `main` as an explicit `>!` statement.
- **Prelude-name clashes renamed**: `sdk.exists`/`isLink`/`drop` ->
  `pathExists`/`pathIsLink`/`dropChars`, `board-lib.sleepMs` -> `sleepFor`,
  the packager's `readBytes` -> `readFileBytes`, `B.exists` -> `B.testPath`.
- **JSON**: Sol 0.13.1's `json.sol` is vendored as `tools/lib/json.sol` and
  imported by relative path, with measures and fuel so it passes the safety
  check (the toolchain's copy was trusted by path; a vendored copy is not).
  Same results and messages on 24 valid and invalid documents.
- **`mkmesh.sol`** is strict-F64 clean: binary32 decoding uses
  `F64.ofInt`/`Num.pow` (integer division floored it), ASCII numbers use
  `Try.parseF64`, `--scale` is `F64`.
- Also on main today: `scanGo` in the SDK `qos` tool stops at the disk head
  again (70cecc4).

The buildroot post-build scripts are unchanged: they run inside the Pi
builder image with that image's own `sol`.

## Verification

- `fpr check` (fprisc main 705dfd3d) passes on all 91 scripts outside
  `tools/buildroot`.
- `./qbuild --help` and `./sweep` start; `./qsol tools/main-profile.sol`
  builds Main and all six desktop apps and makes the disk (on the
  `apps-as-files` branch, which carries this change merged).

## What this needs

A built fprisc checkout recent enough for `>!` and `testPath` (fprisc main
from 27 November on). `../fprisc` on a branch older than that fails to parse
the scripts; point `--fprisc`/`FPRISC_ROOT`/`fprisc.path` at a newer one.
