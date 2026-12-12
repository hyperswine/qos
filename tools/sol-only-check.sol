# Intent: Repository hygiene check rejecting repo-owned Python or shell scripts (including extensionless launchers).
# Contract: `sol tools/sol-only-check.sol`.

# Reject repository-owned Python/shell files, including extensionless launchers.
B = use "sol/lib/build".
run : Unit -> Unit .
run Unit =
  tracked = List.filter (fn p -> p != "" and B.testPath "-f" p) (Str.lines (query ["git","ls-files","--cached","--others","--exclude-standard","--","*.py","*.sh"]));
  candidates = List.filter (fn p -> p != "") (Str.lines (query ["git","grep","--untracked","-I","-l","-E","^#!.*(bash|/sh|python)","--"]));
  bad = List.filter (fn p -> not (rootfs p)) (List.append (List.filter legacy tracked) (List.filter script candidates));
  if bad == [] then print "Sol-only script policy: passed" else error "retired script files: {bad}".

# ---- Helpers ----

query argv = ProcessResult code out err = unwrap (Proc.runNow (ProcessSpec argv "" [] "" 0));
  if code == 0 or code == 1 then out else error "policy query failed: {err}".
legacy path = Str.endsWith ".py" path or Str.endsWith ".sh" path.
# Image hooks under tools/buildroot/ run on the Pi (BusyBox init, post-build
# in the builder image). They are not contributor launchers.
rootfs path = Str.startsWith "tools/buildroot/" path.
script path = if not (B.testPath "-f" path) then False else
  first = case Str.lines (readPath path) of line :: _ -> line | [] -> "";
  Str.startsWith "#!" first and List.any (fn word -> Str.contains word first) ["/sh","bash","python"].

>! run Unit.
