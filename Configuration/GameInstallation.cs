using System.Text.Json.Serialization;

namespace LabPlus.Configuration;

public sealed class GameInstallation
{
    public string Id { get; set; } = Guid.NewGuid().ToString("N");
    public string ExecutablePath { get; set; } = "";
    // An empty name follows version detection; a custom name survives updates.
    public string Name { get; set; } = "";
    public string DetectedVersion { get; set; } = "";

    [JsonIgnore]
    public string DisplayName => string.IsNullOrWhiteSpace(Name)
        ? string.IsNullOrEmpty(DetectedVersion) ? "Unknown version" : DetectedVersion
        : Name;
}
