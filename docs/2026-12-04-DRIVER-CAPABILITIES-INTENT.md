# Capabilities, effects and linear handles for QOS drivers (intent)

Kind: intent. Written 4 December 2026 against qos `2965cbd` and fprisc
`main` of the same day. Nothing here changes code. It says what QOS means to
do with FP-RISC's effects and coeffects once the language work lands, and
where, so the language proposals can be checked against a real consumer.

## 1. Scope: drivers, not apps

Most QOS apps are MVU apps. They already describe what they want done as
data (`sdk/qos/desktop.fpr`: `Cmd = Fetch Int Job | Log String`), and the
runtime performs it under the manifest's permissions. That model works, and
this page leaves it alone.

Drivers are different. They touch registers, interrupt lines and DMA memory
directly, and today they hold that authority by convention. That is where
typed capabilities, linear handles and effects pay off, so that is where this
intent applies.

## 2. What drivers do today

From the current tree:

- **Addresses are numbers.** `hal/virt/virtio.fpr` probes
  `Addr.ofI64 (I64.trunc 268439552)` (0x10001000) and recognises a device by
  the magic `1953655158` (`'virt'`). `reg base off = Reg.at (Addr.add base off)`
  accepts any address. Nothing ties a driver to the window it was meant to use.
- **Interrupt lines are numbers.** `programs/mods/uart.fpr` has
  `uartIrq = 10` written in; `Sys.irqBind irq me` and `Sys.irqAck` take an
  `Int`.
- **Exclusive ownership is a runtime check.** The UART actor's `UOpen`
  "claim[s] the device (one owner at a time)", and it "answers UErr honestly
  if spoken to out of order (a raw-message caller is not type-checked)".
- **DMA lifetimes are comments.** `virtio.fpr`: "the caller owns queue memory
  and device-specific DMA/completion lifetimes"; "Reset is separate: recovery
  must confirm reset before reusing DMA memory."
- **Fault policy is mixed into the mechanism.** Service values are untyped
  `IoV`, and failures frequently end in `IErr e -> error e`.
- **Testing is done by hand.** "probeAt also supports a memory-backed
  register bank in the differential test": a fixture, built ad hoc.
- **The pieces for a typed version already exist.** `bsp/<board>/board.json`
  names each device with its driver, base and IRQ
  (`{"name": "con0", "driver": "uart16550", "base": "0x10000000", "irq": 10}`),
  and the device and interrupt are already injected when the board is
  enumerated ("spawned by whoever enumerates the board", `actorOn nm irq me`).
  The handoff exists; it is untyped.

## 3. What QOS intends to do

Driver modules would declare `profile builtin, effects, capabilities.` (or
`extbase` for drivers that run above the builtin tier), and import a QOS
driver SDK module that provides the types and effects below.

### 3.1 Register windows are capabilities

A `Cap.Mmio` token names one register window from the board manifest:
base and length. `Reg.at` takes the window and an offset, and the offset is
checked against the window, statically when it is a literal and the layout
is known, otherwise at run time. Driver code never builds an `Addr` from an
integer; doing that needs `unsafe`, so it shows up in review. `probeAt` scans
inside the window it was given rather than a hard-coded range.

### 3.2 Interrupt lines and devices are claimed into linear handles

