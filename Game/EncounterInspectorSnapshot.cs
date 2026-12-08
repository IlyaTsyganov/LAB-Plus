using System.Globalization;

namespace LabPlus.Game;

public sealed record EncounterRuntimeCommand(string Key, string ParentKey, string Kind, string TypeName,
    int? Target, int? Progress, int? Budget, int? Tracked, int Disabled, int Initialized, int Waiting,
    string Threshold, string Detail, string RuntimeLabel);

public sealed record EncounterRuntimeActor(string CommandKey, uint Id, uint Generation, string ClassName,
    string Name, double? Health, double? MaximumHealth, string State, string Membership, string Detail);

// A separate demand-driven contract: old manager/count and live-number readers
// retain their V1 meaning. Tokens identify one inspector observation session.
public sealed record EncounterInspectorSnapshot(int Process, DateTimeOffset Captured, string Token,
    string Phase, string Map, string WorldIdentity, uint ManagerId, uint ManagerGeneration, int ScriptIndex,
    int Unavailable, string ManagerName, string Detail, IReadOnlyList<EncounterRuntimeCommand> Commands,
    IReadOnlyList<EncounterRuntimeActor> Actors)
{
    public const int MaximumCommands = 128;
    public const int MaximumActors = 2048;
    public const int MaximumBytes = 4_000_000;
    private static readonly object RequestGate = new();
    public bool Ready => Phase is "live" or "paused";
    public bool HasLevelIdentity => Map.Length > 0 && WorldValid(WorldIdentity);
    public string ContextKey => $"{Process}\n{Token}\n{Map}\n{WorldIdentity}\n{ManagerId}:{ManagerGeneration}";
    public bool IsFresh(DateTimeOffset now) => Captured <= now.AddSeconds(5)
        && now - Captured <= TimeSpan.FromSeconds(2);

    public static void Request(string directory, int process, string token, uint managerId,
        uint generation, DateTimeOffset now)
    {
        if (process <= 0 || !TokenValid(token)) throw new ArgumentException("Invalid inspector request identity.");
        // A retired window must not delete a newer window's renewal between
        // its token check and deletion. The application is single-instance;
        // all managed request publishers/cleanup share this short file gate.
        lock (RequestGate)
        {
            Directory.CreateDirectory(directory);
            string path = RequestPath(directory, process), temporary = path + ".tmp";
            File.WriteAllText(temporary, FormattableString.Invariant(
                $"#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1\t{process}\t{now.ToUnixTimeMilliseconds()}\t{token}\t{managerId}\t{generation}\n"));
            File.Move(temporary, path, overwrite: true);
        }
    }

    public static void ClearRequest(string directory, int process, string token)
    {
        if (process <= 0 || !TokenValid(token)) return;
        lock (RequestGate)
        {
            string path = RequestPath(directory, process);
            if (!File.Exists(path) || new FileInfo(path).Length > 512) return;
            string[] fields = File.ReadAllText(path).TrimEnd('\r', '\n').Split('\t');
            if (fields.Length == 6 && fields[0] == "#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1"
                && fields[1] == process.ToString(CultureInfo.InvariantCulture) && fields[3] == token)
            {
                File.Delete(path);
            }
        }
    }

    public static EncounterInspectorSnapshot? Read(string directory, int process, string token,
        uint managerId, uint generation)
    {
        if (process <= 0 || !TokenValid(token)) return null;
        string path = Path.Combine(directory, $"encounter-inspector-{process}.tsv");
        if (!File.Exists(path)) return null;
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        if (stream.Length > MaximumBytes) return null;
        using var reader = new StreamReader(stream);
        var lines = new List<string>();
        int characters = 0;
        while (reader.ReadLine() is { } line)
        {
            characters += line.Length;
            if (characters > MaximumBytes || line.Length > 16384 || lines.Count >= MaximumCommands + MaximumActors + 1) return null;
            lines.Add(line);
        }
        var snapshot = Parse(lines.ToArray());
        return snapshot is not null && snapshot.Process == process && snapshot.Token == token
            && snapshot.ManagerId == managerId && snapshot.ManagerGeneration == generation ? snapshot : null;
    }

    public static EncounterInspectorSnapshot? Parse(string[] lines)
    {
        if (lines.Length is < 1 or > MaximumCommands + MaximumActors + 1) return null;
        var header = lines[0].Split('\t');
        if (header.Length != 13 || !CellsValid(header) || header[0] != "#LABPLUS_ENCOUNTER_INSPECTOR_V1"
            || !Positive(header[1], out int process) || !long.TryParse(header[2], NumberStyles.None, CultureInfo.InvariantCulture, out long epoch)
            || !TokenValid(header[3]) || header[4] is not ("live" or "paused" or "loading" or "unsupported_profile"
                or "metadata_unavailable" or "read_error" or "manager_unavailable" or "waiting_callback")
            || !Unsigned(header[7], out uint manager) || !Unsigned(header[8], out uint generation)
            || !Integer(header[9], out int script) || script < -1
            || !Integer(header[10], out int unavailable) || unavailable < 0) return null;
        DateTimeOffset captured;
        try { captured = DateTimeOffset.FromUnixTimeMilliseconds(epoch); }
        catch (ArgumentOutOfRangeException) { return null; }
        bool ready = header[4] is "live" or "paused";
        if (ready && (header[5].Length == 0 || !WorldValid(header[6]) || header[11].Length == 0)) return null;
        var commands = new List<EncounterRuntimeCommand>();
        var actors = new List<EncounterRuntimeActor>();
        var keys = new HashSet<string>(StringComparer.Ordinal);
        var actorKeys = new HashSet<(string, uint, uint)>();
        foreach (string line in lines.Skip(1))
        {
            string[] cells = line.Split('\t');
            if (!CellsValid(cells)) return null;
            if (cells[0] == "C")
            {
                if (cells.Length != 15 || commands.Count >= MaximumCommands || cells[1].Length is 0 or > 160
                    || !keys.Add(cells[1]) || cells[1] == cells[2] || cells[4].Length == 0
                    || cells[3] is not ("maintain" or "wait_ai_remaining" or "wait_kill_count" or "wait_maintain_complete"
                        or "wait_multiple" or "unknown_wait" or "other")
                    || !OptionalInt(cells[5], out int? target) || !OptionalInt(cells[6], out int? progress)
                    || !OptionalInt(cells[7], out int? budget) || !OptionalInt(cells[8], out int? tracked)
                    || tracked < 0 || progress < 0 || !Flag(cells[9], out int disabled)
                    || !Flag(cells[10], out int initialized) || !Flag(cells[11], out int waiting)
                    || cells[12] is not ("met" or "pending" or "unknown")) return null;
                commands.Add(new(cells[1], cells[2], cells[3], cells[4], target, progress, budget, tracked,
                    disabled, initialized, waiting, cells[12], cells[13], cells[14]));
            }
            else if (cells[0] == "A")
            {
                if (cells.Length != 11 || actors.Count >= MaximumActors || !Unsigned(cells[2], out uint id)
                    || !Unsigned(cells[3], out uint actorGeneration) || cells[4].Length == 0
                    || !actorKeys.Add((cells[1], id, actorGeneration))
                    || !OptionalNumber(cells[6], out double? health) || !OptionalNumber(cells[7], out double? maximum)
                    || maximum is <= 0 || cells[8] is not ("alive" or "dead" or "unknown")) return null;
                actors.Add(new(cells[1], id, actorGeneration, cells[4], cells[5], health, maximum,
                    cells[8], cells[9], cells[10]));
            }
            else return null;
        }
        if (!ready && (commands.Count > 0 || actors.Count > 0)) return null;
        if (commands.Any(command => command.ParentKey.Length > 0 && !keys.Contains(command.ParentKey))
            || actors.Any(actor => actor.CommandKey.Length > 0 && !keys.Contains(actor.CommandKey))) return null;
        // A malformed parent cycle must not reach recursive tree renderers.
        var parents = commands.ToDictionary(command => command.Key, command => command.ParentKey, StringComparer.Ordinal);
        foreach (var command in commands)
        {
            var visited = new HashSet<string>(StringComparer.Ordinal);
            string key = command.Key;
            while (key.Length > 0)
            {
                if (!visited.Add(key)) return null;
                key = parents[key];
            }
        }
        return new(process, captured, header[3], header[4], header[5], header[6], manager, generation,
            script, unavailable, header[11], header[12], commands, actors);
    }

    private static string RequestPath(string directory, int process) => Path.Combine(directory, $"encounter-inspector-{process}.request");
    private static bool TokenValid(string token) => token.Length == 32 && token.All(c => c is >= '0' and <= '9' or >= 'a' and <= 'f');
    private static bool CellsValid(string[] cells) => cells.All(cell => cell.Length <= 1024 && !cell.Any(c => c < 32));
    private static bool Integer(string text, out int value) => int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out value);
    private static bool Unsigned(string text, out uint value) => uint.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out value);
    private static bool Positive(string text, out int value) => int.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out value) && value > 0;
    private static bool Flag(string text, out int value) => Integer(text, out value) && value is >= -1 and <= 1;
    private static bool OptionalInt(string text, out int? value)
    {
        value = null;
        if (text == "?") return true;
        if (!Integer(text, out int number)) return false;
        value = number;
        return true;
    }
    private static bool OptionalNumber(string text, out double? value)
    {
        value = null;
        if (text == "?") return true;
        if (!double.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out double number) || !double.IsFinite(number)) return false;
        value = number;
        return true;
    }
    private static bool WorldValid(string text) => text.Split(':') is [var map, var world]
        && ulong.TryParse(map, NumberStyles.None, CultureInfo.InvariantCulture, out ulong mapId) && mapId != 0
        && ulong.TryParse(world, NumberStyles.None, CultureInfo.InvariantCulture, out ulong worldId) && worldId != 0;
}
