# Architecture

LAB Plus uses a modular architecture within the existing C#, C++ and JavaScript
projects. A component owns a feature or a resource; folders alone do not provide
that ownership. Read [BUILD.md](BUILD.md) to run the application and checks, and
[CONTRIBUTING.md](CONTRIBUTING.md) before changing a component.
[AGENTS.md](AGENTS.md) turns these boundaries into coding rules and concrete
extension recipes for contributors and AI agents.

This document describes the refactoring branch. Its status and acceptance work
are recorded in [the refactoring plan](docs/refactoring-plan.md). A proposed
boundary is not evidence that every legacy implementation already follows it.

## The same responsibilities across languages

| Responsibility | Rule | Examples |
| --- | --- | --- |
| Presentation | Turn input into an operation and display the result. | WebView assets, screen state and forms |
| Feature or session owner | Coordinate the operation and own its mutable state and lifetime. | Game launch, HUD session, checkpoint workflow |
| External adapter | Validate data at the process, file, executable, ABI or browser boundary. | Memory readers, compatibility profiles, settings stores, command pipe |
| Computation | Receive explicit inputs and return a result without reaching into another component's mutable state. | Spatial-index construction, parsing and comparison |

A UI event must not decide whether an executable or memory layout is safe. A
memory primitive must not know how a screen or overlay is rendered. A renderer
consumes prepared data; it does not become the owner of persistence or process
discovery. These rules apply to new work and to each extracted legacy component.

## Component map

| Location | Responsibility and entry points |
| --- | --- |
| [Program.cs](Program.cs), [UI/WorkspaceWindow.cs](UI/WorkspaceWindow.cs) | Desktop startup, the application context, native WebView hosts and shutdown. |
| [UI/State](UI/State), `UI/*Form.cs` | Screen models, user actions and presentation state. `LabPlusForm` is a model, not a WinForms control. |
| [WorkspacePresenter](UI/WorkspacePresenter.cs), [ScreenStateAdapter](UI/ScreenStateAdapter.cs) | Browser transport and projection of the current screen tree. |
| [Assets/ui](Assets/ui) | HTML/CSS/JavaScript rendering and typed action messages. No game memory or preference-file access. |
| [Configuration](Configuration) | Main preferences, normalization and JSON/Viewer INI persistence. |
| [Game](Game) | Verified launch, Steam and firewall checks, Vulkan runtime preparation, command transport, observations and checkpoint services. |
| [Hud/Models](Hud/Models) | Shared preference data and native HUD state contracts, independent of hooks and session orchestration. |
| [Hud/Diagnostics](Hud/Diagnostics) | HUD logging, usable without a renderer or a running session. |
| [Hud/Memory](Hud/Memory) | Process memory, executable/layout resolution and sampling. |
| [Hud/Overlay](Hud/Overlay) | Native HUD hooks, generated machine code and overlay/metrics updates. |
| [Hud/Runtime](Hud/Runtime) | HUD settings persistence, process/session ownership and combined launch configuration. |
| [Updates](Updates) | Version checks, download, package validation, installation and rollback. |
| [Native/CollisionViewer/src](Native/CollisionViewer/src) | Code inside the game: Vulkan layer, scene preparation, geometry and native tools. |
| [Native/Lighting](Native/Lighting) | Separate controllable Vulkan lighting correction. |
| [Tests](Tests), [Tools](Tools) | Fixtures, browser scenarios, audits and measurements; not application services. |

The managed application is still one [labplus.csproj](labplus.csproj). Component
dependencies are conventions protected by architecture fixtures rather than
separate production assemblies. System.Drawing data used by the HUD is not a
dependency on the desktop UI.

## Dependency direction

The desktop presentation calls `Game`, `Configuration`, `Updates` and HUD runtime
services, and uses shared HUD models and diagnostics. It does not call HUD memory
adapters or overlay hooks directly. Those services do not call presentation
classes or WinForms.
`Game` does not depend on HUD. The combined viewer/lighting policy therefore
belongs to [CombinedLaunchConfiguration](Hud/Runtime/CombinedLaunchConfiguration.cs),
which can use both HUD and `Game` operations; the form requests that operation.

Within HUD, runtime coordinates memory and overlay components. Overlay can use
memory adapters, models and diagnostics. Memory can use models and diagnostics,
but must not depend on overlay or runtime. Shared layout
descriptions belong with compatibility/memory; shared state offsets belong to
their ABI contract. [NativeHudCommands](Hud/Models/NativeHudCommands.cs) owns the
ordered console command names used by presentation, runtime and native code
generation; the index is a retained callback/mailbox ID. Moving a type must
preserve byte layout and serialized data. The command catalog is not a sortable
display list; changes need explicit compatibility checks and an independently
specified golden order.

Keep the graph acyclic. Introduce a shared contract only when independent
consumers need it. A forwarding getter or a new interface for every existing
method does not establish an ownership boundary.

## Desktop and browser flow

`Program.Main` initializes the desktop and single-instance handling.
`WorkspaceApplicationContext` offers startup updates before constructing the main
window, command server and game monitor. The context owns their final disposal.

Browser events reach `WorkspacePresenter`, which queues handling on the UI
thread. Projected controls go to `ScreenStateAdapter`; screen-specific actions go
to the owning form's `DispatchWorkspace`. Services perform the operation and the
presenter serializes the form's `WorkspaceSnapshot`. JavaScript renders that
snapshot. The presenter does not select concrete forms or know their titles.

