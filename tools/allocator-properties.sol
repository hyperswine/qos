# Intent: Run the real allocator and QLog byte fold on the same deterministic
# trace on the host, QEMU virt and optionally the other macOS architecture.
# The default digest also links independent Linux and macOS CI jobs.
B = use "sol/lib/build".
K = use "sdk/sdk".
P = use "sol/lib/proc".

execute label seed steps expected cmd =
  result = case P.output (Proc.runNow (P.withTimeout 30000 (P.spec cmd))) of
      Ok output -> String.trim output
    | Err why -> why;
  _ = print "{label} {result}";
  if String.startsWith "PASS " result and String.len result == 13 and (expected == "" or result == expected)
    then result
    else
      dest = "build/properties/allocator-{label}-{seed}-{steps}.log";
      _ = K.mkdirs "build/properties";
      _ = K.writeText dest "{label} --seed {seed} --steps {steps}\nExpected {expected}\n{result}\n";
      error "Allocator result failed or diverged, saved {dest}".
checkTarget work flags seed steps expected target =
  bin = "{work}/allocator-{target}";
  riscv = target == "rv32" or target == "rv64";
  width = if target == "rv32" then "32" else "64";
  abi = if target == "rv32" then "ilp32" else "lp64";
  compiler = if riscv then
      ["riscv64-unknown-elf-gcc","-march=rv{width}imac","-mabi={abi}","-mcmodel=medany",
       "-msmall-data-limit=0","-mno-relax","-ffreestanding","-fno-builtin","-nostdlib",
       "-Ttests/host/allocator_properties.ld"]
    else if target == "host" then ["cc"] else ["cc","-arch",target];
  lib = if riscv then ["-lgcc"] else [];
  _ = K.command (compiler + flags + lib + ["-o",bin]);
  execute target seed steps expected (if riscv then
    ["qemu-system-riscv{width}","-machine","virt","-nographic","-bios","none","-kernel",bin]
    else [bin]).

>! (targets,seed,steps) = case args Unit of
      [] -> (["rv32","rv64"],1984,2048)
    | ["--host"] -> ([],1984,2048)
    | ["--host","--seed",s,"--steps",n] -> ([],parseInt s,parseInt n)
    | ["--mac"] -> (["arm64","x86_64","rv32","rv64"],1984,2048)
    | ["--seed",s,"--steps",n] -> (["rv32","rv64"],parseInt s,parseInt n)
    | _ -> error "usage: sol tools/allocator-properties.sol [--host | --mac | [--host] --seed N --steps N]";
  _ = K.check "invalid trace size or seed" (seed > 0 and seed <= 2147483646 and steps > 0 and steps <= 100000);
  runtime = "{B.setting "FPRISC_ROOT" "../fprisc"}/runtime";
  flags = ["-std=c11","-O2","-DFPR_BUDDY_MIN=64","-DFPR_PROCESS_HANDLES","-DTEST_SEED={seed}",
    "-DTEST_STEPS={steps}","-I{runtime}","tests/host/allocator_properties.c","{runtime}/buddy.c"];
  work = tempDir "qos-allocator";
  _ = print "Allocator seed {seed}, {steps} steps";
  golden = if seed == 1984 and steps == 2048 then "PASS 101c46ab" else "";
  reference = checkTarget work flags seed steps golden "host";
  _ = List.map (checkTarget work flags seed steps reference) targets;
  print "Allocator properties passed".
