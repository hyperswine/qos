# Untyped APIs in QOS: review

Kind: review, no code changed. Written against QOS `main` at `b410a7d`
(23 December 2026, 8:29 PM AEDT), which was still `origin/main` when this page
was written. QOS pins fprisc `d8fd5d31` (`fprisc.lock.json`). The compile
probes below used an `fpr` built from fprisc `86704234`. Between those two
fprisc revisions, `compiler/Infer/Builtins.hs`, `core/prelude.fpr`,
`std/typedactor.fpr` and `std/actor.fpr` are unchanged.

This page writes up a survey of places in QOS where a value is not checked
against a type. The casts and language rules that QOS shares with fprisc are
described in full in fprisc's review of untyped APIs
(`fprisc/docs/2026-12-24-UNTYPED-APIS-REVIEW.md`, in the matching fprisc pull
request). This page says where QOS uses them.

## 1. Method

- **Compiled only:** probe programs for QOS's foreign primitives and module
  lookup, with `fpr compile --foreign=core/foreign.fpr --system=qos-portable`.
  A probe that compiled was accepted by the type checker. None was linked or run.
- **Counted:** the declarations in `core/foreign.fpr`, with a small script, and
  checked by reading.
- **Read:** everything else, including the docs quoted here.

Not checked:

- No QOS host or image was built or run, so no QOS finding here rests on a run.
- Nothing ran on bare metal or a board.
- Whether app code can call each foreign primitive directly was not tested. The
  probes were standalone programs compiled with QOS's foreign file.

## 2. Findings

### 2.1 `core/foreign.fpr`: primitives with a free type variable

`core/foreign.fpr` declares the primitives that QOS implements in C. It has
79 declarations, and 31 of them have a free type variable: a lowercase type
that no argument fixes, or one that lets any argument through. The file header
says (lines 22-24): "The types are the ones the compiler had, verbatim,
including the many that are `a -> b`: those were never really typed, and giving
them honest types is now a change to THIS file rather than to the compiler."

| Line | Declaration | Signature |
|---|---|---|
| 29 | `glRender` | `a -> b` |
| 30 | `glRenderUi` | `a -> b -> Int -> c` |
| 32 | `inputPoll` | `a -> b` |
| 33 | `sndPlay` | `a -> Int` |
| 37 | `blkPages` | `a -> Int` |
| 44 | `blkRead` | `a -> Int -> b` |
| 45 | `blkWrite` | `a -> Int -> b -> Unit` |
| 47 | `blkFlush` | `a -> Int` |
| 48 | `netPoll` | `Int -> a` |
| 49 | `netRead` | `Int -> a` |
| 50 | `netWrite` | `Int -> a -> Unit` |
| 75 | `Pin.mode` | `a -> Int -> Unit` |
| 76 | `Pin.read` | `a -> Int` |
| 77 | `Pin.write` | `a -> Int -> Unit` |
| 78 | `Pin.wire` | `a -> b -> Unit` |
| 79 | `Pin.feed` | `a -> Int -> Int -> Unit` |
| 80 | `Pin.tget` | `a -> Int` |
| 81 | `Pin.tlen` | `a -> Int` |
| 82 | `Pin.tclear` | `a -> Unit` |
| 87 | `Sys.caps` | `Unit -> a` |
| 88 | `Sys.storeReq` | `a -> b` |
| 102 | `Sys.receiveUntil` | `Int -> Int -> Result a String` |
| 103 | `Sys.receiveFromUntil` | `Int -> Int -> Int -> Result a String` |
| 109 | `timeNow` | `a -> Int` |
| 114 | `Sys.bindApp` | `a -> b` |
| 115 | `Sys.bindStore` | `a -> b` |
| 116 | `Apps.list` | `Unit -> a` |
| 117 | `Apps.read` | `String -> a` |
| 120 | `Mod.fn` | `String -> String -> a` |
| 125 | `Mod.rowFn` | `Int -> Int -> a` |
| 134 | `Sys.growLog` | `Int -> a` |

- **Reach:** any QOS unit sees these names, because the build passes the file
  with `--foreign=` (`dependency.mk`). Most callers are OS modules and tests.
