using System.Globalization;
using System.Text;

namespace LabPlus.Game;

public enum EncounterScriptParseStatus { Found, Missing, Ambiguous, Malformed, Limited }
public enum EncounterEventKind { Other, Spawn, Maintain, StopMaintaining, BlockingWait, Flow }
public sealed record EncounterSourceSpan(int StartOffset, int Length, int FirstLine, int LastLine);
public sealed record EncounterScriptValue(string Type, string Value, EncounterSourceSpan Span, bool IsBlock);
public sealed record EncounterScriptArgument(int Index, IReadOnlyList<EncounterScriptValue> Values, EncounterSourceSpan Span)
{
    public string Type => Values.Count == 1 ? Values[0].Type : "Compound";
    public string Value => Values.Count == 1 ? Values[0].Value : "Multiple typed values; see raw argument.";
}
public sealed record EncounterMaintainData(string SpawnTypes, int DesiredCount, int MaximumSpawns, double MinimumDelay,
    int RespawnThreshold, string SpawnGroup, string GroupLabel, double MaximumDelay);
public sealed record EncounterScriptEvent(int Index, string Name, EncounterEventKind Kind,
    IReadOnlyList<EncounterScriptArgument> Arguments, EncounterSourceSpan Span)
{
    public EncounterMaintainData? Maintain { get; init; }
    public string? GroupLabel { get; init; }
    public bool BindingSupported { get; init; }
    public bool Enabled { get; init; } = true;
    public bool ClientDisabled { get; init; }
}
public sealed record EncounterScriptDefinition(int Index, string Target, IReadOnlyList<EncounterScriptEvent> Events, EncounterSourceSpan Span)
{
    public bool BindingSupported { get; init; }
}
public sealed record EncounterScriptParseResult(EncounterScriptParseStatus Status, string Message, EncounterScriptDocument? Document);

// Authored data only. File order and wait classifications never prove that a
// runtime event has executed, completed or satisfied its condition.
public sealed class EncounterScriptDocument
{
    public const int MaximumManagerCharacters = 8 * 1024 * 1024;
    public const int MaximumDepth = 128;
    private const int MaximumNodes = 200000, MaximumItems = 65536;
    public EntityTextDocument Source { get; }
    public string ManagerName { get; }
    public EncounterSourceSpan Span { get; }
    public IReadOnlyList<EncounterScriptDefinition> Scripts { get; }
    public IReadOnlyList<string> Diagnostics { get; }

    private EncounterScriptDocument(EntityTextDocument source, string manager, EncounterSourceSpan span,
        IReadOnlyList<EncounterScriptDefinition> scripts, IReadOnlyList<string> diagnostics)
    {
        Source = source; ManagerName = manager; Span = span; Scripts = scripts; Diagnostics = diagnostics;
    }

    public string Raw(EncounterSourceSpan span)
    {
        if (span.StartOffset < Span.StartOffset || span.Length < 0
            || (long)span.StartOffset + span.Length > (long)Span.StartOffset + Span.Length)
            throw new ArgumentOutOfRangeException(nameof(span));
        return Source.Text.Substring(span.StartOffset, span.Length);
    }

