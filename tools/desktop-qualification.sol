# Intent: use the staged SDK exactly as six independent desktop authors do.
# Build and run may be on separate hosts with the same OS and architecture.
# Contract: build PREFIX REPOS OUT, then run PREFIX OUT. OUT is disposable.
K = use "sdk/sdk".
ids = ["clock","files","editor","terminal","logs","disk"].

buildOne qos repos out id =
  project = "{out}/projects/{id}";
  source = "{repos}/qos-{id}";
  _ = K.mkdirs project >>
      K.copy "{source}/qos.toml" "{project}/qos.toml" >>
      K.copyTree "{source}/src" "{project}/src" >>
      print (K.commandIn project [qos,"build"]);
  qa = "{project}/build/{id}.qa";
  meta = K.commandIn project [qos,"inspect",qa,"--json"];
  K.check "incompatible {id}: {meta}" (String.contains "\"compatible\":true" meta) >>
  K.copy qa "{out}/{id}.qa".

buildDriver root dest name file =
  # Main emits more than the command capture limit during a cold build.
  argv = K.solCommand root + ["tools/build-checkout-app.sol","app","tests/{name}.fpr","{dest}/{file}.qa","{dest}/driver-{file}",""];
  status = K.need (Proc.streamNow (ProcessSpec argv root [] "" 1800000));
  K.check "{name} build failed ({status})" (status == 0).

buildAll prefix repos out =
  root = K.qosRoot;
  _ = K.mkdirs out;
  dest = K.realpath out;
  List.map (buildOne "{prefix}/bin/qos" repos dest) ids >>
  buildDriver root dest "desktopqualification" "desktop" >>
  buildDriver root dest "storageprotocol" "storage" >>
  print "Desktop fixtures ready in {dest}".

# 64-bit evdev replay, one key transition per poll. F2 leaves the HUD,
# Q exits the launcher. The real Main entry must boot and return cleanly.
key code value = String.repeat 16 "\0" + String.fromCode 1 + "\0" + String.fromCode code + "\0" + String.fromCode value + "\0\0\0".
boot sdk work image source keys expected =
  env = [("FPR_DISK",image),("FPR_EVDEV",keys),("FPR_PORT","0"),("FPR_HARTS","2")];
  result = Proc.runNow (ProcessSpec ["{sdk}/runtime/qosp-gl","--yes",source] work env "" 120000);
  ProcessResult rc out err = K.need result;
  log = out + err;
  _ = print log >>
      K.check "desktop host exit {rc}" (rc == 0 and not (String.contains "PANIC" log));
  List.map (fn marker -> K.check "desktop missing {marker}" (String.contains marker log))
    (["shell: Main Profile ready"] + expected).

runAll prefix out =
  qos = "{prefix}/bin/qos";
  sdk = "{prefix}/libexec/qos-portable";
  work = tempDir "qos-desktop-ci";
  disk = "{work}/main.disk";
  _ = print (K.command [qos,"disk","create",disk]) >>
      List.map (fn id -> print (K.command [qos,"disk","add",disk,"{out}/{id}.qa"])) ids;
  # Run the wire-compatibility fixture on a fresh disk before the UI.
  image = "{work}/storage.disk";
  _ = K.command [qos,"disk","create",image];
  checkWire = ProcessSpec ["{sdk}/runtime/qosp","--yes","{out}/storage.qa"] work
    [("FPR_DISK",image),("FPR_PORT","0"),("FPR_HARTS","2")] "" 60000;
  ProcessResult code stdout stderr = K.need (Proc.runNow checkWire);
  _ = K.check "storage protocol failed: {stdout}{stderr}" (code == 0 and String.contains "storageprotocol: HOLDS" stdout);
  keys = "{work}/quit.keys";
  _ = K.writeText keys (key 60 1 + key 60 0 + key 16 1 + key 16 0) >>
      boot sdk work disk "{sdk}/profile/main.qa" keys ["shell ended"];
  empty = "{work}/empty.keys";
  _ = K.writeText empty "";
  boot sdk work disk "{out}/desktop.qa" empty (["desktop qualification: HOLDS"] + List.map (fn id -> "desktop: {id} frame received") ids) >>
  print "PASS Main boot, six desktop sessions and shutdown".

>! case args Unit of
    ["build",prefix,repos,out] -> buildAll (K.realpath prefix) (K.realpath repos) out
  | ["run",prefix,out] -> runAll (K.realpath prefix) (K.realpath out)
  | _ -> error "usage: desktop-qualification.sol build PREFIX REPOS OUT | run PREFIX OUT".