The screen adapter keeps IDs for attached nodes, including hidden controls,
inactive tabs and collapsed tree branches. Detached/disposed nodes and their
caches are released. Stale input cannot restore a removed node.

Each state envelope also carries retained identities from that complete owner,
including when a custom screen skips control projection. The browser uses that
ownership evidence to retire cached DOM, auxiliary elements and pending callbacks.
It preserves attached hidden controls and their identity. A surviving subtree is
detached from a retired DOM ancestor so the cache cannot retain the old hierarchy.
Ownership changes participate in the presenter's unchanged-state check.

`LabPlusForm` provides the ordinary window snapshot. Each tool owns its
`WorkspaceScreenDescription`; dialogs derive their current title and compact
state at publication time. `MainForm` owns its distinct JSON contract, including
the embedded Saves tree. The presenter passes a cached projection callback backed
by its one adapter for the complete screen, so projecting a subtree does not
replace the adapter's lifetime owner. A new screen can supply metadata, custom
state and actions without changing the transport.

Each nonmodal workspace has an independent native taskbar window and caption.
`LabPlusForm` tracks its logical owner and children for lifetime cleanup, without
assigning a native owner that would hide the tool when the main window minimizes.
Canceled parent closing leaves children alive; accepted closing/disposal releases
them, including a child still preparing. Activation restores minimized windows.
Unbound prewarmed hosts never enter the taskbar. Modal dialogs retain native
ownership and no duplicate taskbar entry; embedded Saves creates no native host.
Taskbar policy is bound before presenter preparation so a native handle change
does not invalidate an already published workspace.

Screen descriptions also own the long-text collapse policy, inherited from the
nearest screen when controls are embedded. `UiPlot` owns its browser layout limits
and pointer dispatch; concrete plots override those small contracts. The adapter
projects those values and clamps input without selecting a form or chart type.
Dialog Enter behavior follows the existing dialog metadata and accept-button
contract. Common dimensions are captured before plot layout adjustment, preserving
the existing first-snapshot and image-size behavior.

`UiTable` owns its viewport height and optional user column widths. The browser
supplies drag/keyboard layout requests; `ScreenStateAdapter` bounds them against
the attached table and visible column identity. Sizing remains available for
read-only or disabled content without enabling row actions. Browser drag listeners
are retired with the table. Ordinary tool dimensions last for that screen's
lifetime; the existing checkpoint preference additionally persists its height.

[PracticeSaveListProjection](UI/PracticeSaveListProjection.cs) computes the list's
account/category/search filter, stable column sort and selected row indices from
explicit values. `PracticeSaveForm` retains its rows and selection; the existing
`PracticeSaveLibrary` remains the owner of categories and manual order. The form
keeps the sequence filter, library order, then UI sort. This presentation helper
does not own controls, persistence or Save/Load validation.

Snapshot construction and JSON serialization still happen before the
unchanged-state check; measure that path before introducing a dirty-state system.

## Thread and resource ownership

| Owner | Work and lifetime |
| --- | --- |
| `MainForm` | UI-thread screen state; 1500 ms process-status timer; 50 ms deferred-save check timer; launch cancellation. |
| `WorkspacePresenter` | UI-thread browser publication, normally every 250 ms, and adapter disposal. |
| `GameMonitor` / `GameSession` | Background polling, normally 50 ms; verified process selection and HUD feature lifetime. UI notifications are marshalled back to the UI thread. |
| `LabCommandServer` | Current-user named-pipe listener, cancellation and companion-presence event. |
| Native `RuntimeSceneManager` | Worker, scene generations, immutable published snapshots and retired-data cleanup. |
| Vulkan device/instance owners | GPU resources, worker shutdown and layer cleanup at the corresponding destruction boundary. |

The creator of a timer, worker, subscription, process handle or hook owns stopping
and disposing it. Late callbacks must return safely after shutdown. Do not block
the UI thread waiting for a pipe connection or move mutable UI state into a worker.

Presenter preparation checks disposal before starting and after each readiness
await. A late successful first-frame capture cannot restart refresh or announce
readiness after closure. The capture operation retains its bounded deadline;
normal preparation still waits for rendered content and the first composited frame.

Normal close first flushes pending settings. A failed flush cancels close before
the launch token or command listener is stopped. `FormClosed` stops timers and
the HUD monitor; context disposal stops the command server, ends research and
disposes the main model and pooled hosts. Direct disposal also attempts a flush.
Closing the companion does not terminate the game. Feature leases stop applying
its state; a later companion can reconnect to compatible retained hooks. Unknown
or incompatible hooks must not be overwritten as if they were the current ABI.

## Persistence and process boundaries

Main preferences are owned by [Configuration/SettingsStore](Configuration/LabPlusSettings.cs).
They normally live below `%LOCALAPPDATA%/labplus`; `LABPLUS_DATA_DIRECTORY` or an
explicit store directory can select isolated data. MainForm constructs the HUD
store below that root's `hud` directory. The HUD store also supports an explicit
directory or `LABPLUS_HUD_DATA_DIRECTORY` when used independently.

