# Building and checking LAB Plus

Run the commands below in PowerShell from the repository root. Start with the
smallest check that covers your change; run the full checks before review.

## Requirements

- Windows x64 and the .NET 10 SDK (x64). The Desktop Runtime alone cannot build.
- Microsoft Edge WebView2 Runtime for the application and browser previews.
- For native builds: Visual Studio or Build Tools with **Desktop development
  with C++** and a Windows SDK. The MSVC script locates the installed tools.
- NuGet access for the first managed restore. The WebView2 package is declared
  in [labplus.csproj](labplus.csproj).

Vulkan headers are checked in under `third_party/Vulkan-Headers`; a separate
Vulkan SDK is not needed to compile. Real Vulkan loader/GPU checks require a
working Vulkan runtime and graphics driver. Browser assets are copied directly
from `Assets/ui`; there is no npm build step.

## First run without a game

```powershell
dotnet restore labplus.csproj
dotnet run --project labplus.csproj --configuration Release -- --preview
```

`--preview` creates a fresh `labplus-preview-*` directory in the Windows temporary
folder. It skips startup updates, the normal command server and game attachment;
the launch button does not start the game. This is the quickest way to work on
the interface without a DOOM Eternal installation or native DLL build. Preview
does not validate game behavior. Close its window to return to the shell.

## Choose a check

| Change | Relevant checks |
| --- | --- |
| Updates and package installation | `Tests/Updates/Updates.Tests.csproj` |
| Launch policy, settings formats, archives and managed game protocols | `Tests/Launcher/LauncherTests.csproj` |
| Managed component boundaries and dependency cycles | `Tests/Architecture/Architecture.Tests.csproj` |
| Screen snapshot/action contracts, UI state ownership and deferred settings | `Tests/ScreenState/ScreenState.Tests.csproj` |
| HUD memory layouts, native bytecode and runtime features | `Tests/Hud/Hud.Tests.csproj` |
| Collision Viewer behavior and native helpers | Native fixtures in `Native/CollisionViewer/tests` |
| Window layout, browser events and DPI behavior | InspectorPreview and VisualPreview below |

For example, the screen-state checks run without opening a browser or a game:

```powershell
dotnet run --project Tests/ScreenState/ScreenState.Tests.csproj --configuration Release
```

The managed fixture projects use synthetic or isolated test data. Their success
does not establish real-game compatibility for every supported patch.

## Reproduce the pull request checks

The source of truth for CI is
[.github/workflows/pr-checks.yml](.github/workflows/pr-checks.yml). This sequence
builds both native DLLs, checks native suite coverage, runs the managed fixtures
and validates the runtime package. It does not start DOOM Eternal.

```powershell
$ErrorActionPreference = 'Stop'
$env:LAB_LAYOUT_TEST_PATHS = ''

cmd /d /c .\Native\CollisionViewer\build-viewer.cmd
if ($LASTEXITCODE -ne 0) { throw 'Native build failed.' }
.\Native\Lighting\build.ps1
.\Native\CollisionViewer\tests\run-fixtures.ps1

foreach ($project in @(
    'Tests/Updates/Updates.Tests.csproj'
    'Tests/Launcher/LauncherTests.csproj'
    'Tests/Architecture/Architecture.Tests.csproj'
    'Tests/ScreenState/ScreenState.Tests.csproj'
    'Tests/Hud/Hud.Tests.csproj'
)) {
    dotnet run --project $project --configuration Release
    if ($LASTEXITCODE -ne 0) { throw "Fixtures failed: $project" }
}

dotnet publish labplus.csproj --configuration Release --self-contained false `
    -p:PlatformTarget=x64 -p:PublishSingleFile=false -p:DebugType=None -p:DebugSymbols=false `
    --output build/pr-checks
if ($LASTEXITCODE -ne 0) { throw 'Publish failed.' }
.\package-local.ps1 -Source build/pr-checks
```

Keep `LAB_LAYOUT_TEST_PATHS` empty for the portable fixture run. The native runner
checks every `*_tests.cpp` against the MSVC build list, then runs `*Tests.exe`;
manual probes are compiled but excluded from that automated set. It rejects
missing or unexpected suite binary names. It does not check whether an existing
EXE was rebuilt after a source change. Rebuild before rerunning it after source
or suite changes. New native suites must be added to both `build-viewer.cmd` and
`build-viewer.ps1`.

## Standalone native boundaries

