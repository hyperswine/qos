# Desktop apps as files: /apps/<Name>.qa

Date: 2026-11-27. Kind: design record and first-pass implementation.
Branches: qos `apps-as-files`, qos-guishell `apps-as-files` (local, not
pushed). Continues [App images as URL objects](2026-10-11-APP-IMAGES-AS-URLS.md)
and replaces the bundled-archive half of
[Installed Main disk creation](2026-10-29-DESKTOP-DISK-INSTALL.md).

## Before

- The SDK stager copied every `.qa` in the Main profile directory into
  `profile/` and listed them in `sdk.json` (`profileApps`, `profileFiles`).
  `qos disk create` wrote each one as the record `apps/<id>.qa` plus the
  catalogue record `apps/index`. The contributor path did the same through
  `tools/mkdisk.sol`, from the `apps = [...]` list in `profiles/Main.toml`.
- At boot, qsys `attachAll` read `apps/index` and each `apps/<id>.qa`
  straight from storage, before the namespace existed, and attached every
  image. The shell read `apps/index` again and matched IDs to the attached
  table numbers. The `/apps` endpoint only described these apps.
- Onboard archives could omit the desktop session/API manifest fields,
  because the installer matched their exact hash against the SDK profile.
- Files was not an app. It was a pane built into the shell (table -2). The
  namespace browser app was called Browser.

## Design

**Source layout.** Each desktop app is its own directory,
`desktop/<Name>/`, with an `app.toml` (`id`, `name`, `entry`) and its
entry source. The entry file name is the app ID, because the plugin build
takes the ID from it. The six apps are Files (the namespace browser,
formerly `apps/browser.fpr`), Clock, Logs, Disk, Terminal and Editor. Their
shared code stays in `programs/mods/*app.fpr`, which the SDK ships as
library modules, not as archives. Moving a directory into its own repository
is a later step. It needs SDK `qos build` support for an entry that exports
`appMain` directly (see Migration).

**Build.** `sol tools/desktop-apps.sol build OUT` builds every
`desktop/*/app.toml` to `OUT/<Name>.qa`, one QAR2 image per app, through
`build-checkout-app.sol desktop`. That mode adds `desktopSession` and
`desktopApi` to the manifest. The values come from `tools/qos/common.fpr`,
the same strings the SDK `qos` command checks. No app is bundled with the
SDK any more, so none is exempt: every app declares the contract it was
compiled against.

**Disk image.** A disk starts empty, and apps are added one at a time as
ordinary files on its URL file system, stored the way the file actors store
files:

- The record keyed by the URL (`/apps/Files.qa`) holds the bytes. A file's
  contents are the replay of its records.
- The append-only `sys/files` record gains `+/apps/Files.qa`. At boot the
  file manager registers every path listed there, so the file can be listed
  and opened like `/home/notes.txt`.
- Adding a URL that already exists replaces it. A `QDEL` tombstone goes in
  first, so the replay returns only the new bytes. The superblock commit
  comes last.

Two implementations of the same format:

- Contributor: `sol tools/desktop-disk.sol create IMAGE MIB` and
  `add IMAGE APP.qa [URL]`. These write QLOG v2 disks, and also v3 disks
  (what the runtime turns a disk into when it boots). On v3 the next
  generation is sealed into the alternate slot, as `tools/qos/disk.fpr`
  does. `add` refuses a disk that still has `apps/index`.
  `sol tools/desktop-apps.sol disk IMAGE OUT` creates IMAGE if it is
  missing and adds every `OUT/*.qa`. `tools/main-profile.sol` now runs
  both steps instead of mkdisk.
- SDK: `qos disk create DEST` writes only the `qos/profile` record.
  `qos disk add DISK APP.qa [URL]` validates the archive like any external
  app, then appends the file, its `sys/files` line and any tombstone in one
  QLOG v3 commit (`D.appendAfter`). `qos install APP.qa DISK` remains: on a
  disk without `apps/index` it adds `/apps/<id>.qa`, and on an older disk
  it updates the catalogue as before. `qos run DISK` validates every
  `/apps/*.qa` file, and also the catalogue if one is present.

**Discovery.** The shell reads the listing `/apps/` through the namespace
(the `/` lister, `EP.NsList`). Each `/apps/<Name>.qa` with no further `/`
becomes a tile titled `<Name>`, with the URL as its id. Tiles from a
legacy `apps/index` still follow, so older disks keep working. No app is
attached at boot for a new disk: `attachAll` finds no catalogue and attaches
nothing.

**Launch.** Opening an app is open, read and close of its URL. This uses
the endpoint contract from 2026-10-02-ENDPOINTS, which the task called the
QA2 protocol: here, that means the QAR2 image carried over the endpoint
protocol. The read goes through `epclient`'s `openUntil`/`readUntil`/
`closeUntil` under the shell's 5 s service deadline. The namespace hands
the open to the file manager, which redirects it to the file's actor.
Then the shell:

