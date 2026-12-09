namespace LabPlus.Game;

[Flags]
internal enum ReleasedAltKey { None = 0, Left = 1, Right = 2 }

internal readonly record struct DossierInputSample(bool Foreground, ReleasedAltKey Alt, bool Tab, bool OtherShortcutKey);

// Only a focus roundtrip observed with Alt can request a release. This policy
// never requests a press and cannot clear physical keyboard state.
internal sealed class AltTabDossierPolicy
{
    private bool _initialized;
    private bool _foreground;
    private ReleasedAltKey _lastAlt;
    private bool _lastShortcut;
    private long _observedAt;
    private ReleasedAltKey _armed;
    private long _lostAt;
    private long _returnedAt = -1;
    private long _quietSince = -1;
    internal string Status { get; private set; } = "Disabled";

    internal void Reset(string status = "Disabled")
    {
        _initialized = false;
        _foreground = false;
        _lastAlt = _armed = ReleasedAltKey.None;
        _lastShortcut = false;
        _observedAt = 0;
        _returnedAt = _quietSince = -1;
        Status = status;
    }

    internal ReleasedAltKey Observe(bool enabled, bool windows11, DossierInputSample sample, long now)
    {
        if (!enabled || !windows11)
        {
            Reset(enabled ? "Windows 11 required" : "Disabled");
            return ReleasedAltKey.None;
        }
        if (!_initialized)
        {
            _initialized = true;
            _foreground = sample.Foreground;
            _lastAlt = sample.Alt;
            _lastShortcut = sample.OtherShortcutKey;
            _observedAt = now;
            Status = "Waiting for Alt-Tab";
            return ReleasedAltKey.None;
        }
        if (_foreground && !sample.Foreground)
        {
            bool recent = now >= _observedAt && now - _observedAt <= 100;
            _armed = sample.OtherShortcutKey || _lastShortcut ? ReleasedAltKey.None :
                sample.Alt | (recent ? _lastAlt : ReleasedAltKey.None);
            if (_armed == (ReleasedAltKey.Left | ReleasedAltKey.Right))
            {
                _armed = ReleasedAltKey.None; // Ambiguous two-Alt chords are never repaired.
            }
            _lostAt = now;
            _returnedAt = _quietSince = -1;
            Status = _armed == ReleasedAltKey.None ? "Focus lost without Alt" : "Alt focus loss observed";
        }
        if (!_foreground && sample.Foreground && _armed != ReleasedAltKey.None)
        {
            _returnedAt = now;
            Status = "Waiting for released shortcut keys";
        }
        _foreground = sample.Foreground;
        _lastAlt = sample.Foreground ? sample.Alt : ReleasedAltKey.None;
        _lastShortcut = sample.OtherShortcutKey;
        _observedAt = now;
        if (_armed == ReleasedAltKey.None)
        {
            return ReleasedAltKey.None;
        }
        if (now < _lostAt || now - _lostAt > 300000 || (_returnedAt >= 0 && now - _returnedAt > 1500))
        {
            _armed = ReleasedAltKey.None;
            Status = "Skipped: focus roundtrip expired";
            return ReleasedAltKey.None;
        }
        if (!sample.Foreground || sample.Alt != ReleasedAltKey.None || sample.Tab || sample.OtherShortcutKey)
        {
            _quietSince = -1;
            return ReleasedAltKey.None;
        }
        if (_quietSince < 0)
        {
            _quietSince = now;
        }
        if (_returnedAt < 0 || now - _quietSince < 100)
        {
            return ReleasedAltKey.None;
        }
        var result = _armed;
        _armed = ReleasedAltKey.None;
        Status = "Window-local Alt release requested";
        return result;
    }
}
