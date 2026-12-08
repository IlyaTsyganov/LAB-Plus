using System.Diagnostics;
using System.Reflection;
using System.Text.Json;
using LabPlus;
using LabPlus.Configuration;

internal static class LiveRefreshChecks
{
    internal static async Task Run(LabPlusForm owner, string output)
    {
        string directory = Path.Combine(output, "live-refresh-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        string path = Path.Combine(directory, "invisible-numbers-1234.tsv");
        void Write(int sequence)
        {
            if (!EntitySourceChecks.TryPublishSnapshot(path, [
                $"#LABPLUS_NUMBERS_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\tlive\ttest/map\tready\tready\tSynthetic refresh probe\t0",
                $"E\t10\t1\tTest encounter\t30\t2\tidAI2\trefresh_probe_{sequence}\t{sequence + 1}\t1000"
            ])) throw new IOException("Could not publish isolated refresh fixture.");
        }
        Write(0);
        using var form = new InvisibleNumbersForm(new LabPlusSettings(), directory, () => { }, () => 1234);
        form.Show(owner);
        var ready = DateTime.UtcNow.AddSeconds(25);
        while (form.Workspace?.Ready.IsCompletedSuccessfully != true && DateTime.UtcNow < ready) await Task.Delay(20);
        if (form.Workspace?.Ready.IsCompletedSuccessfully != true) throw new TimeoutException("Live refresh window did not prepare.");

        // The live screen must publish completed observations itself; a generic
        // workspace timer must not hide an extra polling stage in this check.
        var fallback = (System.Windows.Forms.Timer)typeof(WorkspacePresenter)
            .GetField("_refresh", BindingFlags.NonPublic | BindingFlags.Instance)!.GetValue(form.Workspace)!;
        fallback.Stop();
        var durations = new List<double>();
        for (int sequence = 1; sequence <= 12; sequence++)
        {
            var elapsed = Stopwatch.StartNew();
            Write(sequence);
            string query = $"[...document.querySelectorAll('tbody td')].some(cell => cell.textContent === 'refresh_probe_{sequence}')";
            bool shown = false;
            while (elapsed.Elapsed < TimeSpan.FromSeconds(3))
            {
                shown = JsonSerializer.Deserialize<bool>(await form.Workspace.Browser.ExecuteScriptAsync(query));
                if (shown) break;
                await Task.Delay(10);
            }
            if (!shown) throw new TimeoutException("Live LAB data depended on the stopped generic workspace timer.");
            durations.Add(elapsed.Elapsed.TotalMilliseconds);
        }
        string request = Path.Combine(directory, "invisible-numbers-1234.request");
        if (!File.Exists(request)) throw new Exception("Live screen did not renew its own demand request.");
        var diagnostic = new
        {
            Meaning = "Isolated TSV publication to visible DOM. Includes polling, file read, browser transport and probe overhead; not game latency or FPS.",
            Samples = durations.Count,
            Milliseconds = durations,
            MeanMilliseconds = durations.Average(),
            MaximumMilliseconds = durations.Max(),
            GenericWorkspaceFallbackStopped = true
        };
        File.WriteAllText(Path.Combine(output, "lab-live-refresh.json"), JsonSerializer.Serialize(diagnostic, new JsonSerializerOptions { WriteIndented = true }));
        form.Close();
        if (!form.IsDisposed) throw new Exception("Live refresh screen did not dispose its polling lifetime.");
        Console.WriteLine(FormattableString.Invariant(
            $"PASS: live LAB observation publication without generic fallback; {durations.Count} isolated TSV-to-DOM samples, mean {durations.Average():0.0} ms, max {durations.Max():0.0} ms. No game latency/FPS claim."));
    }
}
