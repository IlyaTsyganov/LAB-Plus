using LabPlus.Hud.Diagnostics;

namespace LabPlus.Hud.Memory;

// Registry discovery and string reads run outside the 20 Hz HUD update. The
// game render callback only sees a published immutable page of text.
internal sealed class ProtectedCvarSampler : IDisposable
{
    private readonly CancellationTokenSource _stop = new();
    private readonly Task _worker;
    private IReadOnlyList<CvarDifference> _snapshot = Array.Empty<CvarDifference>();
    internal IReadOnlyList<CvarDifference> Snapshot => Volatile.Read(ref _snapshot);

    internal ProtectedCvarSampler(ProtectedCvarMonitor monitor, CheatCvarSession session)
        : this(async () => {
            await session.BeginAsync();
            return session.DisplayChanges(monitor.Read());
        }) { }

    // The full registry/name/reset-string cache remains owned by the monitor.
    // Only its bounded current-value read runs on this faster cadence. A slow
    // read never overlaps another read or creates a catch-up queue.
    internal ProtectedCvarSampler(Func<Task<IReadOnlyList<CvarDifference>>> read,
        Func<long>? clock = null, Func<int, CancellationToken, Task>? delay = null,
        Action<Exception>? reportFailure = null)
    {
        clock ??= () => Environment.TickCount64;
        delay ??= Task.Delay;
        reportFailure ??= error => Log.Warning(error, "Cheat cvar monitor unavailable; other LAB features remain active");
        _worker = Task.Run(async () => {
            bool failed = false;
            try {
                while(!_stop.IsCancellationRequested) {
                    long started = clock();
                    try {
                        var current = await read();
                        _stop.Token.ThrowIfCancellationRequested();
                        if(!current.SequenceEqual(Snapshot)) Volatile.Write(ref _snapshot, current);
                        failed = false;
                    } catch(Exception e) when(e is IOException or InvalidOperationException or System.ComponentModel.Win32Exception) {
                        Volatile.Write(ref _snapshot, Array.Empty<CvarDifference>());
                        if(!failed) reportFailure(e);
                        failed = true;
                    }
                    int wait = failed ? 500 : (int)Math.Clamp(100 - Math.Max(0, clock() - started), 1, 100);
                    await delay(wait, _stop.Token);
                }
            } catch(OperationCanceledException) { }
        });
    }
    public void Dispose() { _stop.Cancel(); _worker.GetAwaiter().GetResult(); _stop.Dispose(); }
}