`viewer.ini` is a game-facing export, not a second UI model. Viewer distance and
red-screen opacity sliders preview immediately and defer persistence until
300 ms without further movement. The live HUD reads its preview from memory;
Viewer distance reaches the game through the saved INI. Precise input, switches,
colors and console commands save immediately. Delayed writes read the latest
model, so a newer console update cannot be overwritten by an older snapshot.

Flush pending edits before launch and normal close. Failed writes remain
available for retry without repeated timer warnings. Forced disposal attempts
the flush and logs a failure. Temporary-file replacement protects each output
file separately; JSON and INI together are not a single filesystem transaction.

The native Viewer reads `viewer.ini` with a 250 ms polling limit. Native console
commands use the current-user `labplus.commands` pipe with a bounded UTF-8 payload
and process identity. Research, movement, level-state and checkpoint operations
use their existing bounded file protocols and identity/token checks. They are
distinct protocols; a common transport must not erase feature-specific validation.

## Volatile player slots

[PlayerStateSession](Native/CollisionViewer/src/player_state.h) owns the ten
player slots, the current request and at most one follow-up load. The game callback in
[player_state_runtime.h](Native/CollisionViewer/src/player_state_runtime.h)
validates the running 1.1 campaign and the player lifetime. It uses engine
placement and the checked field list in
[player_state_layout.h](Native/CollisionViewer/src/player_state_layout.h).
Ammo counts use verified, map-enabled inventory items. The slot carries the pool
name, generation, capacity and count. The current inventory supplies the write
address after placement. Player fields and counts share a rollback check.
A scalar rollback cannot undo a placement. Map or player replacement and loss of
the companion clear the session. Nothing is written to checkpoint archives.

The [input policy](Native/CollisionViewer/src/player_state_input.h) stores
only held gameplay actions. Its [reader](Native/CollisionViewer/src/player_state_input_reader.h)
checks the command consumed by the local controller against the raw tracker.
The [native switch](Native/CollisionViewer/src/player_state_hold_cvar.h) is
off by default. Its engine-owned registration references a single process-lifetime
data page so names, defaults, help and completion survive development swaps.
Input intent lives outside the ten slots and is never serialized.

Only an explicit ON load with eligible actions can arm the
[one-command adapter](Native/CollisionViewer/src/player_state_input_apply.h).
The game rebuilds input after the frame callback. The adapter temporarily
substitutes the verified local generator's dispatch table for one generation.
It preserves the original producer and returns control before merging the
allowlisted actions. The next game callback checks actual consumption before
arming another command. The first use pins that build until process exit so
an in-flight dispatch can finish safely. In development, switching revisions
retires the adapter and never carries an active hold through handoff.

[Player HUD synchronization](Native/CollisionViewer/src/player_state_hud.h) runs
after the inventory readback. The HUD receives deltas during play. Its counters
can drift across repeated restores. Rebind the current right-hand item, clips,
shared pool and local HUD elements for each refresh. Verify the layout and the
1.1 redraw function before touching display values. Incompatible, ambiguous or
unavailable displays yield a separate warning. Slots contain no UI pointers.

Equipment uses the same validated local display independently of the weapon
in hand. Match the live grenade selection to its declaration. Derive remaining
time from the rebased recharge record, including the reuse-only Flame Belch
case. Fuel uses the chainsaw's shared pool. The Crucible ammo entry on 1.1
is a 1/1 placeholder. Use the owned sword's judgement meter for the charges
and exclude the placeholder from scalar writes. Update the cached counts and cooldown times. Request a redraw by
setting the corresponding native update bits after readback. The game retains
ownership of widget visibility, capacities and equipment selection.

[Ability snapshots](Native/CollisionViewer/src/player_state_abilities.h)
store charges and timing for granted abilities. The dash meter pre-exists
the actual inventory grant. Bind the ability, player and meter owner before
accessing its cooldown. Preserve remaining pause durations and rebase game
time deadlines. Saving mid-dash is unavailable. A compatible load requests
the normal dash exit once and waits for both the ability and physics to
confirm it before placement. Only the game handles repeated dash input.
The glory kill upgrade handler
holds the charge for Blood Punch. The power strike meter can remain at zero
with a full Blood Punch. Verify the actual grant before restoring either
charge or the last use time.

