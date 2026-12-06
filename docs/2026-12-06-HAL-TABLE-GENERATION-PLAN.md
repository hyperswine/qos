# Generating `qos_hal_t`'s device members from the driver declarations (plan)

Kind: plan. No code changes with it. Revision: `main` after #55 (6 December
2026). Follows step 5 of [2026-11-18-DEVICE-CLASSES.md](2026-11-18-DEVICE-CLASSES.md)
and Batch 3 of [2026-11-27-SIMPLIFICATION-REVIEW.md](2026-11-27-SIMPLIFICATION-REVIEW.md).

`qos_hal_t` ([qos/appside/qos_abi.h](../qos/appside/qos_abi.h)) is a versioned ABI
between the Portable host and every app image (`QOS_ABI_VERSION` 24). Any change
to its layout means every app image has to be rebuilt, so this is a plan only. Nothing
here should land before Jack picks an option and the Mac/Pi checks below are planned.

## Where things stand

- **The table.** `qos_hal_t` is append-only. Each block is marked
  "vN additions (appended: earlier offsets unchanged)". Counted from
  `qos_abi.h` on `main`, it has 44 function-pointer members. The 2026-11-18 doc
  gives 86 slots: re-count before relying on either figure. Device members and
  runtime members are mixed:
  - device: `putc`, `mmio_read`/`mmio_write`, `dev_lookup`, `net_*` (4),
    `gfx_*` (7), `blk_pages`/`blk_read`/`blk_write`, `blk_submit`/`blk_done`/
    `blk_result`/`blk_release`, `snd_play`, `snd_music`, `clock_now`
  - runtime: `poweroff`, `wfi`, `start_hart`, `set_log_sink`, the stack guard trio,
    `heap_release`, the lifecycle five (`shutdown_*`, `ready`), the hart doorbell
    and timer five, the compile four, `mem_total`
- **The fill.** [qos/portable/haltab.c](../qos/portable/haltab.c) fills the table
  from `hal/unix`, and [qos/appside/hal.c](../qos/appside/hal.c) turns its members
  back into the `fpr_g_*` primitives inside each image.
- **The declarations.** `hal/drivers/*.json` describe Native drivers: class, ops
  symbol, state type, header, params and sources. The classes are audio, block (3),
  clock, console (2), hostfs, input, net (2) and transport. `tools/board.sol` turns
  `bsp/*/board.json` plus these into `devtable.c`, `sources.txt` and `board.mk`.
  The operations themselves are the C structs in `hal/classes/*.h`
  (`qos_block_ops`, `qos_console_ops`, `qos_clock_ops`, `qos_audio_ops`,
  `qos_input_ops`, `qos_hostfs_ops`). The JSON does not carry signatures.
- **The mismatch.** The Portable members are not the class ops. For example,
  block is `blk_pages`/`blk_read`/`blk_write` plus a submit/done/result/release
  job API, while `qos_block_ops` is `pages`/`read`/`write_record`/`flush` over
  a state pointer. Clock is `int64_t clock_now(void)` against
  `now(st, dst, max)` (a string). Generating the current members from the JSON
  would encode today's differences, not remove them.

## Options

1. **Generate the existing layout (no ABI change).** A Sol tool
   (`tools/haltab.sol`, Sol only) reads a new declaration of the table, in the
   order it has now, and writes `haltab.c`'s initializer and the
   `appside/hal.c` shims. It also checks that `qos_abi.h` matches the declaration
   member for member. This removes hand-kept copies but doesn't touch the
   versioning. *Check:* the generated files match the hand-written ones,
   and `QOS_ABI_VERSION` is unchanged.
2. **Per-class sub-tables (one ABI bump).** Replace the device members with one
   pointer per class: `const qos_block_ops *block; void *block_st;` and so on,
   each class versioned on its own, NULL when the host lacks it (as graphics
   already is). The members come from `hal/classes/*.h` plus a class list
   generated from the driver JSON, and the runtime members stay hand-written.
   This is DEVICE-CLASSES step 5. It needs one `QOS_ABI_VERSION` bump, every app
   image rebuilt, and `hal/unix` adapters written to the class ops (the block job
   API and the clock string form first).
3. **Do nothing yet.** Finish the Native class adapters (DEVICE-CLASSES steps
   1-4) first, so the class ops have settled before Portable takes on their shape.

The recommendation is 3, then 2. Option 1 is cheap, but it builds a generator
for a layout that option 2 replaces.

## Order of work, if option 2 is chosen

1. Write the class contracts the Portable host is missing: graphics and sound
   have no `hal/classes` header yet, and net has drivers but no header.
2. Write `hal/unix` adapters that implement `qos_*_ops` over today's raw files,
   behind the existing table (no ABI change), and prove them with the
   Portable headless tests.
3. Add the generator: driver JSON plus class headers produce the class list
   and the `appside/hal.c` binding. Sol only, and a CI check that the generated
   files are current, kept within the 15-20 minute CI budget.
4. The ABI bump: switch `qos_hal_t` to sub-tables, keep the runtime members in
   place, bump `QOS_ABI_VERSION` and rebuild every image. This is one PR,
   merged only together with the rebuilt Portable SDK.

## Checks that must run on Jack's Mac or the Pi

- The Portable boot (`qosp-gl`) with the Main profile and the desktop apps,
  including graphics, sound, keyboard and block storage.
- `qos build` Main and the desktop plugins, and the Portable SDK package, after
  the bump.
- The Pi 4B image with the data partition and storage replay.

The box can run the headless Portable tests and type-checks but not a windowed
boot.
