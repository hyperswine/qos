# QOS architectural constitution and review

15 December 2026 · Architecture review and intent · QOS `91feb59`

This is a source review and a proposed direction. The constitution describes
the system we intend to build. The acceptance tests below have not been run.

## The design we want to keep

Someone should be able to add a service that the authors of QOS never
anticipated. Existing applications should be able to discover and use it
without a new system call, a change to Main or a special shell command.

| Question | Foundation | Responsibility |
|---|---|---|
| Who does the work? | Actors | Computation, messages, state and resource ownership |
| How do I reach it? | URL-addressed files | Discovery, access under grants and opening sessions |
| How do I install and start it? | `.qa` packages | Identity, distribution, execution and lifecycle of apps and services |

These should be the only general mechanisms an application author needs to
understand. A file can represent stored bytes, a live device or an entry into
a conversation with a service. The namespace is itself an actor. Libraries
can offer domain-specific types and convenient operations over this foundation.

## Review of the current tree

The [September audit](2026-09-29-QOS-ARCHITECTURE-AUDIT.md) identified several
competing ways to reach services. The [October design review](2026-10-18-QOS-DESIGN-ALIGNMENT.md)
set out ownership and lifecycle rules. The common endpoint protocol and apps
as files have brought QOS closer to that design. The main remaining pressure
comes from the growing set of features that Main and the runtime know by name.

### Where composition works

- [Endpoint operations](../programs/mods/ep.fpr) cover registration, grants,
  resolution, open, read, write and close. [System services](../programs/mods/sysep.fpr)
  can claim URLs as individual owners instead of extending a central router.
- [Qsys](../programs/mods/qsys.fpr) registers known files with a manager
  that can start a file actor on first open. A persistent name does not
  require a permanently running actor.
- [Graphics](../programs/mods/graphics.fpr) owns the display and multiplexes
  client sessions. A client can open a URL and then speak a specialised
  protocol without owning the display.
- [Apps as files](2026-11-29-APPS-AS-FILES-PORT.md) makes installed images
  discoverable under `/apps/*.qa`. The [image endpoint](../programs/mods/appsep.fpr)
  can serve the bytes of a package through the namespace.

### Where new features still accumulate

| Finding at the reviewed revision | Consequence |
|---|---|
| The [internal Main protocol](../programs/mods/appwire.fpr) has 18 job constructors, including clock, compilation and several document operations. The [public desktop SDK](../sdk/qos/desktop.fpr) exposes a smaller set. | A new kind of work can require a coordinated Main and app rebuild. Moving each new verb into the public SDK would repeat the problem. |
| [App workers](../programs/mods/appjobs.fpr) call uptime, log and compiler primitives directly. [Sound helpers](../programs/mods/sfx.fpr) call the host synthesizer. | Access policy and failure handling can differ between a direct call and an endpoint. Check the semantics of each before merging paths. |
| [Portable boot](../programs/mods/services.fpr) spawns linked implementations of Files and Graphics. | A service can have actor ownership and a URL while still depending on the host build for installation and replacement. A name ending in `.qa` alone does not demonstrate independent loading. |
| [Services](../programs/mods/services.fpr), [Qsys](../programs/mods/qsys.fpr) and [System](../programs/mods/sysep.fpr) each assemble parts of the namespace. | Profiles need different devices and policies. Repeating registration, grant and shutdown logic makes their contracts harder to keep consistent. |

## Architectural constitution

1. **Actors execute independently.** Compose independently running software
   from actors. Keep pure computation and local helpers ordinary functions.
2. **Public resources have URLs.** Expose every externally accessible OS
   resource through the namespace. Discovery respects the caller's grants.
3. **Apps and services share one package model.** Use `.qa` for applications
   and independently deployable services, with a common identity and lifecycle.
4. **Authority is explicit.** A URL names a resource. Grants determine what
   a caller may do, and an open session carries the resulting authority.
5. **Mutable resources have one owner at a time.** Other actors receive
   messages, snapshots or explicitly transferred ownership. Define cleanup
   when either party exits.
6. **Convenience belongs in libraries.** Keep typed clients, MVU commands,
   pipelines and domain vocabulary above the common mechanisms.
7. **New services extend the namespace.** Installing one should require no
   change to unrelated services, the shell or the application wire protocol.
8. **Profiles share semantics.** Where Native and Portable support the same
   resource, preserve authority, results, errors and lifecycle. Report absent
   capabilities explicitly.
9. **New primitives require justification.** Document the attempted
   composition, the concrete limitation, the smallest necessary addition
   and the evidence that would allow its removal.
