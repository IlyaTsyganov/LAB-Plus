# Encounter Inspector

Encounter Inspector is a separate nonmodal desktop window opened for a selected
manager in **Active encounters**. Its three sources have different meanings:

- **Authored scenario:** the exact `idEncounterManager` declaration from the
  selected installation's current-level entity file. Scripts, event calls,
  arguments and source locations describe configuration, not executed history.
- **Runtime observations:** copied, identity-checked commands and actors from
  that manager. The initial command reader supports only the audited retail 1.1
  executable. Unsupported or incomplete data stays explicitly unavailable.
- **Observation history:** actors seen while this inspector session is open.
  It is bounded to 2,048 identities and does not reconstruct earlier combat.

The window uses the ordinary independent taskbar host. Its logical parent owns
accepted-close cleanup; it does not borrow another screen's controls. Changing
the executable, process, map/world or manager identity invalidates the relevant
source and observation context. Closing the window stops requests and owned work.

## Scenario and blockers

The main view is **Scenario + blockers**. Authored source order remains visible
beside observed waits, their AND/OR children and parallel maintain commands.
**Source**, **Actors** and **Triggers** provide the selected details. The source
view retains the complete current-level file, original line numbers, literal
search and the exact selected event span.

An audited execution sidecar records a source event when it is dispatched and
the runtime commands registered synchronously inside it. One source event can
create several commands. The desktop validates the same capture token, time,
world and manager, then compares event index, target, definition, enabled/client
flags and every supported typed argument with the displayed source. Enum values
come from independently guarded retail metadata. This verifies individual
observed events, not the entire future plan. Unknown data, unsupported argument
types or a source mismatch withdraw the corresponding execution mapping.

This is a verified structural match to the displayed program position, not an
immutable pointer back to the original text asset. The supported source format
has explicit counts and contiguous `item[0]` through `item[N-1]` in file order
for scripts, events and arguments. Other indexed layouts remain authored-only.
The audited encounter constructor selects an initializer that preserves event
order; the ordinary timeline initializer's time sort is a different path.
Equal payloads at different supported indices retain distinct observed dispatch
occurrences and logical positions. Unrecognized event controls are not ignored
to obtain an exact match.

Open the inspector before the encounter reaches the events to be observed.
Commands created earlier, unobserved asynchronous registrations and lost bounded
history cannot be retrospectively mapped by name or by subtracting one from a
cursor. A recorded dispatch means issued/observed, not that its effects finished.

**Follow observed waits** reveals a verified blocking wait when the anchor
changes. Manual selection or scrolling pauses following; **Jump to active**
explicitly resumes it. Counter refreshes do not move selection or scroll.
Temporary unavailable mapping suppresses source links and execution markers;
manual authored browsing remains available. A user can pin a chosen wait as a
finish check; the pin is separate from the manager's actual exit state.

**Triggers** lists validated current manager relationships. **Show in world**
pins the selected outline independently of source browsing and crosshair
inspection. The first implementation reports **Bounds only**, not an exact
trigger surface. It never fires, enables or activates the trigger. See the
[outline contract and limitations](encounter-highlight.md).

## Counters and conditions

`maintainAICount` has several different quantities. Its desired AI count is a
concurrent target; `maxAIToRespawn` is a total spawn budget (`-1` is unlimited).
The native `currentCount` field accumulates spawns. It is **not** the number of
living AI. The command's tracked actor list, individually observed actor states,
and unavailable actor reads are shown separately. A tracked-list size alone must
not be relabelled an exact living count.