[Hand animation samples](Native/CollisionViewer/src/player_state_phase.h)
retain the original game tick, transition phase, visible item token and
two event cursors. The [reader](Native/CollisionViewer/src/player_state_animation.h)
checks layout, ownership, route and update stamps at capture. The
[base model reader](Native/CollisionViewer/src/player_state_clips.h) verifies
the graph twice and records up to eight contributing clips. Inconsistent
observations leave the optional section empty. Development transfers use the
oldest lossless schema, 5 for phase data, 6 for clips, 7 for item selection
8 for the map census, 9 for actor animations and 10 for Destroyer Blade.
Restore never writes event cursors.
The [actor animation reader](Native/CollisionViewer/src/player_state_actor_animation.h)
checks stack ownership and graph identity twice. Store one ordered sample per
eligible living actor, with one synchronization record per contributing clip.
The world tick remains the sample clock after rebasing player timers.
The [charge reader](Native/CollisionViewer/src/player_state_blade.h) observes
the equipped Ballista, its mod, charge history, event parameters and the
second model. Charge duration and the phase of the hands are separate clocks.
Event parameters have different units and must be finite.
The [graph reader](Native/CollisionViewer/src/player_state_graph.h) samples
routes, edges and pending notifications for both actor and hands graphs.
The hands item resolves its own model from the declaration hierarchy. Capture
the route twice and check the owner and clock before publishing the slot.
Compare the visible item, action, route and individual clip clocks on the
first observed step. A missing measurement remains unknown.
The [loop reader](Native/CollisionViewer/src/player_state_idle.h) checks the
live graph, inherited markers and handlers for a matching event-free loop.
The [clock transaction](Native/CollisionViewer/src/player_state_idle_apply.h)
includes zero-weight contributors and the item model. It compares each clock
at the point of use and rolls back only its own writes on conflict. Verify the
updated phase and clip identity at the next simulation step. When an instant
selection creates a new model, make one attempt to bind the idle graph on the
first step, anchored to the original load time. Skip it on a newer request.
The [Destroyer Blade reader](Native/CollisionViewer/src/player_state_charge_seek.h)
can seek in either direction within a verified live wind-up.
It checks the two model trees and event owners and updates charge, clocks and
the current shot parameters in one conditional batch. The engine reconciles
its own tracked events on the next step. These experimental seeks live in the
signed development module. They do not reconstruct an absent graph or
simulate held input.
[Weapon selection](Native/CollisionViewer/src/player_state_selection.h) distinguishes
the visible item from the selected primary. Resolve owned items by spawn ID.
The game consumes its own pending switch and clears its instant-selection flag.
Request immediate selection independently of saved animation eligibility.
Verify the visible item separately on the following simulation step. To
interrupt an in-progress switch, verify the live route and equipped item, apply
the validated quick slot order and let the native hands reset select the
primary. On the first simulation step, rebind the ammo display to the current
weapon. Never replay saved ammo as part of this display refresh.

[World samples](Native/CollisionViewer/src/player_state_world.h) are immutable,
pointer-free records tied to the source tick. The [map reader](Native/CollisionViewer/src/player_state_world_reader.h)
checks the entity table twice, reads selected AI, encounter, mover, prop and
projectile fields, and rejects a different map or clock. Compare the saved
and live sets by map index and generation before applying player values.
The [event reader](Native/CollisionViewer/src/player_state_event_reader.h)
borrows event and receiver pointers during two observations on the game thread.
It omits cancelled rows, binds recipients to world indices where possible
and orders the retained descriptors by relative deadline and insertion serial.
An unavailable queue and an observed empty queue have distinct representations.
The current descriptors support comparison only. Replay requires typed
arguments, ownership and a coordinated restore of the whole simulation.
Transfer version 11 preserves graph routes, item clips and event descriptors.
Older snapshots retain their original coverage when crossing revisions.
[Actor health](Native/CollisionViewer/src/player_state_actors.h) compares
living incarnations only. Its [adapter](Native/CollisionViewer/src/player_state_actors_live.h)
rechecks identity, pool, birth time, class, life flags, threshold and component
limits before each conditional scalar update. A failed batch rolls back only
its own changes. Missing actors are reported separately.
[Actor motion](Native/CollisionViewer/src/player_state_actor_motion.h)
distinguishes controller velocity from the rigid body's linear velocity.
Only newly tagged samples of the same living, unbound actor are eligible.
After health readback, verify the calling thread, native methods, entity and
Havok body generations before requesting a position or velocity change.
The pre-frame callback can migrate among engine workers. Resolve the current
worker at the point of use. Only the main thread owns queue zero. For a known
worker, check its own queue and the simulation task, then use the engine's
setters. LAB Plus never writes directly into a physics queue.
The controller can update before Havok processes its queue. Check the completed
job generation, AI work flag and signal lists before using the engine's body
placement method. Confirm the controller and physical transform immediately
and monitor steps 1, 10 and 60 in development. Stop on uncertain readback.
A submitted move cannot be rolled back by the scalar health transaction.
Orientation, AI decisions, creation
and removal remain outside the prototype.
The development transfer encodes
columns against the previous slot and rejects an oversized or incomplete
handoff without displacing the current module.

Health and armor use the same local warning elements and a separate health
display. Keep floating-point values in the counters and round up only for
the native bar redraw. Skip manual fills, Sentinel Armor and demon HUDs.
The adapter checks the redraw code and runtime element identities before use.

The physics sample includes the last ground position and ground-plane flag.
After placement an airborne snapshot clears residual contact even if the player
only walked off a ledge. A ground snapshot cannot fabricate a landing in air.
The physics step remains responsible for ground entities and collision traces.
The console resolves an active-slot bind to a number before queuing it.
Selection is local to the running companion session and uses the HUD stack.

[The preview publisher](Native/CollisionViewer/src/player_state_preview.h)
associates the next eligible Vulkan frame with a specific slot revision.
Only a fixed-size projection of slot metadata, HP and thumbnails crosses the
process boundary. [PlayerStateGallery](Game/PlayerStateGallery.cs) validates the
mapping for the selected PID. The active Saves page prepares JPEG cards off the
UI thread and discards late results when its owner or process changes. Loading
does not depend on image availability. See the [scope and test plan](docs/save-states-plan.ru.md).

### Player traversal on retail 1.1

