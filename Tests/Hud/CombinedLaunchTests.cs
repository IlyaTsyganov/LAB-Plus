using System.Diagnostics;
using LabPlus.Hud.Runtime;

internal static class CombinedLaunchTests
{
    internal static void Run(Action<bool, string> check)
    {
        string root = Path.Combine(Path.GetTempPath(), "labplus-combined-launch-" + Guid.NewGuid().ToString("N"));
        try
        {
            var store = new SettingsStore(root);
            store.Update(settings => { settings.GamePath = "selected-game.exe"; settings.LightingFix = false; return true; });
            string saved = File.ReadAllText(store.FilePath);
            var start = Child();
            CombinedLaunchConfiguration.Configure(start, store, _ => false,
                (_, _) => throw new Exception("An unsupported game attempted lighting preparation."));
            check(start.Environment["LABPLUS_LIGHTING_FIX"] == "0" && start.Environment["LABPLUS_HUD_LIGHTING_FIX"] == "0" &&
                start.Environment["VK_INSTANCE_LAYERS"] == "other.layer;another.layer",
                "Unsupported combined launch disables inherited LAB lighting and retains unrelated layers");
            check(start.FileName == "verified-game.exe" && !start.UseShellExecute && start.WorkingDirectory == "verified-directory" &&
                start.ArgumentList.SequenceEqual(["original-argument"]),
                "Combined launch does not replace the target, working directory or arguments verified by GameLauncher");

            start = Child();
            CombinedLaunchConfiguration.Configure(start, store,
                path => path == "selected-game.exe",
                (settings, owner) =>
                {
                    check(settings.LightingFix && ReferenceEquals(owner, store), "Eligible combined launch prepares a live-controllable lighting snapshot");
                    var lighting = new ProcessStartInfo("different-target.exe");
                    lighting.Environment.Clear();
                    lighting.Environment["VK_INSTANCE_LAYERS"] = "other.layer;VK_LAYER_LABPLUS_lighting";
                    lighting.Environment["VK_LAYER_PATH"] = "prepared-lighting";
                    lighting.Environment["LABPLUS_HUD_DATA_DIRECTORY"] = root;
                    lighting.Environment["LABPLUS_HUD_LIGHTING_FIX"] = "1";
                    lighting.Environment["SteamAppId"] = "782330";
                    lighting.Environment["UNRELATED_VALUE"] = "must-not-be-copied";
                    return lighting;
                });
            check(start.FileName == "verified-game.exe" && start.Environment["VK_LAYER_PATH"] == "prepared-lighting" &&
                start.Environment["LABPLUS_HUD_DATA_DIRECTORY"] == root && start.Environment["LABPLUS_HUD_LIGHTING_FIX"] == "1" &&
                start.Environment["SteamAppId"] == "782330" && start.Environment["UNRELATED_VALUE"] == "original",
                "Combined lighting transfers only its child-environment contract and preserves the verified executable");
            check(!store.Snapshot().LightingFix && File.ReadAllText(store.FilePath) == saved,
                "Preloading controllable lighting leaves the disabled saved preference unchanged");
        }
        finally
        {
            string directory = Path.GetFullPath(root);
            if (!directory.StartsWith(Path.GetFullPath(Path.GetTempPath()), StringComparison.OrdinalIgnoreCase) ||
                !Path.GetFileName(directory).StartsWith("labplus-combined-launch-", StringComparison.Ordinal))
                throw new InvalidOperationException("Unexpected fixture directory.");
            if (Directory.Exists(directory)) Directory.Delete(directory, recursive: true);
        }
    }

    private static ProcessStartInfo Child()
    {
        var start = new ProcessStartInfo("verified-game.exe") { UseShellExecute = false, WorkingDirectory = "verified-directory" };
        start.ArgumentList.Add("original-argument");
        start.Environment["VK_INSTANCE_LAYERS"] = "other.layer;VK_LAYER_LABPLUS_lighting;;another.layer";
        start.Environment["LABPLUS_LIGHTING_FIX"] = "1";
        start.Environment["LABPLUS_HUD_LIGHTING_FIX"] = "1";
        start.Environment["UNRELATED_VALUE"] = "original";
        return start;
    }
}