1. reads the id and name from the image manifest (`QS.qaManifest`);
2. attaches the image (`Plug.attach`, the same in-app loader boot used);
3. opens the session with `AP.OpenNamed <manifest id> <table>`.

The table is cached per URL for the rest of the boot, so reopening an app
does not attach a second copy. A file replaced while QOS runs is picked up
at the next boot. A read or attach failure leaves the app sheet showing
`Cannot open URL: why`. R retries the launch.

**The built-in Files tile is removed.** Files is `/apps/Files.qa`. The
pane code (panemvu, panejobs) is unchanged and still serves the Logs sheet.

## A runtime fault this exposed

Under the current FP-RISC runtime, actor handles are opaque values; they
print as `<9005.1>`. qsys's file manager and file actors still compared them
with `> 0`. That panics (`Int: expected Int or BigInt`) as soon as a file
actor's last lease closes (`fileIdle`'s `mgr > 0`), or when a second file is
opened while one is live (`filesLive`). Since a panic ends the host, closing
the first app file read crashed QOS. The fix, a separate commit, compares
handles only with `==`/`!=`, as a6fedbd did for `runprog`. Zero still means
no actor, and `filesEntry`'s -1 still means an unknown path. Any app that
opens and closes two files in `/home` hits the same code. That may matter
to the separate investigation of GUI shell freezes in apps.

## Migration

Done in this pass:

1. The shell discovers `/apps/*.qa` and launches over the namespace, and
   keeps legacy `apps/index` tiles. It builds against SDK 0.6.1 unchanged.
2. App sources are in `desktop/<Name>/`. The build and disk steps exist,
   and main-profile uses them.
3. The SDK stager copies only `main.qa`. `profileApps` is empty, and the
   `qos` command has `disk create` (no apps) and `disk add`.

Not done:

- **SDK `qos build` for these apps.** The SDK's desktop build wraps the
  `qos/desktop` adapter. The onboard apps implement the app session
  directly (`appMain`). A `[build] adapter = "none"` option would make each
  `desktop/<Name>` an ordinary SDK project, which could then live in its own
  repository. Until then, apps are built from a QOS checkout.
- **Writing `/apps` at runtime.** `/apps` itself is still owned by the
  read-only `/apps` endpoint. Only the paths in `sys/files` reach the file
  manager. Installing from inside QOS (Terminal, Files) means giving the
  file manager the `/apps` prefix and dropping `attachAll` and the
  catalogue.
- **Retiring `apps/index`.** qsys `attachAll`, the shell's `installed`, the
  installer's legacy branch, and the plugin fixtures that still seed through
  mkdisk can go once no supported disk carries a catalogue.
- **The Pi 4B.** Its disk and image are unchanged. A Pi build needs the
  apps rebuilt at the Pi's ABI, a new disk, and the owner's approval for
  deployment.
- `tools/guishell-check` (retired with the Python tools) expected the old
  tile count. There is no automated GUI check of the new grid yet; the
  scripted run below is manual.

## Verification

On this Mac (AArch64, fprisc at `../fprisc`):

| Check | Result |
|---|---|
| `qos build` of the shell against installed SDK 0.6.1 | builds |
| `sol tools/main-profile.sol --output OUT` | six apps built separately; new disk; each added as `/apps/<Name>.qa` (4.5 min) |
| `qosp-gl --yes main.qa` on that disk, keys through an `FPR_EVDEV` FIFO | `Main Profile ready (9 shortcuts, 2 pages)`; Clock, Disk, Editor and Files opened from their files, attached as tables #0 to #3; Files rendered its namespace listing (snapshot); clean shutdown, storage flushed |
| before the qsys fix | the first app file's close panicked the host |
| `desktop-disk.sol add` on a booted (v3) disk, replacing Files | superblock g6 -> g7 in the alternate slot; Files opens from the new bytes |
| staged SDK (`stage-portable-sdk.sol --profile OUT`) | `profile/` holds only `main.qa`; `profileApps = []` |
| staged `qos disk create` then six `qos disk add` calls | generations 3 to 8, one per app; adding Files again reports `Replaced` (generation 9) |
| `qos disk add` refusals | `/apps/sub/x.qa` refused as not `/apps/<Name>.qa`; an app built before the manifest stamp refused for a missing `desktopSession` |
| staged `qos run sdk.disk`, keys through the FIFO | profile and app files validated, host launched; Clock, Disk, Editor and Files opened from their files; storage drained and flushed |

The host binaries in the staged SDK are the ones built in the main checkout
at `bf68290`. This change touches no host C code. The apps and `main.qa`
carry ABI `24.264` (fprisc at `../fprisc`), not the Pi's SDK 0.6.1 `24.262`.
