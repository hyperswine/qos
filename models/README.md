# Models

Small models of QOS protocols, written for the Sol Rewriting System (SRS) that
ships in `fpr`. Each one states a promise as a property over every order in
which the steps can happen, and the checker either verifies it or prints the
steps that break it.

A model is not the code. Each file says in its header which code it follows
and how closely. When a model finds something, turn the printed steps into a
test of the real code.

## Running them

From an fprisc checkout that has `make srs` and `make srs-spot` built:

```sh
./srs check PATH/TO/qos/models/namespace-open.srs
```

Exit status 0 means every property holds, 1 that one is violated, 3 that the
check could not finish. Files named `*-common.srs` and `bool.srs` are imported
by the others and are not run on their own.

## What is here

| Model | Follows | Result |
| --- | --- | --- |
| `namespace-open-before.srs` | the namespace delivering opens itself, before pull request 116 | both properties violated: an owner that asked the namespace a question reads an open as the answer |
| `namespace-open.srs` | the namespace with its carrier actor (`programs/mods/epservice.fpr`) | verified |
| `recovery-copy-hash.srs` | copies named after a hash of their text (first design of pull request 115) | both violated |
| `recovery-copy-reread.srs` | a refused save reads its copy again before it names it (pull request 115 up to commit 8218b51) | `namedCopyIsThere` verified, `textIsKept` violated: a save that read the file back removes the shared copy after another session was told its text is safe there |
| `recovery-copy.srs` | `Jobs.saveWith` in `programs/mods/appjobs.fpr`: a refused save stores a new copy and names that one | verified |
| `recovery-copy-full-disk.srs` | the same, when the new copy cannot be stored and the save names the copy it started with | both violated, and only through a step where no copy can be stored |
| `storage-append.srs` | one write to the storage log with flush (`programs/mods/qlog.fpr`, v3) | verified |
| `storage-append-buffered.srs` | the same write on a device that cannot flush (Native today) | both violated, as the reliability page says |
| `storage-compact.srs` | the clean-up of the log with flush, staged in SWAP | verified |
| `storage-compact-buffered.srs` | the same clean-up without flush | violated, as `qlog.fpr` says |

The storage models follow the format comment in `qlog.fpr`. They have not been
compared with the code line by line, and no test cuts the power yet.
