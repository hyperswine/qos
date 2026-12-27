# QOS correctness review

Kind: review, 27 December 2026. No QOS code was changed.

This page records the correctness review of QOS that was delivered to Jack
in chat on 27 December 2026. It writes that review down. It does not redo
the review, and it does not propose code changes.

## Revision

The source was reviewed at QOS `origin/main`
`0d29105c821f99cb89dbc23b8d48f396e95833ae`, committed 26 December 2026 at
10:15 AM AEDT ("SRS models of the namespace, recovery copies and the
storage log"). The GUI shell submodule `external/qos-guishell` is pinned at
`a6ffd12`. QOS pins FP-RISC `d8fd5d31` (`fprisc.lock.json`).

The 26 December inefficiency review of the same commit is a separate
record ([PR 119](https://github.com/hyperswine/qos/pull/119)). Idle
polling, Spectre frame cost, storage index scans and host timer wakeups
are performance findings and are left out of this page.

## Method

- **Read** the kernel, IPC, drivers, loader, filesystem and storage, app
  model, core utilities and GUI shell at `0d29105c`.
- **Ran** the pinned compiler, built from fprisc `d8fd5d31` with GHC
  9.8.2, on this review machine (x86-64 Linux, QEMU 8.2.2, RISC-V GCC).
  Hosted fixtures used the headless `qos/qosp`. Native checks used
  QEMU virt.
- **Read** GitHub CI for this commit: run
  [51862898224](https://github.com/hyperswine/qos/actions/runs/51862898224)
  (`sol-native` failed; `qa64-corpus` and `portable-sdk` succeeded).

Where a finding was confirmed by a run, this page says so. Where it was
confirmed by reading, this page says so. Confirmed issues and plausible
but unconfirmed issues are listed separately.

## Confirmed issues

### 1. Native `Sys.bindStore` panics on the current storage prototype

Severity: critical. Confirmed by a run, and by GitHub CI.

`loader/process.c` `g_sys_bind_store` (lines 462-468) accepts a prototype
only when the constructor variant is 1:

```
if (!ISPTR(rpc_proto) || ((hdr_t *)rpc_proto)->var != 1)
  fpr_cpanic("Sys.bindStore: expected TimedRpc prototype");
```

`std/storage` v8.0 (`b3:8f3041edb9c469e5f5eed2a6b7387640`) now declares a
single constructor:

```
Rpc = Type (TimedRpc (Actor (Int, Result String e)) Int Int Int String String).
```

The previous wire type, still in the store as
`b3:fefdb2f9b6388edcbb6d0ebb6849bcb9`, was
`Rpc … | TimedRpc …`, so `TimedRpc` was variant 1. With one constructor,
`TimedRpc` is variant 0. Every current
`Sys.bindStore a (S.TimedRpc …)` therefore panics before storage is bound.

Callers include `programs/system.fpr` line 182, which binds the files
actor at boot when a disk is present, and `tests/nativerefusal.fpr`,
which binds several store actors.

Trigger: any native kernel that binds a disk-backed store with the v8.0
prototype.

Local run of `tools/native-image-check.sol rv64` on this commit:

```
PASS image
FAIL refusal:
[ERR] Sys.bindStore: expected TimedRpc prototype
*** FPRISC PANIC [actor 0]: Sys.bindStore: expected TimedRpc prototype ***
PASS width
```

CI run 51862898224 on the same commit failed at the step
"rv64 and rv32 process images run". Job
[160341785011](https://github.com/hyperswine/qos/actions/runs/51862898224/job/160341785011)
printed the same panic:

```
FAIL refusal:
[blk] virtio-blk v1 slot 7, 2048 pages of 4096 bytes
[ERR] Sys.bindStore: expected TimedRpc prototype

*** FPRISC PANIC [actor 0]: Sys.bindStore: expected TimedRpc prototype ***
```

`image` and `width` still pass because those kernels do not call
`Sys.bindStore`. `tools/native-fixtures.sol nativesave` also passed: it
talks to the files actor directly and never binds the process store.
Process apps that use `Sys.storeReq` cannot complete a storage call until
this bind succeeds.

### 2. `blockdb` KV encoding is not round-trip safe

Severity: high. Confirmed by a run of the same encode and decode
algorithm.

`programs/mods/blockdb.fpr` `encodeKvs` and `decodeKvs` (lines 200-226)
store records as `key=value` joined by `;`, with no escaping. A value
that contains `;`, or a key that contains `=` or `;`, comes back as
different pairs after recover.

The write path accepts any `VStr` and any `/mydb/<key>` path (`PWrite`,
lines 277-290). After a remount, `recover` rebuilds the map from that
payload, so the in-memory database can disagree with what was written.

A standalone program that copies the same two functions printed:

```
encoded [alpha=a;b;c=d=ok]
decoded [c]=>[d=ok] [alpha]=>[a]
```

The value `a;b` was cut at the semicolon, and the key `c=d` was read as
key `c` with value `d=ok`. `tests/resourcesessions.fpr` writes only
simple literals (`alpha`, `beta`, `gamma`), which is why that fixture
still passes.

### 3. `Endpoint.simple` and the keyboard owner ignore handle ownership

Severity: medium. Confirmed by reading.

`programs/mods/ep.fpr` `sMsg` (lines 494-497) records the opener on
`Open`, then `Read` and `Write` look up only the handle id:

```
| Open url mode to0 -> (from, to) = caller to0; T.reply to (Opened next) >> ((next, String.cat url "", from) :: hs, next + 1)
| Read h n to -> T.reply to (sRead rd me (hFind hs h)) >> (hs, next)
| Write h v to -> T.reply to (sWrite wr me (hFind hs h) v) >> (hs, next)
```

The comment on `simple` (lines 164-166) says every open is a handle bound
to its url and its client. `sRead` then calls the callback with the
stored opener, so another actor that can send to the owner can use a
guessed sequential handle and run the operation as that opener.

`programs/system.fpr` and `programs/mods/sysep.fpr` serve clock, display,
UART, timer, pins and `/services/storage` with `Endpoint.simple`. The
keyboard owner in `sysep.fpr` (lines 327-332) likewise finds the handle
and never compares the caller.

Files (`programs/mods/qsys.fpr` `holds`), `programs/mods/blockep.fpr` and
`epservice.simpleUntil` do check the client.

Trigger: two clients of one `simple` or keyboard owner; the second uses
the first client's handle id.

This sits inside the documented cooperative trust model, and
`qsys.fpr` already notes that a Reply's caller is a claim. It is still a
contract mismatch with the handle tables those owners keep, and with the
stricter owners beside them.

### 4. Resource-session `RGrant` never replaces or revokes earlier grants

Severity: medium. Confirmed by reading.

`programs/mods/resourcesession.fpr` `RGrant` (lines 215-217) prepends a
new row and leaves the old rows in place:

```
| RGrant pid gs to ->
    _ = T.reply to (Ok 1);
    RtSt mounts binds ((pid, copyGrants gs) :: grants) resCount
```

`allowedIn` (lines 456-461) succeeds if any row for that pid covers the
path. Granting `RReadWrite`, then granting only `RRead`, still allows
writes. Granting an empty list also leaves the old rights in place.

`programs/mods/epservice.fpr` `NsGrant` removes the previous rows for
that pid (`withoutPid`). `tests/resourcesessions.fpr` grants each pid
once, so it does not catch this.

Trigger: a second `RGrant` for the same pid, including a narrower grant
or an empty grant meant to revoke.

### 5. Runtime QAR reader trusts a non-sequential section table

Severity: medium. Confirmed by reading, compared with the SDK reader.

`programs/mods/qar.fpr` `findSection` and `sectionBounds` (lines 82-104)
take `off` and `len` from each table row and only check that the slice
lies inside the archive. `tools/qos/qa.fpr` `sectionGo` requires each
section to start at the running cursor and rejects overlap, gaps and
trailing bytes.

Trigger: a crafted `.qa` whose table names overlapping or gapped
payloads.

Native placement still requires 64-hex IMAGE and RELOC digests
(`loader/process.c` `check_image`). Portable launch treats a missing
`sha` as nothing claimed (`qos/portable/qosp.fpr` `shaGate`). A
hand-built archive can therefore present one set of extents to a digest
check and another to a later slice, depending on the caller.

## Plausible, not confirmed by a run

These were found by reading. None was reproduced with a crafted archive
or a live second client.

1. **LOAD decimals past a tagged Int can panic the portable loader.**
   `programs/mods/qaimg.fpr` `decimalGo` (lines 114-122) accumulates with
   no `natMax` cap. A number past the tagged range becomes a BigInt.
   `Host.loadImage` then calls `fpr_list_ints` and panics if a field is
   not a tagged Int (`qos/portable/host.c` line 238). Native
   `check_image` refuses the same list. Trigger: a LOAD field whose
   decimal does not fit a tagged Int.

2. **`qaimg` accepts a `sha` or `relsha` line longer than 64 characters
   and keeps the first 64.** The comment on `putSha` says "exactly 64
   characters"; the code uses `e - v >= 64`
   (`programs/mods/qaimg.fpr` lines 149-157). A matching 64-hex prefix
   with trailing junk would still pass the digest check.

3. **`Endpoint.simple` never drops handles of dead clients.** `ep.fpr`
   says an owner whose reply is refused because the client has ended
   closes that handle. `sMsg` does not. `simpleUntil` and files do
   sweep. Long-lived `simple` services can retain handles until reboot.

4. **`TellProgram` reports success without checking delivery.**
   `programs/mods/appjobs.fpr` lines 294-298 call `RP.tellActor` and
   always return `Ok (AW.Done "")`.

5. **`coreutil.wordAt` and `qlog.numericWord` treat a doubled space as
   an empty field, and `parseDigits` of that field is 0.** Well-formed
   logs use single spaces. A corrupt superblock or record header with
   extra spaces can parse a field as 0 and then fail or pass later
   bounds checks depending on the other fields.

6. **Documented recovery-copy gaps.**
   [Saving documents and qualifying the desktop](2026-12-24-RELIABILITY.md)
   already records the read-then-delete window and the refused-save
   fallback when a new copy cannot be stored. The current `appjobs` code
   matches that page. These are known remaining races.

## What looked correct

- Native process image placement: ABI and plane checks, section bounds,
  required SHA-256, relocation bounds, pid reclaim. Local
  `native-image-check` rv64: `PASS image`, `PASS width`.
- Native buffered save and recovery copies: `PASS nativesave` and
  reopen.
- Portable storage fixtures: `PASS bufferedsave`, `PASS recoverycopies`.
- Namespace open delivery after the carrier actor: `PASS twosessions`,
  `PASS epecho`.
- Resource-session happy path: `PASS resourcesessions`.
- GUI and app session fixtures: `PASS guishell`, `PASS panemvu`,
  `PASS appjobs`.
- `coreutil.parseNat` bounds, `editbuf` (`editbuf: HOLDS`), app-id path
  rules, portable KV framing and torn-tail repair, plugin overlap and
  digest checks, files and `blockep` handle-to-client checks,
  `epservice` grant replacement.

`tests/coreutil.fpr` itself ran and printed `coreutil: OK`. The hosted
fixture runner then reported `FAIL coreutil` because that test has no
`#: expect` line, so the runner's expected text is empty. That is a
harness mismatch, and the helper checks themselves held.

## What could not be checked

- Spectre boards, Pi, Star64, FreeBSD, and a physical display.
- A full Main window boot with the six desktop apps.
- `native-image-check` on rv32. CI stopped after the rv64 refusal panic;
  this review ran rv64 only.
- Hardware power-cut behaviour beyond the existing models and the
  `nativesave` flush-disabled reopen.
- Network under load, and QEMU `epmemory` (already recorded as a known
  retained-root failure).
- A live second-client run of finding 3. That finding is from the owner
  loops and their comments.

Nothing in QOS code was changed by the review.