- **Documented:** yes, in the header quoted above.
- **Probes (compiled only):** all accepted.
  - `Sys.caps Unit` used as an `Int` and added to 1.
  - `glRender "not a scene"` with its result used as a `String`.
  - `Mod.fn "h" "n"` used as an `Int` and added to 1.
  - `Pin.read "pin name"`, giving a `String` where a pin number is meant.
  - `Sys.receiveUntil 0 0`, whose `Result a String` was printed.
- **SDK use:** `sdk/portable/qos/process.fpr:18` and
  `sdk/portable/qos/display.fpr:75` compare `Sys.caps Unit` with a string, so
  there the free result is used as text.

The other declarations in the file use concrete types. Several take a
`Device`, such as `conWrite : Device -> String -> Int`.

### 2.2 Casts shared with fprisc

fprisc's `Handle.to*` built-ins are unchecked casts, and `std/typedactor`'s
`T.untyped : AnyActor -> Actor p` gives an actor of unknown type any message
type. QOS uses both directly.

- `Handle.to*` in QOS source:
  - `std/net.fpr:67`: `installed word = if word == 0 then None else Some (Handle.toActor word).`,
    which turns an `Int` word into an actor.
  - `programs/mods/epclient.fpr:185`: `Handle.toActor next`.
  - `programs/mods/ep.fpr:182` and `programs/mods/resourcesession.fpr:408`:
    `(Handle.toAny from, Handle.toReply fields)`, rebuilding a reply's sender and
    reply handle from its fields.
  - `programs/mods/uart.fpr:184`: `Handle.toSelf (Handle.ofSelf me)`, a round trip.
- `T.untyped` is used in many QOS files, including OS modules, the
  `bsp/spectre-mpu` modules and tests. For example,
  `programs/mods/appclient.fpr:138` sends the app bootstrap tuple through
  `T.untyped (T.any actor)`.

These uses were read, not probed in QOS.

### 2.3 Constructor fields written as bare lowercase names

A field written as a bare lowercase name is not checked: it takes any value and
gives back any type. [Typed actor handles](2026-12-13-TYPED-ACTOR-HANDLES.md)
records that this caused trouble before: "`Type (Qsys sys st vfs log apps)`
checked nothing: a lower-case field takes any value and gives back any type, and
three tests had gone wrong behind it."

- `programs/mods/qlog.fpr:120` still declares
  `Meta = Type (Meta head ver wflag cflag dend shead mroot).`, and lines 117-118
  declare `Rec` and `RecH` the same way.
- **Probes (compiled only):**
  - `M = Type (Meta head ver).`, storing a `String` in the first field and
    adding it to 1: accepted.
  - A copy of `qlog`'s `Meta` shape, storing a `String` in the `ver` field and
    adding it to 1: accepted.
- **Count (approximate):** the same line scan as in the fprisc review matched
  42 constructors in QOS source. It only matches single-line declarations. It
  also matches a type variable that the type declares, such as the `e` in
  `std/storage.fpr:23`'s `Rpc`, and some field names that may be meant as
  integers or text. So 42 is an upper estimate of the declarations affected, not
  a count of defects. Matches include `programs/mods/qlog.fpr`,
  `programs/mods/scene2d.fpr`, `programs/mods/fprlive.fpr`,
  `programs/mods/manifest.fpr`, `programs/mods/dungeonrules.fpr` and tests.

### 2.4 Module lookup by name

- `modFind : String -> (Int, a)` and `modFindAt : Int -> String -> (Int, a)`
  are declared in fprisc's prelude (`core/prelude.fpr:91-100` in fprisc), and
  QOS reaches them as `Mod.find` and `Mod.findAt`.
- `bind : String -> _ .` in `std/loader.fpr:92` and `std/livereload.fpr:119`
  answers whatever `Mod.find` found, at whatever type the caller expects.
- **Reach:** OS-internal, used by the loader and live reload.
- **Documented:** the reload gate compares export arity and the checked
  interface of each export (`modCompatMatch`, fprisc `core/prelude.fpr`).
  `programs/mods/appclient.fpr:30-32` says of unsafe FP roots: "ABI/archive
  trust plus the primitive handshake are the remaining boundary. This is not
  type or process isolation."
