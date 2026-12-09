namespace LabPlus.Hud.Models;

internal sealed class MeterSettings
{
    public bool Enabled { get; set; } = true;
    public int X { get; set; }
    public int Y { get; set; } = 860;
    public double Size { get; set; } = 3;
    public string Color { get; set; } = "#ffffff";
}

internal sealed class LabSettings
{
    public string GamePath { get; set; } = "";
    public bool LightingFix { get; set; } = true;
    public bool ModbotFix { get; set; } = true;
    public bool RemoveCheckpointDelay { get; set; }
    public bool AltTabDossierWorkaroundEnabled { get; set; }
    public bool HideDriverName { get; set; } = true;
    public bool SpeedometersEnabled { get; set; }
    public double TintOpacity { get; set; } = 100;
    public bool VerticalShowSign { get; set; } = true;
    public MeterSettings Current { get; set; } = new() { X = 160, Color = "#f1f1f1" };
    public MeterSettings Landing { get; set; } = new() { X = 720, Color = "#e4ba73" };
    public MeterSettings Vertical { get; set; } = new() { X = 1280, Color = "#8ad5e9" };
    internal const string DefaultGamePath = @"C:\Program Files (x86)\Steam\steamapps\common\DOOMEternal\DOOMEternalx64vk.exe";

    internal MeterSettings Meter(string key) => key switch
    {
        "current" => Current,
        "landing" => Landing,
        "vertical" => Vertical,
        _ => throw new ArgumentException("Unknown speedometer")
    };
}
