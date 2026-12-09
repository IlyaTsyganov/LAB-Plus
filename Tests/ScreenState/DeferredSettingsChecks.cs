using LabPlus;
using LabPlus.Configuration;
using System.Reflection;
using System.Text.Json;

internal static class DeferredSettingsChecks
{
    internal static void MainSnapshotPreservesBrowserContract()
    {
        using var fixture = new Fixture();
        LabPlusForm screen = fixture.Form;
        using var projection = new ScreenStateAdapter(screen);
        Func<IEnumerable<UiNode>, object[]> project = projection.Snapshot;
        JsonElement Snapshot() => JsonSerializer.SerializeToElement(screen.WorkspaceSnapshot(project), WorkspacePresenter.Json);

        var state = Snapshot();
        Require(state.EnumerateObject().Select(property => property.Name).ToHashSet().SetEquals(
            ["appVersion", "enabled", "shots", "projectileMode", "world", "triggers", "walls", "inspector", "disabled", "history",
             "style", "distance", "gamePath", "gameVersion", "gameInstallations", "selectedGameInstallationId", "canEditGameInstallations", "altTabDossierWorkaroundEnabled", "gameStatus", "viewerStatus", "desruStatus", "canLaunch", "preview",
             "appearances", "lab", "labStatus"]),
            "The main screen changed its browser contract: " + string.Join(", ", state.EnumerateObject().Select(property => property.Name)));
        Require(state.GetProperty("enabled").GetBoolean() && state.GetProperty("distance").GetInt32() == 100 &&
            state.GetProperty("preview").GetBoolean() && state.GetProperty("lab").GetProperty("tintOpacity").GetDouble() == 100,
            "Main settings were not projected through the base screen contract.");

        screen.DispatchWorkspace(JsonSerializer.SerializeToElement(new { kind = "navigate", page = "Saves" }));
        state = Snapshot();
        Require(state.GetProperty("saves").GetArrayLength() > 0,
            "The main screen could not project its embedded Saves from the full owner tree.");
        var saves = screen.Controls.OfType<PracticeSaveForm>().Single();
        using var guidanceFont = LabPlusTheme.Ui(9.5f);
        var guidance = new UiText { Text = new string('x', 221), Font = guidanceFont };
        saves.Controls.Add(guidance);
        var projectedGuidance = Snapshot().GetProperty("saves").EnumerateArray()
            .Single(node => node.GetProperty("text").GetString() == guidance.Text);
        Require(!projectedGuidance.GetProperty("collapsible").GetBoolean(),
            "Embedded Saves collapsed its prerequisite guidance under the main screen's default policy.");
        fixture.Send("setting", "distance", 155, slider: true);
        Require(Snapshot().GetProperty("distance").GetInt32() == 155,
            "An action through the screen contract did not update published main state.");
    }

    internal static void SlidersPreviewBeforeSaving()
    {
        using var fixture = new Fixture();
        string viewer = File.ReadAllText(fixture.Viewer.SettingsPath);
        string ini = File.ReadAllText(fixture.Viewer.ViewerSettingsPath);
        string hud = File.ReadAllText(fixture.Hud.FilePath);
        string console = File.ReadAllText(fixture.Hud.ConsoleSettingsPath);
        for (int i = 0; i < 20; i++)
        {
            fixture.Send("setting", "distance", 50 + i * 5, slider: true);
            fixture.Send("lab-setting", "tintOpacity", i, slider: true);
            fixture.Now += 10;
            fixture.Form.SaveDeferredSettingsIfDue();
        }
        Require(fixture.Field<UiNumber>("_distanceInput").Value == 145 && fixture.Hud.Snapshot().TintOpacity == 19,
            "Slider values were not visible immediately.");
        Require(File.ReadAllText(fixture.Viewer.SettingsPath) == viewer && File.ReadAllText(fixture.Viewer.ViewerSettingsPath) == ini &&
            File.ReadAllText(fixture.Hud.FilePath) == hud && File.ReadAllText(fixture.Hud.ConsoleSettingsPath) == console,
            "A slider wrote settings before the quiet period.");
        fixture.Now = 489; fixture.Form.SaveDeferredSettingsIfDue();
        Require(fixture.Viewer.Load().ViewDistanceMeters == 100 && fixture.SavedTint() == 100, "The quiet period ended too early.");
        fixture.Now = 490; fixture.Form.SaveDeferredSettingsIfDue();
        Require(fixture.Viewer.Load().ViewDistanceMeters == 145 && fixture.SavedTint() == 19, "The final slider values were not saved.");
        Require(File.ReadAllText(fixture.Viewer.ViewerSettingsPath).Contains("Distance=145"), "The game did not receive the final distance.");
    }

