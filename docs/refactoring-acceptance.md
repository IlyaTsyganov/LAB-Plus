# Experimental refactoring acceptance — 2026-12-07

The ten follow-on stages in [the backlog](refactoring-backlog.md) are implemented
in the combined verification branch `codex/refactoring-final-review`. The shared
experimental branch is `codex/refactored-experimental`; `main`, the original PR
#2–9 bases/heads and release publication remain outside this work.

This document records completed local verification and independent review of the
combined source, with freshly rebuilt native DLLs. Remote publication and CI are
separate gates; this report does not assert that they have completed.

After publication, use the
[verification branch history](https://github.com/IlyaTsyganov/LAB-Plus/commits/codex/refactoring-final-review)
and its [Actions runs](https://github.com/IlyaTsyganov/LAB-Plus/actions?query=branch%3Acodex%2Frefactoring-final-review)
to match the integration PR's current HEAD with its workflow run. The integration
PR description records the exact verified commit, run URL and observed result;
check that record before treating the published candidate as CI-validated.

## Resulting boundaries

- Screens own presentation policy; the adapter owns generic projection and IDs,
  while the presenter transports snapshots and actions. Browser cache ownership
  follows the complete screen, including retained hidden controls.
- Checkpoint projection receives explicit values. The form owns its rows and
  selection; Game services retain archive operations and validation.
- Native models and computations have explicit owners. Finisher models, guarded
  target sampling, selection/guidance, presentation and live HUD coordination are
  distinct. Settings parsing and outline construction receive values instead of
  reading composition state.
- `AGENTS.md` is an English guide for future features, fixes and refactors. The
  actual component map and commands remain in [ARCHITECTURE](../ARCHITECTURE.md)
  and [BUILD](../BUILD.md), without a file-size quota or a new framework.

## Verification on the combined source

| Check | Result and scope |
| --- | --- |
| MSVC native builds | Collision and lighting DLLs rebuilt from combined source |
| Native runner | 37 automated suites passed; all 38 test sources mapped identically by both build scripts, including the manual patch probe |
| Updates | 33 checks passed |
| Launcher | Passed launch policy, settings, archives and managed protocols |
| Architecture | Passed dependency/cycle rules, 581 local types |
| ScreenState | 31/31 passed, including all nine added headless registrations |
| HUD | 413 checks passed, including executed x64 metrics/HUD/tint/Modbot fixtures |
| InspectorPreview | Passed isolated model/layout/navigation scenarios |
| Full VisualPreview | Passed real WebView interactions, tool windows, loader integration and 125%/150% browser scales |
| Focused Saves | Passed synthetic current-slot staging, DLC limits, selection/order, categories, cancellation, save and bulk deletion |
| Runtime package | Release publish and package validation passed, 29 runtime files |
| Documentation | Local links, source consistency and whitespace checked |

Representative screenshots from the combined browser runs were inspected.
Native tests use production types and retain the recorded golden cases. New
standalone fixtures include their owner first; the guarded reader uses Win32
without importing the Vulkan translation unit. Native build warnings about unused
static helpers were not suppressed. NuGet audit remained enabled; local restore
could report NU1900 while its advisory service was unavailable.

## Independent review and corrected findings

Each implementation received review by an agent other than its author. Two fresh
reviewers then examined the combined C#/JavaScript and native source separately.

The review/fix loop covered browser-retired DOM retention, a retained child rooting
its retired ancestor, deterministic browser/modal readiness in category checks,
and post-disposal preparation. The actual `Prepare` regression first reproduced a
restarted disposed timer after a successful late capture. After the guards, refresh
stays stopped, readiness stays canceled and startup state/time remain unchanged.
The same case is included in the full browser preview.

Documentation review also corrected the reader's responsibility to guarded target
acquisition/sampling and qualified animation/guidance selection. It does not own
process setup. Mechanical formatting was checked against operation tokens; no
validation, dependency rule or test assertion was weakened to pass.

## Evidence limits and retained ownership

No game or Steam session and no operation on real user saves was performed in
this continuation. Fixtures, executable/code inspection and real Vulkan-loader
checks do not establish per-patch gameplay, FPS or game-memory measurements. The
relationship to the earlier 39 MiB observation remains unproven.

Vulkan resource composition, native HUD/draw-time refresh, and compatibility tables
retain their coherent owners. Some legacy implementation headers still share a
translation unit. Their size alone is not a reason to add another layer. Merging
into `main`, changing the original PR stack or publishing a release requires a
separate explicit task.