The development module observes player mechanics on the game thread.
`player_state_traversal_reader.h` checks reflected layouts, owner links
and stable samples before returning a value-only frame. The traversal model
keeps concurrent phases and a separate body graph. Its short airborne history
belongs to the current session. Only a validated sample associated with a
specific grab enters a slot. The runtime can defer placement until control
returns and can request a new approach through ordinary locomotion.
Placement never writes the explicit movement mode or a state machine.
The loss report compares the controlling state, attachment, clock, motion
and body separately from the hands. Unevaluated body clocks are diagnostic
only. See the [campaign checks](docs/save-states-traversal-11.ru.md).

An existing attachment can be rewound in place. The controller, aligned
channel, eligible hand tracks, item deadlines and ledge anchors share one
checked edit plan. Both halves of a linear hands blend must have compatible
routes, weights and event histories. A new handler keeps its own generation
counters. A stationary ledge or bar can also require a small position
correction after a new trace. That engine call has its own identity checks
and readback. An uncertain result blocks further writes for the session.

A stationary wall grip uses the same position check. Movement during a climb
is measured against continued play without input. The original disconnect
timestamp can survive a rapid intermediate request in the same session.
A manual release invalidates the match. A single retry can re-establish an
unattended falling approach while the original wall search remains active.

A change between two active paired scenes first checks the target without
mutating either actor. The release must be observed before another native
controller can own the player. A different living target must still have
its original identity. These transitions do not recreate deleted actors.
Scene slots can now carry the same world census, actor graphs and pending
event metadata as regular saves. The event check accounts for time since the
seek and object generation. Event arguments and the actual queue remain
outside the restore path. The data does not authorize creating actors or
replaying callbacks.

Independent observations at steps 1 and 10 use the actual seek tick. An
overlapping request supersedes the remaining observations.

### Save-state observations on retail 1.1

Only the development module schedules a read-only control after capture and a
verification after restore. Both use the same readers on the game callback.
The [comparison](Native/CollisionViewer/src/player_state_loss.h) accepts owned
samples and clock anchors. It matches actors and event receivers by world
identity, separates clip path and resource changes from drift, weight and phase,
and leaves unavailable observations explicit. The
[report](Native/CollisionViewer/src/player_state_report.h) emits bounded
per-domain examples. Observations use a module-local capture ID. Imported slots
have a source tick but no original capture ID. Neither a pending observation
nor a synthetic input hold crosses a DLL handoff.

The [action reader](Native/CollisionViewer/src/player_state_action_reader.h)
samples flags and remaining deadlines on the equipped item independently
of graph nodes. It checks the player, inventory entry, item and reflected
layout, then compares two reads. Input permissions, charge state, firing flags
and the remaining diagnostic fields stay read-only. The optional
[action clocks](Native/CollisionViewer/src/player_state_deadlines.h) retain
both next-fire deadlines and the start and end of the cooldown, keyed by
spawn ID and resource fingerprints. The existing player time translation moves
positive deadlines by the load delta. The [apply step](Native/CollisionViewer/src/player_state_action_apply.h)
requires the same stable item and overrides after selection. It validates all
four fields, uses compare-and-exchange, verifies the result and rolls back
its own changes on failure. Uncertain rollback blocks further restores.
Legacy slots, pending selections and unavailable sections skip this step.
This is one optional section of the partial practice restore.

The DEV [perk reader](Native/CollisionViewer/src/player_state_perks.h)
resolves both fire modes and reads the player's available and active perks.
Two distinct, owned families must explain the live and saved keys uniquely
and have reciprocal exclusion links. Direct selection uses the verified
engine activation call and the ordinary hands reset. The session checks both
declarations, active grants and the selected family before placement.
A failed match suppresses saved weapon input. This path does not grant
upgrades, replace resource pointers or edit transition timers.

The [model reader](Native/CollisionViewer/src/player_state_model_clocks.h)
checks both MD6 trees, including silent leaves and inherited markers.
[Module actions](Native/CollisionViewer/src/player_state_module_action.h)
pair the trees with the measured mode, charge and event payload. Incomplete
trees and unsupported markers permit observation only. The session binds
a live matching route once, immediately or during a bounded command window.
The existing checked transaction applies only clock changes. The engine
continues to own the event queues and the next progress computation.

After a confirmed clock restore the module may retain an owned
[prior event sample](Native/CollisionViewer/src/player_state_action_event.h)
for the pending action. The prior event must precede the new action. The
binding callback checks the same item, resources, threshold and parameter
values before restoring the saved progress and equal-sized payload together
with its clocks. No allocation, list growth or event dispatch is requested.
Empty storage keeps the original clock-only path. The observation expires
with the binding request and never crosses a module boundary. The first
consumer is the existing charge adapter. Other actions still need a validated
capture and application path.

The [serializer observer](Native/CollisionViewer/src/player_state_serializer.h)
validates reflected types, map ownership and two header reads at a stable tick.
It never reads profile or slot payloads, follows jobs or calls the checkpoint
pipeline. See the [1.1 investigation](docs/save-states-serializer.ru.md) for
why a zero job handle does not establish completion.

### Optional development host

