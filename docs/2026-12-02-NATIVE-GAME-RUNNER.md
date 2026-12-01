# A native runner for std/game apps (2 December 2026)

Kind: delivery record. Branch `native-game-runner`; not merged.

A std/game app (four pure functions; fprisc `std/game.fpr`) now builds as an
ordinary executable for this machine, with no QOS host, archive or disk:

```sh
fpr sol tools/native-game.sol ../dungeon/src/dungeon.fpr --out dungeon
./dungeon
```

Dungeon's source is unchanged. It names `mods/gamerun`; the native build puts
`native/` ahead of `programs/` on `FPR_PATH`, so it gets the runner below.

## What is new

- **`native/mods/gamerun.fpr`**: `Run.run config app` with the QOS runner's
  config record and contract, as one frame loop (`Sys.loop`) on the main
  thread, with no actors: waiting inputs through `subs`' decoders, the tick
  subscription paid for elapsed time (at most 5 periods a frame), one step of
  pending `Latest` jobs, `view` drawn, the frame budget slept out. Commands
  are performed once, in order. `Capture` writes `/tmp/<name>-<n>.ppm`, as
  the QOS graphics service does. Closing the window ends the run.
- **`native/gamehost.c` + `native/gamehost.fpr`**: FP-RISC entry points over
  the host tiers qosp already uses, linked straight into the executable:
  `gfx_raw.h` (window, scene walker, 2D overlay, snapshot, input) and
  `snd_raw.h` (tones, music), plus a monotonic clock and storage.
- **Storage tasks** (`Replay`, `ReadLatest`, `Append`) are answered
  synchronously from one append-only record file per name under
  `$FPR_GAME_DATA`, or `./data/<name>-native`; each append is fsynced.
  Without `storage = True` every task answers `Err "no storage"`.
- **`tools/native-game.sol`**: the build (`fpr build --harts 1` with the
  host sources, GLFW from pkg-config, the platform's GL and audio libraries).

## Verification (macOS ARM64, fprisc main)

| Check | Result |
|---|---|
| Dungeon built natively, keys through an `FPR_EVDEV` FIFO (Enter, moves, P, Q) | board, UI text and input work; two snapshots written; "dungeon over", exit 0 |
| Dungeon idle for 10 s | resident memory flat (about 90 MiB) |
| `native/tests/storage.fpr` | output equals `storage.expected`: two appends, latest, replay, a missing name, ten ticks, quit |
| Linked libraries | GLFW (Homebrew), OpenGL, AudioToolbox, CoreFoundation, libSystem |

## Not done

- Linux: the script has the flags (`-lGL`, ALSA) but was not run there.
- Sound was linked but not heard: Dungeon is silent, and no test plays a tone
  or a music file. A game's `mods/sfx` needs the native `tone` behind it.
- Terra II: not built. It also needs `mods/sfx`, music and its meshes.
- The executable loads Homebrew's GLFW; a distributable build must bundle or
  statically link it.
- One hart (`--harts 1`): the window lives on the main thread. Jobs run in
  the frame loop, one step a frame; storage blocks the frame it is asked in.
- Window resize events are not passed to the game (std/game has no input
  for them).
