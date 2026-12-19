# Application UI and the QOS SDK

Design intent · 19 December 2026

A QOS execution target tells a developer where code can run. A graphical application also needs a compatible presentation service. Desktop can bundle the [GUI Shell](../external/qos-guishell) and choose it by default while server and embedded images can make different choices.

## Two ways to build a view

Keep the model, updates, commands and subscriptions in the application. Choose the view according to the interaction it needs. These names and signatures illustrate the proposed boundary.

| Application | View | SDK responsibility |
| --- | --- | --- |
| Portable | `std/ui` elements from an ExtBase MVU application | Select a compatible driver and connect events |
| Shell-specific | `GUIShell.Element` | Supply the versioned shell API and check service compatibility |
| Headless | No graphical view | Run updates and commands without starting a shell |

For example, a portable settings panel might return `UI.Box [UI.Button "Save" SaveRequested]`. On Desktop, `GUIShell.UIDriver` translates the tree into shell elements. Activating the button should deliver one `SaveRequested` message. The application decides what to save and handles the result.

A native editor could embed that same panel inside shell-specific navigation using the driver's translation function. Keep focus, event routing and teardown under one owner so embedding a panel cannot register handlers twice.

## Make target selection visible

Publish the shell package and supported driver versions in the SDK catalogue. A project using native elements could declare the following dependency.

```toml
[deps]
guishell = ["1.1"]
```

A portable project should be able to use the image's default driver without importing shell modules. Allow an explicit driver override. Show the selected SDK, matched compiler, shell API and driver in the build description shared with the editor.

Keep `qos build` responsible for QOS packaging and its matched toolchain. If FP-RISC's proposed `fprpkg` supplies a resolved project description, consume those choices once. Avoid a second round of dependency selection inside the SDK. Document how existing hosted applications and desktop plugins map to this model before changing their entry points.

## What to check

- **Build versus launch.** An installed SDK proves the API is available for compilation. Check the destination image when known and verify the running service at launch. Name the missing provider or incompatible version and offer a supported alternative if one exists.
- **Interaction across drivers.** Exercise keyboard activation, focus after an update, accessibility labels and cancellation. Report unsupported required controls instead of silently dropping them.
- **Lifecycle and permissions.** Close and reopen the panel during a pending save. Check for duplicate subscriptions and late events. Selecting a driver must leave file access subject to normal QOS permissions.
- **Image independence.** Run the same portable panel on Desktop and another conforming driver. On a headless image, verify the service still runs and a graphical launch explains what is missing.
