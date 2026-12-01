namespace LabPlus.Hud.Models;

// Position is the command ID used by retained native callbacks and mailboxes.
// Keep existing names and their order when extending this shared contract.
internal static class NativeHudCommands
{
    internal static IReadOnlyList<string> Names { get; } = Array.AsReadOnly(new[]
    {
        "labplus_speedometer_show",
        "labplus_speedometer_x_pos",
        "labplus_speedometer_y_pos",
        "labplus_speedometer_size",
        "labplus_lowhptintopacity",
        "labplus_speedometer_landing_show",
        "labplus_speedometer_color",
        "labplus_speedometer_vertical_show",
        "labplus_speedometer_sign_vertical"
    });

    internal static int IndexOf(string? name)
    {
        for (int index = 0; index < Names.Count; index++)
            if (string.Equals(Names[index], name, StringComparison.Ordinal)) return index;
        return -1;
    }
}
