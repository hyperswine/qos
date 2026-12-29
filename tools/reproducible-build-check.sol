# Intent: Check that `qos build` gives the same .qa bytes for one project in two folders.
# Neighbors: tools/qos/build.fpr, tools/stage-portable-sdk.sol.

# Folder-independent app builds.
#
#   sol tools/reproducible-build-check.sol [QOS] [--desktop-only]
#
# QOS is the qos command (default `qos` on PATH). --desktop-only skips the
# process pair, for an SDK on a host where kind = "app" does not build yet
# (x86-64: its platform files are AArch64).
#
# `qos new` makes a desktop app; a copy of it goes to a second folder whose
# path differs in name and length, and each copy is built there. Then the
# same for a small kind = "app" (process) project. Each pair of .qa files
# must be byte-identical: qos-distribution's `disk.sol --from-source`
# rebuilds every pinned app in its own folder and requires the release's
# sha256. Prints PASS/FAIL per kind and fails if either differs.
B = use "sol/lib/build".
K = use "sdk/sdk".

# in Sol, not shasum: a Debian runner has no perl tools
sha path = K.sha256 path.

# build one project in each folder; -> PASS/FAIL and whether they match
pair qos name first second qa =
  _ = B.command ["cp", "-R", first, second] >>
      B.inDirectory first [] [qos, "build"] >>
      B.inDirectory second [] [qos, "build"];
  a = sha "{first}/build/{qa}";
  b = sha "{second}/build/{qa}";
  ok = a == b;
  print (if ok then "PASS {name}: {a}" else "FAIL {name}: {first} gives {a}, {second} gives {b}") >>
  ok.

process = "manifest = 2\n\n[app]\nid = \"repro.process\"\nname = \"Process\"\nversion = \"0.1.0\"\nkind = \"app\"\n\n[build]\nentry = \"main.fpr\"\ntarget = \"qos-portable\"\n".

>! (qos, desktopOnly) = case args Unit of
      [] -> ("qos", False)
    | ["--desktop-only"] -> ("qos", True)
    | [q] -> (q, False)
    | [q, "--desktop-only"] -> (q, True)
    | _ -> error "usage: sol tools/reproducible-build-check.sol [QOS] [--desktop-only]";
  work = B.query ["mktemp", "-d", "/tmp/qos-repro.XXXXXX"];
  # different names AND lengths, so neither the path nor its length can leak unnoticed
  one = "{work}/a";
  two = "{work}/second-folder/deeper";
  _ = B.command ["mkdir", "-p", one, two] >>
      B.command [qos, "new", "{one}/counter"];
  desktop = pair qos "desktop app" "{one}/counter" "{two}/counter" "counter.qa";
  proc = if desktopOnly then True else
    _ = B.command ["mkdir", "-p", "{one}/process"] >>
        writeNow "{one}/process/main.fpr" "main = print \"process app\".\n" >>
        writeNow "{one}/process/qos.toml" process;
    pair qos "process app" "{one}/process" "{two}/process" "repro.process.qa";
  _ = B.command ["rm", "-rf", work];
  if desktop and proc then print "reproducible builds: {if desktopOnly then 1 else 2} passed" else error "reproducible builds: a project built to different bytes in different folders".
