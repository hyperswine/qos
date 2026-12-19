# Typed resource sessions across local and remote providers

19 December 2026 · Design proposal. Paths and signatures below illustrate intent.

Extend the [QOS architectural constitution](2026-12-15-QOS-ARCHITECTURAL-CONSTITUTION.md)
with one test of the design. A touchscreen app should read the same sensor
whether the sensor service runs beside it or on a small MCU across the LAN.
Adding the provider should require no new syscall or service-specific SDK branch.

## Resolve once, then use the session

Build on [endpoint operations](../programs/mods/ep.fpr) and the
[graphics owner](../programs/mods/graphics.fpr). At open, the namespace actor
resolves the address, checks grants and arranges a session with the provider.
Check the expected contract before exchanging values. Subsequent requests
can go directly to the owner or through an established transport adapter.

| Operation | Intended meaning |
| --- | --- |
| Bind or mount | Give an existing resource another name or delegate a prefix to a resolver. |
| Open or close | Acquire or release a session with specific rights. |
| Read or write | Use a provider's typed operation. A graphics endpoint might accept draw commands and return status. |
| Delegate | Pass permitted rights to another actor, possibly narrowed. |
| Duplicate | Create an independent resource if the provider supports copying. |

A client can require just the row `{ read : Handle -> Result a Err | r }`.
Writes can accept a different type. These sketches omit communication effects.
Keep name lookup, resource identity and authority separate. Rebinding should
affect future opens. Define revocation and owner death explicitly so a stale
session cannot silently reach a replacement. Unlinking a name, writing an
empty value and destroying a resource have different consequences.

## Keep ordinary tools small

```text
Proc.running = read' "/process/running"
Proc.actors pid = read' "/process/{pid}/actors"
```

Each call performs a fresh effect. The one-shot helper closes on success and
failure. Tools can enumerate references, filter metadata, open selected files,
parse and aggregate rows, then publish a report. Providers may offer shortcuts
such as `/process/running`. Leave general computation to FP-RISC or Sol.
A process can exit between listing and reading, so specify partial results.

## Mount a sensor with minimal setup

1. Discover an FPRLive endpoint via LAN mDNS or supply it directly. A compatible
   hello starts the ordinary protocol. Reuse configured trust and grants.
   Avoid a second inventory of services in discovery metadata.
2. Mount the permitted remote root at `/esp32`. Forward `/esp32/sensor` as
   `/sensor`. A static table on the MCU can return a typed integer with agreed
   units. It needs no disk, QOS installation or remote execution support.
3. Let a headless sensor actor own sampling and logging. The display reads the
   current value and subscribes to changes. A compute service at `/node/fpr`
   negotiates its own ABI only when opened.

Make disconnection, cancellation and queue limits observable. A lost reply to
a write can mean the change already happened. Avoid automatic replay of
non-idempotent commands. A local time budget cannot guarantee remote completion.

## Let storage providers choose their implementation

The default Files service could use append-only storage on disk 0, partition 0
as an installation convention. Fold committed changes by file identity, using
indices and checkpoints to avoid full scans. Batch persistent application
fields according to their policies. Budget incremental compaction and GC,
reserve relocation space and keep the old mapping valid until commit.
Measure write amplification and recovery time. The provider can choose one
actor, bounded shards or actors for active files while preserving ordering.

A database can use an ordinary file or hold an exclusive, range-limited block
capability for disk 0, partition 1. In either case it may publish its logical
resources under `/mydb`. Prevent overlapping writable owners. A raw backend
must supply the ordering, flush and recovery semantics its database expects.

For a WASM build, map supported WASI file operations to granted sessions.
Use a database VFS or explicit QOS imports for block access and provider
registration. Validation alone cannot establish storage correctness.
Compare AOT or JIT against native with the same durability settings, measuring
host calls, buffer copies and latency before promising near-native performance.

## First demonstration

Run one display against a local provider and a mounted MCU. Count resolutions
across repeated reads, deny a client, rebind the path, stop the original owner
and check session cleanup. Separately mount a database over a disposable block
image, refuse a conflicting writer and recover after an interrupted commit.