The normal native build and fixture runner include these focused checks:

| Suite | Boundary protected |
| --- | --- |
| `GameTimerMathTests.exe` | Timer defaults, engine ticks, deadlines and charge queues |
| `EnemyBarMathTests.exe` | Enemy observations, guarded phase health and family anchor heights |
| `SyncTargetModelTests.exe` | Level identity, finisher defaults, sampled copies and shared geometry |
| `ReflectionSchemaTests.exe` | Schema values and borrowed lookup identity |
| `SyncTargetReaderTests.exe` | Guarded capture through the real Win32 adapter using shared synthetic fixtures |
| `SyncTargetGuidanceTests.exe` | Priorities/ties, manual/automatic choices, borrowed rules and geometry invalidation |
| `SyncTargetPresentationTests.exe` | Text/locale, 125 ms candidate windows and appended vertex payloads |
| `ViewerSettingsParserTests.exe` | Textual scale, RGB, opacity and bounded animation keys |
| `VolumeOutlineGeometryTests.exe` | Exact dash endpoints, precedence, subdivisions and payloads |
| `ViewGeometryTests.exe` | Camera visibility, picking and candidate ordering |
| `VolumeHistoryTests.exe` | Retained geometry generations and release |
| `AiFreezeTests.exe` | Grouped AI cvar capture, owned/borrowed restoration, partial delivery, foreign binding/value changes and pause/loading lifecycle with synthetic callbacks |
| `EncounterInspectorTests.exe` | Standalone copied request/snapshot model, token/PID/TTL, counter meanings, nullable values and output bounds |
| `EncounterExecutionTests.exe` | Observed dispatch occurrences, one-to-many command origins, context changes and bounded provenance history |
| `EncounterExecutionHooksTests.exe` | Isolated real detours, original-call count, nested/concurrent dispatch, exception cleanup, destructor return and disable |
| `EncounterExecutionEnumsTests.exe` | Relocated retail enum identities, 64-bit masks, corruption and unavailable reads |
| `EncounterHighlightTests.exe` | Independent selection scope/revisions, request lease, bounds-only geometry and owner retirement |

Each includes its production owner first. Value/computation fixtures compile
without Windows or Vulkan; the reader fixture uses Win32 without the Vulkan
translation unit. Existing integration fixtures and recorded goldens remain in
the full runner. Rebuild before rerunning after source changes.

`EncounterTests.exe` additionally exercises the production encounter-inspector
memory reader against synthetic Win32 memory, including typed adopted actors,
death flags versus component HP, stale managed tokens, RTTI, generation reuse,
loading and a shared reference-visit bound. This reader remains an integration
header tested with the existing Vulkan fixture; it is not claimed to be a
standalone pure library.

## Check the actual interface

These previews need WebView2 and an interactive Windows desktop. Build the native
libraries first: VisualPreview also exercises the real Vulkan loader. Both use
isolated preferences and fixtures rather than starting the game.

```powershell
New-Item -ItemType Directory -Path build/screenshots -Force | Out-Null
dotnet run --project Tests/InspectorPreview/InspectorPreview.csproj --configuration Release -- build/screenshots/application.png
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/visual-qa
```

For a focused check of the screen/transport boundary, run VisualPreview with
`--workspace-contract-only` after its output directory. It opens an otherwise
unknown screen, checks its own metadata and sends ordinary and custom browser
actions. The full preview includes that scenario. Headless screen-state checks
also protect the main snapshot, embedded Saves and dynamic dialog metadata.

Use `--browser-lifetime-only` after the output directory for the focused real
WebView ownership scenario. It checks hidden/tab identity, retirement of controls
and tree nodes, canceled callbacks, auxiliary DOM cleanup and collection after
repeated changes, including reparenting a retained child. The full preview also
includes it. Headless ScreenState checks cover complete-owner publication even
when a custom screen does not project controls. `--saves-only` exercises the
embedded checkpoint workflow with isolated data.

`--workspace-prepare-only` runs the deterministic close-during-preparation check.
It gates the final capture in the actual presenter, disposes the screen and then
completes capture successfully. Refresh must remain stopped and readiness canceled;
repeated preparation must do no work. The full preview also includes this case.

Inspect the generated screenshots as well as the exit status. These checks cover
browser events, windows and DPI scaling; they are outside the PR workflow.
Live game, per-patch behavior, GPU rendering and performance acceptance still
need their own measurements and observations.

