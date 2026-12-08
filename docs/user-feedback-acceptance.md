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

`labplus_ai_freeze 1` enables the guarded global engine freeze-action mode on retail
1.1; `labplus_ai_freeze 0` stops admission and restores LAB-owned targets. A query
without an argument reports observed, pending and unverified outcomes. The
[input/AI investigation](user-feedback-input-ai.md) records the verified engine
path, per-actor ownership, new-spawn scan, restoration limits and unsupported
versions. Player control and the world clock continue; the engine's action rules
and supported actor layouts apply. This is a gameplay candidate, not claimed live acceptance.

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

Local verification on 2026-12-08:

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
  dedicated freeze-action state; bosses,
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
