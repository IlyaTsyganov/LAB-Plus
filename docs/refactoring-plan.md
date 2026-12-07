# Refactoring plan and acceptance

The goal is readable components with clear ownership, a reproducible build and a
contributor workflow that does not depend on chat history. Work stays on branches;
merging into `main` and publishing a release require a separate decision.

## Completed preparation

| Change | Evidence |
| --- | --- |
| Automatic build, fixture coverage and package checks for every PR | [PR #2](https://github.com/IlyaTsyganov/LAB-Plus/pull/2) |
| Release detached screen nodes, caches and subscriptions; reject stale input | [PR #3](https://github.com/IlyaTsyganov/LAB-Plus/pull/3), screen-state fixtures |
| Cache DLL identity for status polling, verify fresh content before launch | [PR #4](https://github.com/IlyaTsyganov/LAB-Plus/pull/4), runtime-library fixtures |
| Coalesce slider writes and flush/retry the latest settings safely | [PR #5](https://github.com/IlyaTsyganov/LAB-Plus/pull/5), clock-driven and real-browser checks |

These are prepared changes, not merged production behavior. PR #5's complete
[Windows check run](https://github.com/IlyaTsyganov/LAB-Plus/actions/runs/46255922169)
passed before the next stage started.

## Prepared PR stack

| PR | Branch | Review base |
| --- | --- | --- |
| [#2](https://github.com/IlyaTsyganov/LAB-Plus/pull/2) | `codex/pr-checks` | `main` |
| [#3](https://github.com/IlyaTsyganov/LAB-Plus/pull/3) | `codex/screen-state-lifetime` | `codex/pr-checks` |
| [#4](https://github.com/IlyaTsyganov/LAB-Plus/pull/4) | `codex/runtime-library-cache` | `codex/screen-state-lifetime` |
| [#5](https://github.com/IlyaTsyganov/LAB-Plus/pull/5) | `codex/deferred-slider-settings` | `codex/runtime-library-cache` |
| [#6](https://github.com/IlyaTsyganov/LAB-Plus/pull/6) | `codex/application-architecture` | `codex/deferred-slider-settings` |
| [#7](https://github.com/IlyaTsyganov/LAB-Plus/pull/7) | `codex/memory-investigation` | `codex/application-architecture` |
| [#8](https://github.com/IlyaTsyganov/LAB-Plus/pull/8) | `codex/patch-acceptance` | `codex/memory-investigation` |

The complete prepared application is at the tip, `codex/patch-acceptance`.
Follow-on work based on the full stack starts there and targets that branch for
review while the stack remains unmerged. Each existing PR keeps its listed base
so its diff shows the corresponding stage. All seven PRs remain drafts.

## Prepared architecture stage

Branch `codex/application-architecture` starts from `codex/deferred-slider-settings`
at `b71947a`. It brings documentation and the first enforceable shared boundaries
together, so the guide describes actual changes rather than an invented framework.

| Work | Acceptance |
| --- | --- |
| Map current components and dependency rules | Architecture guide matches source paths, calls and resource owners. |
| Remove HUD layer cycles | Memory does not depend on rendering/session orchestration; shared models and ABI data have an independent owner. |
| Move combined launch policy out of UI | Existing verified target, Steam/firewall order and child-only configuration stay protected. |
| Extract spatial-index construction | Independent native module owns its result; fixtures preserve bounds, partitioning and rendering behavior. |
| Guard architecture in CI | Compiled dependency checks reject forbidden cross-component references with useful diagnostics. |
| Establish performance evidence | Comparable before/after reports, allocation counts and explicit limits; no unmeasured FPS claim. |
| Give contributors a complete entry path | README links to build, architecture and contribution guides; commands and links are checked. |
| Run regression and acceptance | Managed/native fixtures, browser previews, runtime package and available real-game/patch checks are recorded. |

Each implementation change must preserve saved formats, compatibility checks,
protocol identity and cancellation/disposal behavior. The completion record below
distinguishes implemented work from the scope of its acceptance evidence.

## Deliberate limits and later work

One managed assembly and one main native translation unit do not by themselves
prevent clear ownership. Architecture checks protect meaningful dependency rules;
new projects, generic service frameworks and arbitrary file splitting are not
acceptance criteria.

Remaining native include-order coupling and presentation-specific projection live
inside their documented owners. A further extraction needs a coherent operation,
an explicit contract and regression evidence. Compatibility tables describe
different features and require coordinated validation; deduplication must preserve
those distinctions instead of hiding them in an unverified universal table.

Fixture success cannot establish every historical retail build or every driver.
The final record must distinguish synthetic checks, available executable images
and actual game sessions. An unavailable environment is an open acceptance item,
not a passing result.

## Completion record

Local verification on 2026-12-01:

| Check | Result and scope |
| --- | --- |
| Architecture | Passed scanner self-checks and compiled dependency rules: 575 types, no forbidden component edges or cycles; presentation cannot access HUD memory or hook implementation. |
| Native build and fixtures | Both native DLLs built; all 26 automatic fixture executables passed and suite mapping/freshness checks passed. |
| HUD | 413 checks passed, including five combined-launch policy checks and four shared-command contract checks. |
| Launcher / updates / screen state | All Launcher fixtures, 33 update checks and 17/17 screen-state checks passed. |
| InspectorPreview / VisualPreview | Passed real browser events, four main pages, tool windows and 125%/150% DPI checks. |
| Package | Release publish and runtime package validation passed, with 29 runtime files. |
| Available retail images | Six installed retail EXE images passed the existing patch-check run: 1.1, 3.1, 5.1, 6.66 Rev 2.2, Rev 3 and Rev 3.2. |
| Modified image | The available 1.1 SpeedrunMod EXE was rejected by the existing exact telemetry-profile guard; no exception or new support claim was added. |
| Performance | [Before/after reports](performance.md): unchanged desktop allocation counts, one save per slider burst, equivalent native geometry output and comparable CPU preparation time. |
| Independent review | Cross-review of managed launch/layout changes, architecture scanning and native ownership found no outstanding P1/P2 issues. |

Image checks are [recorded separately](benchmarks/available-patch-images.json).
Each successful per-image run includes repeated common fixtures and five checks
against that real image, not 184 unique new scenarios per patch. The other
historical retail images were not available locally. Native profile fixtures cover
all supported profiles with synthetic data; this is not 22 live game sessions.

The browser regression also exposed a pre-existing fixture race: WinForms may
register the same physical modal host twice in `Application.OpenForms`. The test
now selects ready visible modal hosts belonging to the expected owner and counts
reference identities. Two different matching windows still fail the test. The
dialog message and Enter-close behavior remain checked.

Actual game-session observations and the final GitHub check URL are recorded in
the pull request validation section. Keep those distinct from executable-image
inspection and synthetic performance results. The stack remains unmerged; the
release workflow and `main` are unchanged.

## Additional live compatibility acceptance

The [live patch record](patch-acceptance.md) tracks work after the architecture
and memory checks. On 2026-12-02, 6.66 Rev 3.2 loaded Exultia and passed observed
Viewer/HUD checks in two repeated launches, including a three-minute run without
CDB. An initial unexplained exit remains open; no production fix or full-patch
acceptance is claimed. On 2026-12-07, 3.1 passed the observed Exultia Viewer/HUD
checks and three-minute camera observation with a temporary save set; the original
user data was then restored and verified. On 2026-12-07 the maintainer excluded
further in-game version checks from this task. The available 5.1, 6.66 Rev 2.2
and 6.66 Rev 3 images therefore retain executable-image/fixture evidence only;
their live behavior is unverified. The stack remains unmerged.

## Handoff under the revised scope

The planned code changes, contributor guides and recorded measurements are
prepared in draft PRs #2 through #8. The Windows check for `8c3afd1` completed
[successfully](https://github.com/IlyaTsyganov/LAB-Plus/actions/runs/47715413190):
both native libraries and all 26 automatic native suites, 33 update checks,
Launcher fixtures, architecture rules, 18/18 screen-state fixtures, 413 HUD
checks and the 29-file runtime package. The browser/DPI checks are recorded in
the architecture-stage completion record above; they are outside Windows CI.

[PR #7](https://github.com/IlyaTsyganov/LAB-Plus/pull/7) records the memory
investigation and the added polling-allocation and form-lifetime checks. A leak
was not confirmed in those tested scopes; the report retains the limits of that
conclusion. The build, architecture and contribution guides provide the entry
path for subsequent work without relying on chat history.

Remaining native include-order coupling and presentation-specific projection
are the deliberate limits described above. The first 6.66 Rev 3.2 exit remains
unexplained. Excluding more live sessions does not establish its cause or expand
the tested compatibility scope. Keep these limitations visible during maintainer
review; none is silently marked as fixed.

Merging the prepared branch stack into `main` and publishing a release remain
separate maintainer decisions. No additional game launch or save switch is
required by the revised task.
