using System.Globalization;
using System.Text;
using System.Buffers;

namespace LabPlus.Game;

public sealed record EncounterHighlightContext(int Process, string Map, string WorldIdentity, uint ManagerId, uint ManagerGeneration);
public sealed record EncounterHighlightTarget(uint Id, uint Generation, string ClassName);
public sealed record EncounterTriggerObservation(string Role, string ReferenceField, uint Id, uint Generation,
    string Name, string ClassName, string Geometry, string Status)
{
    public bool RelationVerified => true;
}
public sealed record EncounterTriggerHighlightSnapshot(EncounterHighlightContext Context, EncounterHighlightTarget? Target,
    string Token, ulong Revision, DateTimeOffset Captured, string Status, string Geometry, string Detail,
    int Unavailable, IReadOnlyList<EncounterTriggerObservation> Triggers)
{
    public bool IsFresh(DateTimeOffset now) => Captured <= now.AddSeconds(1) && now - Captured <= TimeSpan.FromSeconds(1);
    public bool HasFreshHighlight(DateTimeOffset now) => Status == "ready" && Geometry == "bounds" && IsFresh(now)
        && now - Captured <= TimeSpan.FromMilliseconds(350);
}

// One inspector owns one channel lease. A displaced owner's refresh/cleanup
// cannot overwrite or delete the next owner's selection.
public sealed class EncounterTriggerHighlightSession : IDisposable
{
    private static readonly object FileGate = new();
    private readonly object _gate = new();
    private readonly string _directory;
    private readonly string _token = Guid.NewGuid().ToString("N");
    private Task _tail = Task.CompletedTask;
    private Task<EncounterTriggerHighlightSnapshot?>? _inFlight;
    private Selection? _inFlightSelection;
    private Selection? _selection;
    private ulong _revision;
    private DateTimeOffset _lastAck;
    private bool _disposed;
    private sealed record Selection(EncounterHighlightContext Context, EncounterHighlightTarget? Target, ulong Revision);

    public EncounterTriggerHighlightSession(string directory) => _directory = directory;
    public bool IsCurrent(EncounterTriggerHighlightSnapshot snapshot)
    {
        lock (_gate) return !_disposed && _selection is { } current && snapshot.Token == _token
            && snapshot.Revision == current.Revision && snapshot.Context == current.Context && snapshot.Target == current.Target;
    }
    public Task<EncounterTriggerHighlightSnapshot?> InspectAsync(EncounterHighlightContext context) => Select(context, null, discovery: true);
    public Task<EncounterTriggerHighlightSnapshot?> SelectAsync(EncounterHighlightContext context, EncounterHighlightTarget target) => Select(context, target, discovery: false);

    private Task<EncounterTriggerHighlightSnapshot?> Select(EncounterHighlightContext context, EncounterHighlightTarget? target, bool discovery)
    {
        if (context.Process <= 0 || context.Map.Length == 0 || !Cell(context.Map) || !World(context.WorldIdentity)
            || target is not null && (!Cell(target.ClassName) || target.ClassName.Length == 0))
            throw new ArgumentException("Invalid encounter highlight context.");
        lock (_gate)
        {
            ObjectDisposedException.ThrowIf(_disposed, this);
            if (_selection is { } previous && previous.Context.Process != context.Process)
                QueueClear(previous);
            _selection = new(context, target, ++_revision);
            _lastAck = default;
            return Queue(_selection, acquire: !discovery, discovery: discovery);
        }
    }

    public Task<EncounterTriggerHighlightSnapshot?> RefreshAsync()
    {
        lock (_gate)
        {
            if (_disposed || _selection is null) return Task.FromResult<EncounterTriggerHighlightSnapshot?>(null);
            return Queue(_selection, acquire: false);
        }
    }

    private Task<EncounterTriggerHighlightSnapshot?> Queue(Selection selected, bool acquire, bool discovery = false)
    {
        if (!acquire && _inFlight is { IsCompleted: false } && ReferenceEquals(_inFlightSelection, selected)) return _inFlight;
        var result = _tail.ContinueWith(_ => Exchange(selected, acquire, discovery), CancellationToken.None,
            TaskContinuationOptions.None, TaskScheduler.Default);
        _tail = result;
        _inFlight = result;
        _inFlightSelection = selected;
        return result;
    }