Following the token/handle split in fprisc's
[capabilities amendment](https://github.com/hyperswine/fprisc/pull/144):

- the **capability** is the right to claim, e.g. `Uart0Irq = Coeffect Cap.Irq.`;
- the **claim** returns a linear handle with exactly one owner:
  `Irq.claim (get Uart0Irq) me : Result IrqHandle String`, released on close.

The UART's runtime "one owner at a time" check becomes a type error, and
`Sys.irqBind`/`Sys.irqAck` take the handle, not a number.

### 3.3 DMA buffers carry their owner in the type

A DMA buffer is a linear handle that is either CPU-owned or device-owned:

```
submit   : Queue -> DmaBuf Cpu -> Result (DmaBuf Device) DevErr
complete : Queue -> Result (DmaBuf Cpu) DevErr
reset    : Device -> List (DmaBuf Device) -> Result (List (DmaBuf Cpu)) DevErr
```

Only `complete`, or a confirmed `reset`, hands a buffer back to the CPU. The
`virtio.fpr` comment about confirming reset before reusing DMA memory
becomes something the compiler checks. `std/uart`'s linear phase-typed
handle already uses this pattern for protocols.

### 3.4 Device faults are effects; the policy is the system's

Timeouts, unexpected status and hung queues are performed as an effect:

```
DeviceFault = Effect { resolve : Fault -> Recovery }.
Recovery = Type (Retry | Reset | Disable | Escalate).
```

The driver implements the mechanism. System.qa, or a supervisor, installs
the handler and decides the policy. Retry policies are bounded, so they fit
the scheduler's WCET model.

### 3.5 Register access is an effect, for testing and tracing

```
Mmio = Effect { read : Int -> I32, write : Int -> I32 -> Unit }.
```

with three handlers:

- **real:** fenced volatile access (what `virtio.fpr`'s `read`/`write` do now);
- **fixture:** an in-memory register model, generalising the existing
  memory-backed register bank, so probe, negotiate and queue logic run in CI
  without a board;
- **trace:** every register access logged, for bringing up a new board.

### 3.6 Drivers name hardware; boards supply it

A driver's manifest names what it needs (`uart0` window, `uart0` IRQ) rather
than addresses. `bsp/<board>/board.json` already maps names to bases and
IRQs; it gains window lengths. `fpr --requirements` lists a driver's hardware
needs, and System.qa grants them as capability tokens when it spawns the
driver, replacing today's `nm`/`irq` arguments. The same driver then runs on
any board whose manifest provides those names.

## 4. Non-goals

- **MVU apps** keep their current model (§1).
- **The process ABI** does not change. Grants still cross the boundary as the
  serialized string; an SDK decodes them once.
- **C drivers.** `hal/drivers/*.c`, `hal/virt/blk.c`, `net.c` and the other C
  backings are out of scope. Capabilities cover FP-RISC code; moving a driver
  into FP-RISC is what brings it under this scheme, in line with the
  C-reduction direction already in the [HAL page](2026-09-19-HAL.md).
- **Runtime checks stay.** Without an MMU, the type system is the isolation
  inside safe code, and `unsafe` code can still forge a token. The
  namespace's runtime grant check remains the second line of defence.

## 5. What this depends on in fprisc

| Needed | fprisc work | State on 4 December |
|---|---|---|
| Effects in Builtin | [profile gating](https://github.com/hyperswine/fprisc/blob/main/docs/2026-12-03-EFFECTS-PROFILE-GATING-PROPOSAL.md) (`profile builtin, effects.` is valid) | decided, not implemented |
| Capability coeffects, token/handle split, no-escape | [capabilities amendment](https://github.com/hyperswine/fprisc/pull/144) | proposed |
| `Name = Effect` / `Name = Coeffect` declarations | [declaration syntax amendment](https://github.com/hyperswine/fprisc/pull/145) | proposed |
| Typed service and driver actors | [typed actors proposal](https://github.com/hyperswine/fprisc/blob/main/docs/2026-12-02-TYPED-ACTORS-PROPOSAL.md) | proposed |
| **Zero-cost handlers in Builtin** | not yet proposed | — |

The last row is the hard one. Effects currently lower to a record of handler
functions, so each `perform` is an indirect call. That is fine for fault
policy, but too slow for a register access in a hot loop. Builtin drivers
need the handler specialised and inlined when it is known at build time (the
real driver build). Until that exists, §3.5 applies to tests and tracing
builds only, and real builds keep direct register access behind the
window capability of §3.1.

## 6. First target: virtio-blk

`hal/virt/virtio.fpr` is already FP-RISC, already has a memory-backed
register bank for its differential test, and has real DMA lifetimes. The
first step is a virtio-blk driver actor on top of it:

1. `Mmio` window capability for the virtio slot range from `bsp/virt/board.json`
   (with its length added); no literal addresses in the driver.
2. A claimed IRQ handle instead of a bound number.
3. Phase-typed queue buffers (§3.3) for descriptor memory.
4. `DeviceFault` performed for timeouts and bad status, with System.qa's policy.
5. Probe and negotiate tested against the fixture handler in CI.

Done when the actor boots on QEMU virt with blk online, the fixture tests run
without QEMU, and no `Addr.ofI64` or raw IRQ number remains in the driver.
The UART actor is the natural second target (IRQ claim and exclusive
ownership), followed by `plic.fpr`.

## 7. Open questions

1. **Window lengths.** Add them to `board.json`, or derive them from the
   driver class? virtio's slots are 4096 bytes each; the UART's window is
   smaller.
2. **Who holds the root.** System.qa enumerates the board and spawns drivers.
   Does it hold `Cap.Root` for hardware itself, or does the loader hand it a
   narrower hardware root?
3. **Bounds checks at run time.** For offsets the compiler cannot prove, is a
   per-access bounds check acceptable in Builtin, or should such accesses
   require `unsafe`?
4. **Shared windows.** `net` and `blk` share the virtio scan base today.
   Should probing produce one window capability per discovered slot, so each
   driver only gets its own device?
