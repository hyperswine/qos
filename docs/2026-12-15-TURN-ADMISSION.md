# Conditional turn admission

15 December 2026. Run from the QOS checkout with the rebuilt FP-RISC
compiler, RISC-V bare-metal GCC and binutils, QEMU and a built qos/qosp.

```sh
FPR_HOME="$(cd ../fprisc && pwd)" ../fprisc/fpr sol tests/turn-admission/run.sol
```

The [runner](../tests/turn-admission/run.sol) builds temporary images and
uses fresh compiler reports. Its reviewed target is the 54 MHz RV32IMAC
manifest in tests/wcet/manifests. Both the manifest and the closed image
are pinned by BLAKE3. A different compiler, runtime or linker may require
requalification. Inspect the new payload and service assumptions before
changing the expected identity.

## Closed two-slot domain

The [counter](../tests/turn-admission/counter.fpr) takes a byte of state
and a byte of input and returns their saturated sum. Its standalone
application bound was 259 cycles. The [slot service](../tests/turn-admission/slots.c)
holds phase, state, input and reply in four bytes per counter. Submitting
while a request or reply is pending refuses the new request. Inputs over
255 and a third slot are refused. State persists across requests.

The linked function dispatch includes slot inspection, update, output
publication and return. The round calls the service twice, with first
slot zero followed by slot one. Both actors may be pending. No allocation,
locks, context switching, external waits or interrupts occur in this
window. The eight bytes cover the slots only. Code, static board runtime
and stack are separate.

| Entry | Modeled upper bound | At nominal 54 MHz |
|---|---:|---:|
| dispatch | 1,003 cycles | 18.57 µs |
| roundBoth | 1,905 cycles | 35.28 µs |

The gate checks a 2,700-cycle round budget and rejects one cycle below
the computed bound. QEMU checks both slots occupied, unread reply
backpressure, oversized input, persistence, saturation and empty dispatch.
An alternate C service with an unbounded wait must produce WCET status 4
and be refused. QEMU validates values and state transitions only.

This model requires one bus master, interrupts off, valid stacks,
unchanged code at the linked addresses and the manifest's execution
and memory timing. It excludes the caller's call, submission, the
qualification harness and external reply collection. No physical board
timing or general QOS deadline follows from the experiment.

## Portable and external services

The [Portable fixture](../tests/turn-admission/portable.fpr) ran through
the ABI v25 host on one hart. Its replies were 10, -1, 33 and 255.
The rejected 256 preserved the previous state.

[tools/turn-admission.sol](../tools/turn-admission.sol) also defines a
conditional composition interface for a separately qualified serial
round-robin service. The provider must bind application preconditions,
runtime and fuel policy, maximum population, storage, queue operations,
copy cost, scheduling, release and interference to the supplied evidence.
The interface assumes trusted reports and envelopes. Its arithmetic tests
use synthetic service costs. The stock Portable scheduler has no such
qualified service envelope here. Admission refuses missing evidence,
stale identity, unproved application paths, excess capacity and budget
overruns. No loader or production scheduler policy changed.
