# QOS Sol Script Ergonomics Audit

**Date:** 2026-12-27

**Scope:** Read-only review of 107 `.sol` scripts in QOS (`tools/`, `hal/spectre/actors/`, `tests/`), with close inspection of `tools/lib/json.sol`, `tools/checkout-build.sol`, `tools/qbuild.sol`, `tools/sdk/sdk.sol`, `tools/pi4/remote.sol`, `tools/pi4/main-soak.sol`, and `tools/pi4/compiler-sdk-strip.sol`.

**Status:** No source files modified.

## Summary

QOS's Sol scripts work reliably, but several recurring ergonomic rough edges add boilerplate, duplicate micro-helpers, and force shell-outs for basic operations:

| # | Area | Impact | Highest-Leverage Fix |
| --- | --- | --- | --- |
| 1 | Filesystem & path shell-outs | Subprocess overhead & mixed absolute/bare tool paths | Add immediate-mode FS/path builtins (or helpers in `sol/lib`) |
| 2 | Immediate file I/O boilerplate | 6-line `Stream` + `tempDir` + `copyPublishNow` copies | Provide `readText` / `writeText` in `sol/lib` |
| 3 | Sequencing boilerplate | Pervasive `_ = ...;` and `if ... then ... else Unit` | Add statement sequencing sugar for `Result`/`Unit` |
| 4 | Raw ASCII codes | Magic ints (`34`, `46`, `47`, `61`, `127,69,76,70`) | Add char literals / small parser & TOML helpers |
| 5 | Duplicated micro-helpers | `need`, `field`/`number`/`flag`, `envText`, `fpriscRoot` | Unify shared helpers in `tools/sdk/sdk.sol` |
| 6 | Vendored `json.sol` & `measure`/fuel tax | Relative imports + manual fuel/measure on recursive code | Align on `std/jsondoc` or trusted `sol/lib/json` |
| 7 | Entry-point inconsistencies | Trampoline file + 3 different entry styles | Standardize `main` signature across scripts |

---

## Detailed Findings

### 1. Immediate-mode scripts shell out for basic filesystem & path ops

Because immediate-mode scripts avoid transactional observations (`tools/sdk/sdk.sol:7-10`), they spawn external processes for routine filesystem and path checks:

- `tools/sdk/sdk.sol:33-45, 55` invokes `/bin/test -e/-f/-L`, `/bin/realpath`, `/bin/mkdir -p`, `/bin/cp -pL/-pPR`, `/bin/ln -s`, `/bin/chmod -R u+w`, and `/usr/bin/find`.
- `tools/checkout-build.sol:20, 121` runs `pwd -P` and `cp -pR` via subprocesses.
- `tools/pi4/compiler-sdk-strip.sol:5, 14-17` spawns `find`, `strip`, `chmod --reference=...`, and `mv -f` per file.
- Hard-coded absolute paths (`/bin/test`, `/usr/bin/find`, `/usr/bin/git`) are mixed with bare command names (`"find"`, `"date"`, `"make"`).

---

### 2. Verbose, duplicated `Stream` + `tempDir` + `copyPublishNow` file I/O

Writing a string immediately requires roughly 6 lines and an arbitrary max-size cap (`16777216` or `Bytes.len bytes + 1`):

- `writeText` (`tools/sdk/sdk.sol:64-71`) and `write` (`tools/pi4/remote.sol:27-34`) are nearly identical copies of `Utf8.encode` → `tempDir` → `Stream.openWrite` → `Stream.writeChunk` → `Stream.closeWrite` → `Fs.copyPublishNow`.
- `readText` (`tools/sdk/sdk.sol:59-63`) manually folds `Stream.foldChunks`, reverses chunks, concatenates, closes the stream, and decodes UTF-8.

---

### 3. Heavy `_ = ...;` and `if ... then ... else Unit` sequencing boilerplate

Without statement-level sequencing sugar for `Result`/`Unit` calls, side-effectful workflows thread dummy bindings and `Unit` branches throughout:

