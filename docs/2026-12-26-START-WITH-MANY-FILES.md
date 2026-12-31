# A start on a disk with many files

Change record and measurement, 2026-12-26.

A start of the file manager got slower with the square of the number of files
the disk's record names: 5.6 s at 2,000 files. It now takes 0.18 s. Three
things were slow, and each compared or split text one byte at a step of
FP-RISC.

## What was slow

Since commit 8b1ad79 (2026-12-08), which removed `unsafe` from the helpers,
`strEq` and `lines` in [coreutil.fpr](../programs/mods/coreutil.fpr) each ran
a `Sys.loop` step with a tuple for every byte.

| Helper | Before | After | Input |
|---|---|---|---|
| `strEq` | 1.5 us | 40 ns | two equal 30-byte names |
| `lines` | 200 ms | 0.05 ms | a record of 2,000 names of 30 bytes |
| `lines` | 9 ms | under 1 ms | one line of 20,000 bytes |
| `startsWith` | 100 ns | unchanged | a 26-byte prefix of a 30-byte name |

Measured on QOS Portable on an M4 Mac. The 40 ns includes the benchmark's own
loop. `startsWith` was not changed: it is a plain recursion with a measure, not
the loop the other two used, and comparing a copied prefix with `==` instead
took 60 ns.

A start meets these helpers in three places:

1. `filesRecorded` in [qsys.fpr](../programs/mods/qsys.fpr) splits the record
   with `lines`.
2. `filesFold` there drops the names the record holds twice: `filesHas`
   compares each name with all before it, with `strEq`.
3. The start then claims every name in the namespace. A claim is refused if the
   name is taken, so the namespace compares it with every registered name
   (`ownerOf` in [ep.fpr](../programs/mods/ep.fpr)), again with `strEq`.

## What changed

- `strEq a b` is `a == b`, the built-in comparison.
- `lines` finds each line's end with the runtime's byte search (`strFindByte`,
  which `std/string.lines` uses too) and takes the line with one `String.sub`.
- The namespace that System starts is `namespace` in
  [epservice.fpr](../programs/mods/epservice.fpr). It now decides a claim and a
  withdrawal itself, by `ep.fpr`'s rules and with its answers, and compares
  names with `==`. Before, it handed both to the pinned `ep.fpr`.

`coreutil` is v4.0 (a major version: the old loops' helper functions are gone)
and `epservice` is v14.0. The 17 files that pinned `epservice` v13.0 pin v14.0.
Modules that use `coreutil` without a pin, `qsys` among them, get the new
helpers at once.

## Why the namespace changed and not ep.fpr

`ep.fpr` pins `coreutil` v3.0, so it keeps the slow `strEq` until it has a new
version of its own. Its types carry its version's hash, so every module that
speaks the wire must move to that version together: about 100 files pin it, and
`epclient`, `epservice`, `blockep`, `files`, `leaseslots`, `std/fs` and
`std/lifecycle` would each need a new version too. The namespace's two list
walks are the only place where a start pays for `ep.fpr`'s `strEq`, so the
smaller move was taken.

## Start times

[tests/startbench.fpr](../tests/startbench.fpr): the real storage owner, file
manager and namespace over a disk held in memory, names of 30 bytes. Each
figure is the range over nine starts (three runs of three), before and after
run in turn on an M4 Mac with other work on it (load average about 4).

| Files | Before | After |
|---|---|---|
| 100 | 15 to 16 ms | 0 to 1 ms |
| 500 | 355 to 368 ms | 9 to 10 ms |
| 2,000 | 5.5 to 5.8 s | 179 to 186 ms |

With only `coreutil` changed and the namespace as it was, the same starts took
8 ms, 0.17 s and 2.6 s.

## Same answers

[tests/coreutilbytes.fpr](../tests/coreutilbytes.fpr) keeps the old loops and
asks both the same questions: `strEq` for every pair of the 256 byte values,
alone and at the start, middle and end of longer strings, and for strings of
two lengths; `lines` for every byte value beside newlines, and for empty,
unended, long and many-lined texts. It runs on Portable and on Native at both
word sizes, and CI runs it in all three places. It failed for each of three
wrong versions tried: a `strEq` that looks at the first byte only, a `lines`
that keeps empty lines, and one that splits on the wrong byte.

31 December: the test built its long texts with `C.concat` over a list of up to 20,000
pieces, and that took most of its time on QOS Native: 36 of 47 seconds under QEMU. In CI
it ran 52 to 88 seconds against the runner's limit of 90, and twice went past it. It now
builds them by doubling: about 7 seconds under QEMU on rv64, the same questions asked.

## What is left

- `concat` in `coreutil` is slow for many pieces: each pass goes round a `Sys.loop` whose
  state is the whole list, which the loop copies. 20,000 two-byte pieces take about 18
  seconds on QOS Native under QEMU. `joinWith` uses it.

- `ep.fpr`'s own `strEq` is still the loop. Callers outside a start use it
  through `EP.strEq` (`files`, `sysep`, `blockep`, `graphics`, `sysabi`,
  `appsep`), mostly on short mode and path words. Two strings of different
  lengths never reach the loop.
- `qlog`, `blockdb` and `resourcesession` pin `coreutil` v3.0 as well. `qlog`
  already compares names with `==`; `blockdb` compares keys with `strEq`.
- At 2,000 files most of the 0.18 s is the namespace adding each claim to the
  end of its list, which copies the list.
