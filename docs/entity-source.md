# Entity Links: vector graph and level source

Entity Links projects its graph as SVG paths, rectangles and text. The browser
receives no embedded bitmap for this plot. Existing cursor-anchored zoom,
right-button pan, node selection and Fit graph retain the same world coordinates.
Other research plots keep their existing rendering contracts.

Each vertex shows its complete entity name and class on separate lines. The
frame width follows measured label width, and column spacing follows the widest
node in that column. No per-node clipping or ellipsis hides label text. Very wide
graphs can be explored with pan/zoom or explicitly fitted to the viewport.

The graph viewport fills available width and has a draggable, keyboard-accessible
height grip (180–1200 CSS pixels). Arrow keys resize it; Home/End select its
limits. Changing viewport or window dimensions preserves the graph's zoom, pan
and node dimensions. SVG pixels stay CSS pixels instead of stretching an old
viewBox to a different width. Fit graph explicitly recalculates the view.
The entity list fills the available Entity Links window height and keeps its own
scrollbars. The reference table fills the remaining space below the graph; it
keeps column-width grips, while its height follows the window. Increasing the
graph's own height gives the table less space. If the window is too short for the
graph and the table's 112-pixel minimum, the workspace scrolls rather than hiding
rows or shrinking graph contents.

A vertical separator changes the list width by dragging left/right, or with
Left/Right/Home/End while focused. The list and detail pane have minimum widths
of 220 and 320 CSS pixels. Width stays with the open window across snapshot
updates and outer resizes. This is an explicit opt-in split contract: other
tool-window splits keep their previous layout. Resize observers, pending updates
and captured drag listeners are released when the split leaves its owner tree.
Changing window, list or table dimensions preserves graph zoom, pan and node size.

The **Adjacent links** view keeps the selected entity's immediate incoming and
outgoing neighbors. **Full logic chain** follows the entire connected component
of observed references in both directions. Strongly connected components place
cycles together; shared nodes appear once, and arrows retain their actual
direction. Parallel fields share an arrow while retaining their field evidence.
Only observed references are shown: the native walker does not distinguish
execution links from structural or owner pointers. For example, `owners[0]`
is an existing verified trigger-to-encounter relationship, so excluding every
owner field would also remove relevant links. The UI states this boundary and
does not claim that reference connectivity proves script execution or causality.

The chain displays at most 200 nodes and 800 reference fields. Breadth-first
admission retains the selected node and nearest connected hops before more
distant fanout. Visible counts show displayed/connected totals and `LIMITED`
when a display or native scan limit applies. A structural hub can exhaust that
budget; the view then explicitly shows a partial observed chain. Zoom, pan,
Fit graph and selecting another entity remain available in either mode.
Clicking a displayed Full logic chain vertex preserves zoom, pan, node positions
and the original capped admission root; only selection, details and source change.

The **Entity file** toolbar button opens or activates one separate Entity File
window for the current Entity Links window. Source controls are created and owned
by that window; they are not moved between screens. It reads
`maps/<current map>.entities` from the selected game installation and displays
the original text through bounded virtual windows (normally 220 lines, up to
1,024 lines for a tall viewport), with line numbers and full-file scrolling.
The document stays in the Game-owned
source adapter/model; browser code renders literal text and requests viewports.
It does not read files, write settings or interpret entity text as HTML.

