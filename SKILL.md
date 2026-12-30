---
name: qos-sdk
description: Create, build, headlessly test, install or run QOS Portable apps written in FP-RISC with the installed `qos` command (projects with a qos.toml, .qa archives, Main disks, modules qos/desktop, std/game, mods/gamerun, std/fs), and contribute to the hyperswine/qos repository (its Sol build tools, native QEMU fixtures, SDK staging). Use when a task mentions qos, qosmeta, qos.toml, a .qa file, QOS Portable or Native, or desktop/<Name> apps. Do NOT use for general FP-RISC programs or the fpr compiler (no qos.toml), bare Sol scripting, or Editor std/hosted programs.
---

# QOS Portable SDK

QOS is an operating system and app runtime written in FP-RISC. **QOS Portable** runs QOS as a process on macOS or Linux; **QOS Native** boots on hardware. The **SDK** is one
hash-checked set: a private `fpr`, FP-RISC libraries, QOS modules, hosts (`qosp`, and `qosp-gl` for a window), the Main desktop and the `qos` command. Never mix files from two
releases.

Commands and code below were run on 2026-12-01 on macOS arm64 with SDK 0.6.5, unless marked **unverified**. Contributor commands used qos 182aa4f and the pinned fprisc
7527124d.

## Versions: installed is not the repo

`qos` on PATH is a launcher (from `qosmeta`) that picks a release under `~/.qos/VERSION`. On this machine the default was 0.6.3 while the repo was at 0.6.5, and 0.6.5 was
installed but not the default. Check first:

```sh
qos --version              # what this directory runs
qosmeta list               # installed releases and the default; `qosmeta which`: which binary and why; --json gives compiler and module paths
qos +0.6.5 --version       # one command with one release
QOS_SDK=0.6.5 qos build    # the same through the environment
```

Order: `+VERSION`, then `QOS_SDK`, then the project's `[sdk] version`, then the default. Traps:

- The launcher reads the pin of the **current directory**. `qos build proj` from outside `proj` uses the default and then fails with `qos.toml needs SDK 0.9.0 or a later
  compatible release; this is QOS Portable 0.6.3` (or `pins SDK =0.6.5`). `cd` into the project, or use `qos +VERSION build proj`.
- `version = "0.6.5"` means the newest installed 0.6.x that is at least 0.6.5. `"=0.6.5"` means exactly that.
- `qos` uses the SDK's own compiler. It ignores `FPR_HOME`, `FPR_PATH`, `FPR_FOREIGN` and `FPRISC_ROOT`, and refuses another `--compiler` (`the selected fpr and SDK differ`).
  `fpr check` from PATH cannot find `qos/desktop`.
- Do not change the default, or install or remove releases, unless asked. `qosmeta pin` edits `qos.toml`, and `qosmeta pin --help` does too (it ignores `--help`).
- Documents older than the installed release describe commands that are gone: `qos.py`, `qos pack`, `qos new --template`, `fpr build --target=qos-portable`. `qos --help` is
  the truth.

Prerequisites: Clang, and `ld.lld` on PATH (0.6.x does not ship a linker; Homebrew `lld` works). `kind = "app"` needs an AArch64 host.

## Commands

In SDK 0.9.7 and earlier, use `qos build` for checking and packaging.
Development SDKs with `qos check` in `--help` also offer `doctor`, `targets`,
`inspect`, `test` and `dev`. See the [developer workflow](docs/2026-12-23-DEVELOPER-WORKFLOW.md).

| Command | Effect |
|---|---|
| `qos new DEST` | Scaffold a desktop counter: `main.fpr`, `qos.toml` (v1), `assets/`, `.gitignore`. The last path part is the id; DEST must not exist. |
| `qos build [PROJECT] [-v] [-f]` | Compile, type and safety check, link, write `build/ID.qa`. Details in `build/qos-build.log`. Prints `Up to date` when inputs are unchanged; `-f` forces. |
| `qos run [PROJECT] [--disk D] [--trace]` | Run a `kind = "app"` project. Creates `data/ID.disk` if missing. |
| `qos run DISK` | Open Main (a GUI window) on a disk. **Unverified here.** |
| `qos disk create DEST [--size MIB]` | A new Main disk with no apps (default 32 MiB). Refuses to overwrite. |
| `qos disk add DISK APP.qa [/apps/Name.qa]` | Add or replace a desktop app file. QOS must be closed. |
| `qos install APP.qa DISK` | The same at `/apps/ID.qa`; on an old disk with `apps/index` it updates that catalogue (that path unverified here). |

