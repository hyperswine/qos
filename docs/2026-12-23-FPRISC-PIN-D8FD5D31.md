# FP-RISC pin d8fd5d31

Kind: change record. 23 December 2026.

Intent: say what moving `fprisc.lock.json` from `16b0eefe` to `d8fd5d31` changed in this
tree, what it asks of an SDK release, and what was run.

## What changed here

- **The built-in `List` has Sol's argument order.** `List.fold`'s step gets the state first;
  `List.take` and `List.drop` get the count first. 17 folds and one take were swapped
  (`programs/pos1.fpr`, both `mods/sfx.fpr`, `tests/pathnotes.fpr`). The compiler refuses a
  forgotten swap, except in `play` of `programs/mods/sfx.fpr`: both orders type-check there,
  and the wrong one hands the count to the synthesizer. `std/list` always had this order.
- **A linear value may not be dropped inside another value.** `serve` in
  `programs/mods/runprog.fpr` dropped the last state of its loop, which by its type can hold
  the running process. It now matches that state and would stop the process.
- **A linear vector may hold large Ints.** Its column then has a new kind, `VK_WIDE`. The scene
  reader `gfx_vec_int_at` (`hal/unix/gfx_scene.inc`), which reads columns itself, takes it, and
  refuses an Int too large for a scene.
- `tests/runprog.fpr` looked for an error text the compiler stopped using before the old pin.
  CI compiles this test and does not run it.

No pinned module in `.fpr/store` needed a new version.

## What it asks of a release

The plane memory ABI goes from 4 to 6 (5 to 7 with compact cells) and the code revision from
321 to 322. The next SDK must therefore ship with every app rebuilt, as after earlier pin
moves. An older `.qa` is refused when it is opened:

```
abi mismatch: plugin clock built for 25.318, this host is 25.322 -- rebuild the plugin
```

The six app repositories build unchanged with an SDK staged from this tree.

## What was run

On an M4 Mac, unless noted: every CI step, except that x86-64 is left to CI. That includes the
188 programs and 20 library units for qa64, the QEMU kernels, the rv64 and rv32 process images,
and one staged SDK building and running apps for all three targets.

Beyond CI: `tests/runprog.fpr` on 8 harts and on 1, `tests/pathnotes.fpr`, `tests/appjobs.fpr`
and `tests/panemvu.fpr` on the Portable host; Main booted with the six rebuilt apps and each one
opened. `tests/guishell.fpr` fails an invariant, and fails the same way on `main` with the old
pin.

Update, the same day: that test was out of date, not the shell. It is corrected, and CI now runs
it with `panemvu` and `appjobs` (`tools/hosted-fixtures.sol`).
