# LAB Plus development guide

These instructions apply to the whole repository, including new features, bug
fixes and refactoring. Prioritize readable code, clear ownership and verified
behavior. Apply the rules to new and changed code; do not expand a small task into
an unrelated rewrite to make all legacy code conform at once.

## Before changing code

1. Read the task and trace the existing path from input to operation, output and
   cleanup. Identify which component owns the behavior and its mutable state.
2. Read [ARCHITECTURE.md](ARCHITECTURE.md) for the current component map and
   dependency direction. Reuse an existing owner before adding another mechanism.
3. Choose relevant checks from [BUILD.md](BUILD.md). Follow
   [CONTRIBUTING.md](CONTRIBUTING.md) when preparing the change for review.
4. For a feature, state the expected behavior and boundary. For a fix, identify
   the failing condition. For a refactor, state which behavior must stay the same.

The current integration target is `codex/refactored-experimental`. Start follow-on
work in a separate branch from it and target it in draft PRs, unless the task
specifies another feature branch. Merging into `main`, changing existing PR bases,
publishing releases and deleting branches require an explicit task authorizing
that action. Branch status and acceptance evidence belong in the
[refactoring plan](docs/refactoring-plan.md), not in this guide.

## Architecture and responsibility

Use the same separation of responsibilities in C#, C++ and JavaScript:

| Responsibility | Owns | Must not own |
| --- | --- | --- |
| Presentation | Screen state, input routing and rendering prepared results | Game compatibility decisions, process memory access or preference-file writes from browser code |
| Feature or session | An operation, its policy, mutable state and lifetime | Another component's internal state or the details of drawing a screen |
| External adapter | Validation and access at file, process, memory, ABI and IPC boundaries | UI decisions or unrelated feature policy |
| Computation | Explicit input values and a returned result | Process discovery, UI controls, hidden I/O or unrelated mutable globals |
| Shared contract | Values needed by independent consumers | Back-references to sessions, readers or renderers |

Keep dependencies acyclic. The managed rules are enforced by
[ArchitectureRules.cs](Tests/Architecture/ArchitectureRules.cs):

- `Configuration`, `Updates`, `Hud.Models` and `Hud.Diagnostics` are independent
  of other application components. `Game` may use `Configuration`.
- HUD memory uses models and diagnostics; overlay may also use memory. HUD runtime
  coordinates `Game` and HUD components. Lower layers do not depend on runtime.
- Presentation may use configuration, game services, updates, HUD runtime and
  shared models/diagnostics. It must not call HUD memory or overlay directly.
- WinForms and WebView2 belong to presentation. `System.Drawing` value types in
  HUD do not by themselves establish a UI dependency.

Give a new namespace a defined place in this graph. A dependency-rule change needs
an architectural reason and an updated explanation, not just a passing test.
When consumers need the same data, use one production contract in a suitable
shared owner; do not copy models or introduce a dependency cycle.

A component should own one coherent operation or resource, with explicit inputs,
outputs and cleanup. Split where this creates a useful boundary that can be
explained and checked. A line-count target alone is not a reason to create a file,
interface or project. Avoid generic managers, service locators, pass-through layers
and an interface for every method. Keep the existing toolchain unless the task
justifies changing it; the browser frontend currently needs no npm build.

## Code style

- Use 4 spaces in C# and C++, and 2 spaces in JavaScript. Put separate operations
  and conditional branches on separate lines. Use braces for new multi-step
  control flow; do not compress handlers or algorithms into single lines. A short
  property or simple forwarding expression can remain an expression.
- C#: use file-scoped namespaces, `PascalCase` types/methods, `camelCase`
  parameters/locals and `_camelCase` private fields. C++: follow the existing
  `PascalCase` types and `camelCase` functions/fields. JavaScript: use `camelCase`,
  `const` by default and `let` for reassignment. Preserve established public names.
- Name operations by their purpose and values by their meaning or units, for
  example `FlushPendingSettings`, `distanceSquared` and `retentionMs`. Avoid vague
  `data`, `helper` or `manager` names when the domain has a clearer term.
- Keep orchestration readable: validate input, call the owner, apply the result.
  Extract a named operation when it clarifies a separate decision or invariant;
  do not hide a short, obvious sequence behind several forwarding methods.
- Keep state private to its owner. Pass required values or a narrow collaborator
  explicitly instead of reaching through another component's fields.
- Comments explain a reason, constraint, unit, compatibility rule or lifetime.
  Do not narrate the code or leave speculative future frameworks in comments.
- Preserve surrounding line endings and formatting. Keep mechanical moves and
  behavior changes distinguishable in review. Do not mix unrelated formatting,
  renaming or generated-data changes into a focused patch.

Use the repository's existing patterns as examples:
[DeferredSave](UI/DeferredSave.cs) for a bounded policy with an explicit clock,
[RuntimeLibraryIdentity](Game/RuntimeLibraryIdentity.cs) for cache ownership,
[CombinedLaunchConfiguration](Hud/Runtime/CombinedLaunchConfiguration.cs) for
coordination across services, and
[spatial_index.h](Native/CollisionViewer/src/spatial_index.h) for computation with
explicit inputs. Follow their boundaries rather than copying incidental details.

