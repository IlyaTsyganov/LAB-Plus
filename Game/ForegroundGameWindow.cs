using System.Runtime.InteropServices;

namespace LabPlus.Game;

public enum GameWindowFocus { Unknown, Foreground, Background }

// Read-only window identity observation; no keyboard input or focus changes.
public static class ForegroundGameWindow
{
    public static GameWindowFocus Read(int process)
    {
        if (process <= 0) return GameWindowFocus.Unknown;
        nint window = GetForegroundWindow();
        if (window == 0 || GetWindowThreadProcessId(window, out uint foreground) == 0 || foreground == 0)
            return GameWindowFocus.Unknown;
        return foreground == process ? GameWindowFocus.Foreground : GameWindowFocus.Background;
    }

    [DllImport("user32.dll")] private static extern nint GetForegroundWindow();
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(nint window, out uint process);
}