    public static EncounterScriptParseResult Parse(EntityTextDocument source, string managerName, CancellationToken cancellation = default)
    {
        cancellation.ThrowIfCancellationRequested();
        var matches = source.FindDeclarations(managerName);
        if (matches.Count == 0) return new(EncounterScriptParseStatus.Missing, "No exact source declaration for this manager.", null);
        if (matches.Count != 1) return new(EncounterScriptParseStatus.Ambiguous, "Manager name has multiple source declarations; none was selected.", null);
        if (matches[0].Class != "idEncounterManager")
            return new(EncounterScriptParseStatus.Missing, "The exact source declaration is not an idEncounterManager.", null);
        var match = matches[0];
        int start = source.LineOffset(match.FirstLine);
        int end = match.LastLine + 1 < source.LineCount ? source.LineOffset(match.LastLine + 1) : source.Text.Length;
        if (end - start > MaximumManagerCharacters)
            return new(EncounterScriptParseStatus.Limited, "Encounter declaration exceeds the 8,388,608 character parser limit.", null);
        try
        {
            var parser = new Parser(source, start, end, cancellation);
            var manager = parser.Manager(managerName);
            var diagnostics = new List<string>();
            Node? edit = One(manager.Definition, "edit");
            if (edit is { IsBlock: false }) throw Bad("Encounter edit must be a source block.");
            Node? component = edit is null ? null : One(edit, "encounterComponent");
            if (component is { IsBlock: false }) throw Bad("encounterComponent must be a source block.");
            Node? groups = component is null ? null : One(component, "entityEvents");
            var scripts = new List<EncounterScriptDefinition>();
            if (groups is null) diagnostics.Add("No authored encounterComponent.entityEvents block is present.");
            else foreach (var (index, script) in Items(groups, "entityEvents", diagnostics))
            {
                cancellation.ThrowIfCancellationRequested();
                string target = Scalar(script, "entity") ?? "";
                var events = new List<EncounterScriptEvent>();
                var eventList = One(script, "events");
                if (eventList is null) diagnostics.Add($"Script item[{index}] has no events block; its raw source is retained.");
                else foreach (var (eventIndex, item) in Items(eventList, $"script[{index}].events", diagnostics))
                {
                    cancellation.ThrowIfCancellationRequested();
                    var call = One(item, "eventCall");
                    string name = call is null ? "(unrecognized event item)" : Scalar(call, "eventDef") ?? "(unnamed event)";
                    var arguments = new List<EncounterScriptArgument>();
                    var args = call is null ? null : One(call, "args");
                    if (args is not null) foreach (var (argumentIndex, argument) in Items(args, $"script[{index}].event[{eventIndex}].args", diagnostics))
                    {
                        cancellation.ThrowIfCancellationRequested();
                        var values = argument.Children.Select(value => new EncounterScriptValue(value.Key,
                            value.IsBlock ? source.Text[value.Start..value.End] : value.Value,
                            SpanOf(source, value), value.IsBlock)).ToArray();
                        // Scalar/unknown item forms are retained, too; no argument
                        // or event is discarded because its schema is unfamiliar.
                        if (!argument.IsBlock) values = [new("(scalar item)", argument.Value, SpanOf(source, argument), false)];
                        arguments.Add(new(argumentIndex, values, SpanOf(source, argument)));
                    }
                    var parsed = new EncounterScriptEvent(eventIndex, name, Kind(name), arguments, SpanOf(source, item));
                    bool? enabled = Boolean(item, "eventEnabled", true), clientDisabled = Boolean(item, "clientDisabled", false);
                    bool supported = item.Children.All(child => child.Key is "eventCall" or "eventEnabled" or "clientDisabled")
                        && call is not null && call.Children.All(child => child.Key is "eventDef" or "args")
                        && Scalar(call, "eventDef") is { Length: > 0 }
                        && enabled is not null && clientDisabled is not null
                        && (args is null || CompleteArguments(args, arguments));
                    parsed = parsed with { GroupLabel = Label(parsed), Maintain = Maintain(parsed), BindingSupported = supported,
                        Enabled = enabled ?? true, ClientDisabled = clientDisabled ?? false };
                    events.Add(parsed);
                }
                scripts.Add(new(index, target, events.AsReadOnly(), SpanOf(source, script))
                {
                    BindingSupported = script.Children.All(child => child.Key is "entity" or "events" or "enabled")
                        && CompleteIndexed(groups) && eventList is not null && CompleteIndexed(eventList)
                        && Boolean(script, "enabled", true) == true
                });
            }
            cancellation.ThrowIfCancellationRequested();
            var document = new EncounterScriptDocument(source, managerName, SpanOf(source, manager.Outer), scripts.AsReadOnly(), diagnostics.AsReadOnly());
            return new(EncounterScriptParseStatus.Found, diagnostics.Count == 0 ? "Exact authored encounter source." : "Authored encounter source has structural diagnostics; raw source is retained.", document);
        }
        catch (ParseFailure failure) { return new(failure.Status, failure.Message, null); }
    }