## State, concurrency and resources

- The creator of a timer, worker, subscription, handle or hook owns stopping and
  releasing it on success, failure and cancellation. Make the close path clear.
  Late callbacks must return safely after shutdown.
- Change UI state on the UI thread. Background work publishes a result for the UI
  dispatcher to apply. Do not block the UI while waiting for external work, such
  as a pipe connection. Propagate cancellation to owned work.
- Distinguish borrowed data from owned data. A borrowed pointer or view cannot
  outlive its owner; a published snapshot retains the data needed by its consumers.
  Prefer RAII in native code and explicit disposal at managed lifetime boundaries.
- Hidden controls, inactive tabs and collapsed branches still belong to a screen.
  Permanently removed or disposed elements must release IDs, caches, callbacks and
  subscriptions. Stale input must not revive them. Give each screen tree one
  identity/lifetime owner, including projections of its subtrees.
- Every cache needs a key, invalidation conditions, a lifetime boundary and defined
  failure behavior. A metadata/status cache must not replace content or identity
  validation required before a sensitive operation such as launching a process.
- Keep one authoritative model for settings. UI previews and delayed writes must
  use the current model, preserve retry behavior and flush at required lifecycle
  boundaries. An exported file is not another UI model. Separate file replacements
  must not be described as a multi-file transaction.

## Extending a feature safely

Put a new action in the component that owns it. The screen describes its state and
handles feature-specific actions; the presenter transports messages and the
adapter projects ordinary controls. Do not add a switch on concrete form types to
the presenter. JavaScript renders snapshots and sends actions through the existing
workspace contract; it does not become a second service or persistence layer.

For new settings, define defaults and normalization in the owning model/store,
preserve old-file loading and use the existing persistence policy. For new native
work, keep value models, pure computation, memory readers and Vulkan integration
distinct. The Vulkan composition point wires these parts together; a new pure
algorithm belongs with its inputs and result, not in that composition point.

Validate external data at its boundary. Invalid or unavailable data needs an
explicit outcome. Catch expected failures where recovery, diagnostics or a user
message are possible. An explicit invalid/unavailable result is valid when the
contract defines it. Do not mask a failure as successful or valid output, or use a
fallback that bypasses validation. Cleanup catches must preserve the original
error when the caller still needs it.

For native console cvars or action-command changes, read the project
[console-cvar skill](.agents/skills/labplus-console-cvars/SKILL.md). It specifies
no-argument descriptions/current/default, genuine engine toggle support,
registration metadata and the associated checks.

Preserve compatibility contracts unless changing them is part of the task:

- Serialized fields, defaults, message names, IDs, units, ABI layout and command
  order. Update both sides of a cross-language contract and its checks together.
- Executable fingerprints, layout/identity/token guards and child-process-only
  configuration. Unknown layouts leave the feature unavailable. Do not merge
  feature-specific compatibility tables on an assumption that offsets match.
- Numeric operation order, rounding and sorting tie-breaks during extraction.
  A deliberate change needs an explanation and a regression check.

New standalone native headers include their own dependencies and are checked as
the first include in a fixture without the Vulkan translation unit. Use production
types in fixtures, not copied DTOs. Existing legacy implementation headers may
still depend on a shared translation unit; do not claim they are all independent.
Leave vendored headers, generated shaders/fonts and historical research data out
of routine cleanup.

## Verification and completion

Tests should protect observable behavior, a contract, ownership or a failure path,
not reproduce the implementation. Use synthetic inputs, temporary data, explicit
clocks and narrow process callbacks where useful. Do not base correctness on sleep
duration; real asynchronous preview waits must have a deadline.

Select checks by the affected boundary using [BUILD.md](BUILD.md):

| Change | Relevant checks |
| --- | --- |
| Documentation/comments | Links, consistency with source, whitespace; script syntax when applicable |
| Managed dependency or type ownership | Architecture suite and affected behavior |
| UI state/lifetime, settings save lifecycle or browser interaction | ScreenState suite; real WebView previews for affected browser behavior/layout |
| Settings, launch or game file protocols | Launcher suite |
| HUD, layout or ABI | HUD suite and compatibility checks |
| Updates | Updates suite |
| Native computation/integration | Rebuilt affected fixtures, native runner and relevant native integration build |

Keep both native build scripts and the fixture runner consistent when adding a
suite. Existing test executables do not prove changed sources were rebuilt.
`dotnet build` alone does not build the native DLLs. Run the required PR checks;
do not weaken guards, dependency rules or tests to get a green result.

Use isolated browser previews and inspect their screenshots. Game sessions and
operations on real saves require a separately explicit task. Do not commit personal
executables, saves, dumps, credentials, local caches or build outputs. Retain
third-party licenses. Report unavailable checks honestly: a fixture or executable
image check is not a game session, and a synthetic CPU measurement is not game FPS.

Before finishing, review the diff for ownership, dependency direction, contract
changes, cleanup and unrelated churn. Update architecture/build/contributor docs
when their facts change. Report the resulting behavior, the clearer boundary,
checks run and material limitations, and provide the diff for review. A passing CI
run confirms those checks; it does not authorize merging or releasing the change.