10. **Fast paths preserve contracts.** Compare each specialised path against
    the ordinary interface for results, ordering, grants, cancellation and
    resource release as well as performance.

### Where the boundary sits

The trusted runtime still schedules actors, transports messages, manages
memory, loads code, enforces supported isolation and connects owners to
hardware. Boot must establish an initial namespace and enough authority to
load the next service. Keep that bootstrap dependency small and explicit.
Cooperative native plugins do not acquire process isolation merely by using
the namespace.

For example, an audio client could open `/services/audio/session` once and
then send typed commands or transfer buffers directly to its owner. The URL
establishes access. No textual encoding or namespace lookup per sample is
required. Private actor messages need no public URL of their own.

## Seven steps to get there

### 1. Establish the foundation and the exception rule

Use this constitution in design review. For each new feature, identify its
owner, URL, package and required grants. For a proposed primitive, record why
an actor, endpoint, library or package cannot provide it. Start an exception
register with the bootstrap dependencies and the condition for revisiting each.

**Acceptance.** A reviewer can classify a proposed feature and identify every
change it would require to the runtime or shared app protocol.

### 2. Inventory runtime operations

Start with [foreign declarations](../core/foreign.fpr), HAL entry points and
their callers. Classify each operation as fundamental runtime support,
service-private access or a replaceable client shortcut. Record its owner,
supported profiles, authority, existing equivalent and migration test.

**Acceptance.** Every app-visible direct operation has a recorded justification
or a replacement plan. Separate hardware access needed by a driver from
convenience access exposed to applications.

### 3. Generalise the desktop command protocol

Let MVU applications request bounded endpoint operations and receive typed
completions through a stable adapter. Preserve request identity, deadlines,
cancellation, close and owner-death behaviour. Retain ergonomic clients such
as document save and private storage. Translate existing jobs during migration.

**Acceptance.** A desktop client can use a previously unknown endpoint without
adding a job constructor. Verify denied access, stale completions and the
[Files revision contract](2026-12-11-FILES-CONTRACT-REVIEW.md). Conditional
replacement must remain atomic at the storage owner.

### 4. Route clock, logs, compilation and audio through owners

Start with clock and logs. Compare uptime units, ordering, severity filters
and snapshot consistency. Make compilation an optional service with explicit
grants. Give audio one owner and a session protocol suitable for streaming.
Retain device calls inside the owners where necessary.

**Acceptance.** Exercise each service through a granted and a denied client.
Check missing services and owner restart. Compare audio latency and underruns
against the direct path before retiring it.

### 5. Share service composition across profiles

Describe service identities, dependencies, mounts, grants and placement in
profile data. Reuse boot and shutdown logic across profiles while keeping
hardware adapters local. Preserve constraints such as graphics thread affinity.

**Acceptance.** Two profiles can select different service sets without editing
the common router. Test duplicate mounts, dependency cycles, partial startup
failure and cleanup. Compare shared endpoints on Native and Portable.

### 6. Load and supervise services as first-class .qa packages

Use the package loader and actor lifecycle to start services, grant authority,
publish ready endpoints, detect death and retire stale sessions. Decide which
services must be linked into constrained or early-boot images. Give linked
owners the same observable contract as their separately loaded counterparts.

**Acceptance.** On a loading-capable profile, install, start, replace and
remove a separately built service without rebuilding Main. A failed replacement
must leave a known service state and must never silently transfer old handles
to a new owner.

### 7. Prove composition through qsh

Use the [functional qsh proposal](2026-12-15-QSH-FUNCTIONAL-SHELL-PROPOSAL.md)
as a client of the same namespace. Install an independently authored
`Weather.qa` with deterministic sample data. The following illustrates the
intended behaviour, with shell syntax still open.

```sh
ls /services/weather
cat /services/weather/current
watch /services/weather/temperature
```

**Acceptance.** Freeze the runtime, Main, shell and shared app protocol before
building Weather. Demonstrate discovery, a read and a live subscription from
existing generic clients. Compare Terminal, an Editor worksheet and a separate
desktop client under equivalent grants. Repeat with access denied, cancel the
subscription, stop the owner and confirm that stale sessions fail and resources
are reclaimed. No client should need a Weather-specific builtin.

## Open decisions

- Which owners must exist before package loading is available on each profile?
- How should typed clients negotiate protocol versions after opening a URL?
- Which grants can be delegated to a child actor, and what happens to active
  sessions when authority is withdrawn?
- Which compatibility adapters can be removed at the next app protocol version,
  and which must remain for previously installed images?