    private static EncounterSourceSpan SpanOf(EntityTextDocument source, Node node) =>
        new(node.Start, node.End - node.Start, source.LineAtOffset(node.Start), source.LineAtOffset(Math.Max(node.Start, node.End - 1)));

    private static Node? One(Node parent, string key)
    {
        Node? found = null;
        foreach (var node in parent.Children.Where(child => child.Key == key))
        {
            if (found is not null) throw Bad($"Duplicate {key} fields make this encounter structure ambiguous.");
            found = node;
        }
        return found;
    }

    private static string? Scalar(Node parent, string key)
    {
        var found = One(parent, key);
        if (found is { IsBlock: true }) throw Bad($"Expected a scalar {key} value.");
        return found?.Value;
    }

    private static bool? Boolean(Node parent, string key, bool fallback)
    {
        string? value = Scalar(parent, key);
        return value is null ? fallback : bool.TryParse(value, out bool flag) ? flag : null;
    }

    private static bool CompleteArguments(Node args, IReadOnlyList<EncounterScriptArgument> arguments) =>
        CompleteIndexed(args)
        && arguments.All(argument => argument.Values.Count == 1 && !argument.Values[0].IsBlock);

    // Both an indexed loader and an append-in-file-order loader agree on this
    // canonical representation. Gaps, missing counts and reordered item keys
    // remain readable authored data, but do not establish an execution ordinal.
    private static bool CompleteIndexed(Node list) =>
        int.TryParse(Scalar(list, "num"), NumberStyles.None, CultureInfo.InvariantCulture, out int count)
        && count is >= 0 and <= MaximumItems && list.Children.Count == count + 1
        && list.Children.Where(child => child.Key != "num").Select(child => child.Key)
            .SequenceEqual(Enumerable.Range(0, count).Select(index => $"item[{index}]"));

    private static IReadOnlyList<(int Index, Node Node)> Items(Node parent, string path, List<string> diagnostics)
    {
        if (!parent.IsBlock) throw Bad($"{path} is not an indexed block.");
        int? declared = null;
        string? count = Scalar(parent, "num");
        if (count is not null)
        {
            if (!int.TryParse(count, NumberStyles.None, CultureInfo.InvariantCulture, out int number)) throw Bad($"Invalid {path}.num.");
            if (number > MaximumItems) throw Limited($"{path} exceeds {MaximumItems} indexed entries.");
            declared = number;
        }
        var items = new SortedDictionary<int, Node>();
        foreach (var child in parent.Children)
        {
            if (child.Key == "num") continue;
            if (!child.Key.StartsWith("item[", StringComparison.Ordinal) || !child.Key.EndsWith(']'))
            {
                diagnostics.Add($"Unknown field in {path}: {child.Key}; see raw source.");
                continue;
            }
            if (!int.TryParse(child.Key.AsSpan(5, child.Key.Length - 6), NumberStyles.None, CultureInfo.InvariantCulture, out int index))
                throw Bad($"Invalid indexed key in {path}.");
            if (index >= MaximumItems) throw Limited($"{path} index exceeds the supported bound.");
            if (declared is { } size && index >= size) throw Bad($"{path}.{child.Key} lies outside its declared num.");
            if (!items.TryAdd(index, child)) throw Bad($"Duplicate {path}.{child.Key}; no index was guessed.");
        }
        if (declared is null) diagnostics.Add($"{path}.num is missing; declared item indices were preserved.");
        else if (declared != items.Count) diagnostics.Add($"{path} contains gaps: num={declared}, declared items={items.Count}. Indices were not renumbered.");
        return items.Select(pair => (pair.Key, pair.Value)).ToArray();
    }