The opt-in [developer host](Native/CollisionViewer/dev/state_host.h) retains
command registration and the Vulkan preview publisher. The game callback alone
enters or swaps the player-state module. The module owns its ten slots, receives
a small service table, and registers no Meathook callbacks. No module is replaced while
a placement is pending. A private, size-bounded handoff carries the slot data
and uncertain-restore latch across a compatible update within one process.
A failed transfer leaves the prior module and previews intact. Legacy slots
lack a support sample. A v1-only session can transfer in either direction.
Ground support requires v2. Ability sections require v3. The dash gain lock
requires v4. For a v3 dash, derive the lock from positive remaining pause
time at import. A session exports
the oldest format that preserves every slot. Loading a legacy slot leaves
abilities unchanged and reports that omission. The loader rejects lossy
downgrades.

Schema 13 carries optional equipped-item clocks. Schema 14 adds a pointer-free
module action and model clocks to slots that have them. Schema 15 adds the
active Crucible flag and [temporary item](Native/CollisionViewer/src/player_state_quick.h)
identity and clocks. Schema 16 records its pose variant and both model trees.
Schema 17 distinguishes a held command accepted by the engine from a sampled
button. Schema 18 adds a terminal graph transition with model identities.
Schema 19 adds a signature and cursor for a verified periodic marker sequence.
No clock values or active input overrides are inferred on import.

The [marker reader](Native/CollisionViewer/src/player_state_marker_history.h)
resolves tracked events against the current owner, leaf and initialization.
The [loop planner](Native/CollisionViewer/src/player_state_loop.h) checks the
declaration, phase, native trigger and deadline before joining a repeated
action. The [terminal path](Native/CollisionViewer/src/player_state_graph_tail.h)
can bind an eventless cached graph branch. Neither path copies or dispatches
handler records.

The [sync reader](Native/CollisionViewer/src/player_state_sync.h) resolves
the controller and active roles through managed entity references. Map
compaction can change row indices while identity stays the same. A deferred
load checks the same controller until both the player and the scene are
released, then revalidates the hand binding and the ordinary load conditions.
The [early exit check](Native/CollisionViewer/src/player_state_sync_cancel.h)
accepts a matching live participant or a later spawn with no conflicting ID
in the snapshot. Releasing a scene grants no right to move, delete or apply
health to an unmatched actor. Waiting state belongs to the session.
After a native abort the session retains only identities for the live target
and the controller's temporary models until release. The game callback resolves
each one again, restores model visibility through the engine and checks the
result before placement. Delayed model removal stays with the engine.
The controller may own a visible model of its own.

The [population planner](Native/CollisionViewer/src/player_state_population.h)
compares ordinary worlds by unique managed identity, pool and birth time.
It can suspend a later spawn or resume a suspended incarnation. A joint
entry can request its own participant. The [live adapter](Native/CollisionViewer/src/player_state_population_live.h)
validates native bindings for the group and rebinds before each operation.
The session retains only value identities while waiting for the engine to
attach or detach the same physics bodies. A failed read is inconclusive.
A failure before commit attempts to reverse submitted operations. World
rows carry the inactive state through the existing transfer codec. Objects
remain registered. The planner cannot rebuild a destroyed actor or its events.

The development module captures a
stable joint graph in a dedicated slot. Its [entry reader](Native/CollisionViewer/src/player_state_sync_start.h)
resolves the saved interaction against the same living actor and checks
the engine's new controller before binding an empty cast. The runtime
calls the single-player engine on the game thread. The session only
keeps the request number, controller ID and birth tick while awaiting
the first stable update. [Role matching](Native/CollisionViewer/src/player_state_sync_reentry.h)
pairs the saved phase with the new event histories. Neither temporary
model pointers nor an in-flight start cross module replacement. A scene
slot does not recreate missing actors or undo world events.

The session verifies the primary item, the temporary hand owner and the
return item independently. A verified forward seek can stop just before
the next marker for normal engine processing. Pending command ownership
expires on a conflicting live press, a mode change, a clock gap or a new
request. The [blend observer](Native/CollisionViewer/src/player_state_blend_observer.h)
only reports MD6 decoding commands and never supplies pose data to a restore.

The host embeds a local directory (by default
under the checkout) and a public key. An atomic local
ticket selects a digest-named module. The host verifies its signature and hash
before loading the new image and checks the ABI before handing off slots.
The resident layer owns image swaps. The tool does not update an
existing game from outside the game process. See [local builds](BUILD.md).

## Native scene and rendering boundary

[vulkan_layer.cpp](Native/CollisionViewer/src/vulkan_layer.cpp) is the native
composition point and Vulkan adapter. Scene preparation already runs through
[runtime_scene.h](Native/CollisionViewer/src/runtime_scene.h); the renderer consumes
completed snapshots. Spatial indexing/BVH and geometry caching already exist.

[viewer_settings_parser.h](Native/CollisionViewer/src/viewer_settings_parser.h)
interprets textual scale, color, opacity and bounded animation keys without I/O
or mutable settings state. The native settings bridge retains Win32 INI reads,
polling, key-specific defaults and the order of application and publication.
An invalid value therefore keeps its existing caller-specific behavior.

[scene_model.h](Native/CollisionViewer/src/scene_model.h) and
[entity_identity.h](Native/CollisionViewer/src/entity_identity.h) own shared scene
and identity values without Windows, Vulkan or memory-reading dependencies.
Readers and renderers use those same types; fixtures do not maintain copied DTOs.