Exit codes: 0 success, 1 failure, 2 usage error. The `.qa` is the distributable. A disk is user data: never recreate one to "update" an app; `disk add` replaces the app file
and leaves the app's saved data.

```sh
qos new my-counter && cd my-counter && qos build    # about 20 s the first time
cd .. && qos disk create main.disk --size 64
qos disk add main.disk my-counter/build/my-counter.qa
```

## Project layout and qos.toml

A project is `qos.toml`, the entry (any `.fpr` inside it), `build/` (output, git-ignored), `assets/` (must stay empty) and, for `kind = "app"`, `data/ID.disk`. Add `/data/` to
`.gitignore` yourself. `tests/`, `data/` and hidden directories are outside the build fingerprint.

`qos new` writes manifest v1 (no `manifest` key), desktop only. Use v2 for a pin or for an app:

```toml
manifest = 2
[app]
id = "todo"                # 1-64 of A-Z a-z 0-9 _ - . ; also the storage identity
name = "Todo"
version = "0.1.0"
kind = "desktop"           # plugin inside Main, or "app": its own process image
[build]
entry = "main.fpr"
target = "qos-portable"
# optimize = "checks-only" # only when a very large program exhausts the compiler; checks stay on; also compiler-memory-mb
[sdk]
version = "0.6.5"
```
`kind = "app"` may add `[run]` (`display = "gl"` or `"none"`, default gl; `disk-mb`; `port`) and `[platform]` (`c-sources = ["native/x.c"]`, and `[platform.override]` to
replace a named SDK C file; headers and the linker script cannot be replaced). Unknown keys and tables are errors. The exact rules are in
[tools/qos/project.fpr](tools/qos/project.fpr), and overrides in [docs/2026-11-01-SDK-PLATFORM-OVERRIDES.md](docs/2026-11-01-SDK-PLATFORM-OVERRIDES.md).

## Desktop apps: the MVU loop

The entry is a module, with no `main`. A generated adapter ([tools/desktop-adapter.fpr.in](tools/desktop-adapter.fpr.in)) calls:

```text
init                          : (model, List D.Cmd)
update D.Event model          : (model, List D.Cmd)
view (width, height) model    : (scene, List String, status String)
```

- **Events**: `D.Key evdevCode`, `D.Tick`, `D.Resize w h`, `D.Pointer x y buttons`, `D.Wheel x y`, `D.Focus active`, `D.Cancel`, `D.Arrived token result`. End `update` with a
  catch-all clause. An initial `Resize` always arrives.
- **Commands** (values; `update` and `view` perform nothing): `D.Fetch token job` and `D.Log text`. Jobs: `D.Clock`, `D.Read key`, `D.Write key text`, `D.Remove key`. Each is
  answered by `D.Arrived token (Ok ... | Err why)` with `D.Time seconds`, `D.Missing | D.Value text`, `D.Saved` or `D.Removed`.
- **Keys**: match `D.keySpace`, `D.keyEnter`, `D.keyUp` and so on, not raw codes. Main handles ESC (return to the desktop).
- **Scene**: `D.text viewport title subtitle rows` for plain text. Otherwise build a tree from `programs/mods/scene2d` (`Box`, `Lbl`; attributes `Row Col Pad Gap W H Grow Bg
  Fg Fs Round Center Mid Clip`; colours are 0-1000 per channel). See [scene2d.fpr](programs/mods/scene2d.fpr) and [UI2D](docs/2026-09-05-UI2D.md). It is an internal module
  without a compatibility promise.

A complete app (`main.fpr`, builds with 0.6.1, 0.6.3 and 0.6.5; not opened in a window here):

