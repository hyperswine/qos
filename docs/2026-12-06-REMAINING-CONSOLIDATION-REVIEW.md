# QOS consolidation review: remaining work

Status: targeted follow-up to the [cleanup backlog](2026-12-06-QOS-CLEANUP-BACKLOG.md). Do not reopen landed changes or patch code from this review alone.

| Remaining candidate | Recommended acceptance |
|---|---|
| **Ordered JSON** | [The vendored parser](../tools/lib/json.sol) overlaps FP-RISC’s [ordered JSON](https://github.com/hyperswine/fprisc/blob/main/std/jsondoc.fpr), present at the 0.18.0 pin. First compare duplicate-key order and lookup, UTF-8 and surrogates, negative zero and large/fractional numbers, limit errors, and exact bytes of hashed manifests. Use the shared implementation behind a small compatibility adapter where the contracts match. A release stager or board script should not accidentally gain a dependency on a different compiler or import path. Keep the map-backed JSON API separate. |
| **Input keys** | The sampled copies of `std/keys` and `appwire` matched all 52 literal key/modifier values. If still duplicated at implementation time, make FP-RISC canonical, with QOS names re-exported for compatibility. Check shifted/modified keys, the pinned FP-RISC dependency, a desktop input fixture and constant-folded comparisons. |
| **Game runners** | [#58](https://github.com/hyperswine/qos/pull/58) already shares tick-period selection and silent sound. Do not re-extract it. A common pure command classifier is worth it only if output/order parity tests reveal drift; keep QOS async storage callbacks and standalone synchronous storage as distinct adapters. |
| **Blanket unsafe** | Reconfirm the scratch wins (for example `tools/board.sol`) at QOS’s selected pin and check dependent entry points. Keep proof-oriented list measures and library reuse separate from trust-list policy; [#66](https://github.com/hyperswine/qos/pull/66) is the existing proposal for the latter. Hardware access and unchecked FFI remain explicit boundaries. |

Do not consolidate the actor runtimes: QOS already compiles the pinned FP-RISC runtime. Shared mechanisms, target HALs, and application service policy belong at different layers; immutable module snapshots are versioning inputs, not duplicate source authorities.

## Landed: ELF/QAR2

[QOS #49](https://github.com/hyperswine/qos/pull/49) already extracted the ELF and QAR2 implementation into `elfqar` 0.1.0, pinned by digest in the [package lock](../fpr-pkg.lock). Both the [Sol packer](../tools/qa-pack.sol) and the [SDK writer](../tools/qos/qa.fpr) call `Qar.write`. Sol still supplies Native ABI fields and publishes the output; the SDK retains QOS archive reading and policy. Keep both entry points; do not schedule a second extraction.

The older two-writer review found that an indented top-level `architecture` key could be missed by the SDK writer. Both entry points now use the [same predicate](https://github.com/hyperswine/elfqar/blob/v0.1.0/qar.fpr#L19-L35), which trims the key, preserves one matching declaration, rejects conflicts or duplicates, and inserts the value only if absent. The #49 author reports byte-identical RV32/RV64 fixture archives across old and new writers and between the two new entry points. This follow-up verified source, not a new build. Keep the parity fixtures as regressions, including absent, indented matching, indented conflicting and duplicate architecture declarations, reader acceptance and separate Native ABI metadata coverage.