    internal static void ExplicitEditsSaveImmediately()
    {
        using var fixture = new Fixture();
        fixture.Send("setting", "distance", 155, slider: true);
        fixture.Send("setting", "distance", 155);
        Require(fixture.Viewer.Load().ViewDistanceMeters == 155, "Committing the same precise value did not flush the drag.");
        fixture.Send("setting", "distance", 160, slider: true);
        fixture.Send("setting", "walls", true);
        Require(fixture.Viewer.Load().ViewDistanceMeters == 160 && fixture.Viewer.Load().ShowInvisibleWalls, "A switch did not save the latest viewer model.");
        fixture.Send("lab-setting", "tintOpacity", 35, slider: true);
        fixture.Send("lab-setting", "lightingFix", false, slider: true);
        Require(fixture.SavedTint() == 35, "A non-slider setting trusted the defer flag.");
        fixture.Send("lab-setting", "current.size", 1.7);
        fixture.Send("lab-setting", "current.color", "#abcdef");
        Require(fixture.SavedHud().Current.Size == 1.7 && fixture.SavedHud().Current.Color == "#abcdef", "Number or color input was deferred.");
        try { fixture.Send("lab-setting", "tintOpacity", 101, slider: true); throw new Exception("Invalid tint was accepted."); }
        catch (ArgumentException) { }
        fixture.Now = 1000; fixture.Form.SaveDeferredSettingsIfDue();
        Require(fixture.SavedTint() == 35 && fixture.Errors.Count == 0, "An invalid edit or old timer changed saved state.");
    }

    internal static void ConsoleUpdatesWinOverPendingPreview()
    {
        using var fixture = new Fixture();
        fixture.Send("lab-setting", "tintOpacity", 30, slider: true);
        fixture.Hud.Update(settings => { settings.TintOpacity = 75; settings.Current.X = 321; return true; });
        fixture.Now = 300; fixture.Form.SaveDeferredSettingsIfDue();
        Require(fixture.SavedTint() == 75 && fixture.SavedHud().Current.X == 321, "A delayed snapshot overwrote newer console settings.");
        Require(fixture.Hud.Apply("tintOpacity", JsonSerializer.SerializeToElement(60)) && fixture.SavedTint() == 60,
            "Existing store Apply no longer saves immediately.");
    }

    internal static void ClosingAndDisposalSaveLastEdit()
    {
        foreach (bool directDispose in new[] { false, true })
        {
            using var fixture = new Fixture();
            fixture.Send("setting", "distance", 175, slider: true);
            fixture.Send("lab-setting", "tintOpacity", 25, slider: true);
            if (directDispose) fixture.Form.Dispose(); else fixture.Form.Close();
            Require(fixture.Viewer.Load().ViewDistanceMeters == 175 && fixture.SavedTint() == 25, "Closing dropped pending settings.");
            fixture.Send("setting", "distance", 20, slider: true);
            fixture.Now = 1000; fixture.Form.SaveDeferredSettingsIfDue();
            Require(fixture.Viewer.Load().ViewDistanceMeters == 175 && fixture.Errors.Count == 0, "A closed window accepted a queued edit.");
        }
    }

