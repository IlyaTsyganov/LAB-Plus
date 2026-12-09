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
| AI freeze | Global mode covering AI and new spawns independently of `noTarget`; preserve prior native AI settings and restore only owned changes. Use verified engine operations; unknown versions remain unavailable. |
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

`labplus_ai_freeze 1` disables the verified native global AI thinking and physics
settings on retail 1.1; `labplus_ai_freeze 0` restores captured values when still
owned by LAB. A fresh query shows both current settings, captured originals and
owned/borrowed state. Acquisition waits for resumed gameplay; global configuration
cleanup can run during pause/loading without old-actor access. The
[input/AI investigation](user-feedback-input-ai.md) records the rejected actor
mechanisms and the final two-cvar implementation. It affects all AI, including
friendly AI and new spawns; player control, projectiles and world time continue.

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
  disposable retail 1.1 practice session. The implementation controls native AI
  thinking and physics globally, including friendly AI. Check original 0/1 values,
  foreign changes, repeated toggles and restoration on map/loading transitions.
  Projectiles and world simulation continue. Offline instruction inspection and
  synthetic callbacks do not establish gameplay acceptance of the wrapper.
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
  The original follow-up still lost short observations before the one-second
  graph capture. The v4 correction below supersedes that retention policy.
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

## Historical v2 AI correction and verification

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

## Final v3: global native AI settings

The user tested v2 in the actual game: animations paused, but enemies continued
sliding until an obstacle. Its script/animation observations therefore proved
only a partial effect. Reverse engineering confirmed that native AI movement
integration checks `ai_enablePhysics`, not the script-freeze flag.

The user then tested `ai_enable 0` together with `ai_enablePhysics 0`, and explicitly
confirmed that this produced the desired result even with `labplus_ai_freeze 0`.
This is user-reported gameplay evidence for the built-in settings, not an agent
gameplay run or proof of the final command wrapper's restoration behavior.

The final implementation uses only those two verified global settings. Actor
scanning, authored FSM transitions, script-freeze calls, FX and physics-wake
operations have been removed. Native per-update branches also cover new spawns.
It captures both original settings before writing either one, borrows values
already at zero and restores only still-owned changes. Canonical registry objects
may differ from static objects, but their shared data must match the actual native
consumers; bindings are rechecked before the ordinary engine setter is called.

Map/loading and companion-loss cleanup release process-global configuration
independently of actor state and advancing gameplay time. Activation requires two
fresh gameplay-clock samples after a new ON request. A query never enables the
mode and refreshes current values on the game callback, including while OFF.

Focused production compilation, adapter-reader/setter fixtures, grouped ownership
and pause/loading tests passed before the full v3 build. The final draft PR records
the exact v3 HEAD, full build/test results, remote CI and subsequent gameplay
acceptance; the v1/v2 checks above remain historical evidence only.

The user subsequently tested the v3 package in retail 1.1 and explicitly confirmed
that `labplus_ai_freeze 1` stops AI and `labplus_ai_freeze 0` restores it. Read-only
inspection of the runtime log also showed the pair changing from 1/1 to 0/0 and
back to 1/1. This is user gameplay acceptance of the basic ON/OFF cycle; it does
not establish every map, initial-value combination or transition listed above.
The agent did not invoke these commands in the game.

## v4: retained observation, stable graph and source search

The user reported that the v3 graph still disappeared after minimizing the game.
Read-only inspection found a live same-world graph with empty selections. The
inspector published no-hit observations every frame, while the graph captured
only once per second; a final short hit could disappear before any graph capture.

The native inspector now keeps a separate copied last valid hit for graph use,
with its original observation time. No-hit frames leave that copy intact. The
HUD and bookmarks continue to consume fresh observations. Before publication,
the graph must revalidate the retained entity against its current map/world,
address, id, generation, class and live node. Known world changes or inspector
disable clear the copy; missing or recycled entities cannot be revived. Snapshot
provenance distinguishes a fresh crosshair selection from a retained observation.

An already-open Entity Links window keeps its last valid graph/source during
same-context no-hit or temporarily unknown observations. Known process, map,
world or entity changes clear it. Temporarily unavailable context is labelled as
last-known data. This does not promise selection persistence across closing and
reopening the window.

