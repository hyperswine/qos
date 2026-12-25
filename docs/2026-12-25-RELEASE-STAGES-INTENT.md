# QOS release stages

Intent for QOS, 25 December 2026. Proposed for future SDK, desktop and
Native releases. The [Portable SDK 0.4.0 record](2026-11-02-PORTABLE-SDK-0.4.0-RELEASE.md)
illustrates why a successful rebuild and a decision to publish need separate
records. Existing releases retain their original status.

## What the label promises

A stage tells someone choosing a build what was tested and what the maintainer
has committed to deliver. A build advances when the maintainer records a new
decision backed by evidence. Time spent in a stage, percentages complete and
tester hours alone never promote it.

| Stage | What the maintainer can say | What to record |
| --- | --- | --- |
| **Dev** | Anyone can build a commit from `main`. For a green snapshot we can vouch only for the checks that ran on that revision. | Pin the commit and link its CI results. Identify failures, skips and untested targets. |
| **Alpha** | I picked this green snapshot for people who want a named build to try without tracking `main`. | Tag the exact commit as alpha. Green CI and deliberate selection suffice. |
| **Beta** | I tested this build substantially beyond routine CI and can show the results. | Tag the commit as beta. Publish the extra workloads, environments, scale or duration, results and known failures. |
| **Pre-release** | I am committing to ship a specific release and working through its remaining risks. | Name the target release, freeze its intended scope, record stronger evidence than beta, and list blockers and exit criteria. This is the final preparation stage. There is no separate release candidate. |
| **Release** | The named artifacts meet the published release requirements for the stated targets. | Complete the release document and link the artifacts, checksums, installation results, compatibility notes and known limitations. Verify the documentation, website and package listings agree. |

Development numbers identify an iteration. In particular, `0.15-dev` and
`0.16-dev` can be mutually incompatible. Neither implies a SemVer upgrade
path. A tag makes a build identifiable. Compatibility comes from the
published contract for that version.

## Applying this to QOS

Name the artifact and target alongside the stage. A Portable SDK beta on
macOS says nothing about a Native image on Spectre-MPU. Record the QOS
commit, FP-RISC pin, SDK and runtime ABI, app revisions and disk format as
applicable. State which combinations work, which require a rebuild and
which require data migration. QOS and its compiler can be at different stages.

- **Beta.** Exercise real apps beyond the usual build checks. For a desktop
  build, record how many sessions opened, edited and saved documents, how
  often the host restarted and what survived. For Native, record the board
  profile, boot medium, memory use and observed failures. Separate emulator
  results, board logs and observations on the physical display.
- **Pre-release.** Name the supported host and board matrix and the previous
  versions users can upgrade from. Repeat the beta workloads with packaged
  builds. Rehearse upgrades on disposable copies of existing profiles, test
  recovery after interrupted saves and record every remaining release blocker.
  If hardware support is claimed, include a boot and app launch on that board.
- **Release.** Complete the release document for each advertised artifact.
  Follow the public instructions on a clean host, including the package
  manager where offered. Build and run a sample app with the installed SDK.
  For a board image, follow the published media and boot instructions.
  Enumerate and test failures such as a missing compiler, incompatible app
  ABI or unsupported disk format. Verify the user gets an actionable error
  and a refused upgrade leaves existing data intact.

Link the evidence to the exact artifacts. If a compiler pin changes, identify
which apps and images must be rebuilt and repeat affected checks. Apply the
[app and data path intent](2026-12-06-APP-PATHS-AND-RELEASE-USE-INTENT.md)
when testing reinstalls and recovery.

## Open decisions

Which targets advance together and which may ship independently? Which
upgrade paths and physical boards are mandatory for each release line?
Where should users find the supported combinations and recovery instructions?
