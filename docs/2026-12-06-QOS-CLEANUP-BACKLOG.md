# QOS cleanup backlog (6 December 2026)

Kind: working note / backlog. The survey counts below were taken from
`main` at `0121251` (fprisc pin `2936a9b9`, fp-risc 0.17.0) on 6 December and
will drift; re-run the commands named below before relying on them. Later
updates in this file are against current `main` (after #65: `7b139a1`,
fprisc 0.18.0).

This records the result of a read-only survey of QOS and the decisions taken on
it, and says which cleanup pull request (A-E) addresses each item. Items marked
**open** have no PR yet.

## Decisions (Jack, 6 December)

- The ELF/QAR2 toolchain is lifted out into its own external library, the way
  `hdl` was (standalone repo, published to `hyperswine/fpr-registry`, consumed
  with `fpr pkg`).
- Old storage and the other compatibility layers can go.
- Unreferenced `.fpr/store` blobs are pruned.
- All Terra II files inside the QOS tree are removed.
- The fprisc repin (to 0.18.0 or later) happens after the cleanups are merged.

## Cleanup pull requests

Each branches from `main`; none is stacked on another.

| PR | Branch | Scope |
| --- | --- | --- |
| A (#45) | `ari/safe-cleanup` | Dangling references, stale docs index, duplicate evidence logs, orphans, placeholders, CI `python3` |
| B (#48) | `ari/storage-compat-removal` | First step only: drops the unused `WireVersion` (`LegacyV1`) label; the rest is listed below |
| C (#47) | `ari/terra2-and-store-prune` | Terra II models and music, store prune (blockio alignment tried and reverted) |
| D | not started | ELF/QAR2 toolchain as an external library |
| E | not opened | fprisc repin; dry-run only until A-D are merged |

## 1. Blanket `unsafe` and moving to profiles, effects and capabilities

- 177 of the 343 `.fpr` files outside `.fpr/` open with `unsafe program` or
  `unsafe module` (tests 128, programs 28, desktop 6, models 4, native 4,
  docs 4, hal 2, tools 1). 11 files use `profile builtin.` (hal/virt and the
  spectre boot actors).
- `core/trusted-modules.txt` had 53 path entries in the early-Dec survey
  (19 of them exact `../.fpr/store/<hash>.fpr` blobs). After the 0.18.0
  repin and later cleanups it was 35 entries (33 source paths + the
  svc `b4e4e109` and actor `2de24bf2` store blobs). Shrink to 10: see
  the progress note below.
- Target: the base profile for ordinary modules, effects for I/O, and
  capabilities for drivers (see
  [driver capabilities intent](2026-12-04-DRIVER-CAPABILITIES-INTENT.md)).
  fp-risc 0.18.0 adds the effects gate, so this waits for the repin.
- Progress under 0.18.0: a module can move to `profile base, effects.` when
  its import closure compiles clean as root. Each function the checker flags
  (recursive, or calling an unsafe-marked function) then gets an explicit
  `name : unsafe <inferred type> .`. A `_` signature is not polymorphic and
  breaks callers. Nominal types printed as `Name@<hash>` have to be written
  as `Alias.Name` (or the local name). timedcall, editbuf and dungeonrules
  are in #60. This batch: `shelllayout`, `scene2d`, `scrolltext` and
  `apppolicy` (`serve` renamed to `ownerLoop` so it does not clash with the
  prelude's `serve`). `appview` followed: compiled on its own it hit an
  fprisc 0.18.0 crash (`typed layout: no record shape has fields
  ["focused","down","capture","wheel","dragged"]`), because it only updates
  the app model's row-polymorphic view fields and never builds such a
  record. QOS-side workaround, no compiler change: appview now declares
  `rest w h`, the view fields at rest, which gives the layout pass a
  concrete shape. With that it moves to `profile base, effects.` with nine
  explicit unsafe signatures. None of those four were on
  `core/trusted-modules.txt`.
  `programs/mods/timedcall.fpr` says to delete it once std/actor parks on
  `receiveFromUntil`; that needs a std/actor repin.
- `core/trusted-modules.txt` shrink (item 3, from `7b139a1`): fprisc 0.18.0
  still uses the list for **import trust** (safety taint in `Safety.hs` /
  `Compile.hs`), not only `| trusted pure`. There is no `| trusted pure`
  anywhere in the QOS tree, so that gate does not justify any QOS entry.
  Trust is by canonical file path, then by the unit hash of a matching
  path: `use "std/actor#2de24bf2"` resolves to `.fpr/store/2de24bf2....fpr`,
  not `std/actor.fpr` (already in `approvedLibraries`). CI typecheck of
  `unsafe program` / `unsafe module` roots (desktop apps, hello_proc,
  gamerun/qsys/guishell wrappers) does **not** need the QOS list -- the
  root's blanket `$module` marks every bind. What still needs it is
  `sol tools/release-modules.sol check` (`fpr commit` of headerless
  release modules as root) and as-root typecheck of profile-base /
  headerless libraries. A leave-one-out plus a combined drop (those
  two checks, plus sysabi as-root not growing new safety errors) went
  from **35 entries to 11** (#66). That missed headerless tests: 12 tests
  and `programs/mods/plug.fpr` stopped type-checking (qar, plugbounds,
  loaderfail, pathnotes, selfhost, sysdisk, admissionnative, errornative,
  mailboxnative, placeuaf, qdisk2, qlogblock). A follow-up restored the
  five entries they need (`manifest`, `qaimg`, `qar`, `qlog`,
  `std/loader`): **16 entries**. Every tracked `.fpr` outside `.fpr/` and
  `docs/` (196 tests, 134 other roots) now type-checks exactly as it did
  with the old 35-entry list. Dropped for good (19): appkit, arcsvc,
  cliapp, coreutil, fprlive, glsvc, matrixkpd, qsys, std/compile,
  std/livereload (redundant with `approvedLibraries` when `FPR_HOME` is the
  QOS root), std/timer, std/uart, sysep, services, files, graphics,
  std/hosted, std/hostedtimers and the svc store blob `b4e4e109`. The other
  remaining entries: `fontm.fpr` (scene2d / scrolltext / editbuf as-root
  need blessed `wGo`); `ep.fpr` (sysabi as-root); `svc.fpr`, `timefmt.fpr`,
  `timer.fpr`, `tui.fpr`, `uart.fpr`, `std/fs.fpr`, `std/storage.fpr`,
  `epservice.fpr` (release-modules / dependent as-root typechecks); and
  `.fpr/store/2de24bf2bdd5cb87.fpr` (pinned actor v4.0). Further cuts need
  explicit `unsafe` signatures in those modules, or store-path coverage in
  the compiler's approved list, and must be checked against the whole
  tree, not only CI's roots.
- Addressed by: the shrink above; remaining profile-base moves and
  further trust-list cuts are **open**. A dropped the dead
  `programs/mods/epdeadline.fpr` trust line. C dropped the 17 trust
  lines whose store blobs it pruned.

## 2. Compatibility layers

- `std/storageprotocol.fpr`: `WireVersion = Type (LegacyV1 | DeadlineV2)`.
  `fromLegacy` still decodes the string error wire for `decodeResult` and
  `std/storageclient.fpr`.
- `legacyResult` callers: `std/qpublication.fpr:20-21`,
  `programs/mods/qsys.fpr:104-105`, `programs/mods/appjobs.fpr:63`,
  `tests/qlogreplace.fpr`.
- The V1 `Rpc` wire is still served by qlog, fs, svc and `programs/system.fpr`,
  and used from C by `loader/process.c` (`storeRpcAt`).
- `qed1`: `programs/mods/editapp.fpr:346-350` (read) and `:905-907`
  (`legacyRecord`, written for a clean buffer); accepted by
  `programs/mods/preferencestore.fpr:60`; used by `tests/appsession.fpr:254`
  and `tests/preferencesrecovery.fpr:26`.
- Small shims: `programs/mods/services.fpr:3`, `endpointstate.fpr:30`,
  `qsys.fpr:407`, `coreutil.fpr:79`.
- `svc.fpr` was pinned (`b4e4e109ca696787`) and imported by 26 files under a pin;
  after split (a) it has no importers.
- `std/storageprotocol` is pinned (`bc38f0b3a5b682a6`) by `files.fpr` and
  `std/storageclient.fpr`, so any change cascades through re-pins.
- Addressed by: **PR B** removes only the unused `WireVersion` label (with a
  storageprotocol, storageclient and files re-pin). The rest is **open** because
  it is still the live protocol: the V1 `Rpc` wire (servers and
  `loader/process.c`), `fromLegacy` (the string error decoder), `legacyResult`
  (its callers need typed errors), `qed1` (still written for clean sessions),
  the qlog v1/v2 on-disk images (buffered storage), the shims and the `svc.fpr`
  migration.
- `svc.fpr` survey (6 December, after #57): no app calls `Svc.read`/`Svc.write`.
  Desktop apps and `apps/` don't import svc. `targets/qos.fpr` (the unused
  named entry point that re-exported `Svc`, `Caps` and `IoV`) is removed.
  What remains is ABI and wire, not an app surface:
  - `Caps` is System.qa's capability value. `programs/system.fpr` routes its
    URL services through `Svc` (`covered` grant check, `kvScope`, open/op/close
    on the namespace). `tests/svcurl`, `pinurl`, `timerroute` and `uartroute`
    test that gate.
  - `Rpc`/`TimedRpc`, `requestFields`, `reply`, `storeRpc(At)` and `resultKept`
    are the storage actor's envelope. They are used by std/fs (release v10.3),
    std/storageclient, qlog, qsys, sysep, system and 15 tests.
    `loader/process.c` takes the `TimedRpc` tid from a prototype at
    `Sys.bindStore`, so C does not need the type's home to stay fixed.
  - So deleting svc means re-homing two nominal types whose identity is
    `Type@<module hash>`: a major version of std/fs and of every module that
    exposes them, plus a repin of each consumer, in the same way as the blockio
    move in #56. Proposed split: (a) move the storage envelope into
    `std/storage` with all sites repinned; (b) move `Caps` and the `Svc` gate
    into System.qa's own module. `targets/qos.fpr` is gone. Step (b) landed:
    `Caps` and the `Svc` gate live in `programs/mods/sysabi.fpr`, used by
    `programs/system.fpr` and the Svc-surface tests. They are not declared in
    `system.fpr` itself (a program whose hash would churn the Caps type on
    every edit). Step (a) landed too: `Rpc`/`TimedRpc`, `requestFields`,
    `storeRpcAt` and `resultKept` live in std/storage v2.1 `24a767bd`
    (`reply` was already there). Every former svc importer (std/fs,
    storageclient, qlog, qsys, sysep, system and 16 tests) uses std/storage
    instead. sysep reads `st.act`/`st.has` directly. The type move re-identifies
    everything that names the envelope, so this was one cascade of majors,
    each repinned at every site: blockio v9.0 `aeabd3b6`, blockep v8.0
    `b77fe15d`, block v9.0 `d369463e`, storageprotocol v3.0 `1f8b1c62`,
    qlog v29.0 `8900d5c8`, fs v11.0 `e8a32ddb`, lifecycle v12.0 `1a354a9e`,
    storageclient v3.0 `16b77565` and files v9.0 `d7773564`. svc is
    re-slimmed to the Caps/Svc gate (v7.0 `01e3502f`), which duplicates
    `programs/mods/sysabi.fpr` and has **no importers**. Retiring it
    (`release.toml`, the trust-list line, the file) is a follow-up. Not
    touched here: the pre-existing stale pins of coreutil and epservice
    `436f6063`.

## 3. Pin sprawl

Pinned versions in use outside `.fpr/` and `docs/`, against the latest entry in
`.fpr/versions.db`:

| Module | Latest | Pinned identities (sites) |
| --- | --- | --- |
| std/fs | v10.2 `0732c436` | `eb554fc5` (45), `0732c436` (1), `179a9d1b` (1), `84826bc9` (1) |
| std/blockio | v8.0 `2cc92a74` | `12684c10` v7.0 (20), `2cc92a74` v8.0 (5) |
| std/block | v8.0 `54c05bd3` | `ac4ea92d` v7.0 (6) |
| qlog | v27.0 `730a3e3a` | `e1cb1034` v26.0 (7), `730a3e3a` (1) |
| epclient | v4.0 `e843297b` | `decd41e2` (11), `e843297b` (2) |
| epservice | v5.0 `7d698506` | `436f6063` (18) |
| std/storage | v2.0 `d3bc6af5` | `d3bc6af5` (14), `a8f7ee14` (1) |
| leaseslots | v4.0 `0eba6525` | `0eba6525` (6), `36e69a22` (1) |
| std/actor | v4.0 `2de24bf2` | `2de24bf2` (85), `201a0e9b` (1) |
| std/lifecycle | v10.0 `b484b7c9` | `1f9abfd0` (2), an identity absent from the store and from `versions.db` |

- The std/blockio double pin: `std/fs.fpr`, `std/block.fpr`,
  `std/lifecycle.fpr` and `programs/mods/qlog.fpr` use v8.0 while
  `programs/mods/blockep.fpr` and 20 tests use v7.0. The committed fs v10.0,
  block v7.0 and qlog v26.0 that most code pins still use v7.0, so full
  alignment needs those consumers moved to the latest versions too.
- `fpr.lock` is stale (it records std/blockio v7.0 for the modules that now pin
  v8.0) and the pinned compiler does not regenerate it.
- `.fpr/store` holds 168 blobs (3,157,573 bytes). A closure from `fpr.lock`,
  every 16-hex source pin and the latest `versions.db` entry per module keeps 45
  and finds 123 unreferenced.
- Duplicated helpers: `strEq` is defined in 10 files, `startsWith` in 4,
  `parseNum` in 3, `pad2` in 4.
- Addressed by: **PR C** prunes the 123 blobs. Moving blockep and the tests to
  blockio v8.0 alone was tried and reverted: `tests/blocklifecycle` stalled with
  blockio v8.0 over std/block v7.0. The blockio, fs, block, qlog, epclient,
  epservice and lifecycle consolidation and the helpers are **open**; the version
  consolidation fits best with the repin (E).
- Update (6 December, after the 0.18.0 repin): `tests/portableshutdown` and
  `tests/powercut` now pin lifecycle v11.0 `36e2585e` (#55). `ari/pin-consolidation`
  moves every remaining site to qlog v28.0, fs v10.3 and blockio v8.0. For
  epclient the graphics endpoint chain (graphics, services, gamerun, dungeon,
  `tests/gfxshare`) stayed on v3.0 `decd41e2` because `external/qos-guishell`
  pinned it; qos-guishell#2 repinned it and the submodule was bumped, so epclient
  is now v4.0 `e843297b` everywhere. The blockio move needs blockep v7.0 `1d1c839a` (major: its reply types name the
  blockio `Reply` type). leaseslots is now one identity, v5.0 `78d60059`
  (major): `intMax Unit` became a named `handleMax` (the same value,
  2^62 - 1) so 0.18.0 commits it. v4.0 `0eba6525` predated the single
  clock read per request, so its `dispatch` took no `now`;
  editorcontrol and preferencecontrol now read the clock once and pass it.
  `files` moved from the store-only `36e69a22` to v5.0 and was committed
  as v8.1 `8ac40a18` (patch); `tests/storagedeadlines` is repinned. The
  `36e69a22` blob stays because files v6.0 to v8.0 in the store pin it. The helper
  dedupe (`strEq`, `startsWith`, `parseNum`, `pad2`) is **open**.

- Update (12 December): #57 already moved the other copies onto `coreutil` and
  `std/string`; `ep` was the last module with its own `strEq`, `startsWith` and
  `parseNum` loops. Its bodies now delegate: `strEq` and `parseNum` to
  `coreutil`, and `startsWith` to a new `coreutil.startsWith`. They were not
  removed, because `sysabi` and `panejobs` call them through `ep`.
  `std/string.startsWith` was not used because a committed module must be
  closed under its pins, and the compiler's `std/string.fpr` imports
  `option`/`order` without pins, so `fpr commit` refuses it. `timefmt.pad2`
  keeps its own copy because `timefmt` is the runtime module that System
  resolves by URL and it imports nothing today. `ep` is now v8.0 (major,
  because the `seGo` and `pnGo` exports went away), and `epclient`,
  `epservice`, `leaseslots`, `blockep`, `files`, `std/fs`, `std/lifecycle`, the
  tests and `external/qos-guishell` are re-pinned to it. The helper dedupe is
  **done**; the version consolidation in this section stays with the repin (E).

## 4. Stale docs and dangling references

- Mentions of retired `.py`/`.sh` tools, `docsdata.fpr`, the moved `devices.c`
  path and missing pages (MEMORY, LAYOUTS, PATHS, PINS, PROCESS-LOADING).
- 11 pages missing from this index.
- 15 byte-identical copies of the logs in
  `docs/evidence/2026-10-25-service-checks/combined-logs/`.
- Addressed by: **PR A**. The identical servo tandem logs were merged into
  `tandem-60s.log` (#54), and `fpr.lock` is regenerated and checked in CI by
  `tools/fpr-lock.sol` (#55).

## 5. Smaller items

- `apps/TUINotes.toml` and `apps/TUIClock.toml` placeholders: **PR A**.
- Orphans `programs/mods/bbspi.fpr` and `programs/liveboard.fpr`: **PR A**.
  `timefmt` stays; it is the only runtime module under `/services/modules`, a
  release module, and pinned.
- CI's `python3` step for the compiler pin: **PR A** (now `jq`; Sol is not yet
  built at that step).
- HAL classes: an earlier survey note called the audio, clock, hostfs and input
  classes header-only. That was wrong: `hal/classes/devices.c` implements their
  primitives for every driver. No action.
- The gamerun shadow: `native/mods/gamerun.fpr` (from `tools/native-game.sol`)
  shadows `programs/mods/gamerun.fpr`, and CI type-checks the latter. The shared
  pure parts (`silent`, `clock`, `agree`) now live in `programs/mods/gameclock.fpr`
  and both runners use them (#58). The loops stay separate by design: actors
  and MVU on QOS, one host loop natively.
- `tools/buildroot`: everything is Sol except
  `board/qosp/rpi4/overlay/etc/init.d/S05qosp-data`, a BusyBox init hook on the
  Pi. The image has no Sol runtime, so it stays a shell script, and
  `sol-only-check.sol` exempts `tools/buildroot/`. The reason is now written in
  `tools/buildroot/README.md` (#58).

## 6. Terra II, the ELF toolchain and the repin

- Terra II: `models/` (hq, infantry, tank, truck meshes, two music tracks and
  `models/build.sol`) and `tests/music.fpr`; `tests/gfxmesh.fpr` moves to an
  inline fixture. **PR C.**
- ELF/QAR2: `tools/qos/elf.fpr` and `tools/qos/qa.fpr` duplicate the Sol tools
  `elf-symbols`, `elf-image`, `qa-pack`, `qa-relocations`, `qa-moved`,
  `qa-imports`, `mkimports` and `mkexports`, including the relocation tables.
  **PR D.**
- Repin to fp-risc 0.18.0 or later: **E**, after A-D merge.

## 7. HAL table generation

- Generating `qos_hal_t`'s device members from the driver JSON is a versioned
  ABI change, so it gets a plan only:
  [2026-12-06-HAL-TABLE-GENERATION-PLAN.md](2026-12-06-HAL-TABLE-GENERATION-PLAN.md).
  It recommends finishing the Native class adapters first and then moving to
  per-class sub-tables in one ABI bump. No code changed.
