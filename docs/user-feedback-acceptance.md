# User feedback implementation and acceptance

Work starts from `codex/refactored-experimental` at
`5b20687fe33cb1e5a2dc005b1bb6ca74fec26481`, on the separate branch
`codex/user-feedback-profiles-input-entities`. The review target is the experimental
branch. This work does not merge or publish a release.

All 27 Markdown files tracked by that baseline were read before implementation,
including `AGENTS.md`, architecture/build/contributor guidance and historical
reverse-engineering notes. Historical observations in those notes are evidence
with their stated limits, not new runtime verification.

## Acceptance boundaries

| Request | Required behavior |
| --- | --- |
| Executable profiles | Persist installations and the selection; recognize the selected executable through the existing 22-build identity adapter; default its editable name to the detected version; preserve the old single path and unrelated settings during migration; use the selection consistently for launch and attachment. |
| Alt-Tab / dossier | Optional, conservative repair after a focus transition; preserve physically held keys and ordinary keyboard input; bounded diagnostics and deterministic regression checks. Real Windows 11 gameplay acceptance is separate. |
| AI freeze | Global mode for compatible living hostile AI, including new spawns, independently of `noTarget`; restore only LAB-owned freezes. Use a verified engine operation; unknown versions/layouts remain unavailable. |
| Entity links and source | Vector graph at every zoom; Adjacent links / Full logic chain modes; read the current installation/map's raw entity text, follow the exact inspector entity, highlight and scroll; clear stale identities on process/map/installation changes and report missing or ambiguous source data. |

## Resulting behavior

The main Viewer tab selects a saved executable installation. The separate Other
tab adds executables, edits display names and removes profiles; its Input section
contains the optional Windows 11 Alt-Tab / dossier workaround. Empty names follow
the detected game version. Detection reuses
the existing 22-build executable adapter, never the folder name. A stored version
label does not replace feature-specific compatibility checks.

Migration retains a missing legacy executable path and unrelated preferences.
Mixed old/new configurations retain unmatched legacy paths; invalid/duplicate
profile IDs are normalized. The legacy path remains the selected-profile mirror
for compatibility. Failed main/HUD writes keep the latest settings pending for
explicit retry and suspend the old HUD attachment until export succeeds. These
are separate file replacements, not a transaction across stores.

The Windows 11 dossier option defaults off. Its clock-driven policy observes an
Alt focus roundtrip, waits for released shortcut keys and a quiet interval, then
requests one bounded game-window-only Alt key-up. It sends no key-down, global
input or keyboard-state reset. AltGr, held keys, ambiguous Alt sides, changed
foreground/identity and expired attempts are skipped. Diagnostics distinguish
requests and timeouts from confirmed gameplay behavior. A synchronous-message
timeout does not prove non-delivery and is never automatically retried.

`labplus_ai_freeze 1` enables the guarded global native script-freeze mode on retail
1.1; `labplus_ai_freeze 0` stops admission and restores LAB-owned targets. A query
without an argument reports observed, pending and unverified outcomes. The
[input/AI investigation](user-feedback-input-ai.md) records the verified engine
path, per-actor ownership, new-spawn scan, restoration limits and unsupported
versions. Player control and the world clock continue. The follow-up replaces an
ineffective authored-action request with the verified native script-freeze pair;
menu pauses defer mutations. This remains a gameplay candidate until tested in game.

The source adapter reads actual active assets using the installation's package
specification and `container.mask`, with metadata FarmHash64 and exact entry bits.
The [source and graph record](entity-source.md) explains selection, bounded virtual
text, exact declaration matching, manual-file caveats and six read-only retail
installation probes. Its source is installation text, not a dump of runtime state.

## Verification record

The host runs Windows 10 (build 19045), .NET SDK 10.0.102 and Visual Studio C++
Build Tools. Before feature changes, Release managed compilation passed with
zero warnings and errors. NuGet restore initially failed in the restricted
network context; the authorized network-enabled restore then succeeded.

Initial candidate verification on 2026-12-08 (commit `631cb118`):

| Check | Result and scope |
| --- | --- |
| Managed Release / publish | Passed with zero warnings and errors |
| MSVC native builds | Collision layer, lighting layer and freshly compiled fixture executables passed; existing native warnings remain unsuppressed |
| Native runner | All 38 automatic suites passed, including global AI ownership, new spawns, unavailable observations, flag restoration and pending cancellation; source/binary coverage passed |
| Launcher | Full suite passed, including synthetic PE fixtures for all 22 executable identities, profile migration/selection/persistence, input policy/adapter boundaries, active entity archive selection and transitive graph projection |
| Architecture | Passed dependency/cycle rules, 632 managed types |
| ScreenState | 33/33 passed, including profile write-failure recovery and retired source-document input |
| HUD | 413 checks passed |
| Updates | 33 checks passed |
| InspectorPreview | Passed isolated settings, tools, graph navigation and save fixtures |
| Full VisualPreview | Passed real WebView events, both graph modes, source scrolling, profiles, Viewer/Research/Saves/LAB, 11 child windows and 125%/150% browser scales; screenshots inspected |
| AI image audit | Audited retail 1.1 SHA, 12 production instruction fingerprints, reflection/RTTI/blackboard atom and rejection of 12 independently corrupted private image copies passed |
| Real installation source probes | Active Hell on Earth asset read successfully on six installations: 1.1, 3.1, 5.1, Rev 2.2, Rev 3 and Rev 3.2; installed Oodle decoding was invoked without starting the game |
| Runtime package | Passed validation with 30 runtime files, including the FarmHash MIT notice; packaged native libraries match the compiled source outputs |
| Documentation / whitespace | Relative Markdown links and `git diff --check` with the repository's CRLF convention passed |

