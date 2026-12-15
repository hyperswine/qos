# qsh as a functional shell for QOS

15 December 2026 · Preliminary proposal · Syntax and APIs open for discussion

## 1. What should it feel like?

A user should be able to start with a familiar pipeline, inspect the shape of
the data, turn a useful expression into a reusable function and deliberately
apply a change. The same vocabulary should work across files, actors, apps,
services, settings and devices. Every operation goes through the QOS service
that owns it. The shell itself needs no universal system privilege.

Here is a proposed worksheet for investigating a slow desktop.

```qsh
let busy = fn p -> p.cpuPercent >= 20
let report = actors.list | filter busy | sortBy .cpuPercent | reverse | take 5

plan report
> report | select [name, cpuPercent, memoryBytes] | table
```

The first line defines a pure predicate. The second builds a reusable query.
`plan` shows what it would read and the result type, without polling actors.
`>` takes a fresh snapshot and displays five rows. A host lacking CPU
accounting should report that limitation during planning when known.
An unavailable metric must never silently become zero.

A second example turns a familiar pipeline into a file operation.

```qsh
let warnings = cat "/home/build log" | grep "WARN" | head 20
let save = warnings | files.create "/home/warnings.txt"

plan save
> warnings
>! save
```

The preview can say exactly which path would be created. It cannot know
the contents without reading the log. Running the last line reads again
and fails if the destination already exists. To save **the exact preview**,
bind the completed read once and reuse the resulting immutable value.

```qsh
> let snapshot = warnings
snapshot | count
>! snapshot | files.create "/home/warnings.txt"
```

All examples above are proposed syntax. Today's qsh does not implement
these prefixes, structured queries or plan bindings.

## 2. Start from the existing shell

- [Terminal](../programs/mods/termapp.fpr) already suspends a pipeline for a
  namespace job and resumes on its reply. Keep that asynchronous MVU model.
  Its current `pure` dispatcher also reads actors, logs and uptime. Those
  observations belong in the query layer because their values change.
