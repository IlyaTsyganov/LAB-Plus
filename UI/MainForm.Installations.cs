using LabPlus.Game;
using System.Text.Json;

namespace LabPlus;

internal sealed partial class MainForm
{
    private bool CanEditGameInstallations => !_launching && !_hudMonitor.LaunchPending;

    private void AddGameInstallation(string path)
    {
        if (!CanEditGameInstallations) return;
        GameInstallationProfiles.Add(_settings, path);
        UpdateGameSelection();
        SaveSettings();
    }

    private void ChangeGameInstallation(JsonElement message)
    {
        if (!CanEditGameInstallations) return;
        string id = message.GetProperty("id").GetString() ?? "";
        bool changed = message.GetProperty("action").GetString() switch
        {
            "select" => GameInstallationProfiles.Select(_settings, id),
            "rename" => GameInstallationProfiles.Rename(_settings, id, message.GetProperty("name").GetString() ?? ""),
            "remove" => GameInstallationProfiles.Remove(_settings, id),
            _ => false
        };
        if (!changed) return;
        UpdateGameSelection();
        SaveSettings();
    }
}
