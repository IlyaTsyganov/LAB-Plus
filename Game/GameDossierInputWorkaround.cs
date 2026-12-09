using System.Runtime.InteropServices;

namespace LabPlus.Game;

internal readonly record struct DossierWindowInput(IntPtr Window, uint Process, ReleasedAltKey Alt, bool Tab, bool OtherShortcutKey)
{
    internal bool IsTarget(int process) => Window != IntPtr.Zero && process > 0 && Process == (uint)process;
    internal DossierInputSample ForTarget(int process) => new(IsTarget(process), Alt, Tab, OtherShortcutKey);
}

// Owned and polled by the verified game monitor. No hooks, process-memory writes,
// SendInput or keyboard-state changes: the release goes to the game window only.
internal sealed class GameDossierInputWorkaround
{
    private readonly AltTabDossierPolicy _policy = new();
    private readonly Action<string> _diagnostic;
    private readonly Func<DossierWindowInput> _readInput;
    private readonly Func<IntPtr, ReleasedAltKey, bool> _release;
    private readonly Func<bool> _windows11;
    private readonly Func<long> _clock;
    private int _process;
    private string _lastStatus = "";
    internal string Status => _policy.Status;

    internal GameDossierInputWorkaround(Action<string> diagnostic) : this(diagnostic, ReadInput, Release,
        () => OperatingSystem.IsWindowsVersionAtLeast(10, 0, 22000), () => Environment.TickCount64) { }

    internal GameDossierInputWorkaround(Action<string> diagnostic, Func<DossierWindowInput> readInput,
        Func<IntPtr, ReleasedAltKey, bool> release, Func<bool> windows11, Func<long> clock)
    {
        _diagnostic = diagnostic;
        _readInput = readInput;
        _release = release;
        _windows11 = windows11;
        _clock = clock;
    }

    internal void Update(bool enabled, int process)
    {
        if (_process != process)
        {
            _policy.Reset("Game identity changed");
            _process = process;
        }
        if (!enabled || process <= 0 || !_windows11())
        {
            _policy.Reset(enabled && process > 0 ? "Windows 11 required" : "Disabled");
            PublishStatus();
            return;
        }
        var observed = _readInput();
        var release = _policy.Observe(true, true, observed.ForTarget(process), _clock());
        if (release != ReleasedAltKey.None)
        {
            // Recheck at the external boundary. A physical Alt/AltGr/Tab/shortcut
            // press or a changed foreground cancels this attempt; never retry it.
            var current = _readInput();
            if (!current.IsTarget(process) || current.Window != observed.Window ||
                current.Alt != ReleasedAltKey.None || current.Tab || current.OtherShortcutKey)
            {
                _diagnostic("Dossier workaround: skipped after input/focus changed");
            }
            else
            {
                bool sent = _release(current.Window, release);
                _diagnostic(sent ? "Dossier workaround: sent window-local Alt key-up; in-game result unverified" :
                    "Dossier workaround: window message failed or timed out; no retry");
            }
        }
        PublishStatus();
    }

    private void PublishStatus()
    {
        if (_lastStatus != _policy.Status)
        {
            _lastStatus = _policy.Status;
            _diagnostic("Dossier workaround: " + _lastStatus);
        }
    }

    private static DossierWindowInput ReadInput()
    {
        var window = GetForegroundWindow();
        GetWindowThreadProcessId(window, out uint process);
        bool left = Down(0xa4), right = Down(0xa5);
        var alt = (left ? ReleasedAltKey.Left : 0) | (right ? ReleasedAltKey.Right : 0);
        bool tab = Down(0x09);
        bool shortcut = Down(0x11) || Down(0x10) || Down(0x5b) || Down(0x5c);
        return new(window, process, alt, tab, shortcut);
    }

    private static bool Release(IntPtr window, ReleasedAltKey keys)
    {
        // Bounded synchronous delivery reduces delayed-release risk. A timeout does
        // not prove non-delivery; treat it as unverified and never retry.
        const uint flags = 0x0001 | 0x0002 | 0x0020; // BLOCK | ABORTIFHUNG | ERRORONEXIT
        bool Send(int state) => SendMessageTimeoutW(window, 0x0105, 0x12, new IntPtr(state), flags, 50, out _) != IntPtr.Zero;
        if ((keys & ReleasedAltKey.Left) != 0 && !Send(unchecked((int)0xe0380001))) return false;
        if ((keys & ReleasedAltKey.Right) != 0 && !Send(unchecked((int)0xe1380001))) return false;
        return true;
    }

    private static bool Down(int key) => (GetAsyncKeyState(key) & 0x8000) != 0;
    [DllImport("user32.dll")] private static extern short GetAsyncKeyState(int key);
    [DllImport("user32.dll")] private static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out uint process);
    [DllImport("user32.dll", SetLastError = true)]
    private static extern IntPtr SendMessageTimeoutW(IntPtr window, uint message, nuint key, IntPtr state,
        uint flags, uint timeout, out nuint result);
}
