using System.Text.Json;

namespace LabPlus;

internal sealed partial class MainForm
{
    private readonly DeferredSave _viewerSettingsSave;
    private readonly DeferredSave _hudSettingsSave;
    private readonly System.Windows.Forms.Timer _settingsSaveTimer = new() { Interval = 50 };
    private readonly Action<Exception>? _reportSettingsError;

    private void InitializeSettingsSaving()
    {
        _settingsSaveTimer.Tick += (_, _) => SaveDeferredSettingsIfDue();
        _settingsSaveTimer.Start();
        FormClosing += (_, e) => { if (!FlushPendingSettings()) e.Cancel = true; };
        FormClosed += (_, _) =>
        {
            _labClosing = true;
            _settingsSaveTimer.Dispose();
            // Also covers direct disposal and closing before a host was created.
            TrySaveSettings(_viewerSettingsSave.Dispose);
            TrySaveSettings(_hudSettingsSave.Dispose);
        };
    }

    private void PersistViewerSettings()
    {
        SuspendMismatchedLabGamePath();
        _settingsStore.Save(_settings);
        SyncLabGamePath();
        if (!_preview) _layerRegistration.Disable();
    }

    private void PersistHudSettings()
    {
        _hudStore.Save();
        Hud.Runtime.GameLauncher.WriteLightingControl(_hudStore, !_labClosing && _hudMonitor.CanApplyFeatures);
    }

    private void SaveSettings()
    {
        if (!_loadingControls) TrySaveSettings(_viewerSettingsSave.SaveNow);
    }

    private void DeferViewerSettings()
    {
        if (!_loadingControls) _viewerSettingsSave.Schedule();
    }

    private void ApplyLabSetting(JsonElement message)
    {
        string name = message.GetProperty("name").GetString() ?? "";
        if (!_hudStore.Preview(name, message.GetProperty("value"))) throw new ArgumentException("Invalid LAB setting.");
        if (name == "tintOpacity" && IsSliderInput(message)) _hudSettingsSave.Schedule();
        else TrySaveSettings(_hudSettingsSave.SaveNow);
    }

    private static bool IsSliderInput(JsonElement message) =>
        message.TryGetProperty("deferSave", out var defer) && defer.ValueKind == JsonValueKind.True;

    internal void SaveDeferredSettingsIfDue()
    {
        TrySaveSettings(_viewerSettingsSave.SaveIfDue);
        TrySaveSettings(_hudSettingsSave.SaveIfDue);
    }

    internal bool FlushPendingSettings()
    {
        bool viewerSaved = TrySaveSettings(_viewerSettingsSave.Flush);
        bool hudSaved = TrySaveSettings(_hudSettingsSave.Flush);
        return viewerSaved && hudSaved;
    }

    private bool TrySaveSettings(Action save)
    {
        try { save(); return true; }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidOperationException or System.Security.SecurityException)
        {
            if (_reportSettingsError is not null) _reportSettingsError(ex);
            else if (IsDisposed || _labClosing) Hud.Diagnostics.Log.Warning(ex, "Settings could not be applied");
            else WorkspaceDialog.Show(this, "Settings could not be applied: " + ex.Message, "LAB Plus Settings", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return false;
        }
    }
}