```
# Tally: Space adds one, the count is saved; R reads it back.
unsafe module.
D = use "qos/desktop".
S = use "programs/mods/scene2d".
String = use "std/string".

init = ({ count = 0, note = "Loading" }, [D.Fetch 1 (D.Read "count")]).

update (D.Key k) m | k == D.keySpace = save { m | count = m.count + 1 }.
update (D.Key k) m | k == D.keyR = ({ m | note = "Loading" }, [D.Fetch 1 (D.Read "count")]).
update (D.Arrived 1 (Ok (D.Value text))) m = case String.toInt text of
    Ok n -> ({ m | count = n, note = "Ready" }, Nil)
  | Err why -> ({ m | note = "Bad saved count" }, Nil).
update (D.Arrived 1 (Ok D.Missing)) m = ({ m | note = "Ready" }, Nil).
update (D.Arrived 2 (Ok D.Saved)) m = ({ m | note = "Saved" }, [D.Log "saved {m.count}"]).
update (D.Arrived _ (Err why)) m = ({ m | note = why }, Nil).
update _ m = (m, Nil).

save m = ({ m | note = "Saving" }, [D.Fetch 2 (D.Write "count" (str m.count))]).

view (w, h) m =
  scene = S.Box [S.Col, S.W w, S.H h, S.Pad 20, S.Gap 12, S.Bg (18, 30, 60), S.Clip]
    [S.Lbl [S.Fs 28, S.Fg (940, 950, 990)] "Tally: {m.count}",
     S.Box [S.Row, S.Gap 8, S.Round 8, S.Pad 8, S.Bg (40, 70, 120)] [S.Lbl [S.Fs 16, S.Fg (940, 950, 990)] m.note]];
  (scene, Nil, m.note).
```

For real data use the scaffold's `Phase` pattern: accept edits only when ready, show a value after its `Saved`, and never replay a timed-out write (it may have committed);
read it back.

**Storage** is bound to `app.id`, not to the version or file name. Two archives with the same id share data, and `disk add` accepts them both. Values are at most 4 MiB, with
no listing and no transactions: [storage contract](docs/2026-10-29-DESKTOP-APP-STORAGE.md).

**Permissions**: a desktop app is a cooperative plugin inside Main's process, not isolated. `qos.toml` has no permissions table. Grants such as `[permissions.optional]` belong
to hand-written archive manifests for QOS Native and checkout-built process apps ([apps/HelloProc.toml](apps/HelloProc.toml), [endpoints](docs/2026-10-02-ENDPOINTS.md),
[archive format](docs/2026-07-19-QA-FORMAT.md)).

## Standalone apps (`kind = "app"`)

The entry is a program (`unsafe program.` and `main`). With `display = "none"`, `qos run` is headless and returns when `main` does; a panic (`error "..."`) exits 1. With
`display = "gl"` it opens a window, so do not run one unattended.

Persistent storage in `data/ID.disk` (two runs printed `count 1`, `count 2`):

```
unsafe program.
Services = use "mods/services".
FS = use "std/fs".
R = use "std/result".
S = use "std/string".

main =
  me = myself Unit;
  hub = Services.boot;
  fs = case FS.connect me hub.ns of Some store -> store | None -> error "no files service";
  before = FS.readLatest me fs "store/count" |> R.withDefault "0";
  n = S.toInt before |> R.withDefault 0;
  saved = FS.append me fs "store/count" (str (n + 1));
  _ = Services.stop me hub;
  (if R.isOk saved then print "count {n + 1}" else error "save failed").
```

Games use `std/game` (pure `init/update/subs/view`) with the runner `mods/gamerun`. Keep the pure part in a module so that tests can use it:

