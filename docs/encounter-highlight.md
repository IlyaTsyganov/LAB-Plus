# Selected encounter trigger outline

Encounter trigger discovery and the selected world outline have their own
`EncounterTriggerHighlightSession` and native `EncounterHighlightBridge`.
They do not change Collision Viewer settings, the crosshair volume selection,
Level State highlights or trigger activation. Inspecting a manager only requests
discovery; **Show in world** explicitly acquires the selected outline.

The initial reader supports the audited retail 1.1 profile. It reads six typed
manager lists: pre-combat, commit, exit, user flag, combat grouping and ambient
AI audio. A copied row proves a current runtime association. A matching authored
entity declaration is a separate source binding and does not authorize an outline.

Resolution checks the current world, manager and target scene ID/generation,
class ancestry, removal state, cached/serialized managed tokens, and the engine's
independent map token and pointer tables. Scene IDs are not managed spawn tokens.
List contents and selected association are checked again after capture. Geometry
uses reflected physics and world bounds, a matching physics map, validated
Havok physics ancestry and repeated pointer/bounds reads. Missing, degenerate,
nonfinite or excessive coordinates remain unavailable.

This implementation draws **Bounds only**: twelve edges of the current world
AABB. It does not claim an exact trigger surface. The acknowledgement explicitly
reports `bounds` or `none`; no fabricated default box is used. A selected-only
render lease works while Collision Viewer is off without starting a complete
world or volume scan. The renderer rechecks current level and entity identities.
The prepared frame expires after 350 ms; requests expire after three seconds.
Menus and loading retain the renderer's normal gameplay visibility rules.

## Independent ownership and protocol

Each session creates a random owner token and monotonic selection revision. The
request and acknowledgement echo PID, map/world, manager and target identities.
Only acknowledgements matching the complete current selection are accepted.
`IsCurrent` also protects an asynchronously delivered result after a newer action.
Discovery and selected-target observations use 100 ms exchanges; neither the
native worker nor managed refresh queues overlapping work indefinitely.

Requests use `encounter-highlight-{pid}.request`:

```text
#LABPLUS_ENCOUNTER_HIGHLIGHT_REQUEST_V1 PID epoch token revision inspect|pin map world managerId managerGeneration targetId targetGeneration targetClass
```

Fields are tab-separated. Inspect requests have zero target fields and an empty
target class. The native acknowledgement uses
`encounter-highlight-{pid}.tsv`; its header is marker, PID, epoch, token, revision,
status, map, world, manager ID/generation, target ID/generation/class, geometry,
detail and unavailable count. `T` rows carry role, reflected reference field,
scene ID/generation, name, class, geometry and availability. At most 256 rows are
published; an unavailable count makes bounded or incomplete discovery explicit.

Native statuses are `inspected`, `ready`, `unavailable`, `unsupported` and
`loading`. Only `ready` carries drawable bounds. Managed `owner_lost` means
another selection owns the channel: background renewal cannot take it over.
A new explicit selection can acquire it. Cleanup deletes only its exact owner
token and retired-revision ceiling; this also retires an older owned request
when its replacement never reached disk. Old cleanup cannot remove a newer pin. Process changes
retire the previous process request. Disposal queues cleanup without blocking
the UI, and expiry remains a fallback if the companion exits abruptly.

## Checks and limits

The standalone native model fixture checks the request scope, TTL, malformed
input, explicit approximation and the exact twelve-edge payload. The production
memory-reader fixture uses synthetic Win32 memory to check live association,
equal stale managed tokens, scene-generation reuse, removal, world changes and
degenerate bounds. Managed Launcher checks cover owner replacement, late or
foreign acknowledgements, unsupported geometry, revision/freshness checks and
process cleanup. These fixtures do not establish real in-game rendering; the
selected bounds still need a user check in the game with Collision Viewer off.
