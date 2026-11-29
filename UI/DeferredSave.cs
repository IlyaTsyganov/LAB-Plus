namespace LabPlus;

// Owned by the UI thread. The callback always saves the current model.
internal sealed class DeferredSave(Action save, Func<long> clock) : IDisposable
{
    internal const int DelayMilliseconds = 300;
    private long? _dueAt;
    private int _version;
    private int _savedVersion;
    private bool _disposed;

    internal void Schedule()
    {
        if (_disposed) return;
        _version++;
        _dueAt = clock() + DelayMilliseconds;
    }

    internal void SaveNow()
    {
        if (_disposed) return;
        _version++;
        Flush();
    }

    internal void SaveIfDue()
    {
        if (_dueAt is long due && clock() >= due) Flush();
    }

    internal void Flush()
    {
        if (_disposed || _savedVersion == _version) return;
        // A failed write stays pending for an explicit retry or the next edit.
        // Do not repeat the same error on every timer tick.
        _dueAt = null;
        int version = _version;
        save();
        _savedVersion = Math.Max(_savedVersion, version);
    }

    public void Dispose()
    {
        try { Flush(); }
        finally { _disposed = true; _dueAt = null; }
    }
}
