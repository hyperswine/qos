# Every program and test compiles in CI (19 December 2026)

## The gap

CI's type-check steps cover the public SDK modules (`sdk/qos/*.fpr`), `apps/hello_proc.fpr`, and a few services checked as `unsafe extbase` wrappers. Nothing compiled `programs/*.fpr` or `tests/*.fpr`, about 190 files. A change could break them and CI stayed green. On 8 December that happened: the "Eliminate unsafe" commit (8b1ad79) left six programs uncompilable, and they were found by hand (fixed in 7a19883).

## The check

`sol tools/corpus-check.sol [--jobs N]`, run from the checkout with `FPRISC_ROOT` set to the pinned fprisc tree, compiles each `programs/*.fpr` and `tests/*.fpr` to assembly for QOS Portable (`--target=qa64`), N at a time. It uses the same `FPR_HOME`, `FPR_PATH` and `FPR_FOREIGN` as the app builds. A file without `main` is a library unit that other tests import (`tests/mathv1.fpr`, `tests/appa.fpr` and others). It is counted as a library, because the tests that import it compile it. Any other compile failure fails the check, and the start of the compiler's output is printed for each one.

CI runs it in its own job, `qa64-corpus`, so it runs beside `sol-native` instead of after it. The job builds the pinned compiler the same way (about 6 minutes) and passes `--jobs $(nproc)`.

On the pin f1324ae0 at 14f9473: 173 files compile, 20 are library units, none fail. Here, with 6 jobs, it took about 8 minutes, roughly 2,000 CPU seconds in all. The slowest files (`tests/guishell.fpr`, `tests/layoutpi.fpr`, `tests/mainmemory.fpr`) take nearly 4 minutes each.

## Not covered

The check compiles. It does not run the `#: expect` tests, which need the Portable host. `tools/native-fixtures.sol` runs the kernel fixtures on QEMU in `sol-native`.