The documentation notice links to the [DOOM Eternal Modding Wiki](https://wiki.eternalmods.com/)
and tells the user to search for the entity's class name to learn about its
parameters. The action uses the fixed wiki homepage in the system browser and
reports an opening failure through the existing dialog pattern.

Graph/inspector selection changes update that open file window through an
immutable process/installation/map/world/entity context. The exact declaration
is highlighted and scrolled into view without opening a second copy of the
window. Closing Entity File cancels its reads/searches and retires its controls;
opening it again creates a fresh screen bound to the graph's current selection.
Closing Entity Links also disposes its file window. Process/map/installation
changes cancel old work and clear or replace the document before a late result
can appear. An unavailable current context is labelled as the last known source.

The source has a permanently visible literal search field, a Match case checkbox,
Previous/Next buttons and a match counter. Search covers the complete raw file,
including comments and strings, using ordinal comparisons; it does not change the
exact selected-entity highlight. Navigation wraps through every occurrence,
including beyond 20,000 matches. A debounced, cancellable worker counts and finds
matches without copying all offsets into memory. Only the visible source window
is projected; at most 2,000 visible highlight segments are supplied, with an
explicit notice if that display limit applies. The current match is always marked.
Replacing the document or closing the screen cancels old work, and messages from
retired document/control identities cannot update the new source. There are no
search keyboard shortcuts or hidden search panels.

The source viewport fills the remaining width and height of Entity File. It has
no independent height grip. Resizing the window or changing display scale
changes the visible area without changing the document, search or exact entity
highlight. A 160-pixel minimum keeps the source readable; very short windows
scroll the surrounding controls. A resize observer requests only missing visible
lines, with bounded buffers, and never writes a competing viewport-height model.
Manual source choice and search stay with the open file window across
same-context reloads; they are not persisted across close/reopen or saved to
game/application settings. Retiring the control cancels its debounce timers and
disconnects its viewport observer.

With Follow crosshair enabled, the volume inspector's exact graph key selects
the corresponding entity. A highlight requires one unique `entityDef` name and
the same declared/runtime class. The outer entity block is highlighted and
scrolled into view. Strings, comments, reference fields, substring matches,
duplicate names and class mismatches cannot select a declaration. A no-hit does
not erase the last observed volume, including on the foreground/Alt-Tab boundary.
The native graph keeps its own copied last-valid observation between graph
samples; the live HUD and bookmark selection remain separate. A retained hit
must still match a fresh current-map node's address, ID, generation and class.
The transport distinguishes `crosshair` from `last-observed`; legacy ten-column
headers remain readable. The graph and associated source stay available while
snapshots are stale or unavailable, explicitly labelled as a last observation.
An ambiguous loading/read failure alone cannot prove a new world. Confirmed
entity absence and known world/map/process/installation changes retire obsolete
identities. Manual selection and Go to selected entity remain available.
Disabling the inspector clears its native last-hit mailbox. An already open
Entity Links window may still show its previously observed, current-map node
as **Last observed volume**, never as a new/current crosshair hit. This window
history ends with that window; no managed selection is persisted across reopen.

## Installation adapter and asset selection

The adapter checks the exact meathook override path under `overrides/maps/`,
then the current map's `.resources` references from `base/packagemapspec.json`.
It reads only the archive tables and requested payload, with bounded ranges.
The supported IDCL table versions are 12 and 13.

Package order alone cannot select the active asset. The adapter reads
`generated/buildgame/container.mask` inside `meta.resources`, identifies each
archive by FarmHash64 of its metadata, and tests the asset's exact entry bit.
Disabled entries are excluded. If mods enable duplicates, the first matching
archive in the package specification's `files` array has priority. Numeric
`_patch` suffixes do not determine order. Missing masks, unknown metadata hashes,
all-disabled assets, invalid data and unresolved ties stay explicitly unavailable.
Corruption does not silently select an older source.

The format/selection evidence is documented by the
[container-mask research notes](https://wiki.eternalmods.com/books/eternal-reverse-engineering-file-formats/page/containermask),
[archive structures and hashing implementation](https://github.com/FlavorfulGecko5/EntityAtlan/blob/3703ac45f2b914217d6b5f404bf756fdb4a72907/common/src/archives/ResourceStructs.cpp),
and [EternalResourceExtractor](https://github.com/brunoanc/EternalResourceExtractor/blob/main/extract.cpp).
The managed metadata hash adapts Google's stable `farmhashna` algorithm; its
[MIT notice](../Assets/licenses/farmhash-MIT.txt) is included in runtime packages.

Compressed archive payloads and the inner entity envelope use
`OodleLZ_Decompress` from the selected installation's absolute
`oo2core_8_win64.dll` path. Dependency lookup is restricted to that DLL's directory
and Windows system libraries. The handle is released after decoding; no Oodle
binary is redistributed. Missing/failed decoding returns an unavailable result.

The document identity includes executable path, process, runtime map and world
identity. File stamps cover source paths, package metadata, archives, container
mask and the decoding library. Changes clear the old document and trigger a new
read. A result is published only if its context and source stamps still match.
Closing cancels pending work; late results cannot revive the screen. Retired
document scroll messages are ignored.

## Limits

This is installation source text, **not a live runtime dump**. Runtime-spawned
entities, modified runtime state and changes made after a map was loaded can
differ from disk. Exact name/class correspondence locates a declaration; it does
not claim the source text contains the entity's current memory state.

Open extracted `.entities` accepts a file whose basename matches the current
map. The UI explicitly identifies it as manually selected: the user must verify
its map and installation. This fallback does not claim that a basename proves
the file is the game's active source. Changes and Reload source retain that
choice for the same map/installation; Use installation source explicitly switches
back. A context change clears the manual choice. An arbitrary extracted file
placed in `base/maps/` is not automatically preferred over verified archives.

Payload/metadata reads are limited to 64 MiB, package JSON to 16 MiB, text to
one million lines and a line to 16,384 characters. Unsupported binary encoding,
oversized data and malformed/partial text produce explicit unavailability.
No game, archive, override or save file is written.

## Verification on 2026-12-08

Launcher fixtures cover lexical structure, comments/strings, exact identity,
ambiguous declarations, class scope, bounded windows, malformed files, archive
range validation, container-mask overrides, package priority, cancellation and
installation/map/file changes. Screen-state fixtures cover read-only source
projection, document identity and rejected retired scroll input.

The real WebView scenario uses fictional entities and an isolated installation.
It checks SVG paths/text without embedded raster content, zoom, literal text,
exact highlight/scroll, navigation through the full virtual document and clearing
on map, installation, missing-file and process changes. Screenshots cover the
source selection and vector graph at 100%, 125% and 150% browser scale.
The browser scenario also checks the two graph modes, a third-hop relay and
cycle without duplicated boxes, plus manual-file reload/change/missing/recovery.
Pure projection fixtures cover transitive reachability, SCC layers, shared nodes,
parallel fields, self-cycles, stable node/edge reordering and both display limits.
Follow-policy fixtures preserve no-hit/unknown-focus observations and distinguish
them from confirmed entity/world/process changes. The real browser check
measures complete SVG label extents and resizes the viewport with outer-window,
pointer-drag and keyboard actions without changing its transform or node size.
It also clicks full-chain nodes after zoom/pan, checks stable node coordinates
and exact source/highlight updates, and measures aligned entity-list heights
after graph/table grip changes and at 125/150% browser scale.
Background/foreground observations in this fixture are injected; it does not
minimize or control a real running game.

Read-only production-adapter probes on installed **Hell on Earth** assets gave:

| Retail installation | Declarations | Lines |
| --- | ---: | ---: |
| 1.1 | 6,659 | 430,956 |
| 3.1 | 9,894 | 530,517 |
| 5.1 | 9,891 | 529,165 |
| 6.66 Rev 2.2 | 9,897 | 544,763 |
| 6.66 Rev 3 | 9,897 | 544,763 |
| 6.66 Rev 3.2 | 9,897 | 544,763 |

These probes read archives and invoke the installed decompressor. They start no
game or Steam process, write no installation data and export no game text. They
verify the production source adapter on those six installations and that one
map, not every map/build or actual volume-inspector synchronization in gameplay.
Reproduce with:

```powershell
dotnet run --project Tests/Launcher/LauncherTests.csproj --configuration Release -- --entity-source-probe <absolute-game-exe> game/sp/e1m1_intro/e1m1_intro
dotnet run --project Tests/VisualPreview/VisualPreview.csproj --configuration Release -- build/entity-source-qa --entity-source-only
```
