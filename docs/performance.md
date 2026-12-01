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
