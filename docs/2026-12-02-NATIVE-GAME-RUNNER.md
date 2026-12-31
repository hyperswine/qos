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
  are performed once, in order (since 31 December without copying the game's
  state: [record](2026-12-31-NATIVE-RUNNER-EFFECTS.md)). `Capture` writes `/tmp/<name>-<n>.ppm`, as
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
| `native/tests/effects.fpr` (31 December) | output equals `effects.expected`: the order of effects, tasks answered at once, a long chain of answers, a timer, jobs, captures, a quit from an answer |
| `native/tests/storage.fpr` | output equals `storage.expected`: two appends, latest, replay, a missing name, ten ticks, quit |
| Linked libraries | GLFW (Homebrew), OpenGL, AudioToolbox, CoreFoundation, libSystem |

## Sound and Terra II (later the same day)

- **`native/mods/sfx.fpr`**: QOS's `mods/sfx` (the SDK 0.6.5 file; removed
  from `programs/mods` in b8694bc) with `sndPlay` defined over the host
  synthesizer. `native/tests/sound.fpr` plays two riffs; with
  `FPR_SND_DUMP` the mix is 1.75 s with 9 tones, and it sounds on the Mac's
  output (AudioQueue).
- **The mesh table grows.** `hal/unix/gfx.c` had `MAX_MESHES 128`; Terra II's
  current tree carries 125 meshes beside the built-in ones and panicked
  "gfx: mesh table full". The table now doubles from 128 (callers hold no
  `mesh_t*` across a call that can add a mesh). This is host code qosp shares.
- **Terra II** (its working tree on 2 December, unchanged) builds natively
  in 95 s (compiler peak 3.4 GiB) to an 8.7 MB executable. Scripted run:
  title, a game started, a call refused, end of turn, the AI's turn, three
  snapshots; music found under `FPR_ASSETS=<terra-ii>` and looping; the
  profile and the game saved as record files; resident memory flat at
  about 100 MiB while idle. Not exercised: a whole match, loading a saved
  game on the next run, the hint job.

## Not done

- Linux: the script has the flags (`-lGL`, ALSA) but was not run there.
- Music paths resolve as given or under `FPR_ASSETS`; an executable started
  elsewhere needs `FPR_ASSETS` set to the game's directory.
- The executable loads Homebrew's GLFW; a distributable build must bundle or
  statically link it.
- One hart (`--harts 1`): the window lives on the main thread. Jobs run in
  the frame loop, one step a frame; storage blocks the frame it is asked in.
- Window resize events are not passed to the game (std/game has no input
  for them).