    private EncounterTriggerHighlightSnapshot? Exchange(Selection selected, bool acquire, bool discovery)
    {
        lock (FileGate)
        lock (_gate)
        {
            if (_disposed || !ReferenceEquals(_selection, selected)) return null;
            Directory.CreateDirectory(_directory);
            string path = RequestPath(selected.Context.Process);
            bool exists = File.Exists(path);
            if (!acquire && (discovery ? exists && !Owns(path, selected.Revision, allowEarlier: true, allowExpiredForeign: true) : !exists || !Owns(path, selected.Revision)))
                return new(selected.Context, selected.Target, _token, selected.Revision, DateTimeOffset.UtcNow,
                    "owner_lost", "none", "Another selection owns this highlight channel. Select a trigger again to acquire it.", 0, []);
            var c = selected.Context;
            var t = selected.Target;
            string text = string.Join('\t', "#LABPLUS_ENCOUNTER_HIGHLIGHT_REQUEST_V1", c.Process.ToString(CultureInfo.InvariantCulture),
                DateTimeOffset.UtcNow.ToUnixTimeMilliseconds().ToString(CultureInfo.InvariantCulture), _token,
                selected.Revision.ToString(CultureInfo.InvariantCulture), t is null ? "inspect" : "pin", c.Map, c.WorldIdentity,
                c.ManagerId.ToString(CultureInfo.InvariantCulture), c.ManagerGeneration.ToString(CultureInfo.InvariantCulture),
                (t?.Id ?? 0).ToString(CultureInfo.InvariantCulture), (t?.Generation ?? 0).ToString(CultureInfo.InvariantCulture), t?.ClassName ?? "");
            File.WriteAllText(path + ".tmp", text + "\n");
            File.Move(path + ".tmp", path, true);
            var snapshot = Read(_directory, selected.Context, selected.Target, _token, selected.Revision, DateTimeOffset.UtcNow);
            if (snapshot is null || snapshot.Captured < _lastAck) return null;
            _lastAck = snapshot.Captured;
            return snapshot;
        }
    }

    public Task ClearAsync()
    {
        lock (_gate)
        {
            var previous = _selection;
            _selection = null;
            ++_revision;
            if (previous is null) return _tail;
            QueueClear(previous);
            return _tail;
        }
    }
    private void QueueClear(Selection previous)
    {
        _tail = _tail.ContinueWith(_ => {
                lock (FileGate)
                {
                    string path = RequestPath(previous.Context.Process);
                    if (File.Exists(path) && Owns(path, previous.Revision, allowEarlier: true)) File.Delete(path);
                }
            }, CancellationToken.None, TaskContinuationOptions.None, TaskScheduler.Default);
    }
    private string RequestPath(int process) => Path.Combine(_directory, $"encounter-highlight-{process}.request");
    private bool Owns(string path, ulong revision, bool allowEarlier = false, bool allowExpiredForeign = false)
    {
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        string? text = ReadBounded(stream, 4096);
        if (text is null) return false;
        var fields = text.TrimEnd('\r', '\n').Split('\t');
        if (fields.Length != 13 || fields[0] != "#LABPLUS_ENCOUNTER_HIGHLIGHT_REQUEST_V1") return false;
        if (fields[3] == _token) return ulong.TryParse(fields[4], NumberStyles.None, CultureInfo.InvariantCulture, out ulong ownedRevision)
            && (allowEarlier ? ownedRevision <= revision : ownedRevision == revision);
        if (!allowExpiredForeign || !long.TryParse(fields[2], NumberStyles.None, CultureInfo.InvariantCulture, out long created) || created < 0) return false;
        long now = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
        return created > now ? created - now > 1000 : now - created > 3000;
    }
    public void Dispose()
    {
        lock (_gate)
        {
            if (_disposed) return;
            _ = ClearAsync().ContinueWith(task => _ = task.Exception, TaskScheduler.Default);
            _disposed = true;
        }
    }

