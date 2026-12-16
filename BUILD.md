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
| `PlayerStateTests.exe` | Session identity, default-off input, per-action takeover, rapid load coalescing, bounded placement retries, timer rebasing, scalar rollback, health and armor HUD, ammo, equipment, dash exit and recharge, Blood Punch and Crucible charges, hand animation phase, event cursors, owned action parameters, stale list rejection and rollback at every edit, mixed clips, unstable graph rejection, inventory selection, instant switch conditions, same-tick world samples, entity reuse and changes, living AI health batches and rollback, controller velocity, Havok body identity, worker queue selection and lifetime, legacy motion exclusion, preview colors, revisions and expiry |
| `PlayerStateLossTests.exe` | Same-frame controls, elapsed clocks, animation routes, clip identity, phase, weight, missing sections, entity reuse, deadline translation, guarded clock writes and rollback |
| `PlayerStateSerializerTests.exe` | Reflected serializer metadata, map ownership, count bounds, stale and torn reads |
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
| `AiFreezeTests.exe` | Acquisition/release code-guard scopes, grouped AI cvar capture, owned/borrowed restoration, partial delivery, foreign binding/value changes and pause/loading lifecycle with synthetic callbacks |
| `AiFreezeSwitchTests.exe` | Transient native requested state, pending/observed/failed feedback, automatic OFF and suppression of mirror echoes without saved-setting transport |

Each includes its production owner first. Value/computation fixtures compile
without Windows or Vulkan; the reader fixture uses Win32 without the Vulkan
translation unit. Existing integration fixtures and recorded goldens remain in
the full runner. Rebuild before rerunning after source changes.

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
`--lab-refresh-only` checks publication by an existing LAB window with the generic
workspace fallback stopped. It records twelve isolated TSV-to-visible-DOM samples
in `lab-live-refresh.json`, including polling, file reads and browser transport.
This measurement is not game latency or FPS. The full preview includes this case.
`--table-sizing-only` exercises common table column/height dragging, keyboard
adjustments, snapshot retention and disposal in an isolated real WebView window.
The [source adapter record](docs/entity-source.md) explains active archive
selection; the [input and AI record](docs/user-feedback-input-ai.md) documents
the experimental workaround, global command and offline image-audit command.

Audit one or more local retail EXEs without starting the game:

```powershell
python Tools/PatchAudit/verify_ai_freeze_profile.py '<retail-game-exe>' --self-test --out build/ai-freeze-audit.json
```

The audit checks the exact per-image AI profile, constructor/consumer/setter
evidence, scaled clock and private mutation rejection. It uses Python's standard
library and the adjacent PE reader; it exports no local EXE paths or game bytes.
It does not establish in-game toggle/bind behavior. New console work follows the
[project console-cvar skill](.agents/skills/labplus-console-cvars/SKILL.md).

## Player states on retail 1.1

After building the native probes, audit one local game image as data. Keep
the generated reports in the ignored build directory.

```powershell
python Tools/PatchAudit/audit_executables.py '<retail-1.1-exe>' --out build/player-state-audit --probe Native/CollisionViewer/bin/RetailPatchPortProbe.exe --probe-arg=--player-states-only
```

This checks reflected fields, placement, HUD redraw code, synthetic equipment
and Crucible bindings and rejection of changed inputs. The Launcher suite exercises the bounded gallery reader. VisualPreview
with `--saves-only` checks the slot previews, enlargement, missing frames and
cleanup with synthetic data. The [manual plan](docs/save-states-plan.ru.md)
separates those checks from actual gameplay acceptance.

For the independent, read-only checkpoint code audit and the local development
log report, use the following commands. The report filters the latest recorded
revision of the specified slot. Add `--details` for all observations or
`--op <number>` for one operation. Use `--summary` to compare the initial
event, clocks and charge error of several attempts on the same slot.

```powershell
python -B Tools/PatchAudit/verify_state_serializer.py '<retail-1.1-exe>' --self-test
python -B Native/CollisionViewer/dev/report.py --slot 2 --last 3
python -B -m unittest discover -s Native/CollisionViewer/dev -p test_report.py
```

## Local development host for player states

This optional Windows x64 build uses PowerShell 7, MSVC and the normal LAB Plus
dependencies. The developer build belongs to this machine and to one local
module directory. Do not distribute or release it. By default that directory
is under the checkout. To keep it independent of the source tree, pass the same
absolute `-DevRoot` path to **every** mode, starting with `Host`. Use a private
local directory outside version control. It must stay in place while the host
is in use. A running host cannot be redirected by changing this parameter.

