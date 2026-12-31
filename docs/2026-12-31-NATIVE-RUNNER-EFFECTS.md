# The native runner performs effects without copying the game

Kind: change record and measurement. 31 December 2026. Branch `native-effects-no-copy`,
on `692ea452`.

Intent: say why a sound or a log line cost a native game 16 ms, what
`native/mods/gamerun.fpr` does instead, how it was checked, and what the frame loop still
copies. The QOS runner had the same fault for every update; that one is fixed in FP-RISC
(`std/game`, [fprisc#258](https://github.com/hyperswine/fprisc/pull/258)) and reaches QOS
apps when `fprisc.lock.json` moves past `05678455`.

## The fault

`perform` ran a transition's effects round a `Sys.loop` whose state was the effects still
to do and the runner's whole world. `Sys.loop` copies its state out of every turn, and once
more when it ends, so that a turn's garbage can be freed. The world holds the game's model,
so one sound copied all of it, twice. `cae228f3` skipped the loop for transitions with no
effects; the ones with effects still paid.

What that costs depends on the size of the model. In Terra II it is about 16 MB (15.4 MiB)
while cards are on screen, and the game's own state is 13 KB of that. The rest is drawing
data kept in the model: the HUD (4.5 MB), each card's face (4.4 MB), the same faces
flattened for drawing (4.4 MB) and their artwork (2.7 MB). The faces share their rectangles
in memory; the copy does not keep sharing, so it writes them out each time they are reached.

## The change

The effects are folded over with the world as the accumulator, so a transition pays only
for what its effects do. A storage task is still answered at once, and what its answer asks
for still goes in front of the rest: the fold keeps what follows for another round. Rounds
go by recursion for the first nine; a longer chain of answers goes on in `Sys.loop`, which
copies the state but frees each round's garbage, so a chain that never ends does not fill
the memory. Order, quit and the config record are unchanged.

## Measurements

Terra II `1f10627` on an M4 Mac mini, FP-RISC 0.24.0, one hart: a scripted Level 3 match
with a fixed deal, the player ending each turn at once.

| No window, 12 turns, two runs each | Before | After |
|---|---:|---:|
| Performing 111 transitions with effects | 1.66-1.70 s | 0.01 s |
| The median one | 15.6-15.9 ms | 1 µs |
| State copied for them | 1,626 MiB | 1 MiB |
| Frames over 16 ms of CPU, of 7,246 | 77-89 | 4 |
| 99th percentile frame | 16.2-16.5 ms | 7.5-7.6 ms |
| Peak resident memory | 85.5 MiB | 53.5 MiB |

These runs had no window, sound or meshes and a clock that moves only when the frame loop
sleeps, so both runners played the same 7,246 frames and printed the same game.

| In a 1920 x 1080 window, 4 turns, two runs each | Before | After |
|---|---:|---:|
| Frame to frame, median | 18.1 ms | 18.1 ms |
| 99th percentile | 40.7-41.1 ms | 26.4-26.5 ms |
| Longest | 45.8-84.2 ms | 28.1-28.2 ms |
| Frames over 33 ms | 68-72 of about 1,940 | 0 of about 2,020 |

These runs used the full meshes and no audio device. Old and new code were in one binary
behind a switch, and the runs alternated. The first 240 frames (the title screen and the
start of the match) are left out. The game printed the same moves in all four.

## What still copies

The frame loop is a `Sys.loop` too (`_ = Sys.loop w0 (frame ...)`). Most frames append only
what changed, but every eighth turn the runtime copies the whole state again
(`FPR_STATE_GENERATIONS`, `runtime/regions.inc` in fprisc): about 7 ms each time while cards
are on screen, 2.8 s over the twelve turns above. In an earlier trial of this change, taking
that limit out (in a scratch copy of the toolchain) brought the loop's share from 3.1 s to
1.0 s, with a peak about 9 MiB higher. The slab the state lives in already bounds the
garbage, so the limit is worth a second look, in fprisc and with its own measurements: it
applies to every program.

## Checks

- `native/tests/effects.fpr` (new): a quiet answer, an answer with a task of its own, a chain
  of twelve answers (across the change to `Sys.loop`), a timer, a job, a cancelled job and two
  captures in one transition, and a quit from an answer. The runner before this change gives
  the same output. Four broken versions of the new one do not: what followed a task performed
  before the rest of its answer, effects dropped after a quiet answer, the chain stopped at
  `Sys.loop`, and a quit that drops nothing.
- `native/tests/storage.fpr`: output equals `storage.expected`.
- Both built with `tools/native-game.sol` and the pinned compiler (`05678455`), in a window,
  and also with FP-RISC 0.24.0.
- The runner passes the type and safety check as CI runs it for the QOS modules.