    public static EncounterTriggerHighlightSnapshot? Read(string directory, EncounterHighlightContext context,
        EncounterHighlightTarget? target, string token, ulong revision, DateTimeOffset now)
    {
        string path = Path.Combine(directory, $"encounter-highlight-{context.Process}.tsv");
        if (!File.Exists(path)) return null;
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        string? text = ReadBounded(stream, 262144);
        if (text is null) return null;
        using var reader = new StringReader(text);
        var h = reader.ReadLine()?.Split('\t');
        if (h is not { Length: 16 } || !h.All(Cell) || h[0] != "#LABPLUS_ENCOUNTER_HIGHLIGHT_V1"
            || h[1] != context.Process.ToString(CultureInfo.InvariantCulture) || h[3] != token
            || h[4] != revision.ToString(CultureInfo.InvariantCulture) || h[6] != context.Map || h[7] != context.WorldIdentity
            || h[8] != context.ManagerId.ToString(CultureInfo.InvariantCulture) || h[9] != context.ManagerGeneration.ToString(CultureInfo.InvariantCulture)
            || h[10] != (target?.Id ?? 0).ToString(CultureInfo.InvariantCulture) || h[11] != (target?.Generation ?? 0).ToString(CultureInfo.InvariantCulture)
            || h[12] != (target?.ClassName ?? "") || !long.TryParse(h[2], out long epoch)
            || h[5] is not ("ready" or "inspected" or "unavailable" or "unsupported" or "loading")
            || h[13] is not ("bounds" or "none") || !int.TryParse(h[15], out int unavailable) || unavailable < 0) return null;
        DateTimeOffset captured;
        try { captured = DateTimeOffset.FromUnixTimeMilliseconds(epoch); } catch (ArgumentOutOfRangeException) { return null; }
        if (captured > now.AddSeconds(1) || now - captured > TimeSpan.FromSeconds(1)) return null;
        var rows = new List<EncounterTriggerObservation>();
        var identities = new HashSet<(string, uint, uint)>();
        while (reader.ReadLine() is { } line)
        {
            var cells = line.Split('\t');
            if (rows.Count >= 256 || cells.Length != 9 || !cells.All(Cell) || cells[0] != "T"
                || !uint.TryParse(cells[3], out uint id) || !uint.TryParse(cells[4], out uint generation)
                || !identities.Add((cells[2], id, generation)) || cells[6].Length == 0
                || cells[7] is not ("bounds" or "none") || cells[8] is not ("available" or "unavailable")
                || (cells[7] == "bounds") != (cells[8] == "available")) return null;
            rows.Add(new(cells[1], cells[2], id, generation, cells[5], cells[6], cells[7], cells[8]));
        }
        if ((h[5] == "ready") != (h[13] == "bounds") || h[5] == "ready" && (target is null || !rows.Any(row =>
            row.Id == target.Id && row.Generation == target.Generation && row.ClassName == target.ClassName && row.Geometry == "bounds"))) return null;
        return new(context, target, token, revision, captured, h[5], h[13], h[14], unavailable, rows.AsReadOnly());
    }
    private static bool Cell(string text) => text.Length <= 1024 && !text.Any(c => c < 32 || c == 127);
    internal static string? ReadBounded(Stream stream, int limit)
    {
        byte[] bytes = ArrayPool<byte>.Shared.Rent(limit + 1);
        try
        {
            int length = 0;
            while (length <= limit)
            {
                int read = stream.Read(bytes, length, limit + 1 - length);
                if (read == 0) break;
                length += read;
            }
            if (length > limit) return null;
            try { return new UTF8Encoding(false, true).GetString(bytes, 0, length); }
            catch (DecoderFallbackException) { return null; }
        }
        finally { ArrayPool<byte>.Shared.Return(bytes); }
    }
    private static bool World(string text) => text.Split(':') is { Length: 2 } values
        && values.All(value => ulong.TryParse(value, NumberStyles.None, CultureInfo.InvariantCulture, out ulong number) && number > 0);
}
