using System.Diagnostics;
using LabPlus.Hud.Models;

namespace LabPlus.Hud.Runtime;

// Compose the controllable lighting layer with the verified viewer launch.
// Only the child environment is changed; target verification remains in GameLauncher.
internal static class CombinedLaunchConfiguration
{
    private static readonly string[] LightingEnvironment =
        ["VK_INSTANCE_LAYERS", "VK_LAYER_PATH", "LABPLUS_HUD_DATA_DIRECTORY", "LABPLUS_HUD_LIGHTING_FIX", "SteamAppId"];

    internal static void Configure(ProcessStartInfo start, SettingsStore store,
        Func<string, bool>? canUseLighting = null,
        Func<LabSettings, SettingsStore, ProcessStartInfo>? prepareLighting = null)
    {
        start.Environment[global::LabPlus.Game.LightingFixPolicy.EnvironmentVariable] = "0";
        start.Environment.TryGetValue("VK_INSTANCE_LAYERS", out string? inheritedLayers);
        start.Environment["VK_INSTANCE_LAYERS"] = string.Join(';', (inheritedLayers ?? "")
            .Split(';', StringSplitOptions.RemoveEmptyEntries).Where(layer => layer != "VK_LAYER_LABPLUS_lighting"));
        start.Environment["LABPLUS_HUD_LIGHTING_FIX"] = "0";

        var settings = store.Snapshot();
        if (!(canUseLighting ?? (path => global::LabPlus.Game.LightingFixPolicy.CanUse(path)))(settings.GamePath)) return;

        // Eligible builds preload the layer so the saved switch can control it live.
        // Snapshot changes here must not enable the user's saved preference.
        settings.LightingFix = true;
        var lighting = (prepareLighting ?? PrepareLighting)(settings, store);
        foreach (string key in LightingEnvironment)
            if (lighting.Environment.TryGetValue(key, out string? value)) start.Environment[key] = value;
    }

    private static ProcessStartInfo PrepareLighting(LabSettings settings, SettingsStore store)
    {
        string folder = GameLauncher.PrepareLighting(store);
        return GameLauncher.CreateStartInfo(settings, store.DirectoryPath, folder);
    }
}
