B = use "sol/lib/build".
K = use "../../../tools/sdk/sdk".
S = use "../../spectre/actors/spectre-build".
# Compile a separate Builtin image. The LP has its own stack, heap and ISA.
build fpr p4 work test = (
  lp = "{p4}/lp";
  bridge = if test then "{p4}/../../tests/p4-lp.c" else "{lp}/bridge.c";
  opts = if test then ["-Wl,--defsym=LP_SIM=1"] else [];
  dir = "{work}/lp";
  _ = K.mkdirs dir;
  _ = B.inDirectory dir [] ["{fpr}/fpr","compile","--system=bare-metal","--profile=builtin","--target=rv32","{lp}/manager.fpr","app.s"];
  _ = B.inDirectory work [] (List.concat [[S.cc],opts,["-march=rv32imc_zicsr","-mabi=ilp32","-Os","-ffreestanding","-ffunction-sections","-fdata-sections",
    "-ffixed-x27","-msmall-data-limit=0","-mno-relax","-DFPR_BUILTIN","-DFPR_NHARTS=1","-I{fpr}/runtime","-I{fpr}/machine/builtin",
    "-nostdlib","-Wl,--gc-sections","-T{lp}/lp.ld","{lp}/start.S",bridge,"lp/app.s"],S.units work "lp",
    ["{fpr}/runtime/runtime.c","{fpr}/runtime/i32.c","{fpr}/machine/builtin/heap.c","{fpr}/machine/virt/memshim.c","-lgcc","-o","lp/manager.elf"]]);
  B.inDirectory work [] [S.objcopy,"-O","binary","lp/manager.elf","manager.bin"]).
