# QOS app paths and v1.0 use

Status: intent. Make project, SDK, app and data ownership visible. Do not replace the existing release manager or move live disks by default.

## Resolve the target, then the SDK

The developer’s Mac selected SDK 0.6.5 inside Terra II and 0.6.3 one directory up via the installed launcher. This was a read-only version check, not a build comparison. For `qos build PROJECT` and `qos run PROJECT`, the explicit project must determine the manifest search origin before launching the SDK. Preserve `+VERSION`, the explicit version environment override, project pin, then default. A disk/profile operand is not a project: use its recorded compatibility identity when supported, or require an explicit matching SDK with a useful error; do not infer identity from the host’s current directory. SDK binaries, compiler, std/runtime, modules and host remain a qualified set; never substitute the active global `fpr`.

Extend the launcher diagnostic to explain the origin, selected SDK, actual compiler, and, for a run, the resolved disk and data root, without writing or opening a new disk. Keep legacy installs readable; a shared managed release root is optional and secondary to deterministic selection.

## App binaries are not app data

- Main desktop apps remain ordinary `/apps/<id>.qa` files on the chosen profile disk. Put backed-up user data under stable app identity within that profile, independent of archive name/version.
- A standalone app selects an explicit instance. [The CLI currently defaults its disk](../tools/qos/qos.fpr) to project-relative `data/<id>.disk`, while [the Portable store](../qos/portable/store.c) derives a relative `qos-store/<id>.kv` in the host. Give the host an absolute instance/data root. Keep project-local dev runs convenient but do not silently share saves between development, installed instances or two independent profiles.
- Never pick between two existing stores by guessing. Show the legacy and new locations and require explicit migration when ambiguous. Preview before moves, hold the relevant lock, and provide backup/rollback for migration. An app uninstall removes code by default, not saves. Reverting a binary is not data rollback: incompatible data schema changes must fail clearly or use a tested migration/backup.
- Treat compilers, SDKs and downloaded archives as managed immutable artifacts; caches are disposable. Disks, KV stores and recovery journals are not caches.

## User-facing qualification

Only install artifacts from the staged release and follow public docs. Build and install a desktop app, run a few ordinary Terra II sessions or comparable workload, update an app, quit, and reopen. Induce a known app crash alongside a healthy app. The healthy one stays usable, the supervisor names the fault, and restart exposes the expected committed state. Rebuild the same pinned project from two working directories and compare selected SDK and output. Run the same installed instance from both directories and confirm its saves; verify a separate dev instance cannot see them by default and uninstall/reinstall retains data.

For Native, pick one declared supported board and task. Record the timing assumptions, workload and artifact, run competing work and a restart/fault, and report observed maxima separately from any justified bound. A QEMU desktop boot does not establish physical timing. Run an observed install-to-recovery session with a fresh user; failure to explain what happened is a release gap, not merely a documentation nicety.