`waitMaintainComplete` concerns the remaining spawn budget, not the death of all
spawned actors. `stopMaintainingAICount` stops replenishment and does not kill
existing actors. These distinctions follow the
[maintain documentation](https://wiki.eternalmods.com/books/eternal-level-modding/page/maintainaicount)
and [wait documentation](https://wiki.eternalmods.com/books/eternal-level-modding/page/waitmaintaincomplete),
and were independently checked against the retail 1.1 consumers as executable
data. The `waitMulitpleConditions` spelling is used in real entity files.

Blocking waits are highlighted because they explain why a script can be waiting.
There is no verified universal encounter `isEndCondition` flag. In particular,
the fourth `waitAIRemaining` argument is **Disable AI Highlight**, as recorded in
[EntitySlayer's schema](https://github.com/FlavorfulGecko5/EntitySlayer/blob/ff0896d4eb1ed72ae7439ebb9ce079fc59595a26/EntitySlayer_Config.txt#L1037)
and [EntityHero's schema](https://github.com/nopjne/EntityHero/blob/e5c79f50780e0af1e3093f6a87629123b71aecb7/eternalevents.txt#L154).
A wait threshold being met does not prove that the manager has exited. The
[official encounter overview](https://idstudio.idsoftware.com/gameplay/gameplay-framework/encounter-manager/index)
distinguishes starting with Commit from force-ending with Exit.

Runtime `activeScriptCommands` can contain persistent maintain commands alongside
blocking waits. A command disappearing is not a recorded completion event. Native
condition evaluators are not called: some update targets or internal state.
Only verified scalar observations and explicitly labelled threshold comparisons
are used. Script changes, random branches and external AI migration also prevent
assuming that every earlier authored event has executed.

Spawn targets and parent/group declarations describe possible spawn locations
and AI definitions. They do not identify individual live actors. Runtime command
membership is shown only when its typed actor list was actually validated;
matching an actor's class name to an authored spawn call is insufficient.
The runtime label is the observed native command label/group filter; it is not
used to claim an exact match to an authored event's `group_label` argument.

## Death, absence and partial reads

A death requires a validated actor identity and an explicit engine dead flag.
Zero component HP alone is insufficient: a boss can still have a living phase.
Losing the actor from a manager/list or failing a read produces
an unavailable/unobserved state, not a death. Confirmed deaths remain in the
bounded history after corpses leave those lists; a new generation in a reused
entity slot is a different actor. An explicit subsequent living observation can
represent revival. Polling can miss both a short-lived actor and the instant of
its death. Counts therefore describe observations, not a complete kill log.

The history key includes the request token, process, map/world and manager
id/generation. Stale and out-of-order snapshots cannot overwrite fresh history.
No borrowed game pointer is retained by the desktop UI. Missing fields are
nullable/unavailable; they must never silently become zero.

A temporary read failure or unknown context retains the last accepted history
and source with an unavailable label. A positively identified process, manager
or world transition clears those values and requires explicit manager selection
again. On first opening with an unsupported command reader, authored source for
the selected manager/map can still be displayed; it is not labelled a verified
live world state.

## Protocol and ownership

`Game/EncounterInspectorSnapshot.cs` owns the managed boundary and
`Game/EncounterObservationHistory.cs` owns the pure observation history. The
native inspector reader owns reflection/ABI validation and copied captures.
Existing Active Encounters and Invisible Numbers V1 contracts remain unchanged.

An open inspector renews `encounter-inspector-{pid}.request` with:

```text
#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1  pid  epochMs  token  managerId  generation
```

Fields are tab-separated. A token contains 32 lowercase hexadecimal characters.
The request expires after four seconds without renewal. The native response
echoes that token and manager identity, so an old file cannot satisfy another
inspector session. A background publisher atomically replaces
`encounter-inspector-{pid}.tsv` with the copied snapshot. Capture does not invoke
game condition methods, issue console commands or alter encounter state.

The V1 response header has 13 fields: marker, PID, epoch milliseconds, token,
phase, map, map/world identity, manager ID, generation, script index, unavailable
read count, exact manager name and detail. `C` rows carry command identities,
parent relationships, kind/type, nullable counters, flags and a labelled
threshold state. `A` rows carry actor identities, optional command membership,
class/name, nullable HP, observed state and evidence detail. Both readers enforce
bounds (128 command rows, 2,048 actor rows, four-megabyte file), referential
integrity and valid states. The managed boundary also rejects parent cycles.

## Live LAB refresh

The requested acceleration excludes Collision Viewer scheduling. Live LAB
windows (Active Encounters, Encounter Inspector, Invisible Numbers, Finisher
Visualizer and Movement Lab) poll every 100 ms instead of 250 ms and publish a
completed result immediately. They no longer wait for the generic workspace's
additional 250 ms fallback; that fallback remains unchanged for other screens.
Owned busy guards prevent overlapping reads. Source archives and encounter
parsing remain cached by context; file-stamp checks are bounded to once a second.
That static-source maintenance interval does not throttle actor/command values.

Native manager observations and encounter HUD formatting now use 100 ms instead
of 250/200 ms. The new inspector captures at 100 ms; its request/publication worker
already uses 100 ms. Invisible Numbers already samples/publishes at 100 ms,
player pose and sync HUD callbacks already run per frame, movement capture uses
50 ms and support-plane HUD text uses 100 ms. Those faster paths are preserved.
LAB's separate lighting-control poll changes from 200 to 100 ms.

Protected-cvar current values for Debug HUD change from a 500 ms polling interval
to a 100 ms start-to-start target, including read cost. The sampler publishes a
completed immutable page immediately, coalesces unchanged pages, never overlaps
reads and never queues catch-up reads after a slow sample. Failures withdraw stale
rows, retain a 500 ms retry backoff and log once per failure streak. Registry/name
discovery remains cached for five seconds or invalidated by registry changes.
Cancellation suppresses a late result. Existing HUD session consumption is 50 ms.

Collision geometry, volume inspector, Entity Links, catalogue discovery, the
shared Viewer INI poll, game-clock calculations, stale-data leases and save/Steam
timeouts keep their previous schedules. Shared Viewer settings delivery can still
take up to its existing 250 ms polling interval; that is separate from ongoing
native value sampling. No end-to-end 100 ms guarantee is claimed.

An isolated real WebView check stopped the generic presenter timer and measured
12 TSV-publication-to-visible-DOM updates: mean 109.6 ms, maximum 122.6 ms. These
figures include the probe, file read and browser transport, and do not measure
retail gameplay latency or FPS. Real-game performance remains an acceptance check.

## Verification boundary

The reproducible read-only executable audit is:

```powershell
python Tools/PatchAudit/verify_encounter_inspector_profile.py '<retail-1.1-exe>' --self-test
```

It requires the exact audited retail 1.1 image, checks reflected fields and RTTI,
checks six condition/spawn consumer fingerprints and two managed-reference
getter/resolver fingerprints used at runtime, rejects private corrupted
copies, and verifies that ASLR relocation targets do not overlap hash regions.
The guarded consumers cover maintain debug/count/spawn behaviour, remaining-AI
waits, kill-count waits, remaining maintain budget and AND/OR waits. No engine
function is invoked. The runtime reader also bounds total actor-reference visits
to 8,192 per capture, including invalid/null references; exhaustion is partial
data and cannot imply an empty or completed encounter.

Equal cached `spawnId` and `serializedSpawnId` values alone are insufficient to
prove membership after address reuse. The reader independently checks the exact
current-map token and pointer tables using the reflected object number, following
the audited native getter/resolver operands. Actor and owner references are
rechecked before publication. No packed token bits are guessed, and scene IDs
are not assumed to be interchangeable with those tokens. A read-only live-map
probe checked table relationships for 100 objects; it observed no nonnull
encounter actor links and is not a combat test. Synthetic fixtures deliberately
keep scene IDs and tokens different and reject equal-but-stale cached tokens.

Protocol/history fixtures use synthetic snapshots and isolated request files.
Source parser fixtures use synthetic declarations; installation probes read
existing archives without changing them or exporting game assets. Browser
previews use isolated preferences and snapshots. None of those checks starts a
game or proves live command lifetime, event coverage or gameplay behaviour.

The final acceptance record and PR distinguish rebuilt fixtures, executable-image
audits, browser checks and user gameplay acceptance. Real retail 1.1 combat
verification remains required before treating the inspector as game-tested.
Other supported launch versions do not inherit retail 1.1 command compatibility.
