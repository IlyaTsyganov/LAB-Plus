using LabPlus.Configuration;
using LabPlus.Game;
using System.Text.Json;
using System.Text.RegularExpressions;

internal static class GameInstallationChecks
{
    internal static void Run(string root, Func<uint, uint, uint, bool, byte[]> executableFixture)
    {
        string directory = Path.Combine(root, "installations");
        Directory.CreateDirectory(directory);
        var store = new SettingsStore(directory);
        string legacy = Path.Combine(directory, "legacy-missing", "DOOMEternalx64vk.exe");
        File.WriteAllText(store.SettingsPath, JsonSerializer.Serialize(new
        {
            GameExecutablePath = legacy, ViewDistanceMeters = 175, ShowWorldCollision = false
        }));
        var settings = store.Load();
        Require(store.GameInstallationsMigrated && settings.GameInstallations.Count == 1 &&
            settings.SelectedGamePath == legacy && settings.GameExecutablePath == legacy,
            "The old single path was lost because its installation was missing.");
        Require(settings.ViewDistanceMeters == 175 && !settings.ShowWorldCollision && !settings.AltTabDossierWorkaroundEnabled,
            "Profile migration changed unrelated settings or enabled experimental input handling.");
        string migratedId = settings.SelectedGameInstallationId;
        store.Save(settings);
        settings = store.Load();
        Require(!store.GameInstallationsMigrated && settings.SelectedGameInstallationId == migratedId &&
            settings.GameInstallations.Count == 1, "A second load repeated migration or changed its identity.");

        File.WriteAllText(store.SettingsPath, JsonSerializer.Serialize(new
        {
            GameExecutablePath = legacy,
            SelectedGameInstallationId = "stale",
            GameInstallations = new object?[]
            {
                null,
                new { Id = "same", ExecutablePath = "second-missing", Name = "Keep second" },
                new { Id = "same", ExecutablePath = "third-missing", Name = "Keep third" },
                new { Id = "", ExecutablePath = "fourth-missing", Name = "Keep fourth" }
            }
        }));
        var mixed = store.Load();
        Require(mixed.GameInstallations.Count == 4 && mixed.SelectedGamePath == legacy &&
            mixed.GameInstallations.Select(item => item.Id).Distinct().Count() == 4 &&
            mixed.GameInstallations.All(item => !string.IsNullOrEmpty(item.Id)) &&
            mixed.GameInstallations.Any(item => item.Name == "Keep third"),
            "Malformed or mixed settings dropped a legacy path or a named profile while repairing identities.");
        var nullSettings = new LabPlusSettings { GameInstallations = null!, GameExecutablePath = null!, SelectedGameInstallationId = null! };
        nullSettings.NormalizeGameInstallations();
        Require(nullSettings.SelectedGamePath == "" && nullSettings.GameInstallations.Count == 0,
            "Null profile settings did not normalize to an empty selection.");

        var matches = Regex.Matches(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "Fixtures", "native_profile.h")),
            "static constexpr GameProfile kProfile\\w+\\{\\s*\"DOOM Eternal (?<version>[^\"]+)\",0x(?<timestamp>[0-9a-f]+),0x(?<size>[0-9a-f]+),\\s*0x(?<rva>[0-9a-f]+),",
            RegexOptions.IgnoreCase | RegexOptions.CultureInvariant);
        Require(matches.Count == 22, "The independent native version fixtures are incomplete.");
        foreach (Match match in matches)
        {
            string version = match.Groups["version"].Value.Replace(" (Release)", "");
            string installationDirectory = Path.Combine(directory, "patch-" + settings.GameInstallations.Count);
            Directory.CreateDirectory(installationDirectory);
            string path = Path.Combine(installationDirectory, "DOOMEternalx64vk.exe");
            uint timestamp = Convert.ToUInt32(match.Groups["timestamp"].Value, 16);
            uint size = Convert.ToUInt32(match.Groups["size"].Value, 16);
            uint rva = Convert.ToUInt32(match.Groups["rva"].Value, 16);
            File.WriteAllBytes(path, executableFixture(timestamp, size, rva, true));
            var profile = GameInstallationProfiles.Add(settings, path);
            Require(profile.DisplayName == version && profile.DetectedVersion == version &&
                settings.SelectedGamePath == path, "A profile guessed its version from its directory or was not selected.");
            Require(GameInstallationProfiles.Rename(settings, profile.Id, "Practice " + version), "Custom profile name rejected.");
            int count = settings.GameInstallations.Count;
            var duplicate = GameInstallationProfiles.Add(settings, path.ToUpperInvariant());
            Require(duplicate.Id == profile.Id && duplicate.Name == "Practice " + version && settings.GameInstallations.Count == count,
                "Adding the same Windows path duplicated the profile or discarded its name.");
            File.WriteAllBytes(path, executableFixture(timestamp, size, rva, false));
            GameInstallationProfiles.Add(settings, path);
            Require(profile.DetectedVersion == "" && profile.Name == "Practice " + version,
                "An unknown fingerprint reused cached compatibility or erased the custom name.");
            Require(GameInstallationProfiles.Rename(settings, profile.Id, "") && profile.DisplayName == "Unknown version",
                "An empty custom name did not restore automatic naming.");
            File.WriteAllBytes(path, executableFixture(timestamp, size, rva, true));
            GameInstallationProfiles.Add(settings, path);
            Require(profile.DisplayName == version, "Automatic naming did not follow new verified metadata.");
        }
        var chosen = settings.GameInstallations[1];
        Require(GameInstallationProfiles.Select(settings, chosen.Id), "An existing profile could not be selected.");
        Require(!GameInstallationProfiles.Select(settings, "stale-id") && settings.SelectedGameInstallationId == chosen.Id,
            "A stale browser action replaced the selected installation.");
        Require(!GameInstallationProfiles.Rename(settings, chosen.Id, "bad\nname") &&
            !GameInstallationProfiles.Rename(settings, chosen.Id, new string('x', 121)), "Invalid display names accepted.");
        GameInstallationProfiles.Rename(settings, chosen.Id, "Custom <practice> & name");
        settings.AltTabDossierWorkaroundEnabled = true;
        store.Save(settings);
        settings = store.Load();
        Require(settings.GameInstallations.Count == 23 && settings.SelectedGameInstallationId == chosen.Id &&
            settings.SelectedGameInstallation?.Name == "Custom <practice> & name" && settings.AltTabDossierWorkaroundEnabled,
            "Profiles, custom names, selected ID or explicit input preference did not survive restart.");
        var launcher = new GameLauncher(store, path =>
        {
            Require(path == chosen.ExecutablePath, "Launch/firewall used another installation.");
            throw new LaunchObserved();
        });
        // Stop at the first launch boundary; never start Steam or a game.
        try { launcher.StartAsync(settings).GetAwaiter().GetResult(); throw new Exception("The launch fixture was not reached."); }
        catch (LaunchObserved) { }
        string selectedId = settings.SelectedGameInstallationId;
        try { GameInstallationProfiles.Add(settings, Path.Combine(directory, "absent", "DOOMEternalx64vk.exe")); }
        catch (FileNotFoundException) { }
        Require(settings.SelectedGameInstallationId == selectedId, "A failed add lost the selected profile.");
        Require(GameInstallationProfiles.Remove(settings, selectedId) && settings.SelectedGameInstallation is not null,
            "Removing a selected profile left an invalid selection.");
        foreach (var id in settings.GameInstallations.Select(item => item.Id).ToArray()) GameInstallationProfiles.Remove(settings, id);
        store.Save(settings);
        settings = store.Load();
        Require(settings.GameInstallations.Count == 0 && settings.SelectedGamePath == "" && settings.GameExecutablePath == "",
            "Removing the last profile resurrected the migrated single path.");
        Console.WriteLine("PASS: executable installations migrate without dropping missing paths; all 22 versions auto-name, rename, deduplicate Windows paths, select launch targets and persist/remove independently.");
    }

    private sealed class LaunchObserved : Exception { }
    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }
}
