# Live patch acceptance

This record separates executable-image checks from actual game sessions. It does
not approve merging the refactoring stack into `main` or publishing a release.

On 2026-12-07 the maintainer excluded further in-game version checks from this
task. This record preserves the completed observations and their coverage gaps.

## Available evidence

| Version | Executable image | Actual game session |
| --- | --- | --- |
| 1.1 | Passed existing identity/layout checks | Exultia: Viewer/HUD, pause/reconnect, before/after performance and memory observations recorded in [PR #6](https://github.com/IlyaTsyganov/LAB-Plus/pull/6), [PR #7](https://github.com/IlyaTsyganov/LAB-Plus/pull/7) and the [memory report](benchmarks/memory-investigation.json). |
| 3.1 | Passed existing identity/layout checks | Exultia: Filled Viewer at 80 metres, HUD-adapter checks and 181/181 ready camera samples over three minutes passed. Original user data was restored and verified after the test. |
| 6.66 Rev 3.2 | Passed existing identity/layout checks | Exultia: two observed runs passed after one unexplained exit; see below. Full acceptance remains open. |
| 5.1, 6.66 Rev 2.2, 6.66 Rev 3 | Passed existing identity/layout checks | Not exercised; further in-game checks were excluded from the task on 2026-12-07. |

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

## 3.1 on 2026-12-07

The same package loaded Exultia using a temporary copy of the pre-6.66 profile and
saves. The [3.1 report](benchmarks/live-patch-3.1.json) records the executable and
package identities. Filled geometry at 80 metres and the LAB indicator were
observed on screen. Existing HUD-adapter checks passed before and after the
observation. All 181 read-only camera samples over 180.009 seconds reported ready,
stable gameplay and a valid camera; the game remained running.

The scene contained 170,535 collision instances, 34,004 unique geometries and
10,984,597 triangles, with zero unsupported geometries. This checks the observed
scene and adapters; it does not establish every feature, other maps, endurance or
comparative performance.

In both the initial 6.66 preparation and this 3.1 preparation, a cold Steam start
exceeded the launcher's 30-second readiness budget. The displayed error allowed a
retry; launching after Steam became ready succeeded. This startup limitation is
separate from the 6.66 game-process exit after level loading.

## Save handling and verification limits

All installed versions use the same Steam AppID and save tree. Isolating LAB's
settings does not isolate game saves. Before switching versions, the game, LAB
and Steam were closed; the complete game save tree and shared game-data folder
were copied and verified against SHA-256 manifests. Steam Cloud was confirmed off
by the existing read-only check. Private logs, snapshots and paths remain under
ignored `build/patch-live`.

The later 3.1 test used an explicitly authorized temporary directory switch.
A fresh return snapshot was verified after the pause. The current directories
were preserved intact, then the original test copy became active. With the game,
LAB and Steam closed again, the full test result was retained separately and the
preserved directories returned to their original locations. All 189 files matched
the return snapshot by size and SHA-256. Artificial filesystem fixtures checked
hidden-file copying, roundtrip preservation, rejection of a changed active tree
and rollback after a failed second-directory installation in both directions.

The 3.1 session was the last game session in this task. The prepared 5.1 LAB
settings were not used to launch the game or switch its save data. No further
game launches or save switches are scheduled. An untested patch's image/fixture
result remains distinct from live acceptance.

If the unexplained exit is revisited in a separately authorized investigation,
capture the failing stack and module before changing code. The current record
does not identify a reproducible fault in an owning component.
