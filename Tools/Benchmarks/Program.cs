using System.Diagnostics;
using System.Text.Json;
using LabPlus;
using LabPlus.Game;

internal static class Program
{
    private static readonly JsonSerializerOptions Json = new() { WriteIndented = true };

    [STAThread]
    private static int Main(string[] args)
    {
        if (args.Length != 2)
        {
            Console.Error.WriteLine("Usage: LabPlus.Benchmarks <revision-label> <report.json>");
            return 2;
        }

        string directory = Path.Combine(Path.GetTempPath(), "labplus-benchmark-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        try
        {
            var measurements = new List<Measurement>();
            MeasureScreenProjection(measurements);
            MeasureLibraryIdentity(directory, measurements);
            int writes = MeasureSliderBurst(measurements);
            var report = new
            {
                revision = args[0],
                recordedUtc = DateTimeOffset.UtcNow,
                runtime = System.Runtime.InteropServices.RuntimeInformation.FrameworkDescription,
                os = System.Runtime.InteropServices.RuntimeInformation.OSDescription,
                logicalProcessors = Environment.ProcessorCount,
                scope = "Synthetic desktop workloads; no game, GPU, FPS or end-to-end UI measurement.",
                method = "Seven batches after warmup; median batch mean and min/max. Allocations cover the current thread only. No timing threshold is used as a correctness test.",
                sliderWritesPerThousandInputs = writes,
                measurements
            };
            string output = Path.GetFullPath(args[1]);
            Directory.CreateDirectory(Path.GetDirectoryName(output)!);
            File.WriteAllText(output, JsonSerializer.Serialize(report, Json));
            Console.WriteLine(JsonSerializer.Serialize(report, Json));
            return 0;
        }
        finally
        {
            string target = Path.GetFullPath(directory);
            string temporary = Path.GetFullPath(Path.GetTempPath()).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar;
            if (!target.StartsWith(temporary, StringComparison.OrdinalIgnoreCase) || !Path.GetFileName(target).StartsWith("labplus-benchmark-", StringComparison.Ordinal))
                throw new InvalidOperationException("Unexpected benchmark directory.");
            Directory.Delete(target, recursive: true);
        }
    }

    private static void MeasureScreenProjection(List<Measurement> results)
    {
        using var form = new LabPlusForm();
        using var adapter = new ScreenStateAdapter(form);
        for (int i = 0; i < 400; i++) form.Controls.Add(new UiText { Text = "Fixture row " + i });
        string snapshot = "";
        results.Add(Measure("project-and-serialize-400-controls", 50, () =>
            snapshot = JsonSerializer.Serialize(adapter.Snapshot(adapter.Roots))));
        if (snapshot.Length < 1000) throw new InvalidOperationException("The projection workload did not serialize its controls.");
    }

    private static void MeasureLibraryIdentity(string directory, List<Measurement> results)
    {
        string path = Path.Combine(directory, "fixture.dll");
        File.WriteAllBytes(path, new byte[16 * 1024 * 1024]);
        var identity = new RuntimeLibraryIdentity(path);
        identity.GetName();
        results.Add(Measure("cached-identity-16MiB", 1000, () => identity.GetName()));
        results.Add(Measure("verified-identity-16MiB", 3, () => identity.GetName(forceRefresh: true)));
    }

    private static int MeasureSliderBurst(List<Measurement> results)
    {
        long now = 0;
        int writes = 0;
        using var save = new DeferredSave(() => writes++, () => now);
        void Burst()
        {
            int before = writes;
            for (int i = 0; i < 1000; i++) { now++; save.Schedule(); save.SaveIfDue(); }
            now += DeferredSave.DelayMilliseconds;
            save.SaveIfDue();
            if (writes - before != 1) throw new InvalidOperationException("A burst must produce exactly one save.");
        }
        results.Add(Measure("schedule-and-flush-1000-slider-inputs", 100, Burst));
        return 1;
    }

    private static Measurement Measure(string scenario, int iterations, Action operation)
    {
        for (int i = 0; i < 10; i++) operation();
        GC.Collect(); GC.WaitForPendingFinalizers(); GC.Collect();
        var times = new List<double>();
        var allocations = new List<double>();
        for (int batch = 0; batch < 7; batch++)
        {
            long allocated = GC.GetAllocatedBytesForCurrentThread();
            long started = Stopwatch.GetTimestamp();
            for (int i = 0; i < iterations; i++) operation();
            times.Add(Stopwatch.GetElapsedTime(started).TotalMilliseconds / iterations);
            allocations.Add((GC.GetAllocatedBytesForCurrentThread() - allocated) / (double)iterations);
        }
        times.Sort(); allocations.Sort();
        return new(scenario, iterations, times[3], times[0], times[^1], allocations[3]);
    }

    private sealed record Measurement(string Scenario, int IterationsPerBatch, double MedianMilliseconds,
        double MinimumMilliseconds, double MaximumMilliseconds, double MedianAllocatedBytes);
}
