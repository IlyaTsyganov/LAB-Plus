# Encounter execution provenance: retail 1.1

This is passive instrumentation of normal engine execution, restricted to the
audited retail 1.1 layout. It does not issue encounter commands, invoke a wait
predicate for inspection, or alter encounter fields. Installing instrumentation
does replace four function entries; this is distinct from a memory-only reader.
No live game hooks were installed during development. Game acceptance remains
required after the isolated fixtures and executable-image checks.

## Verified execution boundaries

The timeline dispatcher `F2E0C0` selects an event using the current
`nextEventIndices[script]`, a `0x70` script stride and a `0xD8` event stride.
At `F2E362` it calls the component's `+0x48` virtual method, before advancing
the cursor at `F2E39A`. The encounter method is `F2D7A0`, with four pointer
arguments: component, target, event definition and argument array.

`F2D7A0` calls `452670`; its argument adapter reaches `452940` and the manager's
native event dispatcher `1D33B50` (`idEncounterManager` vtable `+0x30`). That
dispatcher takes manager, result storage, event definition and copied arguments;
its original RAX result is forwarded unchanged. `FF5910(manager, command)`
registers the exact command pointer in the manager list or the current nested
wait's child list. One source event can register several commands: the Maintain
handler `FFC7F0` can also create a generated WaitForMaintainComplete.

The fourth boundary, managed base destruction `450600`, retires a command's
address association. Its tail reaches `457A60`; the wrapper preserves RAX and
does not treat this as the scalar-deleting destructor with an EDX flag argument.
All original operations execute once. Observation failures do not repeat or
replace them. Both timeline and native event scopes use SEH `finally` cleanup.
Thread-local bounded scopes prevent another thread, nested native event, or
same-definition native re-entry from inheriting an outer source occurrence.

## Logical source positions

The manager constructor `FF2470` installs the encounter component vtable
`27774E8` at `manager+D38`. The initializer `100A290` calls its `+8` method,
`F2C1E0`. That audited override walks scripts/events without sorting them.
In contrast, the ordinary timeline initializer `F2C400`, vtable `27267E0`,
reaches the unstable event-time sort `F2DCD0` through `27268E0`.
The runtime checks the actual encounter component vtable and initializer, and
hashes the complete encounter initializer including its final RET.

Source links represent verified **structural matches to logical program
positions**. They require the canonical counted, contiguous file-order source
arrays and matching event name, target, supported typed arguments and flags.
They are not immutable pointers to the original physical asset text. The
generic reflection codec has not been exhaustively reverse engineered.
Unsupported source syntax or typed values stay unavailable.

Only actually observed dispatches publish loaded event descriptors. There is no
claim of a complete future execution plan or reconstructed earlier history.
Cursor movement, missing commands and handler return do not establish condition
satisfaction, completion, cancellation or skipped source events.

## Values and lifetime

`idEventDef.formatspec` and `argTypes` supply the consumer format and semantic
type. The guarded union-copy switch proves 64-bit `i/d`, sign-extended 32-bit
`e`, 32-bit `f`, and C-string pointer `s` inputs. Boolean consumers accept only
verified integer representations of zero or one. Unknown/custom argument values
are never evaluated. Entity arguments require the current independent token and
pointer tables, compatible reflected class ancestry, and a repeated current
name observation. No packed token bits are assumed.

The initial reader accepts bounded ASCII names/literals; non-ASCII or control
characters make the affected value unavailable. Exact hexadecimal string bytes
are separate from sanitized display text. Scalar bit patterns are transported
without floating-point decimal conversion. The `T` format tag is numeric ASCII
for the canonical consumer format, not a claim that the raw union tag matched it.

The ledger context contains request token, map name, map/world identity and
manager ID/generation. Occurrences are monotone and bounded; a changed loaded
descriptor withdraws older history rather than rewriting its meaning.
Registration obtains a receipt before the original operation and commits only
if destruction or another registration did not supersede it. A second receipt,
sampled before reading a command, prevents a reused pointer from joining a newer
registration to an older `C` row. `D` and `B` rows are copied under one ledger
lock and paired with the inspector snapshot's exact timestamp and context.

## Hook and transport ownership

The pinned official MinHook revision and license are recorded in
[`third_party/MinHook/README.md`](../third_party/MinHook/README.md). MinHook owns
instruction decoding, relocation and thread instruction-pointer repair.
Unreached failed installations release their buffers; a possibly entered
installation retains its four bounded trampolines and owner until process exit.
Explicit stop disables observation and restores entries it still owns. A
foreign replacement is not overwritten. Request expiry withdraws the context;
it does not repeatedly install or remove hooks.

The separate `encounter-execution-{pid}.tsv` protocol leaves inspector V1
unchanged. Its header has 12 fields; `P/T` describe copied loaded events and
arguments, `D` records observed dispatch occurrences, `B` joins current command
keys, and `E` supplies independently validated enum symbols. The two files are
separate atomic replacements, not a transaction; consumers reject mismatched
timestamps, tokens, managers or world identities.

## Reproducible checks

```powershell
python Tools/PatchAudit/verify_encounter_execution_profile.py '<retail-1.1-exe>' --self-test
python Tools/PatchAudit/verify_encounter_execution_enums.py '<retail-1.1-exe>' --self-test
```

The execution audit checks the exact image SHA, 19 reflected fields, 13 guarded
entry/consumer regions, synchronous call/vtable relationships, argument-copy
semantics, initializer contrast and non-overlapping ASLR relocations. Private
mutations include the encounter initializer's final RET. No executable bytes or
assets are exported.

`EncounterExecutionTests` checks copied ledger/wire behavior and can emit a
fully synthetic interoperability sample with `--protocol-sample <path>`.
`EncounterExecutionHooksTests` installs real hooks only on functions in its own
test executable, exercising nested/concurrent dispatch, C++/SEH exceptions,
original results, shutdown and foreign-entry preservation. `EncounterTests`
exercises the production reader against synthetic Win32 memory, including
derived entity arguments, renamed references, invalid tokens and slot reuse.
These are not real-game or performance acceptance tests.
