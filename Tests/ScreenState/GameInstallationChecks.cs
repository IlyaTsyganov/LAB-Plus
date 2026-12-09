using LabPlus;
using LabPlus.Configuration;
using System.Reflection;
using System.Text.Json;

internal static class GameInstallationChecks
{
    internal static void SelectionOwnsLaunchAndAttachmentPath()
    {
        string directory = Path.Combine(Path.GetTempPath(), "labplus-installation-state-" + Guid.NewGuid().ToString("N"));
        string[] keys = ["LABPLUS_DATA_DIRECTORY", "LABPLUS_PREVIEW", "LABPLUS_STATE_TESTS"];
        var savedEnvironment = keys.ToDictionary(key => key, Environment.GetEnvironmentVariable);
        try
        {
            Environment.SetEnvironmentVariable(keys[0], directory);
            Environment.SetEnvironmentVariable(keys[1], "1");
            Environment.SetEnvironmentVariable(keys[2], "1");
            var store = new SettingsStore(directory);
            var first = new GameInstallation { ExecutablePath = Path.Combine(directory, "missing-a", "DOOMEternalx64vk.exe"), Name = "First" };
            var second = new GameInstallation { ExecutablePath = Path.Combine(directory, "missing-b", "DOOMEternalx64vk.exe"), DetectedVersion = "1.1" };
            store.Save(new LabPlusSettings { GameInstallations = [first, second], SelectedGameInstallationId = first.Id });
            var errors = new List<Exception>();
            using var form = new MainForm(() => 0, errors.Add);
            using var projection = new ScreenStateAdapter(form);
            JsonElement Snapshot() => JsonSerializer.SerializeToElement(form.WorkspaceSnapshot(projection.Snapshot), WorkspacePresenter.Json);
            void Send(object message) => form.DispatchWorkspace(JsonSerializer.SerializeToElement(message));
            var hud = (LabPlus.Hud.Runtime.SettingsStore)typeof(MainForm).GetField("_hudStore", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(form)!;
            Send(new { kind = "navigate", page = "Other" });
            Require((string?)typeof(MainForm).GetField("_page", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(form) == "Other",
                "The main screen rejected Other navigation.");
            Send(new { kind = "navigate", page = "Saves" });
            var saves = (PracticeSaveForm)typeof(MainForm).GetField("_practiceSaves", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(form)!;
            Send(new { kind = "navigate", page = "Other" });
            Require(!(bool)typeof(PracticeSaveForm).GetField("_runtimePolling", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(saves)!,
                "Leaving Saves for Other retained inactive runtime polling.");
            Send(new { kind = "game-installation", action = "select", id = second.Id });
            var snapshot = Snapshot();
            Require(snapshot.GetProperty("gamePath").GetString() == second.ExecutablePath && hud.Snapshot().GamePath == second.ExecutablePath,
                "Selecting an installation did not update the main launch and attachment paths together.");
            Require(snapshot.GetProperty("gameVersion").GetString() == "Unavailable", "A missing selected executable was not reported.");
            string hudBlocker = hud.FilePath + ".tmp";
            Directory.CreateDirectory(hudBlocker);
            try
            {
                Send(new { kind = "game-installation", action = "select", id = first.Id });
                Require(hud.Snapshot().GamePath == "" && store.Load().SelectedGameInstallationId == first.Id && errors.Count == 1,
                    "A failed HUD export left attachment on the previous installation or lost the authoritative selection.");
                Send(new { kind = "game-installation", action = "select", id = second.Id });
                Require(hud.Snapshot().GamePath == "" && store.Load().SelectedGameInstallationId == second.Id && !form.FlushPendingSettings(),
                    "A failed export discarded the latest selection or allowed launch/close without a retry.");
                int errorCount = errors.Count;
                form.SaveDeferredSettingsIfDue();
                Require(errors.Count == errorCount, "A failed profile export reported the same error on every timer tick.");
            }
            finally { Directory.Delete(hudBlocker); }
            Require(form.FlushPendingSettings() && hud.Snapshot().GamePath == second.ExecutablePath,
                "Retry did not synchronize the latest selected installation after a HUD write failure.");
            string mainBlocker = store.SettingsPath + ".tmp";
            Directory.CreateDirectory(mainBlocker);
            try
            {
                Send(new { kind = "game-installation", action = "select", id = first.Id });
                Require(hud.Snapshot().GamePath == "" && store.Load().SelectedGameInstallationId == second.Id,
                    "A failed authoritative write left features attached to the old installation or overwrote the old file.");
            }
            finally { Directory.Delete(mainBlocker); }
            Require(form.FlushPendingSettings() && hud.Snapshot().GamePath == first.ExecutablePath && store.Load().SelectedGameInstallationId == first.Id,
                "Retry lost a selected installation after the authoritative file write failed.");
            Send(new { kind = "game-installation", action = "select", id = second.Id });
            Send(new { kind = "game-installation", action = "rename", id = second.Id, name = "Practice" });
            Require(store.Load().SelectedGameInstallation?.Name == "Practice", "A browser rename did not persist.");
            typeof(MainForm).GetField("_launching", BindingFlags.Instance | BindingFlags.NonPublic)!.SetValue(form, true);
            Send(new { kind = "game-installation", action = "select", id = first.Id });
            Send(new { kind = "game-installation", action = "remove", id = second.Id });
            Require(store.Load().SelectedGameInstallationId == second.Id && store.Load().GameInstallations.Count == 2,
                "A queued profile action retargeted a pending launch.");
            typeof(MainForm).GetField("_launching", BindingFlags.Instance | BindingFlags.NonPublic)!.SetValue(form, false);
            var monitor = (LabPlus.Hud.Runtime.GameMonitor)typeof(MainForm).GetField("_hudMonitor", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(form)!;
            Require(monitor.TryBeginLaunch(), "Could not prepare an isolated launch-pending fixture.");
            Send(new { kind = "game-installation", action = "select", id = first.Id });
            Require(store.Load().SelectedGameInstallationId == second.Id, "A profile action retargeted launch before process detection.");
            monitor.CancelLaunch();
            Send(new { kind = "preference", name = "altTabDossierWorkaroundEnabled", value = true });
            Require(store.Load().AltTabDossierWorkaroundEnabled && hud.Snapshot().AltTabDossierWorkaroundEnabled,
                "The independent input option did not reach settings and the monitored session with Viewer disabled.");
            Send(new { kind = "game-installation", action = "remove", id = second.Id });
            Require(store.Load().SelectedGameInstallationId == first.Id && hud.Snapshot().GamePath == first.ExecutablePath,
                "Removing the selected profile left attachment on a removed installation.");
            Send(new { kind = "game-installation", action = "select", id = second.Id });
            Require(store.Load().SelectedGameInstallationId == first.Id, "A removed profile accepted stale selection input.");
            Send(new { kind = "game-installation", action = "remove", id = first.Id });
            var savedHud = JsonSerializer.Deserialize<LabPlus.Hud.Models.LabSettings>(File.ReadAllText(hud.FilePath), LabPlus.Hud.Runtime.SettingsStore.Json)!;
            Require(hud.Snapshot().GamePath == "" && savedHud.GamePath == "" && store.Load().GameInstallations.Count == 0,
                "Removing the last installation left a saved attachment path or resurrected the migrated profile.");
        }
        finally
        {
            foreach (var item in savedEnvironment) Environment.SetEnvironmentVariable(item.Key, item.Value);
            if (Directory.Exists(directory)) Directory.Delete(directory, recursive: true);
        }
    }

    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }
}
