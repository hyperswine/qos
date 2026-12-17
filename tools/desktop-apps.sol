# Intent: Build every Main Profile desktop app (.qa) and assemble them onto a disk image.
# Owns: desktop app discovery, build dispatch, and disk image seeding.
# Neighbors: tools/desktop-disk.sol, tools/main-profile.sol, desktop/.

# desktop-apps.sol -- build every Main desktop app, and put them on a disk.
#
#   sol tools/desktop-apps.sol build OUTPUT
#   sol tools/desktop-apps.sol disk IMAGE OUTPUT [SIZE_MIB]
#
# Each desktop app is its own directory: desktop/<Name>/app.toml names its
# id and entry source. `build` compiles every one to OUTPUT/<Name>.qa (one
# QAR2 image per app, nothing else bundled). `disk` adds each OUTPUT/*.qa to
# IMAGE one at a time as the file /apps/<Name>.qa, creating IMAGE first when
# it does not exist; an app already on the disk is replaced, user files stay.
# (docs/2026-11-27-APPS-AS-FILES.md)
K = use "sdk/sdk".
J = use "lib/json".

run : List String -> Unit .
run argv =
  root = K.trimEnd (K.command ["/usr/bin/git", "rev-parse", "--show-toplevel"]);
  case argv of
    ["build", output] -> build root output
  | ["disk", image, output] -> disk root (K.realpath (K.parent image) + "/" + K.baseName image) (K.realpath output) "32"
  | ["disk", image, output, size] -> disk root (K.realpath (K.parent image) + "/" + K.baseName image) (K.realpath output) size
  | _ -> error "usage: desktop-apps.sol build OUTPUT | disk IMAGE OUTPUT [SIZE_MIB]".

# ---- Helpers ----

setting name fallback = case K.need (Env.get name) of EnvText s -> if s == "" then fallback else s | EnvMissing -> fallback.
execute root env argv = status = K.need (Proc.streamNow (ProcessSpec argv root env "" 0));
  if status == 0 then Unit else Script.abort status.

# "key = value" lines of an app.toml; the value is a JSON string
field path key = case List.filter (fn line -> String.startsWith "{key} = " line) (List.map String.trim (String.lines (K.readText path))) of
    [line] -> K.need (J.parse (String.sub line (String.len key + 3) (String.len line - String.len key - 3)) |>? J.text)
  | _ -> error "{path} needs one {key} field".

# the app directories, sorted by name
apps : String -> List String .
apps root = List.map (fn rel -> K.parent rel) (List.filter (fn rel -> K.baseName rel == "app.toml") (K.files "{root}/desktop")).

build : String -> String -> Unit .
build root output =
  _ = K.mkdirs output; out = K.realpath output;
  fpr = K.realpath (setting "FPRISC_ROOT" (if K.isFile "{root}/fprisc.path" then String.trim (K.readText "{root}/fprisc.path") else "{root}/../fprisc"));
  arch = setting "APP_HOST" ""; cc = setting "QOS_RV64_CC" "";
  env = [("FPRISC_ROOT",fpr),("FPR_HOME",root),("FPR_PATH","{root}/programs:{fpr}"),("FPR_FOREIGN","{root}/core/foreign.fpr"),("XDG_CACHE_HOME","{out}/cache")]
    + (if arch == "" then [] else [("APP_HOST",arch)]) + (if cc == "" then [] else [("QOS_RV64_CC",cc)]);
  runner = K.solCommand root;
  names = apps root;
  _ = K.check "no desktop apps under {root}/desktop" (names != []);
  _ = List.map (fn name ->
      toml = "{root}/desktop/{name}/app.toml";
      entry = field toml "entry";
      _ = K.check "{toml}: the entry's file name is the app id" (K.baseName entry == "{field toml "id"}.fpr");
      execute root env (runner + ["{root}/tools/build-checkout-app.sol","desktop","{root}/desktop/{name}/{entry}","{out}/{name}.qa","{out}/build-{name}",field toml "name"])) names;
  print "desktop-apps: built {List.len names} apps in {out}: {String.join ", " (List.map (fn n -> "{n}.qa") names)}".

disk : String -> String -> String -> String -> Unit .
disk root image output size =
  runner = K.solCommand root;
  archives = List.filter (fn n -> K.suffix n == ".qa" and String.contains "/" n == False) (K.files output);
  _ = K.check "no .qa apps in {output}; run desktop-apps.sol build first" (archives != []);
  _ = (if K.pathExists image then Unit else execute root [] (runner + ["{root}/tools/desktop-disk.sol","create",image,size]));
  _ = List.map (fn name -> execute root [] (runner + ["{root}/tools/desktop-disk.sol","add",image,"{output}/{name}"])) archives;
  print "desktop-apps: {image} holds {List.len archives} apps under /apps".

>! run (args Unit).