- `tools/checkout-build.sol:15, 22, 28-30, 121-125`
- `tools/pi4/main-soak.sol:23-54, 89-93`

---

### 4. Raw ASCII codes instead of character literals or parser helpers

Without character literals, a regex engine, or a small TOML helper, scripts fall back to numeric ASCII codes:

- `tools/sdk/sdk.sol:47-53`: `parent`, `baseName`, and `suffix` split on `47` (`/`) and `46` (`.`).
- `tools/pi4/compiler-sdk-strip.sol:24`: ELF magic checked as `[127,69,76,70]`.
- `tools/checkout-build.sol:58-92`: a hand-rolled state-machine comment stripper and subset TOML parser using `34`, `35`, `39`, `61`, `92`, plus `J.parse value |>? J.text` to unquote TOML strings.
- `tools/lib/json.sol:48-133`: character comparisons written as raw ints (`34`, `44`, `91`, `92`, `93`, `123`, `125`, etc.).

---

### 5. Duplicated micro-helpers across scripts

- `need r = case r of Ok x -> x | Err why -> error "{why}".` is redefined in `tools/sdk/sdk.sol:17`, `tools/pi4/remote.sol:8`, and elsewhere.
- `number`, `flag`, and `field` JSON accessors in `tools/pi4/remote.sol:35-36, 46` overlap with `tools/sdk/sdk.sol:86-94`.
- `setting` and `fpriscRoot` lookup logic in `tools/checkout-build.sol:16-18, 45` duplicate `envText` and `fpriscRoot` in `tools/sdk/sdk.sol:117-123`.

---

### 6. Vendored `json.sol` and explicit `measure` / fuel annotations

- As documented in `tools/lib/json.sol:1-10`, QOS vendors Sol 0.13.1's `json.sol` and imports it via relative path (`"../lib/json"` / `"lib/json"`) because `fprisc main` replaced it with `std/jsondoc` and `$FPR_HOME` redirects `sol/lib/...` imports.
- Because the vendored copy lives outside trusted `sol/lib`, recursive helpers must carry explicit `measure` annotations or synthetic fuel parameters (`2 * String.len s + 4`, `String.len s - i + 1`).
- Polling/retry loops in scripts like `tools/pi4/main-soak.sol:63-68, 81-83, 100` similarly combine `measure tries` countdowns with `unsafe` annotations for the main soak loop (`soakCycle`).

---

### 7. Minor entry-point & indirection inconsistencies

- `tools/qbuild.sol` is a 7-line trampoline (`>! Build.main (args Unit).`) into `tools/checkout-build.sol`.
- Entry conventions vary across scripts:
  - `main : List String -> Unit .` (`tools/checkout-build.sol:10-11`)
  - `main : Unit -> Unit .` + `>! soak (... (args Unit))` (`tools/pi4/main-soak.sol:109`)
  - Bare `>! case args Unit of ...` (`tools/pi4/compiler-sdk-strip.sol:31`)

## Review comment, 27 December 2026

The pinned toolchain already has `writeTextNow` and `baseName` in `sol/lib/base`. Its writer opens the destination directly. SDK and Pi scripts need to finish a scratch file before publishing. Consolidate that operation with its failure behavior intact. Checkout-build already uses `>>` for sequencing. Any further shorthand should make error propagation explicit. A JSON migration needs to preserve fractional and exponent spellings and resolve imports under the pinned SDK.

The local fix shares a chunked scratch-file publisher across the SDK, Pi drivers and QA packer. A 16 MiB UTF-8 replacement passed a byte comparison through the Pi driver after the SDK wrote an empty file. The Pi compiler SDK stages the new module and the development compiler cache tracks it.

A comparison of the two JSON parsers preserved `1.2500` and `1e+03` in both. For `-0` the vendored parser rendered `0` and `std/jsondoc` rendered `-0`. A migration would change serialized output for existing callers.