    private static EncounterEventKind Kind(string name) => name switch
    {
        "spawnSingleAI" or "spawnAI" or "staggeredAISpawn" or "spawnArchvile" or "spawnSpirit" or "spawnPossessedAI" or "spawnBuffPod" => EncounterEventKind.Spawn,
        "maintainAICount" => EncounterEventKind.Maintain,
        "stopMaintainingAICount" => EncounterEventKind.StopMaintaining,
        "wait" or "waitForEventFlag" or "waitAIRemaining" or "waitKillCount" or "waitRandomKillCount" or "waitAIHealthLevel"
            or "waitMaintainComplete" or "waitStaggeredSpawnComplete" or "waitMulitpleConditions" => EncounterEventKind.BlockingWait,
        "setNextScriptIndex" or "setNextScriptIndexRandom" or "proceedToNextScript" => EncounterEventKind.Flow,
        _ => EncounterEventKind.Other
    };

    private static string? Argument(EncounterScriptEvent item, int index, string type) =>
        item.Arguments.FirstOrDefault(argument => argument.Index == index) is { Values.Count: 1 } match
            && match.Values[0].Type == type && !match.Values[0].IsBlock ? match.Values[0].Value : null;

    private static string? Label(EncounterScriptEvent item)
    {
        int index = item.Name switch
        {
            "maintainAICount" => 6, "spawnSingleAI" => 2, "spawnAI" or "staggeredAISpawn" => 3,
            "stopMaintainingAICount" => 1, "waitAIRemaining" or "waitKillCount" or "waitAIHealthLevel"
                or "waitMaintainComplete" or "waitStaggeredSpawnComplete" => 2, _ => -1
        };
        return index < 0 ? null : Argument(item, index, "string");
    }

    private static EncounterMaintainData? Maintain(EncounterScriptEvent item)
    {
        if (item.Name != "maintainAICount") return null;
        string? types = Argument(item, 0, "eEncounterSpawnType_t"), group = Argument(item, 5, "entity"), label = Argument(item, 6, "string");
        bool Integer(int index, out int value) => int.TryParse(Argument(item, index, "int"), NumberStyles.Integer, CultureInfo.InvariantCulture, out value);
        bool Number(int index, out double value) => double.TryParse(Argument(item, index, "float"), NumberStyles.Float, CultureInfo.InvariantCulture, out value) && double.IsFinite(value);
        if (types is null || group is null || label is null || !Integer(1, out int desired) || !Integer(2, out int maximum)
            || !Number(3, out double minimumDelay) || !Integer(4, out int threshold) || !Number(7, out double maximumDelay)) return null;
        return new(types, desired, maximum, minimumDelay, threshold, group, label, maximumDelay);
    }

    private sealed class Node(string key, int start, bool block, string value = "")
    {
        internal string Key = key, Value = value;
        internal int Start = start, End;
        internal bool IsBlock = block;
        internal List<Node> Children = [];
    }
    private sealed class ParseFailure(EncounterScriptParseStatus status, string message) : Exception(message)
    { internal EncounterScriptParseStatus Status = status; }
    private static ParseFailure Bad(string message) => new(EncounterScriptParseStatus.Malformed, message);
    private static ParseFailure Limited(string message) => new(EncounterScriptParseStatus.Limited, message);

    private sealed class Parser(EntityTextDocument source, int start, int end, CancellationToken cancellation)
    {
        private readonly string _text = source.Text;
        private int _position = start, _nodes, _tokens;
        private Token? _lookahead;
        private sealed record Token(string Value, int Start, int End, bool Quoted = false);

        internal (Node Outer, Node Definition) Manager(string name)
        {
            while (Take() is { } token)
            {
                if (token.Quoted || token.Value != "entity" || Peek() is not { Quoted: false, Value: "{" }) continue;
                Take();
                var outer = Block("entity", token.Start, 1);
                var definition = outer.Children.FirstOrDefault(node => node.Key == "entityDef " + name);
                if (definition is null) continue;
                if (Scalar(definition, "class") != "idEncounterManager") throw Bad("Encounter declaration class changed while parsing its exact source span.");
                return (outer, definition);
            }
            throw Bad("The exact encounter declaration could not be located inside its indexed source span.");
        }