```powershell
$dev = '.\Native\CollisionViewer\dev\build.ps1'
& $dev -Mode Host
& $dev -Mode Build -Revision 1
& $dev -Mode Build -Revision 2
& $dev -Mode Test -Previous 1 -Revision 2
& $dev -Mode Activate -Revision 1
& $dev -Mode Package -Destination (Join-Path $PWD 'build/LABPlus-Dev')
```

Use the packaged launcher to start retail 1.1 once. A change to player-state
code can now be built with a new revision, checked against the previous
revision and activated without restarting the current game. For example, use
`& $dev -Mode Activate -Revision 2` and check for the matching active revision
in `VulkanViewer.log` or run `labplus_state_status`. Activate a previously tested
revision to roll back. The test runs in a separate process with its own
activation file and synthetic data. It does not update the running host.

For the current save-state baseline use revisions 120 and 121 or later on a
clean checkout. Older revision numbers in these examples skip newer test cases.
See the [development handoff](docs/save-states-handoff.ru.md).
The test exercises mixed slots through schema 29 with current module pairs.
Use two distinct clean builds of the current code for full traversal coverage. Scene slots use v20 for a phase, v21 for event
histories and v22 for a value-only entry description. Traversal controllers
and the body graph use v23. An airborne approach requires v24, the aligned
channel v25, the contact v26, the complete hands tree v27 and a two-way
hands blend v28. A paired scene with a world census, actor graphs or a
timeline needs v29. The test checks both slot orders and rejects truncated
worlds and blends without replacing the live slots.
A module which cannot read the required
schema must leave the current module and slots in place. Use the isolated
test for older pairs. In a game session select only clean development builds
listed in the handoff.
Historical r54–73 support v14 module clocks, r74 adds v15 temporary actions,
r78 adds v16 temporary poses and r89 adds v17 accepted input. Revision 97
adds v18 terminal transitions and r101 adds v19 periodic marker cursors.
For an upgrade test use a previously built module with the same host key,
for example r93 and r120. A compatible pair also tests rollback with all ten slots.
Long resource names can exceed the host limit. The test verifies rejection
without truncation. Run the offline report tests from the repository root
with `python -B -m unittest discover -s Native/CollisionViewer/dev -p test_report.py`.

Optional data check for an extracted 1.1 resource tree, including patch1.
Run `python -B Tools/PatchAudit/verify_state_modules.py <extracted-root> --self-test --summary`.
Pass `--log <VulkanViewer.log>` to match observed declaration pairs.
These are resource checks. Only the running session can establish current
ownership, completed selection and animation progress.

Revision 49 adds optional equipped-item clocks. Test both the transition from
a legacy module and a pair of current modules. When a slot needs v13, rollback
to a v12-only module is rejected before releasing the active module.
Revision 30 added actor animations. Revision 31 added the Destroyer Blade
charge record. Revision 32 accepts the full range of finite parameters seen
at full charge. Revision 38 adds routes and world events. Revision 39 adds
optional logical button samples. Revision 40 checks adapter re-entry after
rolling back to a build with compatible input records. An older module that
cannot import all slots is rejected.
The running revision and previews remain intact. The host transfer limit
remains 128 KiB. Check the printed handoff size on every format change.

Keep the local signing key, loader configuration and modules under the ignored
`build/player-state-dev` directory or `<DevRoot>/player-state-dev`. They are
never packaged or committed.
Changing that directory, the resident Vulkan layer, the host contract, command
registration or the launcher itself requires a new host build and restart.
The ordinary launcher and release layer do not poll or load development modules.

For graphics isolation, `& $dev -Mode Host -NoGraphics` builds a separate
`build/player-state-dev/dev-host-no-graphics.dll`. With the game closed, use it
as `Native/CollisionViewer/bin/labplus-layer.dll` only in the local developer
package. The next launch logs `graphics passthrough active`. The layer registers
commands and forwards the original present without intercepting image, depth,
queue submission or swapchain operations. Collision rendering, the Vulkan
lighting fix and screenshot capture are unavailable in this mode. Slot metadata
and signed module reload stay available. Restore the package DLL from
`build/player-state-dev/dev-host.dll` with the game closed for a normal run.
For the intermediate test, use `& $dev -Mode Host -PreviewsOnly` to
build `build/player-state-dev/dev-host-previews.dll`. This variant requests transfer
access for 1.1 screenshots and submits copies on demand. It keeps depth tracking,
lighting changes and layer rendering off. A clean run in either isolation mode
does not establish a graphics driver fault or a fix.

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
