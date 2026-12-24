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

Each document save has the new text in a recovery copy,
`<path>.<milliseconds>-<id>.~save`, before updating the document. The
name says nothing about the text: any program may list names, and a name
made from the text would let one that may not read the document test a
guess at it. A save first reads the copies its document already has and
takes one that holds this very text; otherwise it stores a new one. The
storage owner checks absence and inserts the copy in one request, so no
save overwrites a copy. A failed target write reports the copy's path. A
successful save deletes only copies of the text it stored, after reading
them.

The TimedRpc tags for buffered save and create-only are 16 and 17.
The actor reply retains the original versioned error type so an already
compiled Files client can decode failures. The new client translates
at the boundary. [Storage protocol tests](../tests/storageprotocol.fpr)
exercise both revisions against the same owner.

## What becomes of a recovery copy

- Trying the same text again uses the copy it already has. A save that
  keeps failing leaves one copy, not one for each attempt.
- Another text has a copy of its own. It stays until that text is saved
  or someone deletes the copy. Nothing else removes it, because it may
  hold the only version of someone's work.
- Two sessions that save the same text can share its copy, and the first
  to succeed removes it. A save that fails therefore reads its copy again
  before it names it, and stores a new one if it is gone: the name in the
  message holds the text at that moment. A later save that stores that
  text removes the copy, as for any copy.
- A person can edit a copy. The save compares texts, so a copy that now
  holds something else is left alone and the text gets a new copy.
- A copy belongs to one document: `/home/doc.md.1-2.~save` is a copy of
  `/home/doc.md` and is never taken for one of `/home/doc`.
- An empty text never takes an earlier copy, because an empty copy reads
  like a name with nothing stored behind it. Failed saves of an empty text
  leave a copy each, until an empty text is saved.
- Two gaps are left, both a few milliseconds wide, because a save reads
  and then removes in two steps. A copy that someone edits between a save
  reading it and removing it is removed with the edit. And when two
  sessions share a copy, one can read the document back, a third session
  can replace the document, the other can be refused and told its text is
  in the copy, and the first then removes the copy. Closing both needs a
  delete that storage makes conditional on the document's text, or a new
  copy for every refused save, which leaves one copy for each attempt.
- Copies are not in the file record (`sys/files`), where each line costs
  a page for good. Boot asks the storage owner for the names that end in
  `.~save` and lists them. This also finds the copy of a save that a power
  cut interrupted.
- If the copy cannot be stored, because the disk is full or too many files
  are open, the save is refused, the document is unchanged and no name is
  listed.

Storage looks at how each name ends before it compares any. On an M4 Mac
the question takes 0.05 ms with 2000 files on the disk and 0.4 ms with
20,000. When storage compared every name with every other, 2000 names of
one length took 3 s. With 6000 it ran out of the 10 s it is given: no
copy was listed, and storage was restarted.

The rest of a start still compares the names of known files in pairs, once
in the file record and once in the namespace. With 2000 names of one length
that takes 6.6 s, as it did before copies were listed.

[The recovery copy test](../tests/recoverycopies.fpr) checks these
promises, except the power cut, on v2 and v3 storage.

## When two sessions use the namespace at once

Every save makes and deletes a file, and the file manager claims and
withdraws a name for each. It asks the namespace and waits for the
answer. An actor waits by sender: the next message from the namespace is
taken as the answer.

The namespace also used to deliver opens itself. If another session
opened a file while the manager was waiting, the manager took that open
for its answer, panicked with `Int: expected Int or BigInt`, and the
program ended. The lister behind every folder listing could fail in the
same way when two sessions listed at once. So could an app service that
claimed or withdrew a name while it was being opened.

Opens now reach their owners from a second actor, `carry` in
[epservice.fpr](../programs/mods/epservice.fpr). What an owner hears from
the namespace itself is only ever the answer to its own question. The
wire format, the client and the owners did not change. `carry` waits for
nobody, so an owner that is busy does not hold up the namespace.

| Cost of the second actor | Before | After |
|---|---|---|
| Open, write and close on one thread, M4 Mac, best of 6 | 4.5 us | 5.5 us |
| Smallest heap for one app launch, RV32 System in QEMU | 8,879 KiB | 8,896 KiB |
| Smallest heap for six launches, RV32 System in QEMU | 9,352 KiB | 9,436 KiB |

Reads and writes on an open handle go straight to the owner and cost what
they did. The heap sizes are from QEMU with the memory settings of the
small boards. They are not those of a Spectre board, where this has not
been run. The Spectre-MPU desktop last peaked 228 KiB under its limit on
the board, so one more actor should fit.

The pins moved from version 11 of the module to version 13, so they also
gain version 12, which only programs that do not pin the module had: the
namespace forgets the grants of a program that has ended.

[The two-session test](../tests/twosessions.fpr) first asks each question
an owner can ask while an open is certain to be waiting. It then runs two
sessions that list, and two that save and open.

## Reproducing the checks

Run from the QOS checkout with the compiler and SDK prerequisites in
[the README](../README.md). The hosted fixtures use the headless host.
The Editor fixture starts a private compiler daemon and waits for its
readiness signal. The native fixture runs two QEMU processes on the
same disposable disk with flush disabled.

```sh
sol tools/build-host.sol plain
sol tools/hosted-fixtures.sol guishell panemvu appjobs
sol tools/hosted-fixtures.sol filelazy bufferedsave recoverycopies twosessions runprog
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
signed release package. The step comes last in its job: it needs a real
OpenGL window, and if it fails there, the other checks have already run.