```
# src/rules.fpr
Game = use "std/game".
S = use "programs/mods/scene2d".
O = use "std/option".

Msg = Type (Right | Stop).
init flags = ({ x = 0 }, Game.none).
update Right m = ({ m | x = m.x + 1 }, Game.none).
update Stop m = (m, Game.batch [Game.log "x was {m.x}", Game.quit]).

key k | k == Game.keyRight = O.Some Right.
key k | k == Game.keyEsc = O.Some Stop.
key k = O.None.
subs m = [Game.keys key].
lights = [((3000, 9000, 6000), (1000, 1000, 1000))].
view m =
  cube = S.Ent "cube" (m.x * 200, 500, 0) 0 (1000, 1000, 1000) (900, 400, 200);
  (hud, _) = S.buildW (960, 600) (S.Lbl [S.Fs 24, S.Fg (940, 950, 990)] "x = {m.x}");
  Game.layers (S.Scene Nil [cube] lights ((0, 3000, 8000), (0, 0, 0), 950)) (hud, S.camAt 600).

app = Game.app init update subs view.
```

```
# src/main.fpr
unsafe program.
G = use "rules".
Run = use "mods/gamerun".
main = Run.run { name = "game", width = 960, height = 600, meshes = Nil,
                 frame = 160000, flags = 0, sound = Run.silent, storage = False } G.app.
```

The overlay is `(entities, camera distance)`. The compiler does **not** check the shape of what `view` hands the renderer: a wrong overlay value still built. Drawing was not
checked in a window here.

## Testing without a window

If `qos test` is available, start from the generated `tests/main.fpr` and run `qos test --seed 1 --cases 100`.

For older SDKs, put a second project under `tests/` (`kind = "app"`, `display = "none"`, its own id, the same `[sdk]` pin) whose entry drives the pure functions, and make it panic on failure:

```
# tests/update.fpr
unsafe program.
App = use "../main".
D = use "qos/desktop".
L = use "std/list".
step (m, _) event = App.update event m.
main =
  a = step App.init (D.Arrived 1 (Ok D.Missing));
  (m, cmds) = step a (D.Key D.keySpace);
  if m.count == 1 and L.length cmds == 1 then print "update: HOLDS" else error "update: {m.count}".
```

```sh
qos build -f tests && qos run tests     # exit 0 and "update: HOLDS", or a panic and exit 1
```

Always pass `-f`: the fingerprint covers only files under the test project, so a change to `../main.fpr` reports `Up to date` and tests old code. A game test feeds `Game.play
G.app flags [Game.Key Game.keyRight, ...]` and checks the model and `Game.logged effects`.

Type-check only, in a subshell so the variables do not leak:

```sh
( S=~/.qos/0.6.5/libexec/qos-portable
  export FPR_HOME=$S/modules FPR_PATH=$S/compiler FPR_FOREIGN=$S/modules/core/foreign.fpr
  $S/compiler/fpr compile --target=qa64 --plugin --editor-json \
    --prelude=$S/compiler/core/prelude.fpr main.fpr /dev/null )   # JSON: "ok":true or false
```

## Common errors

| Message or symptom | Cause and fix |
|---|---|
| `unexpected '='` inside a function body | Local bindings end with `;`. Only the whole definition ends with `.`. |
| `unbound name: length` | Library functions need an import: `L = use "std/list".` then `L.length`. |
| `qos: fpr failed; see .../qos-build.log` | Read the log; a type error names file, line and definition. |
| `qos run PROJECT runs kind = "app"` | Desktop apps run in Main: add to a disk, then `qos run DISK`. |
| `Main desktop apps must be plugins with entry=fpr_modtab` | Only `kind = "desktop"` archives go on a disk. |
| `asset packaging is not supported by desktop SDK v2` | Remove files from `assets/`; embed data in modules. |
| `[app] needs id, kind, name, version; unknown foo` | Remove the key; nothing unknown is ignored. |
| `install Clang and lld and add their bin directories to PATH` | `clang` or `ld.lld` is missing from PATH. |
| `qos run` shows old behaviour | It never rebuilds. Run `qos build` first. |
| `disk is in use` (from source, not triggered here) | Close QOS before changing the disk. |

## Contributing to the QOS repository

Tools are Sol scripts run by a **built fprisc checkout at the pin** in [fprisc.lock.json](fprisc.lock.json). Read [README.md](README.md) first. The Main profile needs `git
submodule update --init` (`external/qos-guishell`; change the shell in its own repository, then advance the pin).