Full logic chain node clicks preserve zoom, pan and the layout anchor, including
bounded graph projections. The selected entity and its exact source declaration
still update. The list at the left stretches with the entire graph-and-table
block above Current-level entity file and has its own scrolling.

The raw source has an always-visible literal search field, Match case,
Previous/Next and an exact whole-file match counter. No search keyboard shortcut
is registered. Search runs on a cancellable worker and navigates every match,
including matches beyond 20,000; only visible highlight segments are bounded.
Entity and search highlights remain distinct. Document replacement and disposal
cancel work and reject stale browser messages. The source viewport has its own
160–900 px height grip, retained during refreshes in that window.

Local verification so far: full MSVC build and all 38 native suites passed;
ScreenState passed 38/38; the focused real WebView search scenario passed literal
text, case switching, wraparound, more than 20,000 matches, document replacement,
retired controls, pointer height dragging and keyboard height adjustment at
125%/150%. The focused graph scenario also passed click-after-zoom/pan with
unchanged node coordinates, exact source selection and aligned entity-list
heights after graph/table/outer-window resizing at 125%/150%. Screenshots were
inspected. Native regression tests reproduce hit → no-hit → delayed capture,
entity-list relocation and identity rejection.
The draft PR and package manifest record the final complete verification.

Real in-game acceptance of this retention correction and Windows 11 Alt-Tab
remains separate from these fixtures. AI behavior is unchanged from the
user-confirmed v3 implementation.

## v5: independent entity-file window and flexible Entity Links

Entity Links now opens the raw source through **Entity file**. One separate file
window owns its document, search, source-height control, manual-file choice and
cancellable I/O. Graph/inspector selection supplies an immutable context and
continues to locate the exact declaration. Repeated opening activates the same
window, including restoring it from minimized state. Closing the file leaves the
graph active; reopening creates fresh controls bound to the current selection.
Closing the graph disposes its file window. Query, manual-file choice and height
belong to the open file window and are not persisted across closing it.

The Entity Links list and reference table now follow the available window
height. The graph retains its own height grip, zoom and pan; the reference table
fills the remaining space and keeps column-width controls. A vertical splitter
changes list width and moves the graph/table together. Pointer and focused-grip
keyboard input are bounded by both column minima. A short window scrolls the
workspace rather than shrinking graph contents or hiding the table's minimum.
Other tables retain their previous manual height controls.

Nonmodal tools have independent native taskbar windows and descriptive captions.
Their logical parent still owns cleanup after accepted closing, including a
child still preparing; a canceled close keeps children alive. Minimizing the
main window no longer hides these tools, and activation restores a minimized
tool. Modal prompts keep native ownership without duplicate taskbar items;
prewarmed hosts and embedded Saves do not create extra taskbar entries.

The first production Release build passed with zero warnings and errors. The
focused separate-file and layout WebView checks passed, including exact source
selection, close/reopen, minimized activation, splitter dragging and 125%/150%.
The focused ordinary-desktop taskbar scenario also passed production constructors
for the main window and eleven tools: native APPWINDOW set, TOOLWINDOW absent,
no native owner, unique captions and prepared pooled WebViews. It checked
independent minimization/restoration, modal Cancel, canceled parent closing,
accepted cleanup, embedded Saves and closing a parent during child preparation.
Restricted-desktop controller creation failed before binding; the ordinary
desktop run passed without changing production code. These are isolated window
checks, not a game session. The
final draft PR and package manifest record the complete focused/full regression
results and exact commit. No native C++ or AI behavior changed in this step; the
v4 full native build and its 38 suites remain applicable to the unchanged sources.
No additional gameplay acceptance is inferred from this UI work.

## v6: parent-sized source and class-documentation notice

Entity File now fills the parent window's remaining area instead of keeping an
independent source-height grip. This supersedes the v4/v5 manual source-height
description above. Other source controls keep their explicit manual mode. Resize
observations request bounded visible windows (220–1,024 lines) without writing a
second height model. A short parent scrolls at the 160-pixel source minimum.
Search and exact graph/inspector declaration selection remain independent.

The approved notice reads: "To learn more about entity parameters, visit the
DOOM Eternal Modding Wiki and search for the entity’s class name." Its wiki
action opens only `https://wiki.eternalmods.com/` through the usual external
browser path. Fixtures inject the opener, so checking the action does not launch
a system browser or accept a browser-supplied destination.