[game_timer_model.h](Native/CollisionViewer/src/game_timer_model.h) owns published
timer values and the scaled game-time domain. [game_timer_math.h](Native/CollisionViewer/src/game_timer_math.h)
receives numeric observations and calculates remaining time, current-clip deadlines
and charge queues without Windows, Vulkan or a process reader. Both native integer
truncations and the order of float operations follow the original calculations.
`game_timers.h` retains reflection/profile guards and memory capture; unavailable
data stays distinct from a ready or expired timer. Standalone math fixtures and
the existing reader/integration fixtures protect these separate responsibilities.

[enemy_telemetry_model.h](Native/CollisionViewer/src/enemy_telemetry_model.h) owns
published enemy observations, including identity and known/unavailable flags.
[enemy_bar_math.h](Native/CollisionViewer/src/enemy_bar_math.h) owns phase-health
conversion and family-specific anchor heights. Both compile without Windows,
Vulkan or memory readers. Layout resolution, guarded memory reads and capture
remain in the telemetry adapters; the value model does not infer missing data.

[level_identity.h](Native/CollisionViewer/src/level_identity.h) owns the map/world/name
identity shared by runtime observations. The finisher contracts live in
[sync_geometry_model.h](Native/CollisionViewer/src/sync_geometry_model.h) and
[sync_target_model.h](Native/CollisionViewer/src/sync_target_model.h). A target frame
owns sampled values and shares immutable prepared geometry; its declaration does
not import readers, geometry algorithms, Windows or Vulkan. Those consumers include
the owning contracts explicitly.

[sync_target_reader.h](Native/CollisionViewer/src/sync_target_reader.h) owns guarded
target acquisition and sampling, caches, retained capture state and the bounded retry.
It borrows settings slots from its longer-lived composition owner and loads them
inside each attempt. Animation/guidance selection and HUD publication remain outside
this reader.
[reflection_schema.h](Native/CollisionViewer/src/reflection_schema.h) owns shared
schema values and borrowed lookup results; graph readers and workers remain in
their adapter. [vector_math.h](Native/CollisionViewer/src/vector_math.h) owns the
existing shared value operations without importing a motion reader or renderer.

[sync_target_guidance.h](Native/CollisionViewer/src/sync_target_guidance.h) owns
selection, aim scopes, prepared guides and feedback from explicit frame values.
Its automatic-selection state belongs to the level/target selection operation.
Rule pointers borrow the caller's frame; prepared geometry uses the frame's shared
ownership. This boundary imports neither process readers nor mutable draw caches.

[sync_target_presentation.h](Native/CollisionViewer/src/sync_target_presentation.h)
prepares text, bounded candidate-name windows and vertices from sampled values.
Candidate windows own copied names and use a caller-provided 64-bit millisecond
clock. `SyncTargetHud`, draw-time refresh and the single published frame remain
together in `sync_target_preview.h`, which coordinates the live session.

[spatial_index.h](Native/CollisionViewer/src/spatial_index.h) owns the index result
and construction algorithm. It receives bounds explicitly and does not depend on
Vulkan, game memory, IPC or `Mesh`. Scene owners adapt their data once, then retain
the resulting index. Renderer and projectile operations consume that owned result.

[camera_model.h](Native/CollisionViewer/src/camera_model.h) owns the camera value
and protects its 76-byte layout; `game_camera.h` owns reading it from the verified
game layout. [view_geometry.h](Native/CollisionViewer/src/view_geometry.h) receives
that camera and scene bounds explicitly and owns visibility, range, screen-center
priority and candidate ordering. Its camera and candidate mesh pointers are
borrowed for the caller's operation, not retained scene ownership.

[volume_outline_geometry.h](Native/CollisionViewer/src/volume_outline_geometry.h)
builds solid, historical-dash or shared-projectile outline segments from explicit
world endpoints and RGBA values. It appends scene-model vertices without retaining
geometry or reading rendering state. The composition point still selects endpoints,
owns caches and draw buffers, and updates counters.

[volume_inspector.h](Native/CollisionViewer/src/volume_inspector.h) selects the
nearest exact surface from those candidates. [volume_history.h](Native/CollisionViewer/src/volume_history.h)
owns retained volume generations and their geometry lifetime; its clock is an
explicit 64-bit millisecond value. These headers compile in standalone fixtures
without Windows, Vulkan or `vulkan_layer.cpp`. Their consumers include the owning
headers explicitly rather than relying on earlier definitions in that file.

Other native implementation headers still share one translation unit and some
include-order contracts. This is a real limitation, not an independent-library
architecture. Extract cohesive types and operations with standalone fixtures;
do not split the file at arbitrary line counts or introduce a second copy of state.

## Compatibility and behavior preservation

Game identity is checked before feature-specific offsets, instruction layouts or
ABI assumptions are used. General build recognition does not mean every hook is
available. An unknown layout leaves that feature unavailable.

Compatibility knowledge currently has multiple owners: managed executable
identities, `Assets/game-profiles.json`, native profiles and specialized hook/ABI
layouts. A patch change must check all affected consumers and their validation
evidence. Do not replace these checks with a guessed common offset table.

Preserve child-process-only launch configuration, target verification, firewall
checks, Steam ordering, saved formats and existing protocol identity checks during
refactors. Keep vendored Vulkan headers, generated font/shader data and historical
research evidence separate from application code cleanup.

## Executable installations and entity source

