# Native Main, Shell.qa, Editor.qa and Server.qa

Status: intent, not implemented. Port the Portable Main experience to Native without creating a second desktop.

## One profile, two targets

[Main.toml](../profiles/Main.toml) already names the shared GUI entry; the [Portable Main builder](../tools/main-profile.sol) builds it and adds desktop apps as files under `/apps/`. The [Native kernel builder](../tools/build-native.sol) seeds boot fixtures, and the [Native process-image builder](../tools/build-process-app.sol) already packages and checks relocatable images. Use those mechanisms, not a Portable host on Native.

One profile declares the shell, stable app IDs, and the set of shipped apps. The build emits separately built, target-qualified archives; same source and behavior does not imply binary ABI compatibility. Declare explicitly which apps the selected Native board supports. Seed a fresh Native disk, reuse the namespace and `/apps/` discovery contract, and preserve user files on upgrades. Refuse a wrong-target archive with a named diagnostic before launch. Retain the serial launcher as a rescue path, not a second graphical shell.

Start on one RV64 QEMU target. Prove common service wiring, disk discovery and process launch separately from graphics. The documented Native virt HAL has block and network, not Portable’s display/input backend. Add the smallest framebuffer and keyboard path that works with the existing scene and input contracts. Land one real tile (Files or Clock), then expand the catalogue. Do not require GPU acceleration, a physical board or every app to make the first slice reviewable. Validate one physical target separately before making a board support claim.

## The shell language

[Terminal.qa already contains qsh](../programs/mods/termapp.fpr): pipelines, bindings and namespace jobs that resume on reply. Extract the model-independent parser, evaluation and I/O protocol rather than introduce another command language. Preserve existing interactive behavior where practical; document deliberate syntax changes. Shell.qa is the interactive frontend; Editor.qa is the document frontend. Decide whether Terminal remains a compatibility name or is replaced only after the same corpus works in both. Neither frontend should implement its own evaluator.

Give the language a small Sol-like grammar: literals, names, bindings, pipelines, and straightforward Result handling. For v0, keep data and resource limits explicit: bounded bytes per read/write, source and parse limits, a per-run work budget and cancellation. No dynamic loading, general host process execution, or unrestricted compiler access is needed. Values are ordinary data; the namespace adapter owns the real handles. A scoped file operation must close exactly once on success, error or cancellation. Distinguish EOF, partial writes and cancellation, and document what is already durable; do not advertise a transaction around arbitrary I/O. Resolve relative paths against the shell’s explicit namespace context, not the host working directory. Pass the same capability scope to scripts launched by Editor and Shell.

Implement a small FP-RISC parser/evaluator first, using a direct interpreter as a semantic reference if useful. Stax is the preferred small bytecode target if it earns its place with simple implementation and measured startup. Do not promise an existing complete Stax backend. WASM is a later interoperability option, not a prerequisite or a substitute for the namespace contract. Portable Editor can offer full Sol as an explicitly different runner; it must not silently run the same qsh script as Sol. Text editing, diagnostics and saving work without a VM or host compiler.

The candidates start at different levels of maturity. FP-RISC already has a [WAT parser and executable interpreter](https://github.com/hyperswine/fprisc/tree/4baad99edef5d05a258eedfe17b15645f825321f/examples/wasm); [Stax is a design sketch](https://github.com/hyperswine/fprisc/blob/4baad99edef5d05a258eedfe17b15645f825321f/examples/stax.fpr). The [WASM implementation record](https://github.com/hyperswine/fprisc/blob/76bde7531e196c94ddce71df9a1fe76a0f4c98e7/docs/2026-10-05-WASM-VM.md) reports 57 in-tree semantics tests passing, not Native QOS validation. Its host shim uses in-memory files and does not implement the scoped close contract; binary loading, WASI and pre-execution validation were left open. If a VM comparison is useful, use the existing WAT interpreter on the same small fixture with a bounded in-memory adapter. Compare cold latency and peak memory against direct qsh before building a new VM. Keep real handle ownership and cancellation in the shared namespace adapter.

Measure cold parse-to-first-result latency and warm evaluation separately, with input size and target recorded; measure file service latency separately. Choose the threshold after a baseline, rather than declaring a speedup without a run.

## Server.qa and fault boundaries

Ship as a supervised headless app, not as a child of the GUI. First fixture: serve a read-only granted directory on an explicitly configured endpoint, off by default on the profile. No arbitrary process execution, remote interactive shell, uploads or implicit public listener in this slice. Cap simultaneous work, request size and wait time; refuse out-of-scope paths. Stopping or crashing Server.qa must leave the desktop, file service and other apps usable.

## Acceptance

1. Boot a clean Native disk to Main. Discover and launch a real app, close it, and return to Main. Reboot with a saved file and verify it remains. Corrupt or substitute a wrong-target test archive and see a diagnostic without wedging Main.
2. In Editor, run a file that reads an input and writes an output. Run the exact bytes in Shell and Portable; compare results, byte output, and diagnostics for a missing file, an I/O error and cancellation. Check closure and no orphaned I/O jobs after cancel.
3. Run the server fixture with Main both present and absent. Exercise scope refusal and a supervisor-observed fault. Record which target, image hash, app versions and services were used. These are gates, not completed results.
