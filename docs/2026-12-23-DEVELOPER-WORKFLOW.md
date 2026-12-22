# Building, testing and previewing a QOS application

23 December 2026 · Developer guide for the SDK sources following `b87a6df`.
These commands first appear in the development SDK. Run `qos --help` to
check the installed version. SDK 0.9.7 predates this workflow.

## Start with an installed SDK

```sh
qos new counter
cd counter
qos doctor .
qos targets
qos check
qos test --seed 1984 --cases 128
qos build
qos inspect build/counter.qa
qos dev
```

For a standalone process use `qos new meter --kind app`. On an AArch64
Portable SDK with a headless host, `qos dev meter --once` builds the process,
runs it once and reports its exit status. A desktop plugin needs Main and
the graphical host. Check the target list before choosing an SDK.

## Understand a failure

- `qos doctor [PROJECT]` checks the SDK metadata, host architecture, compiler
  digest and tool paths. Give a project to validate its manifest and SDK
  constraint. `qosmeta which --json` explains the SDK selection.
- `qos targets` reports build and run availability for Portable and each
  RISC-V target. The Portable host list distinguishes headless and GL.
  Standalone Portable process builds currently require AArch64. QEMU
  availability does not imply that a kernel supplies a graphical shell.
- `qos check [PROJECT] [--target TARGET]` type-checks the actual entry,
  including the generated plugin adapter when applicable. Native checks
  use the foreground configuration. It leaves no package. Linking, resource
  limits and native overrides are still checked by `qos build`.
- `qos inspect APP.qa` shows size, hash, manifest, permissions, target
  and SDK compatibility. A readable archive can have `compatible: false`.
  Compatibility describes the package contract. Loading still requires
  the runtime and the ordinary install and launch checks.

All four commands and `qos test` accept `--json`. Standard output carries
one object with `format = 1`, `command` and `ok`. Compiler diagnostics retain
their FP-RISC file names, positions and diagnostic codes. Operational errors
use `error`. Usage errors exit 2. A failed check or test exits 1. Diagnostic
notes including unchecked development pins go to standard error.

## Connect to a service

The [weather client](../tests/sdk-weather/main.fpr) declares a read grant
on `/services/weather`. It uses the standard desktop adapter and ordinary
job permissions. No weather-specific code lives in Main.

```fpr
R = use "qos/resource".
C = use "qos/command".
Msg = Type (Reading (Result Int R.Error)).
refresh = C.request (R.readInt "/services/weather/temperature") Reading
          |> C.timeout 60 |> C.latest "weather".
```

`R.discover "/services/weather"` lists names under that directory. Decode
text with `readText`, integers with `readInt`, or supply a custom decoder to
`reader`. The decoder checks the reply shape. String errors from existing
providers are classified at the boundary. Unrecognized errors retain their
original message in `Failed`. A timeout on a mutation can mean the outcome
is unknown. Check the current value before deciding whether to try again.

For a process with a namespace, `qos/service` exposes typed callbacks,
registration, directory discovery and one-shot calls with millisecond
budgets. The [example tests](../tests/sdk-weather/tests/main.fpr) register
an actual provider and route integer readings to the desktop model. The
provider exists during the tests. A regular launch on a system without
that service displays an unavailable state.

For a resource-session router, `qos/handle` checks a named contract at open.
Choose a codec such as `Handle.integer "sensor/i64-mC"` and explicit rights.
`get` and `put` return a result and the next linear channel. Pass that
channel to the next operation or to `close`, including on error. The router
and namespace are distinct existing protocols. An actor must have access
to the appropriate one.

## Route asynchronous work

Keep `C.start (model, commands)` as the initial value and use
`C.step update input` for desktop events. The model is available as
`app.model`. `input` maps each non-reply event to application messages.
`C.request` associates a typed result with its message constructor.
For lower-level integration use `batch` and `accept` with a session-local
state. Give this router exclusive ownership of its reply tokens.

- `latest` supersedes prior work sharing a nonempty key. `debounce` holds
  requests for a number of explicit desktop ticks. `timeout` starts
  counting ticks on dispatch. The provider's own I/O budget remains active.
- `cancel` and `close` stop reply delivery. They cannot roll back a write.
  Keep the state returned by `close` if the same session will be reused.
- `qos/preferences` provides `load`, `listen`, `answer` and `save`. Listening
  keeps one subscription for repeated queries. The app validates its schema,
  handles conflicting revisions and decides when to persist.

## Test and replay

`qos test` builds a fresh headless process and a private disk in a temporary
directory under `build/`. It uses the selected Portable compiler and host,
requires AArch64, and removes the test workspace after execution. It runs
trusted project code with a clean test identity. Production app storage and
the ordinary application archive are left alone. Build and run each have a
120 second limit.

A project exports `suite seed cases` in `tests/main.fpr`, returning a
nonempty list of `std/test` outcomes. The default seed is 1 and the default
case count is 100. Use seeds 1 through 2147483646 and 1 through 100000 cases.
A failed property prints a case seed for `qos test --seed N --cases 1`.
`qos/test.traces` reduces a failing input by deleting events.
`intTraces` also tries smaller nonnegative operands. Use
`values seed field count bound` to generate a separate stream for each
field of a case. See the [property suites](2026-12-23-PROPERTY-TESTING.md)
for the test matrix, replay commands and failure logs.
Keep generators and predicates deterministic and start each trace from a
fresh model. Provide ticks and replies explicitly. `reply` checks the
supplied mock grants against the real desktop permission rules.

## Development loop

`qos dev` watches the same source and configuration inputs as the builder.
Two matching samples coalesce saves. A failed build leaves the existing
process running. A successful rebuild stops the previous child before
reopening `data/dev-ID.disk`. App data written to this development disk
persists. Unsaved in-memory state is lost. Restart is a process restart.
Close the watcher with Ctrl-C.

AArch64 desktop previews build a private launcher from the SDK shell once
per watch session and open the edited plugin in a window. The first build
can take longer. On hosts that only support plugins, choose the app from
Main's dock. `--once` runs a single build and launch without watching.

## Reproduce from a checkout

Use the normal SDK stager. To stage a small development SDK for headless
tests, first build `qosp` and pass `--surface-host none`. Use `--profile`
with matching prebuilt Main, qosp and qosp-gl for desktop previews.
`--host-dir DIR` selects an alternate directory of matching host binaries.

```sh
fpr sol tools/sdk-developer-check.sol /path/to/sdk-prefix
fpr sol tools/sdk-developer-check.sol /path/to/sdk-prefix /path/to/GitHub
```

The second invocation also checks temporary copies of the extracted Files,
Terminal and Editor projects with [model tests](../tests/sdk-apps).
