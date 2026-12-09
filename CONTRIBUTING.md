# Contributing

Start with [BUILD.md](BUILD.md) to run an isolated preview and a relevant fixture.
Then read [ARCHITECTURE.md](ARCHITECTURE.md) for component ownership. You do not
need a game installation to work on most UI, parsing and persistence changes.
[AGENTS.md](AGENTS.md) is the shared coding reference for human contributors and
AI agents, with existing examples and the rules for extending each component.

## Find the owner of a change

| Change | Start here |
| --- | --- |
| Main-window layout or an interaction | `Assets/ui/main.js`, the relevant `UI/MainForm.*` file, browser and screen-state checks |
| Tool-window state | Its `UI/*Form.cs` and existing `Game/` service/parser |
| Checkpoint list filtering, sorting or selection mapping | `UI/PracticeSaveListProjection.cs` and headless list checks; categories/manual order stay in `Game/PracticeSaveLibrary.cs` |
| Screen header or custom browser action | The owning form's `WorkspaceDescription`, `WorkspaceSnapshot` and `DispatchWorkspace`; keep concrete screen choices out of `WorkspacePresenter` |
| Text collapse, plot layout or pointer behavior | Screen-description policy and `UiPlot` contracts; keep form/chart choices out of `ScreenStateAdapter` |
| Main preference or Viewer export | `Configuration/LabPlusSettings.cs`, UI save policy and Launcher fixtures |
| HUD preference | `Hud/Models`, the HUD store/console controls, consuming feature and HUD fixtures |
| Shared HUD command | `Hud/Models/NativeHudCommands.cs`, mailbox/code consumers and independent command-order compatibility checks |
| Launch behavior | `Game/GameLauncher.cs`, `Hud/Runtime/CombinedLaunchConfiguration.cs`, launch fixtures |
| Game compatibility | The owning executable/layout/profile adapter and feature-specific fixtures |
| Native scene or rendering | `Native/CollisionViewer/src` and the corresponding native fixtures |
| Camera visibility, selection or volume lifetime | `camera_model.h`, `view_geometry.h`, `volume_inspector.h`, `volume_history.h` and their standalone fixtures |
| Lighting correction | `Native/Lighting` and lighting/launch checks |
| Update installation | `Updates` and `Tests/Updates` |

Trace an existing action from input to service to output before adding another
route. Reuse an existing parser, store or lifecycle owner when it already owns
the operation. Add a new component when it can own a coherent responsibility.

## Make the change readable

Use names that describe behavior, explicit inputs and small interfaces that hide
mutable state. Keep rendering, external-data validation and session orchestration
in their owners. Background work publishes results; UI state changes on the UI
thread. New cross-component dependencies must follow the architecture graph.

Keep each PR focused on a behavior or a component boundary. Separate a mechanical
move from a behavior change when that makes review easier. Preserve surrounding
line endings; avoid whole-file formatting or generated-data changes unrelated to
the task. Do not use a line-count target as a reason to split a file.

An invalid or unavailable external state needs an explicit result. Do not replace
identity, ABI, path or protocol validation with a broad exception handler. Resource
owners must stop workers, release subscriptions and tolerate late callbacks.

## Check behavior

Choose checks using [BUILD.md](BUILD.md). A test should protect a behavior,
boundary or failure case, not repeat the implementation. Use synthetic inputs,
temporary data and an injected clock/process callback where appropriate. Avoid
sleep-based correctness assertions and changes to real save data in fixtures.

When changing a native suite, keep both native build scripts and the fixture
coverage runner consistent. When changing a dependency boundary, run the
architecture suite. For browser events or layout, run the real WebView previews
as well as headless state checks. Review generated screenshots.

Report which checks ran and what they do not prove. State whether compatibility
evidence uses fixtures, executable-image inspection or an actual game session.
Performance reports need a reproducible workload and a comparison on the same
machine; a synthetic CPU measurement is not a game FPS result.

## Open a pull request

Describe the concrete problem, resulting behavior, affected owner and validation.
For a refactor, explain the new boundary and what protects existing behavior.
Include any remaining limitations that matter to the reviewer.

Review dependency cycles, mixed responsibilities, access to another component's
mutable fields and interfaces that expose implementation details. These principles
also appear in [deslop-please](https://github.com/deterministic-machines/deslop-please).
The [reviewed revision](https://github.com/deterministic-machines/deslop-please/blob/45f3e0c867b1e06c941d918a4af13212326810ba/README.md)
has no built-in C# or C++ frontend. Use architectural review and this repository's
checks for those components.

[The refactoring plan](docs/refactoring-plan.md) lists the prepared branches and
each PR's base. While that stack remains unmerged, follow-on work on the complete
application starts from `codex/refactored-experimental` and targets that branch
for review. It contains the full stack plus the development guidance.
[PR #9](https://github.com/IlyaTsyganov/LAB-Plus/pull/9), whose branch
is `codex/architecture-boundaries`, targets `codex/patch-acceptance`.
Keep proposals as drafts until review and acceptance are complete. A passing
build is not permission to merge the stack into `main` or publish a release;
those are separate maintainer decisions.

Never include personal game executables, user saves, credentials, local caches or
build artifacts in a PR. Keep third-party licenses and notices with their sources.
