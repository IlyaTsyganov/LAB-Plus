# Live patch acceptance

This record separates executable-image checks from actual game sessions. It does
not approve merging the refactoring stack into `main` or publishing a release.

## Available evidence

| Version | Executable image | Actual game session |
| --- | --- | --- |
| 1.1 | Passed existing identity/layout checks | Exultia: Viewer/HUD, pause/reconnect, before/after performance and memory observations recorded in [PR #6](https://github.com/IlyaTsyganov/LAB-Plus/pull/6), [PR #7](https://github.com/IlyaTsyganov/LAB-Plus/pull/7) and the [memory report](benchmarks/memory-investigation.json). |
| 6.66 Rev 3.2 | Passed existing identity/layout checks | Exultia: two observed runs passed after one unexplained exit; see below. Full acceptance remains open. |
| 3.1, 5.1, 6.66 Rev 2.2, 6.66 Rev 3 | Passed existing identity/layout checks | Not yet exercised in this acceptance stage. |

The [image report](benchmarks/available-patch-images.json) records the exact scope
and revision of those checks. Synthetic fixtures for other supported profiles do
not establish live compatibility with those games.

## 6.66 Rev 3.2 on 2026-12-02

The tested application package was built from `e8068770`. The later `20b8109`
revision adds memory fixtures and documentation without production-code changes.
The [structured report](benchmarks/live-patch-acceptance.json) records identities,
observations and limitations.

All three launches used the same package and settings: Filled Viewer at 80 metres,
world collision/triggers/invisible walls enabled, HUD speedometers configured on.
The game contained an existing M347h00k `XINPUT1_3.dll`. Its startup notification
reported a missing `locate_resourcelist_add_entry` pattern. The mod was not changed.

| Run | Result |
| --- | --- |
| Initial launch | The user reported an exit after Exultia appeared. The native log ended after `Level changed`, before a confirmed first draw or completed physics scene. No crash dump was obtained. |
| Repeat with Microsoft CDB | Scene loaded; 180.446 seconds of process observation completed without an exit or captured first/second-chance access violation. Camera and existing HUD-adapter checks passed before and after the observation. The game was then closed deliberately; CDB recorded exit code 0. |
| Repeat without CDB | 181 read-only camera samples over 180.015 seconds all reported a ready, stable, visible gameplay state and valid camera. The game remained running; the HUD-adapter check passed afterwards. |

The repeated launches prepared 170,770 collision instances, 34,033 unique
geometries and 11,027,058 triangles, with zero unsupported geometries. Filled
geometry and the LAB indicator were observed on screen; the native log confirmed
ongoing drawing. The HUD helper checks adapter identity, command registration and
leases; it does not prove every individual speed value or every overlay feature.

The first exit is **unexplained**, not fixed. Its final log line does not identify
the faulting thread or module. Neither a later successful launch nor the MH
notification proves the cause. CDB's automatic capture covered access violations;
this is not evidence that every kind of failure was monitored. These sessions are
compatibility observations, not comparative FPS measurements or an endurance test.

## Save handling and remaining work

All installed versions use the same Steam AppID and save tree. Isolating LAB's
settings does not isolate game saves. Before switching versions, the game, LAB
and Steam were closed; the complete game save tree and shared game-data folder
were copied and verified against SHA-256 manifests. Steam Cloud was confirmed off
by the existing read-only check. No save rollback or mod replacement was performed.
Private logs, snapshots and paths remain under ignored `build/patch-live`.

Before testing an older patch, preserve its compatible profile/save state and
decide how it will be isolated from the newer game's writes. Do not silently
restore or downgrade the user's shared saves. Complete the other available live
patch checks after that preparation.

If the exit recurs, capture the failing stack and module, then compare the same
scene/settings/mods with the prepared baseline. Change the owning component only
after identifying a reproducible failure; retain the executable and ABI guards.
