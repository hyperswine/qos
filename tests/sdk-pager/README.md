# Cooperative actor paging

The SDK module [qos/pager](../../sdk/qos/pager.fpr) keeps a live address
and mailbox while releasing the actor's serializable working state at
turn boundaries. Use a dedicated, single-writer record per actor and
grant only the application's own Files prefix. The threshold is local
to the actor. It compares allocations since the last boundary, including
temporaries, and the size of the serialized state against a byte limit.
It needs enough headroom for serialization, Files and the boundary itself.

The [test actor](main.fpr) demonstrates both APIs.

* P.serve takes a location, initial bytes and a capture-free handler.
  A request wakes a cold actor before dispatch. The handler receives the
  request, the load result and a warning if the previous append failed.
  Return Replace for new bytes, Keep for an unchanged value or Finish to
  exit. A read-only turn on a cold page keeps the existing reference.
* P.park and P.take support actors with their own message loop. After
  P.park use only the returned location and state, as with AC.boundary.
  Failed writes keep bytes resident. On read failure the actor can reply
  with an error and keep the reference for retry. The length and checksum
  detect accidental changes. Use the Files grant for access control.

The app must choose a stable format for its state. Process addresses,
live handles, in-flight replies, mailboxes and execution stacks stay out
of the file. This does not add global memory-pressure detection, suspend
arbitrary programs or restart an actor after power loss. Frequent updates
can exhaust an append-only volume. Use this for cold state and keep hot
animation data resident.

## Test

Stage the SDK with the new module and QOS_PROCESS_HANDLES=1. In this
folder, with WORK a fresh absolute scratch directory, run

```sh
"$SDK/bin/qos" build
"$SDK/bin/qos" run --disk "$WORK/portable.disk"
"$SDK/bin/qos" build --target riscv32-qos --board tangnano20k
```

For the native test, set APP to the resulting RV32 pager.qa, change to
the QOS root and run

```sh
export QOS_PROCESS_HANDLES=1
SYSTEM="$PWD/tests/nativepager.fpr" BUILD="$WORK/kernel" HARTS=1 \
  QOS_BOARD=virt32 XLEN=32 FPR_HOME="$PWD" FPR_PATH="$FPRISC_ROOT" \
  NATIVE_CFLAGS_EXTRA=-DFPR_PROCESS_HANDLES \
  "$FPRISC_ROOT/fpr" sol tools/build-native.sol "$WORK/pager.elf" rv32
"$FPRISC_ROOT/fpr" sol tools/mkdisk.sol "$WORK/pager.img" 8 "$APP"
qemu-system-riscv32 -machine virt -smp 1 -m 256M -nographic -bios none \
  -kernel "$WORK/pager.elf" -drive "file=$WORK/pager.img,if=none,format=raw,id=hd0" \
  -device virtio-blk-device,drive=hd0
```

On 22 December 2026 the development SDK was tested with the new module
copied alongside the fixture and imported locally. Both Portable and
RV32 QEMU passed the repeated-message, warm, denied-write, restore and
changed-record checks. With an 8,192-byte payload and a 16,384-byte
threshold the actor allocation gauge fell from 41,280 to 144 bytes on
Portable and from 41,296 to 144 on RV32. These readings include allocation
temporaries. They do not measure physical RAM freed. The Tang Nano game
uses a RAM volume and has no persistent pager in this experiment.
