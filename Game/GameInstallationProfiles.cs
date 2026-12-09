using LabPlus.Configuration;

namespace LabPlus.Game;

internal static class GameInstallationProfiles
{
    internal static GameInstallation Add(LabPlusSettings settings, string executablePath)
    {
        string path = GameLauncher.ValidateGamePath(executablePath);
        // Read before changing settings: an inaccessible file must not lose the selection.
        string version = GameExecutableInfo.Read(path)?.Version ?? "";
        settings.NormalizeGameInstallations();
        var installation = settings.GameInstallations.FirstOrDefault(item =>
            string.Equals(item.ExecutablePath, path, StringComparison.OrdinalIgnoreCase));
        if (installation is null)
        {
            installation = new GameInstallation { ExecutablePath = path };
            settings.GameInstallations.Add(installation);
        }
        installation.DetectedVersion = version;
        Select(settings, installation.Id);
        return installation;
    }

    internal static bool Select(LabPlusSettings settings, string id)
    {
        var installation = settings.GameInstallations.FirstOrDefault(item => item.Id == id);
        if (installation is null) return false;
        settings.SelectedGameInstallationId = installation.Id;
        settings.GameExecutablePath = installation.ExecutablePath;
        return true;
    }

    internal static bool Rename(LabPlusSettings settings, string id, string name)
    {
        if (name.Length > 120 || name.Any(char.IsControl)) return false;
        var installation = settings.GameInstallations.FirstOrDefault(item => item.Id == id);
        if (installation is null) return false;
        installation.Name = name.Trim();
        return true;
    }

    internal static bool Remove(LabPlusSettings settings, string id)
    {
        int index = settings.GameInstallations.FindIndex(item => item.Id == id);
        if (index < 0) return false;
        bool selected = settings.SelectedGameInstallationId == id;
        settings.GameInstallations.RemoveAt(index);
        if (selected)
        {
            settings.SelectedGameInstallationId = "";
            settings.GameExecutablePath = "";
            if (settings.GameInstallations.Count > 0)
            {
                Select(settings, settings.GameInstallations[Math.Min(index, settings.GameInstallations.Count - 1)].Id);
            }
        }
        return true;
    }
}
