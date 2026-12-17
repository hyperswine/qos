# Intent: Shared host-side Buildroot post-build helpers for QOS board hooks.
# Owns: mode-preserving file rewrites, inittab console helpers, and env/path checks.
# Neighbors: tools/buildroot/board/qosp/rpi4/post-build.sol, tools/buildroot/board/qosp/star64/post-build.sol.

# Host-side helpers for the board hooks. Keep existing file modes when rewriting
# Buildroot outputs. Temporary siblings allow rename on the same filesystem.
Unix = use "sol/lib/unix".
setting key = case unwrap (Env.get key) of EnvText s -> s | EnvMissing -> "".
required key = value = setting key; if value == "" then error "missing {key}" else value.
runIn dir argv = status = unwrap (Proc.streamNow (ProcessSpec argv dir [] "" 0)); if status == 0 then Unit else error "{argv} exited {status}".
command argv = runIn "" argv.
testPath flag path = unwrap (Unix.testNow flag path).
readText path =
  reader = unwrap (Stream.openRead path 65536);
  (result,next) = Stream.foldChunks (fn acc b -> b :: acc) [] reader;
  _ = unwrap (Stream.closeRead next);
  unwrap (Utf8.decode (Bytes.concat (List.rev (unwrap result)))).
rewrite path text =
  # mktemp produces a unique sibling. cp -p supplies the original file mode
  # and ownership before tee overwrites its contents.
  ProcessResult status out err = unwrap (Proc.runNow (ProcessSpec ["mktemp",path + ".XXXXXXXX"] "" [] "" 0));
  if status != 0 then error "cannot create temporary file for {path}: {err}" else
    tmp = String.sub out 0 (String.len out - 1);
    copy = Unix.copyPreserving path tmp;
    result = (case copy of Ok Unit ->
      (case Proc.pipeline (PipelineSpec [ProcessSpec ["tee",tmp] "" [] "" 0] (PipeBytes (unwrap (Utf8.encode text))) PipeDiscard PipeOutputInherit 0 PipeFail) of
        Ok (PipelineResult 0 _ _ _) -> mapErr (fn why -> str why) (Fs.renameNow tmp path True)
      | _ -> Err "writing temporary file failed")
      | Err why -> Err why);
    case result of Ok Unit -> Unit | Err why -> _ = unwrap (Unix.removeIfExists tmp); error "updating {path}: {why}".
rows text = String.split 10 text.
linesText lines = String.join "" (List.map (fn line -> line + "\n") lines).
withConsole lines tty comment = linesText lines + (if List.any (String.startsWith (tty + "::")) lines then "" else "\n" + getty tty comment + "\n").

# ---- Helpers ----

getty tty comment = "{tty}::respawn:/sbin/getty -L {tty} 0 linux # {comment}".
