# Saving documents and qualifying the desktop

24 December 2026

## What the save path promises

Opening a file in `save` mode leaves the old bytes alone. On a buffered
v2 device, the storage owner reserves room for both records, marks the
old head dirty, writes the tombstone and replacement, then publishes one
new head. Insufficient space leaves the old value readable. If an
interruption leaves the dirty marker intact, reopening ignores the
unpublished tail. Hardware without flush support can still lose or
reorder writes on power loss. Durable and revision-checked writes require
v3 and refuse a downgrade. The explicit low-level `replace` open retains
its existing truncate-on-open semantics.

Each document save creates a separate
`<path>.<milliseconds>-<id>.~save` before updating the document.
The storage owner checks absence and inserts the copy in one request.
An existing copy blocks that attempt even if identifiers repeat after
restart. A failed target write reports the recovery path. A successful
save deletes only its own copy after verifying the contents.

The TimedRpc tags for buffered save and create-only are 16 and 17.
The actor reply retains the original versioned error type so an already
compiled Files client can decode failures. The new client translates
at the boundary. [Storage protocol tests](../tests/storageprotocol.fpr)
exercise both revisions against the same owner.

## Reproducing the checks

Run from the QOS checkout with the compiler and SDK prerequisites in
[the README](../README.md). The hosted fixtures use the headless host.
The Editor fixture starts a private compiler daemon and waits for its
readiness signal. The native fixture runs two QEMU processes on the
same disposable disk with flush disabled.

```sh
sol tools/build-host.sol plain
sol tools/hosted-fixtures.sol guishell panemvu appjobs
sol tools/hosted-fixtures.sol filelazy bufferedsave runprog
sol tools/native-fixtures.sol nativesave
sol tools/fpr-lock.sol check
sol tools/release-modules.sol check
```

The [CI workflow](../.github/workflows/ci.yml) keeps the fixed checks
and adds these rotating runs each night. Replace 1210 with
`GITHUB_RUN_NUMBER % 2147483646 + 1` to replay a particular run.

```sh
sol tools/property-check.sol host --seed 1210 --cases 4096
sol tools/allocator-properties.sol --seed 1210 --steps 8192
sol tools/property-check.sol system "$PREFIX" --seed 1210 --cases 128
sol tools/property-check.sol terminal "$PREFIX" "$REPOS/qos-terminal" --seed 1210 --cases 512
```

The allocator compares the host, RV32 and RV64 digests. Use `--host`
before `--seed` on a machine without the RISC-V tools. The SDK tests
need a staged Portable prefix. Failures retain logs under
`build/properties`.

## Desktop qualification

Nightly and manual jobs stage Main and both hosts on macOS. The app
revisions in the workflow come from `qos-distribution` at `da4470a506f3`.
For a local replay, set `PREFIX` to that staged SDK, `REPOS` to the
directory containing the six extracted checkouts, and `OUT` to a fresh
build directory.

```sh
sol tools/desktop-qualification.sol build "$PREFIX" "$REPOS" "$OUT"
sol tools/desktop-qualification.sol run "$PREFIX" "$OUT"
```

The build phase compiles each project with the staged CLI and checks
its compatibility report. The run phase installs the apps on a new disk,
checks the storage protocol on a separate disk, and boots the production
Main entry with a short keyboard replay. A second boot uses the
[scripted shell driver](../tests/desktopqualification.fpr) to open and
close Clock, Files, Editor, Terminal, Logs and Disk. Each app must return
a frame and release its session before the next opens. This checks real
plugin loading and shutdown. It does not compare pixels or qualify a
signed release package.
