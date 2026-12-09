using System.Globalization;
using System.Runtime.CompilerServices;
using System.Security.Cryptography;
using System.Text;

namespace LabPlus.Game;

public enum EncounterSourceBindingStatus { Exact, Unavailable, Mismatch, SourceChanged }
public sealed record EncounterEventAddress(int ScriptIndex, int EventIndex)
{
    public string Key => FormattableString.Invariant($"{ScriptIndex}:{EventIndex}");
}
public sealed record EncounterCommandOrigin(string CommandKey, EncounterEventAddress Event, ulong Occurrence);
public sealed record EncounterObservedDispatch(ulong Occurrence, EncounterEventAddress Event,
    string EventName, DateTimeOffset Observed);

// An exact result applies only to the returned observed events/commands. It
// never certifies unobserved future rows or reconstructs execution from order.
public sealed record EncounterSourceBinding(EncounterSourceBindingStatus Status, string Detail, string SourceKey,
    IReadOnlyList<EncounterCommandOrigin> Commands, IReadOnlyList<EncounterObservedDispatch> Dispatches)
{
    private sealed record SourceIdentity(string Key,
        IReadOnlyDictionary<EncounterEventAddress, (EncounterScriptDefinition Script, EncounterScriptEvent Event)> Events);
    private static readonly ConditionalWeakTable<EncounterScriptDocument, SourceIdentity> Sources = new();

    public static EncounterSourceBinding Verify(EncounterInspectorSnapshot? runtime, EncounterExecutionSnapshot? execution,
        EncounterScriptDocument? source, DateTimeOffset? now = null)
    {
        EncounterSourceBinding Missing(string detail) => new(EncounterSourceBindingStatus.Unavailable, detail, "", [], []);
        if (source is null) return Missing("Source mapping unavailable: no unique parsed manager declaration.");
        if (runtime is not { Ready: true, HasLevelIdentity: true } || execution is not { Ready: true }
            || execution.Quality == "unavailable") return Missing("Source mapping unavailable: waiting for observed execution provenance.");
        var clock = now ?? DateTimeOffset.UtcNow;
        if (!runtime.IsFresh(clock) || !execution.IsFresh(clock) || runtime.Captured != execution.Captured
            || runtime.Process != execution.Process || runtime.Token != execution.Token
            || runtime.Map != execution.Map || runtime.WorldIdentity != execution.WorldIdentity
            || runtime.ManagerId != execution.ManagerId || runtime.ManagerGeneration != execution.ManagerGeneration
            || runtime.ScriptIndex != execution.ScriptIndex)
            return Missing("Source mapping unavailable: execution and runtime captures do not identify the same fresh observation.");
        if (runtime.ManagerName != source.ManagerName)
            return Missing("Source mapping unavailable: the source declaration belongs to another manager.");
        var identity = Sources.GetValue(source, CreateSourceIdentity);
        var enumValues = execution.Enums.Where(item => item.Quality == "exact")
            .ToDictionary(item => (item.Type, item.Symbol), item => item.Value);
        var matched = new HashSet<EncounterEventAddress>();
        int unsupported = 0;
        foreach (var loaded in execution.Events)
        {
            var address = new EncounterEventAddress(loaded.ScriptIndex, loaded.EventIndex);
            if (loaded.Quality != "exact")
            {
                unsupported++;
                continue;
            }
            if (!identity.Events.TryGetValue(address, out var authored))
                return Mismatch(identity.Key, "An observed event index is missing from this source. Reload the current installation source.");
            if (!authored.Script.BindingSupported || !authored.Event.BindingSupported)
            {
                unsupported++;
                continue;
            }
            if (loaded.EventName != authored.Event.Name || loaded.TargetName != authored.Script.Target
                || loaded.Enabled != (authored.Event.Enabled ? 1 : 0)
                || loaded.ClientDisabled != (authored.Event.ClientDisabled ? 1 : 0)
                || loaded.ArgumentCount != authored.Event.Arguments.Count)
                return Mismatch(identity.Key, "Observed event definition, target, flags or argument count differs from the displayed source.");
            bool complete = true;
            foreach (var argument in loaded.Arguments)
            {
                var authoredArgument = authored.Event.Arguments.FirstOrDefault(item => item.Index == argument.Index);
                var result = MatchArgument(authoredArgument, argument, enumValues, source.Source);
                if (result == EncounterSourceBindingStatus.Mismatch)
                    return Mismatch(identity.Key, "Observed typed event arguments differ from the displayed source. No execution marker was inferred.");
                if (result != EncounterSourceBindingStatus.Exact) complete = false;
            }
            if (complete) matched.Add(address);
            else unsupported++;
        }
        var runtimeKeys = runtime.Commands.Select(item => item.Key).ToHashSet(StringComparer.Ordinal);
        if (execution.Origins.Any(item => !runtimeKeys.Contains(item.CommandKey)))
            return Missing("Source mapping unavailable: command provenance belongs to another runtime capture.");
        var dispatches = execution.Dispatches.Where(item => item.Quality == "exact" && item.Status != "error"
            && matched.Contains(new(item.ScriptIndex, item.EventIndex)))
            .Select(item => new EncounterObservedDispatch(item.Occurrence, new(item.ScriptIndex, item.EventIndex),
                item.EventName, item.Observed)).ToArray();
        var byOccurrence = dispatches.ToDictionary(item => item.Occurrence);
        var commands = execution.Origins.Where(item => item.Quality == "exact" && byOccurrence.ContainsKey(item.Occurrence))
            .Select(item => new EncounterCommandOrigin(item.CommandKey, byOccurrence[item.Occurrence].Event, item.Occurrence)).ToArray();
        if (matched.Count == 0 || dispatches.Length == 0)
            return new(EncounterSourceBindingStatus.Unavailable, "No observed event has a complete verified source match. Authored browsing remains available.", identity.Key, [], []);
        string detail = FormattableString.Invariant($"Exact matches for {matched.Count} observed source events; {commands.Length} live command origins. Future rows are unverified.");
        if (unsupported > 0) detail += FormattableString.Invariant($" {unsupported} observed event descriptors are unavailable.");
        return new(EncounterSourceBindingStatus.Exact, detail, identity.Key, commands, dispatches);
    }

    private static EncounterSourceBinding Mismatch(string sourceKey, string detail) =>
        new(EncounterSourceBindingStatus.Mismatch, detail, sourceKey, [], []);

    private static SourceIdentity CreateSourceIdentity(EncounterScriptDocument source)
    {
        // Hash one bounded declaration once per immutable parsed document, not
        // the complete current-map asset on every 100 ms value refresh.
        string hash = Convert.ToHexStringLower(SHA256.HashData(Encoding.UTF8.GetBytes(source.Raw(source.Span))));
        string key = FormattableString.Invariant($"{source.ManagerName}:{source.Span.StartOffset}:{source.Span.FirstLine}:{hash}");
        return new(key, source.Scripts.SelectMany(script => script.Events.Select(item =>
            (Address: new EncounterEventAddress(script.Index, item.Index), Script: script, Event: item)))
            .ToDictionary(item => item.Address, item => (item.Script, item.Event)));
    }

    private static EncounterSourceBindingStatus MatchArgument(EncounterScriptArgument? authored,
        EncounterExecutionArgument loaded, IReadOnlyDictionary<(string, string), ulong> enums, EntityTextDocument source)
    {
        if (authored is not { Values.Count: 1 } || authored.Values[0].IsBlock || loaded.Quality != "exact")
            return EncounterSourceBindingStatus.Unavailable;
        var value = authored.Values[0];
        bool equal;
        switch (loaded.ValueKind)
        {
            case "int":
                ulong expected;
                if (value.Type == "int" && loaded.ExpectedSchema == "int")
                {
                    if (!long.TryParse(value.Value, NumberStyles.AllowLeadingSign, CultureInfo.InvariantCulture, out long integer))
                        return EncounterSourceBindingStatus.Unavailable;
                    expected = unchecked((ulong)integer);
                }
                else if (value.Type == loaded.ExpectedSchema && enums.TryGetValue((value.Type, value.Value), out ulong enumValue))
                    expected = enumValue;
                else return EncounterSourceBindingStatus.Unavailable;
                equal = loaded.ValueHex == expected.ToString("x16", CultureInfo.InvariantCulture);
                break;
            case "float":
                if (value.Type != "float" || loaded.ExpectedSchema != "float"
                    || !float.TryParse(value.Value, NumberStyles.Float, CultureInfo.InvariantCulture, out float number)
                    || !float.IsFinite(number)) return EncounterSourceBindingStatus.Unavailable;
                equal = loaded.ValueHex == BitConverter.SingleToUInt32Bits(number).ToString("x8", CultureInfo.InvariantCulture);
                break;
            case "bool":
                if (value.Type != "bool" || loaded.ExpectedSchema != "bool" || !bool.TryParse(value.Value, out bool flag))
                    return EncounterSourceBindingStatus.Unavailable;
                equal = loaded.ValueHex == (flag ? "0000000000000001" : "0000000000000000");
                break;
            case "string":
                if (value.Type != "string" || loaded.ExpectedSchema != "char*") return EncounterSourceBindingStatus.Unavailable;
                equal = loaded.ValueHex == Convert.ToHexStringLower(Encoding.UTF8.GetBytes(value.Value));
                break;
            case "entity":
                if (value.Type != "entity" || !loaded.ExpectedSchema.EndsWith('*')) return EncounterSourceBindingStatus.Unavailable;
                if (value.Value.Length > 0 && source.FindDeclarations(value.Value).Count != 1)
                    return EncounterSourceBindingStatus.Unavailable;
                equal = loaded.ValueHex == Convert.ToHexStringLower(Encoding.UTF8.GetBytes(value.Value));
                break;
            default:
                return EncounterSourceBindingStatus.Unavailable;
        }
        return equal ? EncounterSourceBindingStatus.Exact : EncounterSourceBindingStatus.Mismatch;
    }
}