All 30 repository Markdown files were reviewed for applicable instructions,
architecture, compatibility and evidence. No nested AGENTS.md or SKILL.md exists
in this branch. Outdated freeze-action/package descriptions were corrected. Two
native AI multi-step lines were expanded without changing C++ tokens; the native
logic and packaged DLL remain the v4 implementation. The affected native fixtures
were rebuilt separately. Earlier process/log inspection was read-only, with a
separate unsuccessful grave/Shift+grave attempt to open the console; agents did
not execute game console commands, native engine calls or game-memory writes.

Focused local checks passed 42/42 ScreenState and the real Entity File WebView
workflow: parent width/height changes, 100%/125%/150%, the approved notice/action,
search, exact selection, missing data and request stability. Very tall source
capacity was checked with a 5,400-pixel CDP viewport because Windows capped the
physical test window; replacing it with a short document recovered without a
blank top. This is browser-layout emulation, not an actual 5,400-pixel monitor.
The draft PR and package manifest record the final full verification and commit.
Real Windows 11 Alt-Tab acceptance remains outstanding.

## v7: separate Encounter Inspector and faster LAB observations

**Active encounters → Encounter Inspector** opens a separate reusable taskbar
window for the selected manager. Its tabs distinguish copied runtime commands
and blocking waits, authored scripts/events with exact original source, and
actors observed since connection. Unknown events and extra arguments stay
readable. Full-manager source also retains exit-trigger and unfamiliar fields.
Static source can remain available when live command inspection is unsupported.

The initial runtime reader supports the audited retail 1.1 executable. Maintain
target, cumulative spawn counter, total budget, tracked references and confirmed
observed living actors are separate values; unavailable/partial reads do not
become zero. Waits are highlighted, including AND/OR child relationships, but no
unverified universal end-condition/completion flag is invented. Source events are
not coloured as executed merely because they precede another event. Runtime
labels do not establish an exact authored event match.

Actors use validated current-map identities and explicit death flags. Zero
component HP alone does not declare a living boss phase dead. Missing actors are
unobserved, not automatically killed. Confirmed deaths and selection survive
transient read failures. Known process/world/manager changes require explicit
reselection; stale or out-of-order results cannot rebind the screen. History is
bounded to 2,048 identities and does not reconstruct events before connection.
The [inspector contract](encounter-inspector.md) records the protocol, bounds,
semantics, compatibility and source references.

Read-only executable inspection confirmed 34 fields, five RTTI identities and
eight guarded code regions, including independent current-map token/pointer
lookup. The reproducible audit rejects private changed consumers and checks ASLR
relocations. A read-only live-map probe confirmed lookup relationships and
loaded-image fingerprints; it observed no nonnull encounter actor links and is
not a combat test. No native predicate, console command, input or game-memory
write was issued for this investigation.

At the user's clarified boundary, only LAB/Debug HUD observation latency was
changed: live LAB windows poll at 100 ms and publish completed results directly;
native manager capture/HUD formatting and new inspector capture use 100 ms.
Protected-cvar current values move from 500 to 100 ms with sequential reads,
unchanged-page coalescing, cached registry discovery and failure backoff.
Separate LAB lighting control changes from 200 to 100 ms. Existing faster native
number, pose, sync and movement paths are preserved. Collision Viewer geometry,
volume inspector, Entity Links, catalogue discovery, the shared Viewer settings
poll and safety/game-clock/save/Steam timing keep their previous schedules.

An isolated real WebView measurement with the generic presenter timer stopped
observed 12 TSV-to-visible-DOM updates averaging 109.6 ms, maximum 122.6 ms.
Those measurements include probe overhead and do not establish game latency or
FPS. Polling still cannot guarantee observing every short-lived actor or death.

The full UI run found an existing source-window race: a preloaded declaration's
scroll was consumed while its viewport was detached. A deterministic
load-before-Show case reproduced it. Pending scroll now waits for an attached,
visible viewport, preserving the original reopen/highlight assertions. The
existing four-argument Active Encounters constructor is retained, including the
reflection-based overview fixture.

Final local verification passed: Release build without warnings/errors,
Launcher, architecture (710 types), 44/44 ScreenState, 421 HUD and 33 update
checks; both MSVC libraries and all 39 native suites. After the last reference/I/O
guard changes, the production DLL and both affected encounter suites were
freshly rebuilt and the 39-suite runner passed again. Existing unrelated native
compiler warnings remain. The full real WebView workflow, InspectorPreview,
focused source/search/layout checks and separate inspector at 100%/125%/150%
passed; screenshots were inspected. Independent managed/native reviews closed
the identified ownership, identity, stale-data and selection issues.