    internal static void FailedSavePreventsCloseAndLaunch()
    {
        using var fixture = new Fixture();
        fixture.Send("setting", "distance", 185, slider: true);
        fixture.Send("lab-setting", "tintOpacity", 15, slider: true);
        string blocker = fixture.Viewer.SettingsPath + ".tmp";
        Directory.CreateDirectory(blocker);
        try
        {
            var closing = new FormClosingEventArgs(CloseReason.UserClosing, false);
            fixture.Form.NotifyClosing(closing);
            Require(closing.Cancel && !fixture.Field<bool>("_labClosing") && !fixture.Field<CancellationTokenSource>("_launchCancellation").IsCancellationRequested,
                "A failed save did not leave the canceled-close window usable.");
            Require(fixture.SavedTint() == 15, "One failed store prevented the other pending save.");
            typeof(MainForm).GetMethod("LaunchGame", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(fixture.Form, null);
            Require(!fixture.Field<bool>("_launching") && fixture.Errors.Count == 2, "Launch proceeded after a failed flush.");
            fixture.Now = 1000; fixture.Form.SaveDeferredSettingsIfDue();
            Require(fixture.Errors.Count == 2, "A timer repeatedly reported the same failed save.");
        }
        finally { Directory.Delete(blocker); }
        Require(fixture.Form.FlushPendingSettings() && fixture.Viewer.Load().ViewDistanceMeters == 185, "The failed viewer save could not be retried.");

        fixture.Send("lab-setting", "tintOpacity", 45, slider: true);
        blocker = fixture.Hud.FilePath + ".tmp";
        Directory.CreateDirectory(blocker);
        try { Require(!fixture.Form.FlushPendingSettings() && fixture.Hud.Snapshot().TintOpacity == 45, "A failed HUD save lost its preview."); }
        finally { Directory.Delete(blocker); }
        Require(fixture.Form.FlushPendingSettings() && fixture.SavedTint() == 45, "The failed HUD save could not be retried.");
    }

    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }

    private sealed class Fixture : IDisposable
    {
        private readonly string _directory = Path.Combine(Path.GetTempPath(), "labplus-deferred-" + Guid.NewGuid().ToString("N"));
        private readonly Dictionary<string, string?> _environment = new();
        internal long Now;
        internal List<Exception> Errors { get; } = [];
        internal MainForm Form { get; }
        internal SettingsStore Viewer { get; }
        internal LabPlus.Hud.Runtime.SettingsStore Hud => Field<LabPlus.Hud.Runtime.SettingsStore>("_hudStore");

        internal Fixture()
        {
            foreach (var (key, value) in new[] { ("LABPLUS_PREVIEW", "1"), ("LABPLUS_STATE_TESTS", "1"), ("LABPLUS_DATA_DIRECTORY", _directory) })
            {
                _environment[key] = Environment.GetEnvironmentVariable(key);
                Environment.SetEnvironmentVariable(key, value);
            }
            Viewer = new(_directory);
            Viewer.Save(new LabPlusSettings { CollisionViewerEnabled = true, ViewDistanceMeters = 100, ShowInvisibleWalls = false });
            Form = new MainForm(() => Now, Errors.Add);
            Hud.Update(_ => true);
        }

        internal T Field<T>(string name) => (T)typeof(MainForm).GetField(name, BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(Form)!;
        internal void Send(string kind, string name, object value, bool slider = false) =>
            ((LabPlusForm)Form).DispatchWorkspace(JsonSerializer.SerializeToElement(new { kind, name, value, deferSave = slider }));
        internal LabPlus.Hud.Models.LabSettings SavedHud() => JsonSerializer.Deserialize<LabPlus.Hud.Models.LabSettings>(File.ReadAllText(Hud.FilePath), LabPlus.Hud.Runtime.SettingsStore.Json)!;
        internal double SavedTint() => SavedHud().TintOpacity;

        public void Dispose()
        {
            Form.Dispose();
            foreach (var (key, value) in _environment) Environment.SetEnvironmentVariable(key, value);
            string directory = Path.GetFullPath(_directory);
            if (!directory.StartsWith(Path.GetFullPath(Path.GetTempPath()), StringComparison.OrdinalIgnoreCase) || !Path.GetFileName(directory).StartsWith("labplus-deferred-"))
                throw new InvalidOperationException("Unexpected fixture directory.");
            Directory.Delete(directory, recursive: true);
        }
    }
}
