using System.Globalization;
using System.Text;

namespace LabPlus.Game;

public sealed record EncounterExecutionArgument(int Index, int FormatTag, string ExpectedSchema,
    string ValueKind, string ValueHex, string ValueText, string Quality);
public sealed record EncounterExecutionPlanEvent(int ScriptIndex, int EventIndex, string EventName,
    string TargetName, string Quality, int Enabled, int ClientDisabled, int ArgumentCount,
    IReadOnlyList<EncounterExecutionArgument> Arguments);
public sealed record EncounterExecutionDispatch(ulong Occurrence, int ScriptIndex, int EventIndex,
    string EventName, string Status, string Quality, DateTimeOffset Observed);
public sealed record EncounterExecutionCommandOrigin(string CommandKey, ulong Occurrence, string Quality);
public sealed record EncounterExecutionEnum(string Type, string Symbol, ulong Value, string Quality);

// Paired with one V1 inspector capture, not a second poll of a moving cursor.
// P/T rows describe events actually observed at dispatch; future authored rows
// remain unverified. Scalar bits and UTF-8 bytes survive text sanitization.
public sealed record EncounterExecutionSnapshot(int Process, DateTimeOffset Captured, string Token,
    string Phase, string Map, string WorldIdentity, uint ManagerId, uint ManagerGeneration,
    int ScriptIndex, string Quality, string Detail, IReadOnlyList<EncounterExecutionPlanEvent> Events,
    IReadOnlyList<EncounterExecutionDispatch> Dispatches,
    IReadOnlyList<EncounterExecutionCommandOrigin> Origins, IReadOnlyList<EncounterExecutionEnum> Enums)
{
    public const int MaximumEvents = 4096;
    public const int MaximumArguments = 64;
    public const int MaximumDispatches = 512;
    public const int MaximumEnums = 4096;
    public const int MaximumBytes = 4_000_000;
    private const int MaximumRows = 1 + MaximumEvents * (MaximumArguments + 1)
        + MaximumDispatches + EncounterInspectorSnapshot.MaximumCommands + MaximumEnums;
    public bool Ready => Phase is "live" or "paused";
    public bool IsFresh(DateTimeOffset now) => Captured <= now.AddSeconds(5)
        && now - Captured <= TimeSpan.FromSeconds(2);

    public static EncounterExecutionSnapshot? Read(string directory, int process, string token,
        uint managerId, uint generation)
    {
        if (process <= 0 || !TokenValid(token)) return null;
        string path = Path.Combine(directory, $"encounter-execution-{process}.tsv");
        if (!File.Exists(path)) return null;
        using var stream = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
        if (stream.Length > MaximumBytes) return null;
        using var content = new MemoryStream();
        byte[] buffer = new byte[8192];
        while (content.Length <= MaximumBytes)
        {
            int count = stream.Read(buffer, 0, (int)Math.Min(buffer.Length, MaximumBytes + 1L - content.Length));
            if (count == 0) break;
            if (content.Length + count > MaximumBytes) return null;
            content.Write(buffer, 0, count);
        }
        string text;
        try { text = new UTF8Encoding(false, true).GetString(content.GetBuffer(), 0, (int)content.Length); }
        catch (DecoderFallbackException) { return null; }
        if (text.EndsWith('\n')) text = text[..^1];
        var result = Parse(text.Split('\n').Select(line => line.TrimEnd('\r')).ToArray());
        return result is not null && result.Process == process && result.Token == token
            && result.ManagerId == managerId && result.ManagerGeneration == generation ? result : null;
    }

    public static EncounterExecutionSnapshot? Parse(string[] lines)
    {
        if (lines.Length is < 1 or > MaximumRows || lines.Any(line => line.Length > 16384)
            || lines.Sum(line => (long)line.Length) > MaximumBytes) return null;
        string[] header = lines[0].Split('\t');
        if (header.Length != 12 || !CellsValid(header) || header[0] != "#LABPLUS_ENCOUNTER_EXECUTION_V1"
            || !Integer(header[1], out int process) || process <= 0 || !Epoch(header[2], out var captured)
            || !TokenValid(header[3]) || header[4] is not ("live" or "paused" or "loading" or "unsupported_profile"
                or "metadata_unavailable" or "read_error" or "manager_unavailable" or "waiting_callback")
            || !uint.TryParse(header[7], NumberStyles.None, CultureInfo.InvariantCulture, out uint manager)
            || !uint.TryParse(header[8], NumberStyles.None, CultureInfo.InvariantCulture, out uint generation)
            || !Integer(header[9], out int scriptIndex) || scriptIndex < -1
            || header[10] is not ("exact" or "partial" or "unavailable")) return null;
        bool ready = header[4] is "live" or "paused";
        if (ready && (header[5].Length == 0 || !WorldValid(header[6]))) return null;
        var events = new Dictionary<(int Script, int Event), EncounterExecutionPlanEvent>();
        var arguments = new Dictionary<(int Script, int Event), List<EncounterExecutionArgument>>();
        var dispatches = new Dictionary<ulong, EncounterExecutionDispatch>();
        var origins = new Dictionary<string, EncounterExecutionCommandOrigin>(StringComparer.Ordinal);
        var enums = new Dictionary<(string Type, string Symbol), EncounterExecutionEnum>();
        foreach (string line in lines.Skip(1))
        {
            if (line.Length > 16384) return null;
            string[] cells = line.Split('\t');
            if (!CellsValid(cells)) return null;
            switch (cells[0])
            {
                case "P":
                    if (cells.Length != 9 || events.Count >= MaximumEvents
                        || !Index(cells[1], out int script) || !Index(cells[2], out int item)
                        || !QualityValid(cells[5]) || !Flag(cells[6], out int enabled)
                        || !Flag(cells[7], out int clientDisabled) || !Integer(cells[8], out int count)
                        || count is < 0 or > MaximumArguments || cells[5] == "exact" && (cells[3].Length == 0 || cells[4].Length == 0)
                        || !events.TryAdd((script, item), new(script, item, cells[3], cells[4], cells[5],
                            enabled, clientDisabled, count, []))) return null;
                    break;
                case "T":
                    if (cells.Length != 10 || !Index(cells[1], out int argumentScript)
                        || !Index(cells[2], out int argumentEvent) || !Integer(cells[3], out int argumentIndex)
                        || argumentIndex is < 0 or >= MaximumArguments || !Integer(cells[4], out int tag)
                        || tag is < 0 or > 255 || !QualityValid(cells[9]) || cells[5].Length > 256
                        || cells[6] is not ("int" or "float" or "bool" or "string" or "entity" or "vector" or "unknown")
                        || !HexValid(cells[7]) || !PayloadValid(cells[6], cells[7], cells[9])
                        || cells[9] == "exact" && !TagValid(tag, cells[6])) return null;
                    var key = (argumentScript, argumentEvent);
                    if (!arguments.TryGetValue(key, out var values)) arguments[key] = values = [];
                    if (values.Count >= MaximumArguments || values.Any(value => value.Index == argumentIndex)) return null;
                    values.Add(new(argumentIndex, tag, cells[5], cells[6], cells[7], cells[8], cells[9]));
                    break;
                case "D":
                    if (cells.Length != 8 || dispatches.Count >= MaximumDispatches
                        || !Occurrence(cells[1], out ulong occurrence) || !Index(cells[2], out int dispatchScript)
                        || !Index(cells[3], out int dispatchEvent) || cells[4].Length == 0
                        || cells[5] is not ("dispatched" or "returned" or "error") || !QualityValid(cells[6])
                        || !Epoch(cells[7], out var observed) || observed > captured.AddSeconds(1)
                        || !dispatches.TryAdd(occurrence, new(occurrence, dispatchScript, dispatchEvent,
                            cells[4], cells[5], cells[6], observed))) return null;
                    break;
                case "B":
                    if (cells.Length != 4 || origins.Count >= EncounterInspectorSnapshot.MaximumCommands
                        || cells[1].Length is 0 or > 160 || !Occurrence(cells[2], out ulong owner)
                        || !QualityValid(cells[3]) || !origins.TryAdd(cells[1], new(cells[1], owner, cells[3]))) return null;
                    break;
                case "E":
                    if (cells.Length != 5 || enums.Count >= MaximumEnums || cells[1].Length is 0 or > 256
                        || cells[2].Length is 0 or > 256 || !QualityValid(cells[4])
                        || cells[3].Length != 16 || !HexValid(cells[3])
                        || !ulong.TryParse(cells[3], NumberStyles.HexNumber, CultureInfo.InvariantCulture, out ulong value)
                        || !enums.TryAdd((cells[1], cells[2]), new(cells[1], cells[2], value, cells[4]))) return null;
                    break;
                default:
                    return null;
            }
        }
        if (!ready && (events.Count > 0 || dispatches.Count > 0 || origins.Count > 0)) return null;
        foreach (var pair in arguments)
        {
            if (!events.TryGetValue(pair.Key, out var item) || pair.Value.Count != item.ArgumentCount
                || !pair.Value.OrderBy(argument => argument.Index).Select(argument => argument.Index)
                    .SequenceEqual(Enumerable.Range(0, item.ArgumentCount))) return null;
            events[pair.Key] = item with { Arguments = pair.Value.OrderBy(argument => argument.Index).ToArray() };
        }
        if (events.Values.Any(item => item.Arguments.Count != item.ArgumentCount)
            || dispatches.Values.Any(dispatch => !events.TryGetValue((dispatch.ScriptIndex, dispatch.EventIndex), out var item)
                || dispatch.EventName != item.EventName)
            || origins.Values.Any(origin => !dispatches.ContainsKey(origin.Occurrence))) return null;
        return new(process, captured, header[3], header[4], header[5], header[6], manager, generation,
            scriptIndex, header[10], header[11], events.Values.OrderBy(item => item.ScriptIndex)
                .ThenBy(item => item.EventIndex).ToArray(), dispatches.Values.OrderBy(item => item.Occurrence).ToArray(),
            origins.Values.ToArray(), enums.Values.ToArray());
    }

    private static bool PayloadValid(string kind, string hex, string quality) => quality != "exact" || kind switch
    {
        "int" or "bool" => hex.Length == 16,
        "float" => hex.Length == 8,
        "string" or "entity" => hex.Length % 2 == 0,
        "vector" => hex.Length == 24,
        _ => false
    };
    private static bool TagValid(int tag, string kind) => (tag, kind) is
        (105, "int") or (102, "float") or (98, "bool") or (115, "string") or (101, "entity") or (118, "vector");
    private static bool HexValid(string text) => text.Length <= 8192 && text.All(c => c is >= '0' and <= '9' or >= 'a' and <= 'f');
    private static bool QualityValid(string text) => text is "exact" or "unknown";
    private static bool CellsValid(string[] cells) => cells.All(cell => cell.Length <= 8192 && !cell.Any(c => c < 32));
    private static bool TokenValid(string text) => text.Length == 32 && text.All(c => c is >= '0' and <= '9' or >= 'a' and <= 'f');
    private static bool Integer(string text, out int value) => int.TryParse(text, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out value);
    private static bool Index(string text, out int value) => Integer(text, out value) && value is >= 0 and < 65536;
    private static bool Flag(string text, out int value) => Integer(text, out value) && value is >= -1 and <= 1;
    private static bool Occurrence(string text, out ulong value) => ulong.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out value) && value != 0;
    private static bool Epoch(string text, out DateTimeOffset value)
    {
        value = default;
        if (!long.TryParse(text, NumberStyles.None, CultureInfo.InvariantCulture, out long epoch)) return false;
        try
        {
            value = DateTimeOffset.FromUnixTimeMilliseconds(epoch);
            return true;
        }
        catch (ArgumentOutOfRangeException) { return false; }
    }
    private static bool WorldValid(string text) => text.Split(':') is [var map, var world]
        && ulong.TryParse(map, NumberStyles.None, CultureInfo.InvariantCulture, out ulong mapId) && mapId != 0
        && ulong.TryParse(world, NumberStyles.None, CultureInfo.InvariantCulture, out ulong worldId) && worldId != 0;
}