- [qshsyntax](../programs/mods/qshsyntax.fpr) shares parsing and text stages.
  Its typed words and pipelines now handle [argument boundaries](2026-10-20-HIGH-VALUE-NEXT.md).
  See the [current syntax and error rules](2026-12-07-QSH-WASM32-WASI.md#current-qsh-syntax).
- [The worksheet](../programs/mods/qshworksheet.fpr) already propagates
  constants, runtime unknowns and errors without issuing jobs. Extend it
  with type and authority information.
- [The Portable WASI prototype](2026-12-07-QSH-WASM32-WASI.md) compiles
  closed text pipelines and two stdin forms. It provides a small execution
  target for parity tests. The interactive shell should remain usable
  without WABT, a compiler server or a host subprocess.

## 3. A small pure language with explicit execution

Use immutable bindings, lexical scope, records, lists, options, results,
conditionals, pattern matching and pure functions. A pipeline passes its
value to the next stage. Preserve records and bytes until a user asks for
text. Rendering a table is a presentation step. Scripts should never have
to parse column spacing to recover a process ID.

Start with bounded collection combinators such as `map`, `filter`, `take`,
`fold` and `sortBy`. Leave arbitrary recursion and background loops for
later. Require explicit text decoding, integer units and path construction
where a conversion may fail. A missing value is distinct from an empty
list, an empty string and a failed read.

| Form | Meaning | May contact a service? |
| --- | --- | --- |
| `let x = e` | Bind an immutable value or a description of work | No |
| `plan e` | Show types, possible operations, scopes, bounds and unresolved targets | No |
| `> e` | Evaluate a pure expression or execute authorised observations | Reads only |
| `> let x = e` | Execute a query once and bind its successful snapshot | Reads only |
| `>! e` | Execute an explicitly mutating plan under existing grants | Only as authorised |

A bare pure expression displays its value. A bare plan displays its summary.
The execution prefix applies to one complete statement. A read followed by
a write requires `>!` for the whole statement. The marker communicates
intent and grants no permissions. Reading a device that consumes data or
acknowledges an interrupt counts as a mutation.

### Values, plans and the interpreter

A useful implementation model is a pure state machine. The following
signatures are sketches, not FP-RISC declarations.

```text
parse    : Source -> Result Script Diagnostics
check    : Catalogue -> Environment -> Script -> Result Checked Diagnostics
describe : Checked -> Summary
step     : State -> Done Value | Failed Error | Request Operation Continuation
resume   : Continuation -> Result Reply Error -> State
```

Only the host interpreter dispatches a request. Given the same inputs and
reply sequence, stepping produces the same requests and values. A system
read creates a plan. Mapping a pure function over it transforms its reply.
Chaining a second operation builds a continuation. No hidden execution
occurs during binding, completion, formatting or inspection.

Track **effects** (possible operations) separately from **coeffects**
(required contexts or grants). Compose both through functions, aliases
and branches. Infer these summaries from the checked tree and trusted
operation descriptions. An unresolved dynamic target stays visible as a
requirement until the service checks the concrete request. For example,
the worksheet might append these comments automatically.

```qsh
let twice = fn n -> n * 2             # Int -> Int
[1, 2, 3] | map twice                 # List Int = [2, 4, 6]
let names = files.list "/home"        # Plan (List Entry)   reads /home
let clean = files.remove "/tmp/a"     # Plan Unit           removes /tmp/a
```

These comments are display metadata. Never write them back into source.
Bound analysis time and constant size. On exhaustion show an unknown
value while retaining the type and required grants.

## 4. Reach the system through one catalogue

Define one versioned operation catalogue shared by Terminal, Editor,
help, checking and host dispatch. Each entry records its stable name,
aliases, argument and result schemas, effect class, required grants,
availability by profile, limits, cancellation behaviour and error variants.
Start with a compiled catalogue. A later service extension must resolve
to a trusted host adapter before it can run.

| Surface | Proposed observations | Proposed changes | Authority boundary |
| --- | --- | --- | --- |
| Namespace and files | `files.list`, `files.read`, `files.stat` | create, replace if current, append, remove | Granted subtree and operation |
| Actors and services | `actors.list`, `services.status` | stop a supervised child, request restart | Supervisor and stable instance identity |
| Desktop and apps | `apps.list`, `windows.list` | launch, focus, close | Session, app manifest and lifecycle service |
| Logs, metrics and clock | `logs.tail`, `system.stats`, `clock.now` | change a logging policy | Visible sources, bounded history and policy owner |
| Settings | `settings.get`, `settings.schema` | validate and apply a revision-checked update | Per-setting read and change grants |
| Network and jobs | `network.status`, `jobs.status` | submit or cancel a named job | Approved endpoint, protocol and job owner |
| Devices and media | `devices.list`, `audio.status` | request an advertised device operation | Driver-owned service and operation-specific grant |

These are targets for coverage. Some require new QOS services or metrics.
A profile can expose a subset. Distinguish unsupported operations, denied
access and temporarily unavailable services without revealing hidden
resources. Completion uses the authorised catalogue snapshot already in
the session. Refreshing live information is itself a query.

Keep short names such as `ls`, `cat`, `ps` and `logs`. Give them explicit
adapters where their existing line-oriented output differs from a structured
operation. Offer `help files.replace`, type-directed completion after `|`
and an explanation of missing grants before submission.

## 5. Authority and failure semantics

1. **Check the whole submission first.** Tokenise quotes, escapes, spaces,
   pipes, semicolons and empty arguments with source spans. Parse and check
   every statement before dispatching the first one. Variable expansion
   supplies values. It cannot inject command names, separators or options.
2. **Narrow authority.** Intersect host policy, app manifest, session grants
   and any script restriction. A script may declare less access. Imported
   functions carry requirements without carrying the author's authority.
   No ambient host shell, arbitrary FFI, raw registers or transferable
   device handles. Keep the [driver boundary](2026-12-04-DRIVER-CAPABILITIES-INTENT.md).
3. **Check again at use.** Resolve relative paths against an explicit session
   snapshot. The namespace owner canonicalises and checks the actual object
   at dispatch, including traversal, aliases, remounts and revoked grants.
   Listing must filter before returning names to qsh. Terminal's current
   root listing plus client-side filtering cannot enforce confidentiality.
4. **Bind sensitive actions to a target.** Preview the concrete operation
   and target. For replacement, include the revision observed by the user.
   Reject stale versions and recycled actor identities. If a service lacks
   conditional replacement, report it. Follow the [Files contract review](2026-12-11-FILES-CONTRACT-REVIEW.md).
5. **Bound each run.** Limit source, evaluation steps, collection sizes,
   bytes, outstanding requests and elapsed time. Yield to the UI between
   turns. Carry a run ID and request ID, propagate cancellation and ignore
   late replies. A future watch stream needs backpressure and a stop rule.
6. **Keep failure out of the data stream.** A failed read stops the pipeline
   before any downstream write. Report the stage, span and typed cause.
   Preserve successful earlier effects in the completion report. A timeout
   after dispatch can mean an unknown outcome. Never silently retry an
   append, launch or device action. Explicit execution provides no rollback.

For example, `files.read "/home/missing" | files.create "/tmp/copy"`
must leave no file when the read fails. If the create reply is lost,
the UI should show the uncertain outcome and offer to inspect the target.

## 6. Compatibility and delivery

Keep existing sessions and saved scripts on legacy semantics initially.
Select the proposed dialect explicitly through a worksheet setting or
script version. Never guess the dialect from a parse failure. In particular,
legacy `let` runs a pipeline, while the new binding can hold a plan.
Offer a migration preview that marks reads and mutations, then require
the user to choose when to switch. Maintain one front end per dialect
shared by all consumers.

| Stage | Deliverable | Acceptance test |
| --- | --- | --- |
| 1 | Lexer, spans and shared syntax tree | Quoted pipes, semicolons, Unicode, empty words and expansion round-trip. A malformed final statement emits zero jobs. |
| 2 | Pure expressions and catalogue-backed worksheet | Terminal and Editor agree on types and constants. A fake host observes zero calls during analysis and preview. |
| 3 | One bounded namespace read | Run `cat "/home/build log" \| count` directly and through Portable with identical bytes or typed errors. Test revoked access, cancellation, UTF-8, empty input and size limits. |
| 4 | One conditional write | A preview has no side effects. Stale revision, denial and upstream failure preserve the original file. Lost replies never trigger automatic retries. |
| 5 | Structured system queries | Filter actor and service records by field. Test an unavailable metric, restricted listing and a disappearing service. |
| 6 | Lifecycle operations and extensions | A supervised restart targets the reviewed instance. Test cancellation, late replies, missing capabilities and an unsupported profile. |

For stage 3 the host can feed a granted file into the existing bounded
WASI stdin adapter. Keep path resolution outside the guest. A general
WASI filesystem or a second command interpreter would add scope before
the first parity test needs either.

## 7. Decisions to revisit after the first prototype

- Should interactive read-only queries run implicitly while scripts retain
  explicit `>`? Measure common command length and accidental reads.
- Should plan composition stay limited to pipelines or admit a small
  pattern-matching block for dependent requests?
- Which operations warrant a separate confirmation in an interactive
  session, and which should be unavailable to unattended scripts?
- Can FP-RISC's effect and coeffect descriptions supply catalogue metadata
  directly while keeping qsh independent of a resident compiler?
- When should a bounded list become a stream? Use log tails and large
  directory listings to measure latency, memory and cancellation first.