The first restricted-desktop WebView attempt could not create its window; the
ordinary desktop runs used isolated fictional data and passed. Intermediate
failures in parsing, layout and new test selectors were fixed and rerun. A native
link attempt overlapping a loader probe was rerun after releasing the probe;
the final native build and runner completed independently. No game session,
game input automation, Steam launch or operation on real saves was performed.

Independent review covered profile persistence, input boundaries, entity-source
identity/lifetime, graph traversal and native freeze ownership/call arguments.
Findings were corrected and reviewed again. These checks do not replace the
separate gameplay acceptance below. The draft PR records the exact published
commit and remote CI result; this file records local evidence.

## Required subsequent gameplay checks

- On Windows 11, repeat Alt-Tab out and back, then open the dossier with Tab.
  Also check held left/right Alt, AltGr combinations, rapid focus changes and
  the disabled setting. Deterministic fixtures on Windows 10 do not prove this.
- Verify global AI freeze/unfreeze, new spawns and ordinary player control in a
  disposable retail 1.1 practice session. The implementation uses the engine's
  native script-freeze and animation pause; bosses,
  nonstandard AI, projectiles and world simulation may continue. Map/loading
  transitions turn the mode off. Offline instruction inspection and synthetic
  engine callbacks do not establish gameplay acceptance.
- Check the new SVG graph and raw source while aiming at volumes, moving between
  maps and switching installations. Confirm that dynamically spawned entities
  without authored source have an explicit unavailable result.
- Launch two saved executable profiles and confirm selection, attachment and
  feature availability. Existing firewall, executable identity and Steam gates
  still apply. The selected installation does not isolate the game's shared
  Steam saves; this task performs no save switch.

## Follow-up feedback: interface corrections

The subsequent review found clipped node names, graph stretching when the outer
window changed size, a lost crosshair selection while the game was minimized,
and history-only geometry intercepting the inspector ray.

- Node rectangles now measure the complete name and class. Column positions and
  connection endpoints use the resulting widths; SVG and hit testing agree.
- The graph has an explicit height grip with keyboard controls. Outer-window
  resizing changes its viewport without stretching the image, changing zoom or
  moving graph coordinates. Fit remains an explicit action.
- Confirmed game-background state retains the last selected entity, graph and
  matching source highlight, including a stale or temporarily unreadable snapshot.
  Known process/map/world changes still clear it. A foreground crosshair miss
  clears the selection normally.
- With Disabled volumes off, disabled, removed, unavailable and retained geometry
  cannot be selected by the inspector, even when history remains visible.
- All ordinary tables expose a height grip and pointer/keyboard column separators.
  Dimensions survive snapshot/data refreshes, and retired controls cancel drags.
  Tool-table dimensions belong to the screen lifetime; checkpoint height keeps
  its existing persisted preference.
- Other is a separate main tab containing Game installations and Input, including
  the Windows 11 Alt-Tab option. These controls have been removed from LAB.

Follow-up local checks: the full real WebView scenario passed all main pages and
tool windows at 100%, 125% and 150%; the focused table scenario and focused entity
scenario passed; screenshots were inspected. Launcher, Architecture (641 types),
ScreenState (36/36), HUD (413), Updates (33) and InspectorPreview passed. The
standalone native picking fixture was rebuilt and passed. These checks do not
establish gameplay acceptance of a replacement AI freeze mechanism.

## Follow-up AI correction and verification

Read-only inspection of the user's already-running retail 1.1 process confirmed
the console result `tracked=3, observed=0, pending=3, unverified=3`. The old helper
set the blackboard flag, but none of those actors' instantiated state trees had
the expected authored FreezeAction. This is a confirmed failure of the first
candidate, despite its offline checks.

The replacement uses the separately verified native script-freeze/resume pair,
zero duration and neutral damage multiplier. It observes the actual script flag
and animation pause instead of waiting for an absent FSM node. It preserves
observed pre-existing freezes and bindings, defers writes until the existing
gameplay-visible gate and two advancing game-clock observations permit them,
and retains ownership after unavailable reads or partial thaw. Only proven
pre-call rejection is retried; a delivered native call is not replayed.

The exact boundaries and physics-activity restoration limitation are recorded in
[the input/AI investigation](user-feedback-input-ai.md). An identical external
script-freeze call after LAB's own request cannot be distinguished without
additional engine instrumentation. This is not a claim of full prior-state
restoration or gameplay acceptance.

Final local follow-up checks on 2026-12-08:

- Full collision DLL and all native fixtures rebuilt; all **38** automatic suites
  and coverage/mapping passed. Existing MSVC warnings remain unsuppressed.
- The updated LabCvar fixture exercises the production native-state reader on
  synthetic memory, including animation, identity and physics-body validation.
  Pure fixtures cover new spawns, menu/clock deferral, transient pre-call failure,
  delivered-call non-replay and partial thaw.
- Offline retail audit passed **20** production fingerprints, arguments, metadata
  and rejection of 20 independently damaged image copies. Read-only comparison
  against the loaded game also matched all 20 fingerprints.
- Launcher, Architecture (**641 types**), ScreenState (**36/36**), HUD (**413**)
  and Updates (**33**) passed. InspectorPreview and full WebView scenarios passed.
- The final main-window WebView run passed with the rebuilt DLL and real Vulkan
  loader. Focused viewport/follow tests and wide/disabled table grip tests passed;
  relevant screenshots were inspected.
- Managed publish and package validation passed with **31 runtime files**.

No replacement script-freeze function was called in the actual game during these
checks. The user's game was only inspected; no new game/Steam process or save
operation was started. A fresh game process is required for acceptance: the old
DLL and its blackboard request are not hot-replaced or adopted by this candidate.
