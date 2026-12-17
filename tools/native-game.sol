# Intent: Build a std/game app as a standalone native host executable without QOS.
# Neighbors: native/gamehost.fpr, native/mods/gamerun.fpr.

# Build a std/game app as a native executable for this machine, with no QOS:
#   fpr sol tools/native-game.sol SOURCE.fpr --out OUT [--fprisc DIR]
# The game names `mods/gamerun`; here it gets native/mods/gamerun.fpr (native/
# is ahead of programs/ on FPR_PATH), and the window, renderer, input and
# sound are QOS Portable's host tiers (hal/unix) linked in through
# native/gamehost.c. Desktop OpenGL through GLFW (pkg-config glfw3); macOS
# audio through AudioToolbox, Linux through ALSA when pkg-config finds it.
K = use "sdk/sdk".
CLI = use "sol/lib/cli".

words argv = case Proc.runNow (ProcessSpec argv "" [] "" 0) of
    Ok (ProcessResult 0 out _) -> String.words out
  | _ -> [].
flagged flag xs = List.concat (List.map (fn x -> [flag, x]) xs).

build : String -> String -> String -> String -> Unit .
build root fprisc source out =
  os = K.trimEnd (K.command ["uname", "-s"]);
  arch = K.trimEnd (K.command ["uname", "-m"]);
  glfwC = words ["pkg-config", "--cflags", "glfw3"];
  glfwL = words ["pkg-config", "--libs", "glfw3"];
  _ = K.check "GLFW is needed (pkg-config glfw3 found nothing)" (glfwL != []);
  alsa = if os == "Darwin" then [] else words ["pkg-config", "--libs", "alsa"];
  snd = if os == "Darwin" then ["-DQOSP_SND_AQ"] else if alsa == [] then [] else ["-DQOSP_SND_ALSA"];
  archC = if arch == "arm64" or arch == "aarch64" then ["-ffixed-x27", "-ffixed-x28", "-DFPR_HART_X28"] else [];
  sys = if os == "Darwin" then ["-framework", "OpenGL", "-framework", "AudioToolbox", "-framework", "CoreFoundation", "-lpthread", "-lm"]
        else ["-lGL", "-lpthread", "-lm"] + alsa;
  srcs = ["{root}/native/gamehost.c"] + List.map (fn n -> "{root}/hal/unix/{n}.c") ["gfx", "hostlog", "evdev_raw", "mice_raw", "snd_raw"];
  cflags = ["-I{root}/hal/unix", "-DQOSP_GFX", "-DFPR_DESKTOP_GL"] + snd + archC + glfwC;
  argv = ["/usr/bin/env", "FPR_HOME={fprisc}", "FPR_PATH={root}/native:{root}/programs",
          "{fprisc}/fpr", "build", source, "-o", out, "--harts", "1"]
         + flagged "--with" srcs + flagged "--cflag" cflags + flagged "--link" (glfwL + sys);
  status = case Proc.streamNow (ProcessSpec argv "" [] "" 0) of Ok code -> code | Err why -> error why;
  if status == 0 then print "native game: {out}" else error "fpr build failed ({status})".

>! parsed = K.need (CLI.parse [CLI.Option "out" "" CLI.One, CLI.Option "fprisc" "" CLI.One] (args Unit));
  root = K.qosRoot;
  case CLI.operands parsed of
    [source] ->
      out = CLI.valueOr "" "out" parsed;
      _ = K.check "usage: native-game.sol SOURCE.fpr --out OUT [--fprisc DIR]" (out != "");
      build root (K.realpath (CLI.valueOr (K.fpriscRoot root) "fprisc" parsed)) (K.realpath source) out
  | _ -> error "usage: native-game.sol SOURCE.fpr --out OUT [--fprisc DIR]".
