# Apps as files, ported onto main (29 November 2026)

Kind: delivery record. Branches `apps-as-files` in qos and qos-guishell
(ff0119b), each with main merged in, then merged to main.

## What changed in the port

- **`tools/qos`** (the SDK command): main rewrote it in pipeline style
  (f10f783, 42a0f62). The branch's pieces are rewritten the same way:
  `disk create` writes only the profile record; `disk add DISK APP.qa [URL]`
  adds the app as `/apps/<Name>.qa` plus a `sys/files` line, and a replace
  tombstones the old record in the same commit (`D.appendAfter`, generalising
  main's `D.append`); `install` adds a file on a new disk and updates the
  catalogue on a legacy one (`legacyCatalogue`); `openProfile` checks every
  `/apps/*.qa` file and reads `apps/index` only when present. `compatibleSdk`
  no longer requires `profileApps`. The unused `bundledApp` is gone.
- **guishell**: `/apps/*.qa` discovery and launch on top of main's
  per-function `unsafe`, `emitLog` and if-style code; the helpers carry
  `measure`s (`hasSlash`, `fileTiles`, `attachedAt`) and the duplicate `EPW`
  import of `ep` is gone.
- **Found on main and fixed there (70cecc4)**: `scanGo` lost its stop at the
  disk head in the pipelined rewrite, so every `qos install` failed with
  "missing QLOG header newline".

## Verification

| Check | Result |
|---|---|
| `tools/qos` builds (fprisc main 705dfd3d) | builds |
| `disk create`, `disk add` x3 (add, replace, other URL), nested URL, `install` on a new disk | generations 3-6; replace writes `QDEL` + one record; `/apps/sub/x.qa` refused |
| `install` and `disk add` on a legacy disk made by main's tool, then main's tool reads it | all succeed |
| SDK 0.6.1 bundled profile archives | refused by both main's tool and the port (no `desktopSession`) |
| guishell `qos build` against installed SDK 0.6.1 | builds |

## The profile build and boot

Blocked at first by qos's Sol tools failing against fprisc main; fixed on
main (2026-11-29-SOL-TOOLS-ON-FPRISC-MAIN.md) and merged in. Then, with
fprisc main 705dfd3d:

| Check | Result |
|---|---|
| `./qsol tools/main-profile.sol --output OUT` | six apps built separately; new disk with no apps; each added as `/apps/<Name>.qa` |
| `qosp-gl --yes main.qa` on that disk (host rebuilt from this tree), keys through an `FPR_EVDEV` FIFO | `Main Profile ready (9 shortcuts, 2 pages)`; Clock, Disk, Editor, Files, Logs and Terminal each opened from its file, attached as tables #0 to #5; no failures; shutdown drained and flushed storage |

The only warning is `app index unavailable`, expected on a disk without the
legacy catalogue. The Pi 4B is unchanged.
