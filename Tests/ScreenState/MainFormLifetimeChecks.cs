using LabPlus;
using LabPlus.Configuration;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Text.Json;

internal static class MainFormLifetimeChecks
{
    internal static void ClosedAndDisposedFormsAreCollected()
    {
        foreach (bool directDispose in new[] { false, true })
        {
            using var environment = new TestEnvironment();
            var released = CreateAndRelease(directDispose);

            // Drain native timer messages after the creation/close stack has gone.
            Application.DoEvents();
            GC.Collect();
            GC.WaitForPendingFinalizers();
            GC.Collect();

            string operation = directDispose ? "Dispose" : "Close";
            Require(!released.Form.IsAlive, $"{operation} left the main form rooted after shutdown.");
            Require(!released.Timer.IsAlive, $"{operation} left the settings timer rooted after shutdown.");
        }
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    private static (WeakReference Form, WeakReference Timer) CreateAndRelease(bool directDispose)
    {
        // Static callbacks cannot keep the form alive through a test fixture or clock.
        using var form = new MainForm(static () => Environment.TickCount64,
            static error => throw new InvalidOperationException("Lifetime fixture could not save settings.", error));
        var timer = (System.Windows.Forms.Timer)typeof(MainForm)
            .GetField("_settingsSaveTimer", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(form)!;
        Require(timer.Enabled, "The settings timer was not running before shutdown.");

        form.DispatchWorkspace(JsonSerializer.SerializeToElement(new
        {
            kind = "setting", name = "distance", value = 175, deferSave = true
        }));
        form.DispatchWorkspace(JsonSerializer.SerializeToElement(new
        {
            kind = "lab-setting", name = "tintOpacity", value = 25, deferSave = true
        }));

        if (directDispose) form.Dispose(); else form.Close();
        Require(form.IsDisposed, "Shutdown did not dispose the main form.");
        Require(!timer.Enabled, "Shutdown left the settings timer running.");
        return (new(form), new(timer));
    }

    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }

    // This scope owns environment and files only, never the form being collected.
    private sealed class TestEnvironment : IDisposable
    {
        private readonly string _directory = Path.Combine(Path.GetTempPath(), "labplus-lifetime-" + Guid.NewGuid().ToString("N"));
        private readonly Dictionary<string, string?> _environment = new();

        internal TestEnvironment()
        {
            foreach (var (key, value) in new[] { ("LABPLUS_PREVIEW", "1"), ("LABPLUS_STATE_TESTS", "1"), ("LABPLUS_DATA_DIRECTORY", _directory) })
            {
                _environment[key] = Environment.GetEnvironmentVariable(key);
                Environment.SetEnvironmentVariable(key, value);
            }
            try
            {
                new SettingsStore(_directory).Save(new LabPlusSettings
                {
                    CollisionViewerEnabled = true, ViewDistanceMeters = 100
                });
            }
            catch { Dispose(); throw; }
        }

        public void Dispose()
        {
            foreach (var (key, value) in _environment) Environment.SetEnvironmentVariable(key, value);
            string directory = Path.GetFullPath(_directory);
            if (!directory.StartsWith(Path.GetFullPath(Path.GetTempPath()), StringComparison.OrdinalIgnoreCase) ||
                !Path.GetFileName(directory).StartsWith("labplus-lifetime-", StringComparison.Ordinal))
                throw new InvalidOperationException("Unexpected fixture directory.");
            if (Directory.Exists(directory)) Directory.Delete(directory, recursive: true);
        }
    }
}
