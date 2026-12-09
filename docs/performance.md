# Performance measurements

Measure a concrete workload before changing its implementation. Separate desktop
CPU/allocation costs, native CPU preparation and actual in-game frametime. A
passing timing sample is not a GPU or game-compatibility result.

## Desktop fixture baseline

[Tools/Benchmarks](../Tools/Benchmarks) uses seven batches after warmup. The report
contains the median of batch means, their min/max, current-thread allocated bytes,
runtime and OS. It uses synthetic data and starts no game or browser window.
Timings are observations, not flaky pass/fail thresholds.

Recorded on the same Windows x64 machine with .NET 10.0.2 and 16 logical processors:

| Workload | `b71947a` baseline, ms/operation | Architecture branch, ms/operation | Allocated bytes/operation, both |
| --- | ---: | ---: | ---: |
| Project and serialize 400 screen controls | 1.116 | 0.955 | 645648 |
| Cached identity of a 16 MiB DLL | 0.01757 | 0.01748 | 96 |
| Fresh verification of a 16 MiB DLL | 17.973 | 15.268 | 928 |
| Schedule and flush 1000 slider events | 0.01361 | 0.01342 | 0 |

Both runs produce exactly one save for a burst of 1000 slider inputs. Baseline
and current reports are checked in as
[desktop-baseline.json](benchmarks/desktop-baseline.json) and
[desktop-current.json](benchmarks/desktop-current.json). These workloads have
unchanged implementations in this architecture stage. The timing differences
show normal run/cache variation; they do not establish an optimization. Allocation
counts are unchanged. Snapshot construction remains a measurable candidate for a
future workload-specific change, not a reason to add an unverified dirty-state cache.

Run the current harness from the repository root in PowerShell:

```powershell
dotnet build Tools/Benchmarks/Benchmarks.csproj --configuration Release --output build/benchmarks-current
if ($LASTEXITCODE -ne 0) { throw 'Benchmark build failed.' }
dotnet build/benchmarks-current/LabPlus.Benchmarks.dll current build/desktop-current.json
```

To reproduce the baseline without changing the working branch:

```powershell
git worktree add --detach ../LAB-Plus-baseline b71947a2e6616f21c31b408ee2186fc70c0c4019
Set-Content -LiteralPath ../LAB-Plus-baseline/Properties/BenchmarksAccess.cs -Value '[assembly: System.Runtime.CompilerServices.InternalsVisibleTo("LabPlus.Benchmarks")]'
$baselineProject = (Resolve-Path ../LAB-Plus-baseline/labplus.csproj).Path
dotnet build Tools/Benchmarks/Benchmarks.csproj --configuration Release "-p:LabPlusProject=$baselineProject" --output build/benchmarks-baseline
if ($LASTEXITCODE -ne 0) { throw 'Baseline benchmark build failed.' }
dotnet build/benchmarks-baseline/LabPlus.Benchmarks.dll b71947a build/desktop-baseline.json
```

The baseline adds only benchmark friend access in an isolated worktree; it does
not alter measured runtime behavior. Use a fresh worktree path if it already
exists. Measure while other heavy work is stopped, repeat suspicious results and
retain the workload/compiler settings. The hash workload uses a generated file,
not the user's game executable. Reports contain no local data-directory paths.

## Native preparation fixture

[performance_tests.cpp](../Native/CollisionViewer/tests/performance_tests.cpp)
prepares 1137 synthetic world meshes and 379758 output vertices. It checks the
output against direct transforms and exercises concurrent preparation while the
driver's present callback is stalled. The measured preparation batch has
100 iterations. It does not submit a real game frame or measure FPS.

With MSVC C++17, `/O2 /EHsc /MD`, the baseline before spatial extraction measured
2.268 ms per iteration; the extracted spatial-index version measured 2.257 ms.
The final model-extraction/full-fixture run measured 2.276 ms. These samples are
practically the same; the computation and output are preserved. Final regression
results are recorded in [the acceptance record](refactoring-plan.md#completion-record).

After the native build, run:

```powershell
.\Native\CollisionViewer\bin\PerformanceTests.exe
if ($LASTEXITCODE -ne 0) { throw 'Native performance fixture failed.' }
```

The fixture's equivalence and concurrency assertions are correctness checks;
its printed timing is a diagnostic sample. Standalone spatial-index fixtures
also protect empty input, leaf capacity, partitioning and ownership.

## Actual game acceptance

For a real-game comparison, record the executable identity/patch, GPU/driver,
resolution, save/map, camera position, enabled features and sampling interval.
Repeat the same route or stationary scene before and after the change, then
compare CPU, RAM, frametime percentiles and 1% low. Keep loading screens, shader
compilation and menu time separate from gameplay samples.

Executable-image inspection validates identity/layout assumptions without running
the game. A game session validates attachment and behavior for that tested build
and environment. Neither establishes every historical build or GPU driver.
The [acceptance record](refactoring-plan.md#completion-record) states which
environments were actually available and what was checked.

## Memory investigation after the real-game comparison

The 2026-12-01 Exultia comparison observed LAB Plus and its WebView2 children at
269.83 MiB before and 309.00 MiB after the refactoring stack. Those are private
committed process bytes, not a count of live application objects. The original
processes had exited during the pause before heap profiling resumed.

On 2026-12-02, isolated desktop preview launches and a headless workload using
the actual MainForm snapshot/status methods produced the following results.
The [measurement record](benchmarks/memory-investigation.json) keeps the measured
values, observer effects and limits; raw dumps remain in ignored build output.

| Check | Before (`ad49efb`) | After (`e806877`) |
| --- | ---: | ---: |
| Temporary allocations in 30 DLL status checks | 51,995,776 bytes | 6,016 bytes |
| Gen 2 collections in the 45-second headless workload | 15 | 0 |
| Headless managed bytes after full collection, screen retained | 746,008 | 793,264 |
| Gen 2 collections in the 90-second desktop counter window | 30 | 0 |
| Desktop live heap, first/second full-GC snapshot | 1,300,938 / 1,300,090 bytes | 1,372,880 / 1,322,068 bytes |

The old status poll read the entire 1.65 MiB DLL every 1500 ms. Removing that
large-object allocation changes collection cadence: ordinary snapshot/settings
allocations can wait longer for collection. The new identity cache retains only
a filename and file stamp. These measurements show a small, bounded live graph,
with one main form, one presenter and one adapter in each desktop snapshot.
The new save state retains two deferred-save objects; their count is stable.

A fresh current-build session with the actual Exultia level loaded was also
profiled. Its two live managed-heap snapshots were 2,725,504 and 2,691,540 bytes,
again retaining one main form/presenter/adapter and two deferred-save objects.
That validates the tested live path; it cannot recover heap evidence from the
original baseline game process that had already exited.

WebView2 private memory fell by about 9 MiB during each desktop observation.
The original 39.17 MiB difference was not reproduced in this no-game scenario;
its median process-total difference was about 8.06 MiB. Managed collection timing
does not explain WebView2 memory, and these observations do not attribute every
byte of the original game-session difference or rule out every possible leak.

Heap snapshots themselves induce full collection and diagnostic buffering.
Private-byte statistics therefore use the natural counter window before dumps.
Headless heap/fragmentation/commit fields describe the latest GC and can be zero
before the first collection; `ManagedBytes` is `GC.GetTotalMemory(false)`.

Regression coverage now checks that cached status reads of a 4 MiB DLL stay
within a generous small-allocation budget and that both Close and direct Dispose
release MainForm and its settings timer, including pending slider changes.
The application does not need a forced-collection workaround for these results.
