using System.Diagnostics;
using System.Text.Json;

namespace LabPlus;

internal sealed partial class MainForm
{
    private Hud.Runtime.SettingsStore _hudStore = null!;
    private Hud.Runtime.GameMonitor _hudMonitor = null!;
    private bool _labClosing;
    private bool _labGamePathDirty;

    private void InitializeLabFeatures()
    {
        _hudStore = new(Path.Combine(_settingsStore.SettingsDirectory, "hud"));
        SyncLabGamePath();
        Hud.Runtime.GameLauncher.WriteLightingControl(_hudStore, false);
        _hudMonitor = new(_hudStore, _preview || Environment.GetEnvironmentVariable("LABPLUS_STATE_TESTS") == "1");
        _hudMonitor.Updated += (_, _) =>
        {
            if (_labClosing || IsDisposed || !IsHandleCreated) return;
            try { BeginInvoke(() => { if (!_labClosing && !IsDisposed) Workspace?.Publish(); }); }
            catch (InvalidOperationException) { /* The native host has finished closing. */ }
        };
        FormClosing += (_, e) => { if (!e.Cancel) { _labClosing = true; _launchCancellation.Cancel(); } };
        FormClosed += (_, _) =>
        {
            _labClosing = true;
            _hudMonitor.Dispose();
            Hud.Runtime.GameLauncher.WriteLightingControl(_hudStore, false);
        };
    }

    private void SetWorkspaceSize(string? preset)
    {
        var size = preset switch { "mini" => new Size(680,580), "compact" => new Size(820,800), "comfortable" => new Size(920,860), _ => throw new ArgumentException("Unknown window size.") };
        WindowState = FormWindowState.Normal;
        var area = Host is null ? Screen.PrimaryScreen!.WorkingArea : Screen.FromControl(Host).WorkingArea;
        ClientSize = new Size(Math.Min(size.Width,area.Width-40),Math.Min(size.Height,area.Height-40));
        if (Host is not null) Host.Location = new Point(Math.Clamp(Host.Left,area.Left,Math.Max(area.Left,area.Right-Host.Width)),Math.Clamp(Host.Top,area.Top,Math.Max(area.Top,area.Bottom-Host.Height)));
    }

    private void SuspendMismatchedLabGamePath()
    {
        var current = _hudStore.Snapshot();
        if (current.GamePath == _settings.SelectedGamePath &&
            current.AltTabDossierWorkaroundEnabled == _settings.AltTabDossierWorkaroundEnabled) return;
        // A failed settings export must not leave the monitor attached to the
        // previous installation. The existing deferred-save operation retries it.
        _labGamePathDirty = true;
        _hudStore.Preview("gamePath", JsonSerializer.SerializeToElement(""));
    }

    private void SyncLabGamePath()
    {
        var current = _hudStore.Snapshot();
        if (!_labGamePathDirty && current.GamePath == _settings.SelectedGamePath &&
            current.AltTabDossierWorkaroundEnabled == _settings.AltTabDossierWorkaroundEnabled) return;
        _hudStore.Update(s =>
        {
            s.GamePath = _settings.SelectedGamePath;
            s.AltTabDossierWorkaroundEnabled = _settings.AltTabDossierWorkaroundEnabled;
            return true;
        });
        _labGamePathDirty = false;
    }

    private void ConfigureLabLaunch(ProcessStartInfo start) =>
        Hud.Runtime.CombinedLaunchConfiguration.Configure(start, _hudStore);

    private void ApplyAppearance(JsonElement message)
    {
        if (!_settings.CollisionViewerEnabled) return;
        Configuration.VolumeAppearance? appearance = message.GetProperty("name").GetString() switch
        {
            "shots" => _settings.ShotAppearance,
                "world" => _settings.WorldAppearance,
            "triggers" => _settings.TriggerAppearance,
            "walls" => _settings.WallAppearance,
            "inspector" => _settings.InspectorAppearance,
            _ => null
        };
        if (appearance is null) throw new ArgumentException("Unknown geometry type.");
        if (message.TryGetProperty("color", out var color))
        {
            if (!Configuration.VolumeAppearance.ValidColor(color.GetString())) throw new ArgumentException("Use a six-digit RGB color.");
            appearance.Color = color.GetString()!.ToLowerInvariant();
        }
        if (message.TryGetProperty("opacity", out var opacity))
        {
            if (!opacity.TryGetInt32(out int value) || value is < 0 or > 100) throw new ArgumentException("Fill opacity must be 0–100%.");
            appearance.FillOpacity = value;
        }
        SaveSettings();
    }
}