The draft PR and package manifest record the exact commit, remote CI result and
runtime hashes. Real retail 1.1 encounter combat and performance verification
remain required; this build is a candidate for that check. The earlier confirmed
AI freeze cycle is unchanged, and real Windows 11 dossier acceptance remains
outstanding. The Wiki patch still awaits approval and was not published. No
experimental-base merge, release or source-branch push is authorized by these
checks.

## v8: Scenario + blockers, execution source links and trigger outlines

The separate Encounter Inspector now shows the authored scenario beside observed
blocking waits, nested AND/OR conditions and persistent maintain commands.
Source/Actors/Triggers provide details. The source view keeps the complete
current-level document, global line numbers, case-sensitive/insensitive literal
search and the exact selected span. At 1240×850 and 100% scale, the selected
source line is visible with Scenario and Why waiting without outer scrolling.
At 125%/150%, Jump and Show source reveal the selected line. Counter refreshes
preserve both inner and outer scroll. Manual browsing/search pauses following;
explicit Jump resumes it. A finish check is a user pin, not a guessed engine flag.

Four audited retail 1.1 MinHook detours record real dispatch occurrences and
synchronous command origins, including one-to-many creation. Separate native
event scopes shadow nested foreign or same-definition calls. Pre-registration
and pre-read receipts, destruction and guarded current identities reject address
reuse. Original operations/results and C++/SEH exceptions are preserved.
The official pinned source and complete MinHook/HDE license are included.

The desktop accepts only paired fresh runtime/execution captures and compares
the observed event's target, definition, flags and every supported typed value.
Canonical counted source arrays, the actual encounter component and its audited
initializer establish the narrow logical-position contract. This is a verified
structural source match, not a physical pointer to immutable original asset text.
Earlier or unobserved commands, unsupported syntax/types and mismatches remain
unmapped. The initial native literal reader is ASCII-only; four independently
guarded enum types retain their full 64-bit values. Future source rows remain
authored data rather than inferred execution history.

Triggers use a separate owner token/revision and renewable lease. Discovery
validates current typed manager relationships; source declaration matching is a
separate fact. Show in world requests the selected target's current AABB outline
while Collision Viewer is off, without a complete scene scan. The UI explicitly
labels Bounds only. A ready acknowledgement confirms prepared geometry, not GPU
visibility; stale acknowledgements withdraw that status. Clear, close, world
changes and owner replacement cannot clear a newer or unrelated tool's selection.
No trigger is fired or enabled, and crosshair selection is unchanged.

Verification uses rebuilt native binaries and synthetic fixtures, including real
detours inside the test executable. The native execution audit checks 19 fields,
13 entry/consumer fingerprints, initializer/vtable relationships, private
corruption rejection and ASLR. Enum metadata checks cover four types/64 symbols;
the existing inspector/highlight audit covers 61 fields and eight consumers.
The native serializer's emitted TSV is accepted by the actual managed parser and
typed source verifier. Focused and full WebView checks cover selection/follow,
actual source visibility, history, trigger ownership, duplicate reference roles,
stale acknowledgements and retirement. Ordinary source search/fill-height checks
protect the default behavior of the Inspector's opt-in reveal/context settings.

Final local verification passed: Release publish, both MSVC libraries and all
43 native suites; Launcher, architecture (763 types), 46/46 ScreenState, 421 HUD
and 33 update checks; the complete real WebView workflow and InspectorPreview.
The focused Inspector was checked at 100%/125%/150%, including actual source-hit
visibility, and affected ordinary source search/fill-height previews passed.
Screenshots were inspected. Native builds retain existing unused-function
warnings; managed publication completed without compiler warnings or errors.

The package manifest records the final local checks, exact feature-branch commit,
CI status and runtime/ZIP hashes. The experimental source branch and Wiki remain
unchanged. No real-game hooks, encounter actions or rendering tests were performed
during this continuation: retail 1.1 combat, selected bounds positioning and
performance still require gameplay acceptance. Open the Inspector before the
events to be captured; existing commands are not retrospectively assigned a line.
