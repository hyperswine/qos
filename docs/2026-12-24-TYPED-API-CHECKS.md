# QOS API type checks

24 December 2026. Follow-up to the [untyped API review](2026-12-24-UNTYPED-APIS-REVIEW.md).
The review records the earlier behaviour. These checks use the compiler pinned
in `fprisc.lock.json` at `d8fd5d31`.

## What a caller can rely on

Of the 31 loose declarations in the review, 24 now have concrete types.
The store binding and two graphics calls also have stronger contracts.

- `Sys.caps Unit` returns text. `Sys.storeReq` takes a numeric operation and a
  string, then returns a result. `Sys.bindStore` ties its prototype to the
  actor's message type. The loader still checks for the timed RPC variant.
- GPIO takes integer pins. Use `Unit` to read the trace length, clear the
  trace, poll input or read the time. Input events are triples and sound commands carry
  six integers.
- Block calls take a `Device`. A single-page write returns `Unit`. The batched
  record writer returns a byte count. Network reads return text, writes return
  a count and closing a connection returns `Unit`. The C adapters must return
  the actual unit value so it can travel through a typed mailbox.
- Both renderers return a pair of integers for draws and dynamic bytes. The
  UI layer takes a list. Scene and entity shapes still depend on the renderer.
  The two raw timed receives and two module lookup functions also retain
  caller-selected types. A raw inbox ID or export name carries no static
  type information.

A valid type does not confer permission. The Editor's `runprog` fixture checks
that `blkPages 0` fails compilation and that requesting a real block device
from a confined program is still refused at runtime.

## Internal records

QLog's record headers, metadata, replay index and cached entries now specify
their field types. The scan helpers keep a URL, page and byte count together.
The new module pins are QLog 39.0, FS 18.1 and Lifecycle 23.0. Header encoding
and field order are unchanged. Manifest and executable image headers now
distinguish text, integer fields and lists of access pairs. Dungeon objects,
enemies and composite goals have concrete payloads too.

The review's estimate of 42 constructors included generic fields. This pass
covers 15 constructors. Shared storage RPC error payloads, app scene encodings
and polymorphic live app models need separate compatibility decisions.

## Running the checks

From the QOS root with `FPRISC_ROOT` pointing at the pinned compiler checkout,
run the first command for the source tree and the second against a staged
Portable SDK.

```sh
sol tools/typed-apis.sol
sol tools/typed-apis.sol "$SDK_PREFIX"
```

Each case compiles a valid control, then changes one expression and requires
a type mismatch. An import failure or compiler crash fails the test. The
checkout checks cover 31 foreign call cases, 15 constructors and six index
helpers. The SDK checks use `qos new` and `qos check` on an app that reads
capabilities, a pin or the block device size. Neither check executes the
generated programs.

For broader compatibility, run `sol tools/fpr-lock.sol check` and
`sol tools/release-modules.sol check`. The hosted fixtures `filelazy`,
`bufferedsave`, `appjobs` and `runprog` exercise the application paths.
The native `blockconform` fixture checks both the disk and RAM drivers.

Check QLog, GL service and networking through an importing program. With the
pinned compiler, checking these modules as standalone programs reports an
unknown `Device` in QLog or a clash with prelude names `serve` and `Bytes`.
The same diagnostics occur with the earlier module sources.
