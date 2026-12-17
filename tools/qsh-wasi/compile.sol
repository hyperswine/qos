# Intent: Compile and validate the qsh WASI binary from the QOS checkout before publishing it.
# Invariant: publishes the wasm artifact only after validation passes.

# Run from the QOS checkout. Publish only after the wasm binary validates.
K = use "../sdk/sdk".
build source output =
  root = K.qosRoot;
  work = tempDir "qsh-wasi";
  _ = K.command ["{K.fpriscRoot root}/fpr","run","{root}/tools/qsh-wasi/compile.fpr",source,"{work}/module.wat"];
  _ = K.command ["wat2wasm","{work}/module.wat","-o","{work}/module.wasm"];
  _ = K.command ["wasm-validate","{work}/module.wasm"];
  size = case String.words (K.command ["wc","-c","{work}/module.wasm"]) of n :: _ -> parseInt n | _ -> error "missing module size";
  _ = K.check "module exceeds the Portable decoder's 16 KiB limit" (size <= 16384);
  _ = K.need (Fs.copyPublishNow "{work}/module.wasm" output 65536 True);
  Unit.

>! case args Unit of
    [source,output] -> build source output
  | _ -> error "usage: sol tools/qsh-wasi/compile.sol SOURCE.qsh OUTPUT.wasm".
