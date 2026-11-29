# The Sol tools without shell launchers (29 November 2026)

Kind: delivery record. Follows 2026-11-29-SOL-TOOLS-ON-FPRISC-MAIN.md.

That change added three shell launchers (`./qsol`, `./qbuild`, `./sweep`)
to run qos's scripts with the FP-RISC checkout's Sol. The repository's
Sol-only policy (`tools/sol-only-check.sol`, run by CI) refuses tracked
shell scripts, so they are gone:

- Run a script with the checkout's `fpr` directly:
  `$FPRISC_ROOT/fpr sol tools/qbuild.sol build host`, `... tools/sweep.sol`.
- A step that starts another Sol script uses `K.solCommand` (new in
  `tools/sdk/sdk.sol`): `$SOL` when set, else `<checkout>/fpr sol`, where the
  checkout is `FPRISC_ROOT`, else `toolchain/` when `.installed` exists, else
  `fprisc.path`, else `../fprisc`. Every former bare-`sol` default uses it:
  checkout-build, desktop-apps, main-profile (it passes `SOL` to the compiler
  daemon only when set), sweep, ccobj's fallback, native-fixtures,
  native-image-check, build-process-app, the Pi reliability and program
  builds, models/build, and the Spectre integrated build and WCET runner.
  `K.qosRoot` is the enclosing git checkout, for scripts that do not know it.
- `native-rt`'s `prepare` takes the Sol command as an argv list. Its caller
  `build-native` used to pass `<fprisc>/fpr` without `sol` when `SOL` was
  unset, which cannot run a script.

`fpr check` passes on every script outside `tools/buildroot`.

The policy check exempts `tools/buildroot/` (29 November 2026). The Pi
first-boot hook `tools/buildroot/board/qosp/rpi4/overlay/etc/init.d/S05qosp-data`
(2026-11-27-PI-DATA-PARTITION.md) is a BusyBox init script on the image, not
a contributor launcher, and is the only such file today.