`Configuration/GameInstallation.cs` stores installation identities, names and
the selected profile in the main preferences. `Game/GameInstallationProfiles.cs`
coordinates selection and uses `GameExecutableInfo` for version detection. The
legacy `GameExecutablePath` remains a compatibility mirror of the selection.
Presentation synchronizes the selected path into the existing HUD monitor; game
launch and process attachment use that same selection. Stored version labels
never authorize a hook or replace the existing executable/layout guards.

`Game/AltTabDossierPolicy.cs` owns the optional focus-transition policy with an
explicit clock. `Game/GameDossierInputWorkaround.cs` is its Windows adapter,
polled by the verified game monitor. The setting defaults off; Windows 11
gameplay verification remains required.

`ai_freeze_cvar_gate.h` owns captured process-global AI settings and grouped
acquisition/restoration. `ai_freeze_profiles.h` supplies separately audited native
thinking/physics gates, canonical cvar globals and setter identities for the 22
recognized retail images. `ai_freeze_code.h` checks bounded acquisition/release
fingerprints through an explicit reader; `ai_freeze.h` coordinates those guards,
canonical bindings and the setter ABI. It changes the
engine settings only through the normal setter on the game callback; it does not
write actor state or call script-freeze/physics-wake functions. Acquiring requires
fresh advancing gameplay observations. The reflected flame-belch field must
match the existing version-specific scaled-clock caller; its offset is not a
retail-1.1 constant. Releasing process-global configuration
also works during pause/loading, without dereferencing old map entities. Native
console dispatch only queues requests or a fresh read-only query.

`TransientAiFreezeCvar` owns the native process-local boolean `labplus_ai_freeze`
outside the saved-setting catalogue and companion pipe. Engine `toggle` and
binds change requested state; the AI owner separately reports observed, pending
and failed state. Frame polling precedes acquisition and guarded feedback follows
it, without overwriting newer native input. There is no native archive flag or
preference-file persistence. `labplus_ai_freeze_status` requests detailed current
and original values. Foreign bindings withhold control and request restoration.

Entity Links supplies SVG through the plot's optional vector projection, retaining
the existing generic pointer contract. `Game/EntityTextDocument.cs` indexes exact
authored declarations without I/O. `Game/LevelEntitySource.cs` reads bounded
installation files/archives and uses that installation's Oodle library without
redistributing it. `EntityGraphForm` owns graph selection and supplies immutable
`EntityFileContext` values to one separately opened `EntityFileForm`. The file
window owns asynchronous source reads, cancellation, installation/process/map
identity, search, manual-source choice and source viewport. Closing it releases
its document and work; reopening binds the graph's current context to new controls.
Closing the graph disposes its file window. The browser
receives bounded line windows and requests scrolling through `UiSourceText`; it
does not read game files. Missing or ambiguous source data never produces an
approximate entity highlight.

`Game/EntityTextSearch.cs` searches immutable source text independently of the
parser and visible window. The screen-owned `EntitySourceSearch` owns query,
cursor, cancellation and debounced worker lifetime. It keeps an exact whole-file
count and first/last/current offsets rather than an array of every match. Only
bounded visible highlights cross `UiSourceText`; document identities reject late
worker results and retired browser input. Search and source-height controls have
no global keyboard shortcut.

`EntityFileForm` opts its `UiSourceText` into `FillAvailableHeight`: its viewport
uses the parent window's remaining area and exposes no independent height grip.
Browser resize observations request bounded line windows (normally 220, at most
1,024 lines) without writing a second viewport-height model or settings. Manual
height remains available to other source controls that do not opt into this mode.
The file window owns its fixed documentation-link action; the browser supplies
no destination URL for that action.

The inspector keeps a separate copied last-hit observation for graph consumers;
its ordinary HUD selection remains fresh. Graph publication revalidates the
retained address, id, generation, class and map/world against the current graph.
The optional V1 selection provenance distinguishes `crosshair` from
`last-observed`, while the parser still accepts older ten-field snapshots.
Full-chain node navigation preserves the existing layout anchor and transform;
selection changes do not imply Fit.

Entity Links opts into `UiSplit.BrowserResizableSplitter`. Its bounded pixel
width belongs to that split's screen lifetime; browser resize/drag messages
cannot resize an unrelated or retired split. Its entity list fills the workspace,
and the reference table fills the remaining height below the independently sized
graph. Other tables retain their manual height policy.

See [the feedback acceptance record](docs/user-feedback-acceptance.md) for the
change's evidence and outstanding gameplay checks.

## Acceptance evidence

Existing live LAB windows use the 100 ms `UiRefreshCadence` target and publish
completed reads directly through their workspace. Their busy guards prevent
overlapping reads; the generic workspace fallback is not the delivery clock.
`ProtectedCvarSampler` owns a serial 100 ms start-to-start current-value read,
including read cost, with 500 ms failure backoff and cancellation before late
publication. `ProtectedCvarMonitor` retains its independent five-second registry
cache. Existing active-encounter capture/HUD formatting and the lighting setting
poll use 100 ms intervals. Collision Viewer discovery and geometry schedules
retain their existing cadence. These are polling targets, not a game-latency or
frame-rate guarantee.

Architecture fixtures protect managed dependency direction; behavioral fixtures
protect settings, lifetime, profiles and protocols. Standalone native fixtures
protect extracted computations; browser previews cover real event transport and
layout. [Performance measurements](docs/performance.md) record their workload and
limits. None of these substitutes for real-game and per-patch acceptance.