        private Node Block(string key, int offset, int depth)
        {
            if (depth > MaximumDepth) throw Limited($"Encounter nesting exceeds {MaximumDepth} blocks.");
            CountNode();
            var result = new Node(key, offset, true);
            while (Take() is { } token)
            {
                if (!token.Quoted && token.Value == "}") { result.End = token.End; return result; }
                if (!token.Quoted && token.Value == ";") continue;
                if (!token.Quoted && token.Value is "{" or "=") throw Bad("Expected a source field name.");
                // Entity headers contain unkeyed layer-name strings. They are
                // values inside a block, not names of the following field.
                if (token.Quoted && Peek() is not { Quoted: false, Value: "=" or "{" })
                {
                    CountNode();
                    var anonymous = new Node("(value)", token.Start, false, token.Value) { End = token.End };
                    if (Peek() is { Quoted: false, Value: ";" }) anonymous.End = Take()!.End;
                    result.Children.Add(anonymous);
                    continue;
                }
                string name = token.Value;
                if (!token.Quoted && name == "entityDef") name += " " + (Take()?.Value ?? throw Bad("Missing entityDef name."));
                if (Peek() is { Quoted: false, Value: "=" }) Take();
                var value = Take() ?? throw Bad("Missing source field value.");
                Node child;
                if (!value.Quoted && value.Value == "{") child = Block(name, token.Start, depth + 1);
                else
                {
                    if (!value.Quoted && value.Value is "}" or ";" or "=") throw Bad($"Missing scalar source value at offset {token.Start}.");
                    CountNode();
                    child = new(name, token.Start, false, value.Value) { End = value.End };
                }
                if (Peek() is { Quoted: false, Value: ";" }) child.End = Take()!.End;
                result.Children.Add(child);
            }
            throw Bad("Unterminated encounter source block.");
        }

        private void CountNode()
        {
            cancellation.ThrowIfCancellationRequested();
            if (++_nodes > MaximumNodes) throw Limited($"Encounter exceeds {MaximumNodes} syntax nodes.");
        }
        private Token? Peek() => _lookahead ??= ReadToken();
        private Token? Take() { var token = Peek(); _lookahead = null; return token; }

        private Token? ReadToken()
        {
            if ((++_tokens & 1023) == 0) cancellation.ThrowIfCancellationRequested();
            while (_position < end)
            {
                char character = _text[_position];
                if (char.IsWhiteSpace(character)) { _position++; continue; }
                if (character == '/' && _position + 1 < end && _text[_position + 1] == '/')
                { while (_position < end && _text[_position] != '\n') _position++; continue; }
                if (character == '/' && _position + 1 < end && _text[_position + 1] == '*')
                {
                    int close = _text.IndexOf("*/", _position + 2, end - _position - 2, StringComparison.Ordinal);
                    if (close < 0) throw Bad("Unterminated encounter comment.");
                    _position = close + 2;
                    continue;
                }
                int first = _position++;
                if (character == '"')
                {
                    var text = new StringBuilder();
                    while (_position < end)
                    {
                        char next = _text[_position++];
                        if (next == '"') return new(text.ToString(), first, _position, true);
                        if (next == '\\' && _position < end)
                        {
                            next = _text[_position++];
                            next = next switch { 'n' => '\n', 'r' => '\r', 't' => '\t', _ => next };
                        }
                        text.Append(next);
                    }
                    throw Bad("Unterminated encounter string.");
                }
                if (character is '{' or '}' or '=' or ';') return new(character.ToString(), first, _position);
                while (_position < end && !char.IsWhiteSpace(_text[_position]) && _text[_position] is not ('{' or '}' or '=' or ';' or '"'))
                {
                    if (_text[_position] == '/' && _position + 1 < end && _text[_position + 1] is '/' or '*') break;
                    _position++;
                }
                return new(_text[first.._position], first, _position);
            }
            return null;
        }
    }
}