- **Probes (compiled only):** `Mod.find "x"`'s second part used as an `Int`,
  and a copy of `bind`'s result used as an `Int`: both accepted.

### 2.5 Endpoints carry values in `IoV`

- `programs/mods/ep.fpr:68`:
  `IoV = Type (IUnit | IInt Int | IStr String | IFn Int | IErr String).`.
  It is a typed sum, but `IFn Int` carries a function as an `Int`.
- `programs/system.fpr:676-678` says: "through the funnel for the gate; the
  resolved value rides IFn. (No in-tree caller applies the fn today -- dynamic
  application goes through Mod.fn PAPs -- so the opaque carrier is honest.)"
- [Driver capabilities intent](2026-12-04-DRIVER-CAPABILITIES-INTENT.md) says
  "Service values are untyped `IoV`".
- The public `sdk/qos/service.fpr:12` narrows values to
  `Value = Type (Text String | Number Int | Done).`. `sdk/qos/handle.fpr:9-10`
  pairs a contract string with a `Codec a` in a `Channel`.
- Read only.

### 2.6 Storage wire, app bootstrap and the host syscall channel

- **Storage wire (internal):** `std/storage.fpr:23` declares
  `Rpc (Actor (Result String e)) Int String String` and
  `TimedRpc (Actor (Int, Result String e)) Int Int Int String String`: an
  integer tag with a string key and payload. `std/storageprotocol.fpr` encodes
  and decodes storage operations over it.
- **App bootstrap (internal):** `programs/mods/appwire.fpr:7` says "Bootstrap
  exchanges primitive tuples before these types." The bootstrap in
  `programs/mods/appclient.fpr:138-140` checks the magic, schema and session id
  of the answer at run time.
- **Host syscall channel (C, internal):** `qos/appside/qos_abi.h:311-312`
  declares `syscall_fn(uint64_t tag, const char *pay, uint64_t len, ...)`, with
  integer tags and byte payloads. The comment at line 64 lists the tags.
- Read only.

### 2.7 Interrupts and register windows

- [Typed actor handles](2026-12-13-TYPED-ACTOR-HANDLES.md) says "UART and timer
  interrupts are still bare Ints in the driver's mailbox."
- [Driver capabilities intent](2026-12-04-DRIVER-CAPABILITIES-INTENT.md) says
  addresses "are numbers", and that a register window "accepts any address.
  Nothing ties a driver to the window it was meant to use." It proposes a
  `Cap.Mmio` token naming one window from the board manifest.
- These are typed as `Int` or `Addr`, so they are not untyped in the sense of
  §2.1. They are listed because the docs name them as unchecked.
- Read only.

### 2.8 The public app SDK is mostly typed

- `sdk/qos/desktop.fpr` `Job` and `Snapshot` are typed sums, though some
  constructors carry text, such as `Value String`.
- `sdk/qos/resource.fpr` has `Request a` and a typed `Error`.
- The loose primitives, `IoV` and module lookup mostly sit under the SDK, in OS
  modules.

## 3. Corrections to the survey notes

- The survey placed `bind` in `qos/std/livereload.fpr:120` and
  `std/loader.fpr:93`. The files are `std/livereload.fpr` and
  `std/loader.fpr`, and the `bind` signatures are on lines 119 and 92.
- The survey quoted "Images are trusted" from a `std/reload.fpr`. There is no
  such file in QOS, and the quote was not found, so this page does not use it.

## 4. Options and questions for Jack

These are suggestions for discussion, not decisions. Nothing here has been changed.

1. **`core/foreign.fpr`:** should the 31 declarations in §2.1 get honest types,
   as its header says is now possible in this file? Which ones first: those the
   SDK uses, such as `Sys.caps`, or the device primitives?
2. **`Handle.to*` and `T.untyped` in QOS:** should each direct use carry a
   comment saying whose word the type is, or move behind a checked route such as
   `T.check`?
3. **Lowercase fields:** should `qlog`'s `Meta`, `Rec` and `RecH` name their
   field types, and should the scan be repeated with a parser rather than a line
   match before deciding?
4. **Module lookup:** is the reload gate's arity and interface check enough for
   `bind`, or should `bind` have a typed form that takes the expected signature?
5. Should any of these get a compile-fail test that records today's behaviour,
   so a later change is visible?
