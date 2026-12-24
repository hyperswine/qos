# Composable QOS system profiles

Intent document for qos at `84a2e33`, 25 December 2026. The changes below are proposed.

## Intent

Make a profile explain which services it includes, why each one is needed and what it costs. Keep Sol as the driver. In [the Spectre-MPU builder](../tools/build-spectre-mpu.sol), a mode currently implies a chain of decisions about retained rendering, handoff, paging, SD storage and windows. Entry points and compiler options then interpret those decisions separately.

## First slice

Give each supported mode a named root. Describe each feature with its requirements and contributions to the existing build, including source files, flags, memory reservations and service bindings. Keep board clock, ABI, selected SD slot and image digest explicit inputs. Resolve a deterministic plan before invoking a compiler.

For example, a retained desktop needs the handoff path, which needs paging and an installed desktop. A measurement build can reuse that profile with a test entry point and instrumentation. A request to explain paging should show the dependency chain. Conflicting entries, cycles, missing image pins and overlapping memory regions should fail with their origins.

## Runtime boundary

Use the existing actors, URL-addressed files and application packages for runtime capabilities. A display actor could expose a proposed `/services/display/0/enabled` endpoint with separate observation and control grants. The board backend owns register access. Remote and local clients should see the same applied state and explicit unsupported or timeout errors. A profile declares availability without granting every app control.

## Acceptance

Capture current entry points, flags, sources and memory layouts for every existing mode. Compare resolved plans before switching drivers. Exercise invalid combinations and test the retained desktop with matching 54 and 72 MHz hardware and software where supported. Record build equivalence, boot evidence and physical display behavior separately.

## Open decisions

Which dependencies are automatically included and which require explicit selection? Where should per-board budgets live? Keep the current mode names until their callers have a migration path.