## Feedback feature checks

Launcher fixtures include executable-profile migration/selection, deterministic
dossier input policy and raw entity source/archive validation. ScreenState checks
cover selection ownership and vector projection. The focused real WebView profile
workflow uses isolated synthetic executables and does not launch a game:

```powershell
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-profiles --installations-only
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-entities --entity-source-only
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-search --source-search-only
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-layout --entity-layout-only
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-taskbar --taskbar-only
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-file-layout --entity-file-layout-only
```

Read-only production probes can inspect an explicitly supplied local executable
and current-map source. They do not execute the game, change archives or print
game asset text:

```powershell
dotnet run --project Tests/Launcher/LauncherTests.csproj --configuration Release -- --installation-profile '<absolute-game-exe>'
dotnet run --project Tests/Launcher/LauncherTests.csproj --configuration Release -- --entity-source-probe '<absolute-game-exe>' 'game/sp/e1m1_intro/e1m1_intro'
```

See [the feedback acceptance record](docs/user-feedback-acceptance.md) for final
results, supported scope and separate Windows 11/in-game acceptance.
`--table-sizing-only` exercises common table column/height dragging, keyboard
adjustments, snapshot retention and disposal in an isolated real WebView window.
The [source adapter record](docs/entity-source.md) explains active archive
selection; the [input and AI record](docs/user-feedback-input-ai.md) documents
the experimental workaround, global command and offline image-audit command.

Encounter Inspector adds Launcher checks for exact authored event extraction,
nullable runtime counters, token/generation/world boundaries, request cleanup
and bounded actor history. ScreenState checks cover manager selection and the
separate window's context lifetime. Its native fixtures and executable-image
audit are described in [the inspector contract](docs/encounter-inspector.md).
The focused real WebView scenario uses isolated source/snapshots:

```powershell
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-encounters --encounter-inspector-only
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/feedback-live-refresh --lab-refresh-only
```

It does not establish real combat behaviour or compatibility outside the audited
retail 1.1 runtime reader. New source/event formats must remain visible as raw
source or explicitly unavailable, rather than being silently reinterpreted.
The live-refresh scenario stops the generic workspace polling timer and checks
that a live LAB screen publishes completed observations itself. Its TSV-to-DOM
timings include probe overhead and are not measurements of game latency or FPS.

Execution provenance adds a separate paired sidecar; Launcher checks reject
source/runtime mismatches, unsupported typed arguments, duplicate/orphan records,
stale or foreign captures and collapsed loop occurrences. ScreenState checks
cover following versus manual source browsing and current trigger actions. The
native hook fixture detours only functions in its own test executable, never a
running game. Read-only enum metadata validation is available separately:

```powershell
python Tools/PatchAudit/verify_encounter_execution_enums.py '<retail-1.1-exe>' --self-test
python Tools/PatchAudit/verify_encounter_execution_profile.py '<retail-1.1-exe>' --self-test
```

For an actual native-serializer/managed-parser interoperability check, emit a
fully synthetic sample and run its explicit Launcher mode:

```powershell
.\Native\CollisionViewer\bin\EncounterExecutionTests.exe --protocol-sample build/execution-sample.tsv
dotnet run --project Tests/Launcher/LauncherTests.csproj --configuration Release -- --execution-protocol build/execution-sample.tsv
```

The [native provenance record](docs/encounter-execution-native.md) describes the
four detours, ownership, narrow source-order contract and reproducible audits.

Selected trigger geometry is deliberately labelled Bounds only. Check it in
retail 1.1 with Collision Viewer off; isolated model/memory/browser fixtures do
not establish live in-game positioning or rendering.

## Full local build and output

```powershell
.\build-local.ps1
```

This builds the native code, runs managed/native checks and both interface
previews, publishes to `build/raw-publish`, then packages into `publish`.
`-SkipTests` produces a package without that validation. `-NativeCompiler` (or
`LABPLUS_CXX`) selects the optional LLVM-MinGW compiler path; the explicit CI
sequence above uses MSVC.

Run `publish/LABPlus.exe` only with the whole `publish` directory present. The
package script copies the required assets, licenses, loader and DLLs, preserves
existing `publish/logs`, and rejects unexpected runtime files. Build outputs live
in ignored directories; do not commit them.

Local build and packaging commands do not create a tag or publish a GitHub
release. Release publication is a separate maintainer workflow.
