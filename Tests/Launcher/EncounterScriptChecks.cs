using LabPlus.Game;
using System.Globalization;

internal static class EncounterScriptChecks
{
    internal static void Run()
    {
        string Event(int index, string name, string args, string extra = "") =>
            $"item[{index}] = {{ /* event comment stays */ eventCall = {{ eventDef = \"{name}\"; args = {{ {args} }} }} {extra} }}";
        string MaintainArgs = "num = 9; item[0] = { eEncounterSpawnType_t = \"ENCOUNTER_SPAWN_IMP\"; } item[1] = { int = 3; } "
            + "item[2] = { int = -1; } item[3] = { float = 1.5; } item[4] = { int = 1; } item[5] = { entity = \"spawn_group\"; } "
            + "item[6] = { string = \"fodder\"; } item[7] = { float = 2.5; } item[8] = { string = \"future argument\"; }";
        string events = "num = 5;\r\n\t"
            + Event(0, "maintainAICount", MaintainArgs) + "\r\n\t"
            + Event(1, "waitMulitpleConditions", "num = 3; item[0] = { int = 2; } item[1] = { encounterLogicOperator_t = \"ENCOUNTER_LOGICAL_OP_OR\"; } item[2] = { bool = false; }")
            + Event(2, "waitAIRemaining", "num = 4; item[0] = { eEncounterSpawnType_t = \"ENCOUNTER_SPAWN_ANY\"; } item[1] = { int = 0; } item[2] = { string = \"main\"; } item[3] = { bool = true; }")
            + Event(3, "customUnknownEvent", "num = 2; item[0] = { string = \"literal } entityDef fake { // \\\"quoted\\\"\"; } item[1] = { vector = { x = 1; y = 2; } }",
                "future = { flag = true; } future = { flag = false; } endCondition = { note = \"raw unknown field\"; }")
            + "item[4] = { unfamiliarPayload = { marker = \"keep this node\"; } }";
        string manager = Manager("manager", "num = 1; item[0] = { entity = \"manager\"; events = { " + events + " } }");
        string before = "entity { entityDef before { class = \"idTrigger\"; } } ";
        string after = " entity { entityDef after { class = \"idTrigger\"; } }";
        string raw = before + manager + after;
        var source = EntityTextDocument.Parse(raw);
        var result = EncounterScriptDocument.Parse(source, "manager");
        Check(result is { Status: EncounterScriptParseStatus.Found, Document: not null }, "Valid encounter was not extracted: " + result.Message);
        var document = result.Document!;
        Check(ReferenceEquals(document.Source, source) && source.Text == raw && document.Raw(document.Span) == manager,
            "Encounter extraction changed source or included neighboring declarations sharing its boundary lines.");
        Check(document.Span.StartOffset == before.Length && document.Scripts.Count == 1 && document.Scripts[0].Index == 0
            && document.Scripts[0].Target == "manager", "Manager/script identity or global source offsets changed.");
        var parsed = document.Scripts[0].Events;
        Check(parsed.Select(item => item.Index).SequenceEqual(new[] { 0, 1, 2, 3, 4 }) && parsed[0].Arguments.Count == 9,
            "Declared events were renumbered, omitted or truncated to an old argument schema.");
        Check(parsed[0].Maintain is { DesiredCount: 3, MaximumSpawns: -1, MinimumDelay: 1.5, RespawnThreshold: 1,
                MaximumDelay: 2.5, SpawnGroup: "spawn_group", GroupLabel: "fodder" } && parsed[0].GroupLabel == "fodder",
            "Static maintain counts, infinite budget, delays or group scope were changed.");
        Check(parsed[1].Name == "waitMulitpleConditions" && parsed[1].Kind == EncounterEventKind.BlockingWait,
            "The engine's actual Mulitple spelling was corrected or its condition node was discarded.");
        Check(parsed[2].Kind == EncounterEventKind.BlockingWait && parsed[2].Arguments.Count == 4
            && parsed[2].Arguments[3] is { Type: "bool", Value: "true" }, "A current wait argument variant was discarded or guessed as endCondition.");
        Check(parsed[3].Kind == EncounterEventKind.Other && parsed[3].Name == "customUnknownEvent"
            && parsed[3].Arguments[0].Value.Contains("} entityDef fake { // \"quoted\"", StringComparison.Ordinal)
            && parsed[3].Arguments[1].Values[0].IsBlock && document.Raw(parsed[3].Span).Contains("raw unknown field", StringComparison.Ordinal)
            && document.Raw(parsed[3].Span).Contains("future = { flag = false; }", StringComparison.Ordinal),
            "Unknown event, nested argument, escaped quote, duplicate unknown field or raw condition data was lost.");
        Check(parsed[4].Kind == EncounterEventKind.Other && document.Raw(parsed[4].Span).Contains("keep this node", StringComparison.Ordinal),
            "An unfamiliar event-item form was silently dropped.");
        foreach (var item in parsed)
        {
            Check(document.Raw(item.Span).StartsWith($"item[{item.Index}]", StringComparison.Ordinal)
                && item.Span.FirstLine == source.LineAtOffset(item.Span.StartOffset)
                && item.Span.LastLine == source.LineAtOffset(item.Span.StartOffset + item.Span.Length - 1),
                "Event raw range does not map to exact original line/offset coordinates.");
        }
        Check(document.Raw(parsed[0].Span).Contains("/* event comment stays */", StringComparison.Ordinal), "Raw source lost comments or formatting.");
        var plain = EntityTextDocument.PlainText(document.Raw(parsed[3].Span));
        Check(plain.Text == document.Raw(parsed[3].Span) && plain.EntityCount == 0 && plain.Select("fake", "idEncounterManager").Span is null
            && string.Join("\n", plain.Window(0)).Contains("literal } entityDef fake { //", StringComparison.Ordinal),
            "Plain raw-event source gained synthetic declarations, changed escaped/comment text or required an entity wrapper.");
        foreach (string invalidPlain in new[] { "embedded\0NUL", new string('x', 17000), new string('x', LevelEntitySourceReader.MaximumBytes + 1) })
        {
            try { EntityTextDocument.PlainText(invalidPlain); throw new Exception("Unbounded plain raw source was accepted."); }
            catch (InvalidDataException) { }
        }

        var gaps = Parse("num = 6; item[2] = { entity = \"manager\"; events = { num = 4; item[3] = { eventCall = { eventDef = \"wait\"; args = { num = 1; item[0] = { float = 1; } } } } } } item[5] = { entity = \"manager\"; events = { num = 0; } }");
        Check(gaps.Document is { } gapDocument && gapDocument.Scripts.Select(script => script.Index).SequenceEqual(new[] { 2, 5 })
            && gapDocument.Scripts[0].Events[0].Index == 3 && gapDocument.Diagnostics.Any(note => note.Contains("gaps", StringComparison.Ordinal)),
            "Gapped script/event indices were silently renumbered or not diagnosed.");
        Check(Parse("num = 2; item[0] = { } item[0] = { }").Status == EncounterScriptParseStatus.Malformed,
            "Duplicate script indices selected one arbitrary script.");
        Check(Parse("num = 1; item[0] = { events = { num = 2; item[0] = { } item[0] = { } } }").Status == EncounterScriptParseStatus.Malformed,
            "Duplicate event indices selected one arbitrary event.");
        Check(Parse("num = 1; item[0] = { events = { num = 1; item[0] = { eventCall = { eventDef = \"wait\"; args = { num = 1; item[0] = { float = 1; } item[0] = { float = 2; } } } } } }").Status == EncounterScriptParseStatus.Malformed,
            "Duplicate argument indices selected an arbitrary value.");
        Check(Parse("num = 1; item[3] = { }").Status == EncounterScriptParseStatus.Malformed, "Out-of-bounds script index was accepted.");
        Check(Parse("num = 1; item[-1] = { }").Status == EncounterScriptParseStatus.Malformed, "Negative script index was accepted.");
        Check(Parse("num = 1000000;").Status == EncounterScriptParseStatus.Limited, "Unbounded script count was accepted.");
        Check(Parse("item[4] = { events = { num = 0; } }").Document?.Scripts[0].Index == 4,
            "A missing num value prevented retention of an otherwise explicit indexed source entry.");
        Check(EncounterScriptDocument.Parse(source, "absent").Status == EncounterScriptParseStatus.Missing
            && EncounterScriptDocument.Parse(source, "before").Status == EncounterScriptParseStatus.Missing,
            "Absent or non-encounter declarations became encounter sources.");
        var duplicate = EntityTextDocument.Parse(manager + "\n" + manager);
        Check(EncounterScriptDocument.Parse(duplicate, "manager").Status == EncounterScriptParseStatus.Ambiguous,
            "Duplicate manager names were resolved by a substring or first match.");
        string nesting = string.Concat(Enumerable.Repeat("nested = { ", 140)) + "value = 1; " + new string('}', 140);
        var deep = EntityTextDocument.Parse(Manager("manager", "num = 1; item[0] = { events = { num = 1; item[0] = { " + nesting + " } } }"));
        Check(EncounterScriptDocument.Parse(deep, "manager").Status == EncounterScriptParseStatus.Limited,
            "Excessive encounter nesting escaped the parser boundary.");
        string comments = string.Concat(Enumerable.Repeat("// " + new string('x', 100) + "\n", 82000));
        var large = EntityTextDocument.Parse(Manager("manager", "num = 0; " + comments));
        Check(EncounterScriptDocument.Parse(large, "manager").Status == EncounterScriptParseStatus.Limited, "Oversized encounter source escaped its explicit bound.");
        using var cancellation = new CancellationTokenSource();
        cancellation.Cancel();
        try { EncounterScriptDocument.Parse(source, "manager", cancellation.Token); throw new Exception("Cancelled encounter parse completed."); }
        catch (OperationCanceledException) { }
        var culture = CultureInfo.CurrentCulture;
        try
        {
            CultureInfo.CurrentCulture = CultureInfo.GetCultureInfo("tr-TR");
            Check(EncounterScriptDocument.Parse(source, "manager").Document?.Scripts[0].Events[0].Maintain?.MinimumDelay == 1.5,
                "Encounter numeric values depend on UI culture.");
        }
        finally { CultureInfo.CurrentCulture = culture; }
        Console.WriteLine("PASS: exact encounter/source offsets, comments/strings/nested typed arguments, unknown events, maintain/wait variants, declared script/event indices, ambiguity, bounds and cancellation.");
    }

    private static EncounterScriptParseResult Parse(string scripts) => EncounterScriptDocument.Parse(EntityTextDocument.Parse(Manager("manager", scripts)), "manager");
    private static string Manager(string name, string scripts) =>
        $"entity {{ layers = {{ \"layer/a\"; \"layer/b\" }} entityDef {name} {{ class = \"idEncounterManager\"; edit = {{ encounterComponent = {{ entityEvents = {{ {scripts} }} }} }} }} }}";
    private static void Check(bool value, string message) { if (!value) throw new Exception(message); }
}
