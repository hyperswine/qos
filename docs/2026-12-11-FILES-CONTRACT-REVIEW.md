# QOS Files contract review

Date: 11 December 2026. Kind: design review and proposed acceptance tests.
Reviewed QOS main [`689d36c`](https://github.com/hyperswine/qos/commit/689d36c38585dff1d7def93fdc9aa5a1daf37f9e).
This page does not change the API or qualify a backend.

## Implementation update, 15 December 2026

The findings below describe the reviewed revision. QLog v35 and Files v16.1
now use path-specific revisions for snapshot, generation and replace-at.
The disk seal still orders publications. An owner remembers the last seal
for each changed key, including deletes and packed writes. Compaction keeps
these revisions. A new owner starts from the recovered seal, so it can
conservatively reject an old token after restart. This costs one entry per
distinct changed path during the lifetime of the owner. Compare a token
only against the same path and owner that issued it.

Editor opens a document with its revision and uses that revision on save.
The storage actor checks and publishes in one turn. A stale save leaves the
editor dirty and the attempted bytes in the existing `.~save` path.
The `qed4` recovery record preserves the token with the original and edited
bytes. Older `qed2` records retain their byte comparison against a fresh
snapshot. Buffered storage refuses conditional replacement. Explicit
unconditional saves still use the legacy buffered write path. The safety
copy is shared per path and can be replaced by a later save attempt.

Open a file with `read-range` to obtain a read-only cursor at byte zero.
Read 1 to 65,536 bytes per request. A successful empty reply means EOF.
Timed and plain reads advance by the returned byte length. An intervening
write to the file returns a conflict. Reassemble bytes before decoding UTF-8.
Ordinary `read` handles still return whole text. The low-level owner operation
is `FS.readAt me fs key revision offset count` (wire tag 15). It scans the
resident index twice and reads only intersecting payload pages plus the
owner's health probe. Payload buffering is proportional to the requested
range plus page rounding. Index traversal still scales with record count.
Buffered disks decline range opens. Directory paging remains proposed.

Regression fixtures cover competing writers, delete and recreate, compaction
and an uncached page boundary in [qlogreplace](../tests/qlogreplace.fpr),
byte cursors in [filerange](../tests/filerange.fpr), stale editor saves and
restart in [preferencespersistent](../tests/preferencespersistent.fpr),
and recovery in [editorstate](../tests/editorstate.fpr).
[Native buffered saves](../tests/nativesave.fpr) use a seeded virtio disk
with `-DQOS_BLK_TEST_NO_FLUSH` to exercise a device that lacks flush.

## Recommendation

Keep the URL namespace and the MVU job model. Make the Files service own what
a read is allowed to cost, when a conditional save may replace a file, and
what the caller can safely do after a failure. Shell and Editor should be able
to use the same operations without knowing the disk format. If a backend
cannot meet a contract, say so in the result rather than substitute a weaker
operation.

Start with one Editor/Shell slice, not a new filesystem, VM or HAL. This
refines the file boundary in the
[Native Main and Shell intent](2026-12-06-NATIVE-MAIN-SHELL-AND-SERVER-INTENT.md)
and is independent of which evaluator runs a Shell script.

## 1. A conditional save has two meanings today

[Editor](../programs/mods/editapp.fpr#L276-L284) submits `SaveFileIfUnchanged`
when it has the original text. On the durable v3 path, the
[Files actor](../programs/mods/qsys.fpr#L332-L365) opens a snapshot and
captures its generation for the subsequent replacement. That prevents an
intervening write from being silently overwritten. The generation belongs to
the entire log, though. The
[disjoint-write test](../tests/qlogreplace.fpr#L15-L28) deliberately expects
one of two writes to different keys to lose when both hold the same generation.

On buffered storage, the
[application job](../programs/mods/appjobs.fpr#L115-L155) recognises a refusal by
its text, compares the current bytes, then separately opens the old save
path. On that path, [opening for save can truncate the file](../programs/mods/qsys.fpr#L337-L354).
An intervening writer between the comparison and the open can be overwritten
even though the job is named “if unchanged”. This is a race inferred from
the ordering, not an observed lost edit.
[`nativesave.fpr`](../tests/nativesave.fpr#L25-L43) checks that the v2 backend
refuses storage-level conditional replacement and that the job-level fallback
works with one writer; it does not check that race.

**Proposed contract.** Read the document with an opaque revision for that
file. Compare the revision and publish the replacement as one operation at
the owner that serialises file changes. Refuse a stale revision without
mutating the target. Deleting and recreating a path must not make an old
revision valid again. Unrelated files must not be reported as conflicts on
this file; the implementation can still serialise commits internally. A
backend without the guarantee returns `Unsupported` before touching the
target. An explicitly chosen overwrite can remain available as a different
operation.

Keep recovery text until the outcome is known; an unsupported or failed
conditional save must not clear the editor's dirty state. Do not discard
the current safety-copy path until replacement and recovery are qualified.
Atomic replacement for concurrent readers and survival after power loss
are separate promises; report durability only where it is actually provided.

## 2. Put traversal and bounds at the namespace boundary

The current [Files read handlers](../programs/mods/qsys.fpr#L318-L375) receive
a size but return the whole text. On a cold file actor that can require
replaying the whole file. In a 10 December scratch rehearsal, source
[`33bf9ad`](https://github.com/hyperswine/qos/commit/33bf9ad0d36d30296912e0b6e812c42c4a8692e1)
ran on the Portable host with FP-RISC 0.20.0 and a synthetic storage owner.
A two-byte request returned all five bytes (`abcde`), for both plain and
timed reads, and repeated reads returned the same body. This exercised the
endpoint, not a physical QLog disk or a Native build. Current source retains
the whole-body behavior.

[Terminal](../programs/mods/termapp.fpr#L148-L177) asks for the
[root listing](../programs/mods/appjobs.fpr#L58-L60) even for `ls path`,
filters it locally, and implements `mkdir` by writing a hidden `.dir`
marker. Those are reasonable implementation shortcuts. They should not be
contracts every frontend has to duplicate.

**Proposed contract.** Preserve the existing whole-file read for compatibility;
do not reinterpret `Read … 0` or make callers guess what the requested size
means. Add an explicitly bounded byte reader with progress and EOF, a
directory-scoped paged listing, and a named directory creation operation
if the target supports it. The service owns scope checks, page limits and the
representation of an empty directory. The first slice needs only a storage
backend with demonstrated bounded access. It is not enough to replay a whole
body and slice the reply. Specify or measure limits on metadata work, physical
pages, buffering and reply bytes separately. A small bounded-object reader is
an acceptable first slice if it can reject oversized objects before loading
them; do not advertise it as a general stream.

Give scoped reads one deadline and one lease owner. On success, failure or
cancellation the owner releases the lease or records an unresolved close.
A late reply must not advance the caller's cursor or affect another reader.
A stream must stay on one file revision or report that the revision changed;
it must not quietly splice together views of different revisions.

## 3. Carry failure information to the caller

[StorageError](../std/storageprotocol.fpr#L11-L22) already has a kind and an
outcome. [QSys](../programs/mods/qsys.fpr#L101-L108) projects errors to text
and [later searches the text](../programs/mods/qsys.fpr#L384-L388) to decide
whether a failed write needs to be reloaded. The caller should not infer from
an English message whether a write was refused before starting, might have
committed but lost its reply, or had a reported result.

**Proposed contract.** Preserve the error kind and outcome through the
endpoint and job result until the UI renders the diagnostic. Use a distinct
`Unsupported` result to signal capabilities, not an exact message match.
An admitted operation whose result is unknown does not become retryable by
timing out. Reload or reconcile before any retry that could duplicate a
mutation. Keep the same distinction for lease cleanup: the existing
[endpoint state](../programs/mods/endpointstate.fpr#L6-L28) is a useful model
because it does not silently clear an unconfirmed open or close.

## Acceptance: the same small contract from Editor and Shell

Run these through the application-facing Files boundary on one declared
Portable target and one Native target. A backend may explicitly refuse an
unsupported operation without side effects. That qualifies the refusal, not
the operation itself.

| Case | Required result |
| --- | --- |
| Open a five-byte file, read at most two bytes at a time | `ab`, `cd`, `e`, EOF. An empty file yields EOF immediately. Check actual storage work and peak buffering, not just reply length; a bounded-stream backend does not do a whole-file replay. Also exercise a byte sequence that splits a UTF-8 character between chunks. |
| List one directory with siblings and a small page limit | Only in-scope children are returned. The request does not fetch the whole namespace for the caller to filter. Check the continuation or an explicit listing-change result and bound server work as well as reply size. |
| Two editors save from the same revision | At most one conditional save commits; the other gets a conflict and retains its edit, or the backend refuses the operation up front. Pause one writer after its comparison to catch a check-then-truncate fallback. Updating a different file must not invalidate the first file's revision. |
| Read cancellation with a second reader active | No canceled output is delivered and the other reader can reach EOF. Verify lease release or a named cleanup obligation; allow an idempotent retry of close, not a second owner. |
| Commit acknowledgment is lost | The caller receives an unknown outcome, retains recovery data, and can re-read to reconcile. An operation refused before starting must be distinguishable. Merely changing diagnostic wording cannot change the retry decision. |

Keep legacy whole-file clients working while the new surface is tested. The
first completion criterion is one real Shell read and one Editor save under
these contracts, with equivalent results wherever a backend claims support.
No new VM, wider authority, or on-disk migration is required to review this
proposal.
