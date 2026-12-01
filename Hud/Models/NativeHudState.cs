namespace LabPlus.Hud.Models;

// Shared memory contract used by observation and rendering. Values must remain
// compatible with callbacks already installed in the running game.
internal static class NativeHudState
{
    internal const int Size = 8192;
    internal const int CvarSessionPointerOffset = Size - 8;
}
