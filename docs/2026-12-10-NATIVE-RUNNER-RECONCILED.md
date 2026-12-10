# The native runner reconciled with Terra II's copy (10 December 2026)

Kind: delivery record. Branch `native-reconcile`.

Terra II vendors the native game runner (`native/` there, refreshed with
`sol project.sol sync-native QOS_CHECKOUT`). Its commit 12320d5 (8 December)
edited the copies so the game compiles safe; QOS meanwhile moved on. This
branch merges the two so the copies equal QOS again and `sync-native` can be
used. QOS stays the source of truth.

## What came from where

| File | Taken from | Why |
|---|---|---|
| `native/mods/gamerun.fpr` | Terra II's safety edits, merged into QOS's | `profile extbase.` instead of `unsafe extbase.`; measures on `loadMeshes`, `inputs`, `ticks`, `cut`; `perform` as one `Sys.loop` (as `programs/mods/gamerun.fpr` already is). Kept from QOS: `silent`/`clock` from `mods/gameclock`, now named through `FPR_PATH` (`use "mods/gameclock"`) so a vendored copy finds it too. Kept QOS's `ticks` order: the catch-up cap is checked after the period test, so a capped frame does not drop the clock's remainder. |
| `native/gamehost.fpr` | Terra II | no `unsafe base.`: the file is body-less host declarations and wrappers, which check safe |
| `native/mods/sfx.fpr` | Terra II | no `unsafe module.`, as `programs/mods/sfx` lost it in 696c572 |
| `programs/mods/scene2d.fpr`, `fontm.fpr` | QOS | QOS's are ahead (profile line, concrete signatures; comments) |
| `programs/mods/coreutil.fpr` | QOS | Both versions are safe. QOS's is the one SDK 0.7.0 ships, so Terra II's QOS build already compiles safe against it; its loops are `Sys.loop` (Terra II's `lines` recursed once per line, not in tail position); it keeps `pad2` (appkit, pos1); and it is a pinned release module (qlog), so rewriting it means a new release version. |
| `hal/unix/*` (gfx.c, gfx_gl.inc, gfx_scene.inc, gfx_raw.h, font_sdf.h, evdev_raw.c/.h) | QOS | the differences were comments only, and QOS's are current (retired tools, `Vector.set`) |

Terra II now also vendors `programs/mods/gameclock.fpr`.

## Verification (macOS ARM64, FP-RISC 0.19.0 = the pin)

- `native/mods/gamerun.fpr`, `native/gamehost.fpr`, and a `profile extbase.`
  root using the native `mods/gamerun` and `mods/sfx`, pass the safety check
  (the CI check_file invocation, `FPR_PATH=native:programs`). The same root
  against origin/main's `native/` fails: `main is unsafe`.
- CI's game roots still pass: `programs/mods/gamerun`, `gameclock`, `fontm`,
  the safe `Sfx.play` wrapper, `scene2d`.
- `tools/native-game.sol` builds Dungeon and Terra II. Dungeon with keys from
  an `FPR_EVDEV` event file (Enter, P, Q): a snapshot, "dungeon over", exit 0.
  Terra II (4.5 min build) with Q from an event file: meshes loaded, profile
  read, "terra2 over", exit 0. `native/tests/sound.fpr` builds (not played).
- `native/tests/storage.fpr`: stdout equals `storage.expected`.
