# Refactoring plan and acceptance

The goal is readable components with clear ownership, a reproducible build and a
contributor workflow that does not depend on chat history. Work stays on branches;
merging into `main` and publishing a release require a separate decision.

## Practice save states

The experimental branch `codex/practice-save-states` starts at `a5cbc6e` on
`codex/refactored-experimental`. See the [handoff and backlog](save-states-handoff.ru.md)
and [1.1 test record](save-states-plan.ru.md). Player restoration works in
part of the campaign. Full world, animation and audio restoration are open.
This branch has no release or merge approval.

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
| [#9](https://github.com/IlyaTsyganov/LAB-Plus/pull/9) | `codex/architecture-boundaries` | `codex/patch-acceptance` |

The PR stack is recorded at `codex/architecture-boundaries`. On 2026-12-07 the
maintainer chose to keep the refactored application as an experimental version
instead of merging it into `main`. The maintained branch is
[`codex/refactored-experimental`](https://github.com/IlyaTsyganov/LAB-Plus/tree/codex/refactored-experimental),
created from the checked stack tip `8c58441`. It contains all PR #2–9 changes
plus the current [coding reference](../AGENTS.md).

Follow-on work starts from the experimental branch and targets that branch for
review. Each existing PR keeps its listed base so its diff shows the corresponding
stage. All eight PRs remain drafts, without auto-merge. No merge or release is
planned as part of this experimental track.

The next finite set of development tasks, their owners and acceptance boundaries
is listed in [the experimental refactoring backlog](refactoring-backlog.md).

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

The boundary follow-up below separates screen projection from browser transport
and extracts standalone camera, view geometry and volume-history contracts. Other
native implementation headers still share the composition translation unit. A
further extraction needs a coherent operation, an explicit contract and regression
evidence. Compatibility tables describe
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
| Native build and fixtures | Both native DLLs built; all 26 automatic fixture executables passed, along with source-to-binary mapping and binary-set checks. |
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
CDB. An initial exit was not diagnosed; no production fix or full-patch acceptance
is claimed. On 2026-12-07, 3.1 passed the observed Exultia Viewer/HUD
checks and three-minute camera observation with a temporary save set; the original
user data was then restored and verified. On 2026-12-07 the maintainer excluded
further in-game version checks from this task. The available 5.1, 6.66 Rev 2.2
and 6.66 Rev 3 images therefore retain executable-image/fixture evidence only;
their live behavior is unverified. The maintainer also excluded further
investigation of that historical exit from this task. The stack remains unmerged.

## Handoff under the revised scope

The planned code changes, contributor guides and recorded measurements are
prepared in draft PRs #2 through #8. The final Windows check for `26dd0bf` completed
[successfully](https://github.com/IlyaTsyganov/LAB-Plus/actions/runs/47793010660):
both native libraries and all 26 automatic native suites, 33 update checks,
Launcher fixtures, architecture rules, 18/18 screen-state fixtures, 413 HUD
checks and the 29-file runtime package. The browser/DPI checks are recorded in
the architecture-stage completion record above; they are outside Windows CI.

[PR #7](https://github.com/IlyaTsyganov/LAB-Plus/pull/7) records the memory
investigation and the added polling-allocation and form-lifetime checks. A leak
was not confirmed in those tested scopes; the report retains the limits of that
conclusion. The build, architecture and contribution guides provide the entry
path for subsequent work without relying on chat history.

The follow-up below addresses the remaining selected architecture boundaries.
Historical game observations remain recorded; excluding more live sessions or
crash investigation does not expand the tested compatibility scope.

Merging the prepared branch stack into `main` and publishing a release remain
separate maintainer decisions. No additional game launch or save switch is
required by the revised task.

## Architecture boundary follow-up

Branch `codex/architecture-boundaries` starts from `codex/patch-acceptance` at
`26dd0bf`. It completes the two selected follow-up changes without a Rust port,
additional game sessions or changes to `main`.

| Boundary | Result and regression protection |
| --- | --- |
| Screen versus browser transport | Forms own metadata, snapshots and custom actions through `LabPlusForm`. `WorkspacePresenter` has no concrete-screen selection. Four new headless checks preserve default/main JSON, embedded Saves, current roots and dynamic dialog metadata; a real WebView scenario exercises an otherwise unknown screen and both standard and custom actions. |
| Native computation versus integration | `camera_model.h` and `view_geometry.h` own explicit camera/geometry inputs; inspector and volume history include their own dependencies. Two standalone fixtures protect visibility, range, ordering, exact selection, state transitions, generation reuse and geometry release without including the Vulkan layer. The camera byte layout is asserted. |

The extracted calculations keep their existing floating-point evaluation order
and candidate tie-break; retained volume times stay 64-bit. Consumers include the
owning camera/view headers explicitly. This does not claim that every legacy
native header is an independent library. Compatibility-table consolidation,
dirty-state publication and a different build-system structure remain future
changes requiring their own demonstrated need.

Local verification on 2026-12-07 passed: both MSVC native builds, all 28 automatic
native suites (all 29 test sources mapped, including the manual probe), 33 update
checks, Launcher fixtures, architecture rules (576 local types), 22/22 screen
checks, 413 HUD checks and the 29-file runtime package. VisualPreview passed the
new contract scenario, existing browser actions, all tool windows and 125%/150%
scales; InspectorPreview passed its isolated workflows. Generated screenshots
were reviewed. Independent UI review and native integration review found no
outstanding P1/P2 issues. The PR records the separate GitHub validation result.

The agreed refactoring changes are ready for maintainer review. No remaining step
in this scope requires a game launch, save switch, crash investigation or Rust
migration. Review and any later merge/release decision remain separate.
## Продолжение экспериментального рефакторинга — 2026-12-07

В [конечном списке задач](refactoring-backlog.md) отражены все последующие этапы,
их владельцы, PR и критерии завершения. Исходники PR #10–22 сведены в отдельной
ветке `codex/refactoring-final-review` для совместных проверок. Поэтапные и новые
независимые code reviews не оставили открытых замечаний; результаты совместных
локальных проверок, границы доказательств и порядок отдельной проверки публикации/CI
по точному HEAD собраны в [итоговом отчёте](refactoring-acceptance.md). Это не разрешение на слияние в `main`
или выпуск релиза.

`AGENTS.md` переведён и переработан на английском: правила применяются к будущим
фичам и исправлениям, без лимита строк и перечня временных задач. Конкретные
владельцы описаны в ARCHITECTURE, команды проверок — в BUILD.

Дополнительно найден P2 в подготовке WebView: позднее успешное завершение первого
кадра запускало disposed-таймер. Сценарий в actual `Prepare` воспроизводил ошибку
до правки и проходит после неё. Двойные записи одного modal host в WinForms
OpenForms сами по себе не доказывают утечку; отдельная переделка registry не нужна.
Связь этих исправлений с прежним ростом памяти на 39 МиБ не установлена.

В этом продолжении не запускаются игра, Steam или операции с реальными
сохранениями. `main`, исходные базы PR #2–9 и релизы сохраняются.

## User feedback candidate — 2026-12-08

`codex/user-feedback-profiles-input-entities` starts from the experimental branch
at `5b20687fe33cb1e5a2dc005b1bb6ca74fec26481`. It prepares persistent executable
profiles, an optional Windows 11 dossier workaround, a guarded global native
AI-settings command for retail 1.1, vector Entity Links with Adjacent links /
Full logic chain views, and exact current-level source selection in a separate
Entity file window. Nonmodal tools have independent taskbar windows; Entity
Links supplies a resizable list/graph split and a table that follows window height.

The [feedback acceptance record](user-feedback-acceptance.md) lists the component
boundaries, independent review, local builds/fixtures, browser screenshots,
31-file runtime package and separate gameplay checks. The draft review targets
`codex/refactored-experimental`; that source branch, `main`, original PR bases
and releases are not changed by this work. The PR records its exact published
HEAD and remote CI result. No new game/Steam session or real save operation was
performed by the agents. The user confirmed the basic retail 1.1 AI ON/OFF cycle
using the native `ai_enable` / `ai_enablePhysics` pair in v3. Windows 11 and the
remaining per-map, initial-value and lifecycle scenarios still require their
separate gameplay acceptance. Earlier freeze-action candidates are historical
failures, not the current implementation.

## Selected feedback integration — 2026-12-09

The user authorized integration into `codex/refactored-experimental`, while
deferring the new Encounter Inspector. `codex/feedback-without-encounter-inspector`
starts at the v6 feedback commit `b18fdf5` and adds only independent improvements
from the later work: faster existing LAB/Debug HUD updates and the Entity File
initial/reopen scroll correction. The original Active Encounters list remains.
The new Inspector, Scenario/blocker tracking, execution hooks and selected-trigger
world outline are excluded from this integration.

The complete encounter work is preserved separately in
[`codex/encounter-inspector-wip`](https://github.com/IlyaTsyganov/LAB-Plus/tree/codex/encounter-inspector-wip)
at `5e041b976585f7ee4268931aa0b3e050188cdc78`. Draft PR #24 contains that deferred
work and must not be used to integrate this selected cut. The integration PR
records its own exact head, local verification and GitHub checks; earlier v7/v8
suite counts and packages do not establish acceptance of this different cut.
This authorization does not include `main`, Wiki edits or a release.

## AI freeze across supported profiles — 2026-12-09

`codex/ai-freeze-all-supported-versions` starts from the selected feedback merge
`2ec41174973a218b44448077172378a9f6a750dd` and targets
`codex/refactored-experimental` in a separate draft PR. It extends the existing
two-cvar owner to separately audited native gates for all 22 recognized retail
images, replaces the retail-1.1 acquisition-clock displacement with exact
validated reflection, and adds a transient native BOOL for standard engine
`toggle`/bind input. `labplus_ai_freeze_status` keeps detailed diagnostics separate
from native current/default queries. Bare queries include a useful description.

The project-local [console-cvar skill](../.agents/skills/labplus-console-cvars/SKILL.md),
linked from AGENTS.md, records the query/help, toggle, persistence, registration
and verification contracts for future agents. The
[per-image audit](validation/ai-freeze-patch-matrix.json) records the source-image
evidence; the PR records its exact checked head and completed builds/fixtures.
Read-only executable audits and synthetic native tests do not establish the
physical toggle/bind round trip or gameplay behavior on all 22 versions. The
earlier user-confirmed explicit retail 1.1 ON/OFF result remains its stated scope.
The deferred encounter work remains outside this branch.
