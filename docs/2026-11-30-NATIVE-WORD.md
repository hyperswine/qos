# QOS Native builds again: the HAL without Word (30 November 2026)

Kind: delivery record.

FP-RISC 0.17.0 (the pin, 57ac732a) has no `Word` type: fprisc 9200fec3 replaced
it with `I32` and `I64`. QOS Native's four raw units (`hal/virt/plic.fpr`,
`virtio.fpr`, `blockpolicy.fpr`, `netpolicy.fpr`) still used it, so no rv64
kernel or process image built. CI compiles neither, and did not notice.

## The migration

- 64-bit values and C `uintptr_t`/`uint64_t` exports are `I64`. Equality, `and`,
  `shr`, wrapping `+`/`-` have the same bits as before; `I64` ORDERS as signed,
  so `blockpolicy`'s unsigned comparison still splits bits 62-63 from the rest.
- 32-bit registers (PLIC, virtio-mmio) read and write as `I32`. Comparisons that
  need an order are `I32.geU`; a 64-bit value is stored by its low 32 bits.
- A raw unit cannot turn an `I32` into an `Int` or `I64` at 0.17.0: `I32.toInt`
  and `toIntU` answer an allocated `Result`, and `I32.toI64U` is refused under
  `--raw`. So `irqClaim` reads the source id from the claim register's ten id
  bits (a PLIC has 1024 sources), and `netpolicy`, whose fields are plain
  memory, reads U32 fields as two 16-bit halves.

## hal/virt/rtshim.c

Two symbols fprisc's `machine/virt` does not supply at the pin; its own
`make bare-metal` fails on `strlen` there too. Both are weak, so a later fprisc
that defines them wins.

- `$arc.I32*` (`fpr_fn__x24arc_x2eI32trunc` and seven more): the ownership
  adapters of I32 operations. The builtin runtime has them in
  `machine/builtin/arc.c`; `machine/virt/rawunit.c` has only the I64 ones, though
  fprisc's `clint.fpr` calls `I32.trunc`.
- `strlen`: GCC 14 turns the runtime's length loops into calls to it, even with
  `-ffreestanding -fno-builtin`; `memshim.c` has only `mem*`.

## Tests

`tools/native-fixtures.sol` reads a `#: csrc` header (test-only C). `virtio` and
`netpolicy`, the differential checks against independent C, are now fixtures,
and `plic` is new: enable masks across word boundaries and bit 31, then a real
UART interrupt claimed, masked and re-armed. CI builds and boots these and
other fixtures, runs `native-image-check.sol rv64`, and builds the rv32 kernel
and an rv32 process image.

## Results (fprisc 57ac732a, macOS; QEMU virt)

- `native-fixtures.sol`: 29 fixtures pass: plic, virtio, netpolicy, and 26 of the
  53 that already had a `#: expect` header (blockrange, leaseslots, disknative,
  blocklifecycle, blockconform, fsbench, ipcbench, tuiframes, ...).
- `programs/system.fpr` builds and boots to the launcher's permission prompt.
- `native-image-check.sol rv64`: 3 of 3. `make bare-metal` (qos-virt.mk) builds.
- fprisc main 1130e18d: plic and blockrange pass.
- The rv64 CI commands and the rv32 builds also pass in `debian:trixie` (arm64,
  the released 0.17.0 Linux compiler), with Debian's gcc 14.2 and QEMU 10.0.13.

Not passing, and not from this change:

- `native-image-check.sol rv32`: kernels and images build and boot, then stop at
  "storage actor admission: <9005.0>": a `Sys.spawnInbox` that returned an
  actor is matched as `Err`. Unmodified main, given only the missing `strlen`,
  stops the same way. rv32 links none of the migrated units.
- `epmemory` runs and reports 22 retained message roots (cause not examined;
  no older baseline was run).
- 26 fixtures do not build as native kernels. Most link primitives only Portable
  has (`Sys.compile`, `Sys.attachImage`, `gl*`). Others stop in the FP-RISC
  compiler first: `std/fs#eb554fc5` fails 0.17.0's safety check (editor,
  loaderfail, pathnotes, selfhost, sysdisk); `filepolicy` has a type error;
  guishell, panemvu and shelllayout need the qos-guishell submodule, absent
  here; qsysfail's compile was killed (exit -9, not examined) in the sweep and had
  not finished after five minutes alone.