```sh
export FPRISC_ROOT=/path/to/fprisc     # its ./fpr is already built
unset FPR_HOME FPR_PATH
S="$FPRISC_ROOT/fpr"                   # run from the QOS root
"$S" sol tools/sol-only-check.sol               # no Python or shell files in the repo
"$S" sol tools/release-modules.sol check        # release.toml modules still commit
"$S" sol tools/qbuild.sol build host            # qos/qosp
"$S" sol tools/qbuild.sol pack tests/sol-hello.fpr --out dist/hello --bundle && ./dist/hello/run
"$S" sol tools/sweep.sol                        # policy + host + bundle smoke; not a full test suite
"$S" sol tools/native-fixtures.sol plic blockrange   # tests/NAME.fpr on QEMU virt
"$S" sol tools/hosted-fixtures.sol guishell panemvu  # tests/NAME.fpr on qos/qosp
"$S" sol tools/native-image-check.sol rv64      # process images; also rv32
```

- `qbuild.sol build ...` and `sweep.sol` run `make fpr` in `FPRISC_ROOT` and **may rewrite that checkout's `fpr`**. Point it at a private clone (a full compiler build
  took 7 minutes), not at one somebody else is using.
- Native checks need `qemu-system-riscv64` (`riscv32` for rv32) and the riscv64-unknown-elf GCC. Name fixtures explicitly: one passes when its `#: expect` text appears with no
  `PANIC` or `FAILED`.
- Results at the pin: `plic`, `blockrange` and both image checks (3 of 3 each, about 3 minutes each) pass. `epmemory` is a known failure (22 retained message roots). The
  [native record](docs/2026-11-30-NATIVE-WORD.md) says 26 fixtures do not build natively, many because they need Portable-only primitives (not rerun here); its rv32 failure no
  longer reproduces at the pin.
- Desktop apps are projects of their own (hyperswine/qos-clock, qos-logs, qos-disk, qos-files, qos-terminal, qos-editor), built with `qos build` against the
  SDK and added with `qos disk add` ([real apps](docs/2026-12-18-REAL-APPS.md)). **Unverified**: `qbuild.sol profile` and all board and Pi steps.
- To stage a development SDK without Main (as CI does), set `FPR_HOME=$PWD` and `FPR_PATH=$PWD/programs:$FPRISC_ROOT`, then run `"$S" sol tools/stage-portable-sdk.sol --fprisc
  "$FPRISC_ROOT" --compiler "$S" --output /new/prefix`. It needs the submodule; without it: `Main source is missing`. The staged `qos new` and `qos build` work, and its
  version reads `development`.
- Rules: Sol, FP-RISC or C only. Pinned uses (`use "std/fs#hash"`) name committed versions, so after editing a module in `release.toml` follow
  [FPR-COMMIT-CLEAN](docs/2026-11-25-FPR-COMMIT-CLEAN.md). Never deploy to devices, publish releases or touch user disks without being asked.

## Where things are

- [tools/qos/](tools/qos/): the `qos` command. [sdk/qos/desktop.fpr](sdk/qos/desktop.fpr): the desktop API. [tools/desktop-counter.fpr](tools/desktop-counter.fpr): the
  scaffold.
- `programs/mods/`, `std/`: QOS modules. Installed copies are in `~/.qos/VERSION/libexec/qos-portable/modules`; the FP-RISC std is in `compiler/std` beside it. Read those, not
  the repo, when building against an installed SDK.
- [docs/README.md](docs/README.md): the dated index. Pages are history, so check the source. Start with [kind = "app"](docs/2026-11-01-SDK-PROCESS-APPS-STEPS-1-2.md), [desktop
  SDK](docs/2026-10-29-INSTALLED-DESKTOP-SDK.md) (its adapter rules, not its commands), [app loop](docs/2026-11-26-APP-LOOP-CALLBACKS.md), [native
  builds](docs/2026-11-30-NATIVE-WORD.md), [bounds](docs/2026-09-19-BOUNDS.md).
