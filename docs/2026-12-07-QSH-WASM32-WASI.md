# Running a compiled qsh command on QOS Portable

Working prototype, 7 December 2026. Tested with sibling QOS and FP-RISC development checkouts based on `d3037dd` and `4baad99e`. The interpreter and binary reader are required from the FP-RISC checkout containing this change. The release SDK does not package this experiment.

[Terminal](../programs/mods/termapp.fpr) and the [compiler](../tools/qsh-wasi/compile.fpr) share [word splitting, bindings, variable expansion and text stages](../programs/mods/qshsyntax.fpr). The compiler accepts newline- or semicolon-separated commands. Closed pipelines using `echo`, `grep`, `head`, `tail`, `count`, `sort`, `rev`, `nl`, and `uniq` are evaluated at compile time. A top-level `cat /dev/stdin` copies bytes at runtime. A top-level `cat /dev/stdin | count` generates a Wasm loop that reads successive 1 KiB chunks, counts lines, formats the decimal result and writes it. Empty input counts as zero. Like Terminal's text splitter, a trailing newline on nonempty input contributes an empty final line. Runtime bindings, other stdin pipelines and general namespace jobs are outside this slice.

`compile.sol` invokes the FP-RISC frontend and WABT to produce an ordinary preview1 command binary exporting memory and `_start`. The [Portable runner](../tools/qsh-wasi/portable.fpr) reads those bytes from a QLOG record. FP-RISC's `examples/wasm/commandbinary.fpr` decodes the supported declarations and instructions, checks section boundaries, branch targets and stack effects, and builds a program for the existing `wasmvm.fpr`. The Portable host executes that binary directly. WABT is a build-time dependency only.

## Reproduce

From the QOS checkout with WABT on PATH, the matching FP-RISC checkout in `../fprisc`, and the matching Portable host built locally:

```sh
work=$(mktemp -d)
../fprisc/fpr sol tools/qsh-wasi/compile.sol tools/qsh-wasi/demo.qsh "$work/module.wasm"
printf 'first\nsecond' > "$work/input"
../fprisc/fpr sol tools/mkdisk.sol --record qsh/module.wasm "$work/module.wasm" \
  --record qsh/stdin "$work/input" "$work/test.disk" 4
../fprisc/fpr sol tools/build-checkout-app.sol app tools/qsh-wasi/portable.fpr \
  "$work/runner.qa" "$work/build" 1
FPR_DISK="$work/test.disk" ./qos/qosp --yes "$work/runner.qa"
```

The guest prints `hello from qsh`, `0`, `π on WASI`, and `2` on separate lines. The runner stores exact guest stdout in `qsh/stdout`; its console also includes host framing. Use a fresh disk for each experiment. To run the decoder and VM regressions, run `./fpr run examples/wasm/commandtest.fpr` from the matching FP-RISC checkout.

## Execution boundary and evidence

The compact reader accepts the compiler's declaration layout, four i32 locals, one bounded 64 KiB memory, the supported i32 and control instructions, and one active data segment. General WASI binaries, alternate section layouts and arbitrary imports require a wider decoder. The standard-stream adapter implements single-iovec preview1 fd_read on descriptor 0 and fd_write on descriptor 1. The host supplies input and buffers output until completion. There are no path imports, preopened directories, clocks or host command calls. Source is capped at 4 KiB, the binary and each stream at 16 KiB, and each invocation at 400,000 guest instructions.

- WABT validated the demo binary (501 bytes, SHA-256 `2ea21a54067dd5c8973e4c93c9f786ad8796beebb355987453e3a2b0fe8be0e3`). Node's preview1 implementation, macOS QOS Portable, and the Pi 4B's Linux ARM64 QOS Portable host executed identical bytes with identical input. The 1,368-byte input crossed the guest's read-buffer boundary. All three produced the same 31 stdout bytes including the line count of 73.
- The Pi test used a separate headless host and disk while the GUI service stayed running. The interactive Terminal app was also rebuilt with the extracted parser. The compiler is a contributor tool; compilation and launch from the live Terminal and Editor remain future work.
- Mac Portable refusal checks covered a truncated section, a changed import, stack underflow, an out-of-bounds iovec, the wrong file descriptor and a looping guest exhausting fuel. Only successful commands publish stdout.

The next useful extension is one scoped namespace read, shared by Terminal and Editor with the same explicit grant, deadline and cancellation behavior. Compare its byte output and errors with direct qsh before adding general file writes or evaluating a larger guest runtime.
