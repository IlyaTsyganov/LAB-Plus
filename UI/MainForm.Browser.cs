using System.Text.Json;

namespace LabPlus;

internal sealed partial class MainForm
{
    internal override object WorkspaceSnapshot(Func<IEnumerable<UiNode>, object[]> project) => new
    {
        appVersion = Updates.AppVersion.Display,
        enabled = _viewerEnabled.Checked, shots = _shotCollision.Checked,
        projectileMode = _settings.ShowSharedShotCollision ? "allClips" : _settings.TrimShotCollision ? "trimOverlap" : "shotOnly", world = _worldCollision.Checked, triggers = _triggers.Checked, walls = _invisibleWalls.Checked,
        inspector = _inspector.Checked, disabled = _disabledVolumes.Checked, history = _volumeHistory.Checked,
        style = _outlines.Checked ? "Outlines" : "Filled", distance = (int)_distanceInput.Value,
        gamePath = _settings.SelectedGamePath, gameVersion = _gameVersion.Text.Replace("Version: ", "", StringComparison.Ordinal),
        gameInstallations = _settings.GameInstallations.Select(item => new { item.Id, item.DisplayName, item.Name, item.ExecutablePath, item.DetectedVersion }).ToArray(),
        selectedGameInstallationId = _settings.SelectedGameInstallationId, canEditGameInstallations = CanEditGameInstallations,
        altTabDossierWorkaroundEnabled = _settings.AltTabDossierWorkaroundEnabled,
        gameStatus = _gameStatus.Text, viewerStatus = _viewerStatus.Text, desruStatus = _desruStatus.Text,
        canLaunch = _launchButton.Enabled, launchStatus = _launchStatus, preview = _preview,
        appearances = new { shots = _settings.ShotAppearance, world = _settings.WorldAppearance, triggers = _settings.TriggerAppearance, walls = _settings.WallAppearance, inspector = _settings.InspectorAppearance },
        lab = _hudStore.Snapshot(), labFeatures = _hudMonitor.Features, labStatus = _hudMonitor.Status,
        playerStates = _page == "Saves" ? _practiceSaves?.PlayerStates : null,
        saves = _practiceSaves is null ? null : project(_practiceSaves.Controls)
    };

    internal override void DispatchWorkspace(JsonElement message)
    {
        if (_labClosing || IsDisposed) return;
        switch (message.GetProperty("kind").GetString())
        {
            case "window-size":
                SetWorkspaceSize(message.GetProperty("value").GetString());
                break;
            case "navigate":
                string page = message.GetProperty("page").GetString() ?? "Viewer";
                if (page is "Viewer" or "Research" or "Saves" or "LAB" or "Other") ShowPage(page);
                break;
            case "lab-setting":
                ApplyLabSetting(message);
                break;
            case "game-installation":
                ChangeGameInstallation(message);
                break;
            case "preference":
                if (message.GetProperty("name").GetString() == "altTabDossierWorkaroundEnabled")
                {
                    _settings.AltTabDossierWorkaroundEnabled = message.GetProperty("value").GetBoolean();
                    SaveSettings();
                }
                break;
            case "appearance":
                ApplyAppearance(message);
                break;
            case "setting":
                string name = message.GetProperty("name").GetString() ?? "";
                if (name != "enabled" && !_viewerEnabled.Checked) return;
                if (name == "projectileMode")
                {
                    if (!_shotCollision.Checked) return;
                    string? mode = message.GetProperty("value").GetString();
                    if (mode is not ("shotOnly" or "trimOverlap" or "allClips")) return;
                    _settings.ShowSharedShotCollision = mode == "allClips";
                    _settings.TrimShotCollision = mode == "trimOverlap";
                    SaveSettings();
                }
                else if (name == "distance")
                {
                    int distance = Math.Clamp(message.GetProperty("value").GetInt32(), 20, 200);
                    if (IsSliderInput(message)) _distance.Value = distance;
                    else
                    {
                        _distanceInput.Value = distance;
                        // Committing the displayed value must also save a pending drag.
                        TrySaveSettings(_viewerSettingsSave.Flush);
                    }
                }
                else if (name == "style") { if (message.GetProperty("value").GetString() == "Outlines") _outlines.Checked = true; else _filled.Checked = true; }
                else
                {
                    UiToggle? control = name switch { "enabled" => _viewerEnabled, "shots" => _shotCollision, "world" => _worldCollision, "triggers" => _triggers, "walls" => _invisibleWalls, "inspector" => _inspector, "disabled" => _disabledVolumes, "history" => _volumeHistory, _ => null };
                    if (control is not null) control.Checked = message.GetProperty("value").GetBoolean();
                }
                break;
            case "action":
                switch (message.GetProperty("name").GetString())
                {
                    case "launch": if (_launchButton.Enabled) _launchButton.PerformClick(); break;
                    case "choose": BrowseForGame(); break;
                    case "types": _triggerTypes.PerformClick(); break;
                    case "folder": OpenDataDirectory(); break;
                    case "help": ShowHelp(); break;
                    case "desru": OpenLink("https://github.com/bowsr/DESRU/releases/latest"); break;
                    case "wiki": OpenLink("https://github.com/IlyaTsyganov/LAB-Plus/wiki"); break;
                    case "community": OpenLink("https://discord.gg/dtDa9VZ"); break;
                }
                break;
            case "tool":
                string? tool = message.GetProperty("name").GetString();
                if (tool is "Movement lab…" or "Research timeline & path…" or "Entity links…" or "Level state: before / after…" or "Active encounters…" or "Invisible numbers…" or "Finisher Visualizer…" or "Research points…") OpenResearchTool(tool);
                break;
        }
    }
}
