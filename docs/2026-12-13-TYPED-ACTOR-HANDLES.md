# Typed actor handles in QOS and the shell

fprisc 0.24 removes the untyped actor handle: `spawn` answers an `Actor q`, its
body gets a `Self q`, and an Int is no longer an actor
(fprisc `docs/2026-12-13-TYPED-ACTORS-T3.md` and `-T4.md`). This note says what that
changed here. `fprisc.lock.json` names the compiler it needs.

## What a service looks like now

- **Endpoint and namespace requests carry their own Reply.** `EP.Read h n to`,
  `EP.NsOpen path mode to` and so on: the answer's type is fixed by the request, and
  a service that forgets to answer, or answers twice, does not compile. `EP.refuse
  why q` answers any endpoint request with an error; `EP.forward owner path mode to`
  passes an open on.
- **Services whose answers all have one type keep `(from, id, request)`**: block
  I/O, net, lifecycle, storage, and the app session and worker. There is nothing for
  a per-request type to say, and `AC.callWithin`/`AC.callUntil` speak it.
- **UART and timer interrupts are still bare Ints** in the driver's mailbox.
- **0 no longer means "no actor".** Optional services are `Option`: the namespace an
  app may run without, the storage handle of a shell without a disk, a pane's worker.
- **A type that carries a handle names the handle's type.** `Type (Qsys sys st vfs
  log apps)` checked nothing: a lower-case field takes any value and gives back any
  type, and three tests had gone wrong behind it. `Qsys`, the app and launcher
  capabilities and FPRLive's states now say `Actor EP.Ns` and so on.
- A loop takes its `Self q`; a helper that only sends and waits for answers takes a
  `Me`. A message for an actor of unknown type goes through `T.untyped`.

## Which timed call to use

`T.callUntil` with a deadline, as a rule. `T.callWithin` starts a helper actor for
every call, with two costs:

- The runtime keeps a record of every actor it ever started, about 850 bytes. A loop
  that reads a pane a few times a second would grow for as long as the machine is
  up. `tests/appsessionmemory.fpr` caught this in the pane reader.
- The service sees the helper as the caller. A lease belongs to the actor that
  opened it, so a read of it through `T.callWithin` is refused
  (`tests/filesreclaim.fpr`).

`T.openSession` and `T.callVia` keep one helper for many calls; the shell's frame
calls use that.

## Old app images are refused

The messages between an app and the system changed shape, and nothing in an image
said so: the code generator and the runtime layout did not move between fprisc 0.19
and 0.24. So both stamps moved here: `QOS_ABI_VERSION` is 25 (Portable), and a native
image's `nativeabi` now includes `QOS_MESSAGE_ABI` (`qos/appside/qos_abi.h`). An app
built before this change is refused with a message that says to rebuild it. Raise
`QOS_MESSAGE_ABI` whenever an app-facing request or answer changes shape.

## Module versions

Every module in `release.toml` that has an actor in its interface has a new major
version: uart 8, timer 7, blockio 14, qlog 34, storage 6, ep 9, epclient 10,
epservice 10, block 14, fs 16, net 9, lifecycle 18, blockep 14, files 14. coreutil,
timefmt and tui did not change. The store and every older pin were moved to 0.24's
module hashes with `fpr repin`; one blob, lifecycle v8.0, could not be loaded before
either and keeps its old name.

`fpr commit` used to refuse any module over `std/typedactor`, because the toolchain's
own files use each other without pins. The compiler named in `fprisc.lock.json` has
the fix.

## Tests whose meaning changed

- `epmemory`: the case of a client pinned to an old ep is gone. Such a client no
  longer compiles.
- `epbench`: the raw rows are now "held (a bare call)" and "held (in a session)".
- `runprog`: a program that says `kill 5` is now refused by the compiler. It used to
  fail when run.
- `appjobs`, `nativerefusal`, `filesshutdown`, `storagedeadlines`: the fixtures
  report through typed requests; what they check is the same.
- `docs/evidence/2026-11-03-fprisc-pin-trial/typedcase_receive.fpr` shows a hazard
  that the compiler now refuses, so it no longer compiles. It is kept as evidence.
- `tools/fixtures/block-trial.fpr.in` is not converted: the module and the script
  that used it were removed on 13 November.
