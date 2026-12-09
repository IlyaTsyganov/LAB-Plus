using System.Globalization;
using System.Text;
using LabPlus.Game;

internal static class EncounterExecutionChecks
{
    private static void Check(bool passed, string message)
    {
        if (!passed) throw new Exception(message);
    }

    internal static void CheckNativeEmission(string path)
    {
        var execution = EncounterExecutionSnapshot.Parse(File.ReadAllLines(path));
        Check(execution is { Process: 1234, ManagerId: 12, ManagerGeneration: 3, ScriptIndex: 2,
            Events.Count: 1, Dispatches.Count: 1, Origins.Count: 1 }, "Actual native serializer output did not satisfy the managed contract.");
        var arguments = execution!.Events[0].Arguments;
        Check(arguments.Select(item => item.ValueKind).SequenceEqual(new[] { "int", "float", "bool", "string", "entity" })
            && arguments[0].ValueHex == "ffffffffffffffff" && arguments[1].ValueHex == "3f800000"
            && arguments[2].ValueHex == "0000000000000001"
            && execution.Enums.Single().Value == 8, "Native scalar bits, canonical tags or enum values changed across languages.");
        string source = """
            entity { entityDef spawn_group { class = "idEntity"; } }
            entity { entityDef manager { class = "idEncounterManager"; edit = {
              encounterComponent = { entityEvents = { num = 3; PRIOR_SCRIPTS item[2] = { entity = "manager";
                events = { num = 8; PRIOR_EVENTS item[7] = { eventCall = { eventDef = "syntheticEvent";
                  args = { num = 5; item[0] = { int = -1; } item[1] = { float = 1; }
                    item[2] = { bool = true; } item[3] = { string = "literal"; }
                    item[4] = { entity = "spawn_group"; }
                  }
                } } }
              } } }
            } } }
            """;
        source = source.Replace("PRIOR_SCRIPTS", "item[0] = { entity = \"manager\"; events = { num = 0; } } item[1] = { entity = \"manager\"; events = { num = 0; } }", StringComparison.Ordinal)
            .Replace("PRIOR_EVENTS", string.Concat(Enumerable.Range(0, 7).Select(index =>
                $"item[{index}] = {{ eventCall = {{ eventDef = \"syntheticOther\"; args = {{ num = 0; }} }} }} ")), StringComparison.Ordinal);
        var document = EncounterScriptDocument.Parse(EntityTextDocument.Parse(source), "manager").Document;
        string key = execution.Origins.Single().CommandKey;
        var runtime = new EncounterInspectorSnapshot(execution.Process, execution.Captured, execution.Token, execution.Phase,
            execution.Map, execution.WorldIdentity, execution.ManagerId, execution.ManagerGeneration, execution.ScriptIndex,
            0, "manager", "Synthetic native serialization", [new(key, "", "other", "SyntheticNativeCommand", null,
                null, null, null, -1, -1, -1, "unknown", "Synthetic command", "")], []);
        var binding = EncounterSourceBinding.Verify(runtime, execution, document, execution.Captured);
        Check(binding is { Status: EncounterSourceBindingStatus.Exact, Commands.Count: 1 }
            && binding.Commands[0].Event == new EncounterEventAddress(2, 7)
            && binding.Commands[0].Occurrence == 1, "Native serialization could not be verified against exact synthetic authored source.");
        Console.WriteLine("PASS: actual native execution serializer → managed parser → typed authored source binding. Synthetic data only.");
    }

    internal static void Run(string directory)
    {
        var now = DateTimeOffset.FromUnixTimeMilliseconds(1800000000000);
        string token = new('a', 32);
        string source = """
            entity { entityDef manager { class = "idEncounterManager";
              edit = { encounterComponent = { entityEvents = { num = 1;
                item[0] = { entity = "manager"; events = { num = 2;
                  item[0] = { eventCall = { eventDef = "waitAIRemaining"; args = { num = 4;
                    item[0] = { eEncounterSpawnType_t = "ENCOUNTER_SPAWN_ANY"; }
                    item[1] = { int = 0; } item[2] = { string = "main\tтест"; } item[3] = { bool = true; }
                  } } }
                  item[1] = { eventCall = { eventDef = "waitAIRemaining"; args = { num = 4;
                    item[0] = { eEncounterSpawnType_t = "ENCOUNTER_SPAWN_ANY"; }
                    item[1] = { int = 0; } item[2] = { string = "main\tтест"; } item[3] = { bool = true; }
                  } } }
                } }
              } } }
            } }
            """;
        EncounterScriptDocument ParseSource(string text) => EncounterScriptDocument.Parse(EntityTextDocument.Parse(text), "manager").Document
            ?? throw new Exception("Synthetic source failed to parse.");
        var document = ParseSource(source);
        string header = $"#LABPLUS_ENCOUNTER_EXECUTION_V1\t1234\t{now.ToUnixTimeMilliseconds()}\t{token}\tlive\ttest/map\t10:20\t7\t2\t0\texact\tObserved dispatch";
        var lines = new List<string> { header };
        string textHex = Convert.ToHexStringLower(Encoding.UTF8.GetBytes("main\tтест"));
        for (int item = 0; item < 2; ++item)
        {
            lines.Add($"P\t0\t{item}\twaitAIRemaining\tmanager\texact\t1\t0\t4");
            lines.Add($"T\t0\t{item}\t0\t105\teEncounterSpawnType_t\tint\t0000000100000000\tANY\texact");
            lines.Add($"T\t0\t{item}\t1\t105\tint\tint\t0000000000000000\t0\texact");
            lines.Add($"T\t0\t{item}\t2\t115\tchar*\tstring\t{textHex}\tsanitized display is not proof\texact");
            lines.Add($"T\t0\t{item}\t3\t98\tbool\tbool\t0000000000000001\ttrue\texact");
            lines.Add($"D\t{21 + item}\t0\t{item}\twaitAIRemaining\treturned\texact\t{now.AddMilliseconds(-500 + item * 100).ToUnixTimeMilliseconds()}");
        }
        lines.AddRange(["B\twait0\t21\texact", "B\twait1\t22\texact", "B\tchild\t21\texact",
            "E\teEncounterSpawnType_t\tENCOUNTER_SPAWN_ANY\t0000000100000000\texact"]);
        var execution = EncounterExecutionSnapshot.Parse(lines.ToArray());
        Check(execution is { Events.Count: 2, Dispatches.Count: 2, Origins.Count: 3 }, "Valid execution sidecar rejected.");
        EncounterRuntimeCommand Command(string key, string parent = "") => new(key, parent, "wait_ai_remaining", "NativeWait",
            0, 2, null, null, -1, -1, 1, "pending", "Observed wait", "main");
        var runtime = new EncounterInspectorSnapshot(1234, now, token, "live", "test/map", "10:20", 7, 2, 0,
            0, "manager", "Copied observation", [Command("wait0"), Command("wait1"), Command("child", "wait0")], []);
        var binding = EncounterSourceBinding.Verify(runtime, execution, document, now);
        Check(binding.Status == EncounterSourceBindingStatus.Exact && binding.Commands.Count == 3 && binding.Dispatches.Count == 2,
            "Identical source commands at different indices or one-to-many origins were lost.");
        Check(binding.Commands.Single(item => item.CommandKey == "wait0").Event.EventIndex == 0
            && binding.Commands.Single(item => item.CommandKey == "wait1").Event.EventIndex == 1
            && binding.Commands.Single(item => item.CommandKey == "child").Occurrence == 21,
            "Source origins were guessed by name, list order or one-command-per-event assumptions.");
        Check(binding.Dispatches[0].Observed == now.AddMilliseconds(-500), "Dispatch time was replaced with the latest poll time.");
        Check(EncounterSourceBinding.Verify(runtime with { ScriptIndex = 5 }, execution! with { ScriptIndex = 5 }, document, now).Commands.Count == 3,
            "Persistent command origin followed the manager's later script index.");
        Check(EncounterSourceBinding.Verify(runtime, execution, document, now).SourceKey == binding.SourceKey
            && EncounterSourceBinding.Verify(runtime, execution, ParseSource("\n\n" + source), now).SourceKey != binding.SourceKey,
            "Source span changes did not invalidate the document identity.");
        Check(EncounterSourceBinding.Verify(runtime, execution, document, now.AddSeconds(3)).Status == EncounterSourceBindingStatus.Unavailable
            && EncounterSourceBinding.Verify(runtime, execution! with { Captured = now.AddMilliseconds(-100) }, document, now).Commands.Count == 0,
            "A stale or torn cross-file capture was bound to source.");
        Check(EncounterSourceBinding.Verify(runtime, execution! with { WorldIdentity = "10:21" }, document, now).Commands.Count == 0
            && EncounterSourceBinding.Verify(runtime, execution with { Token = new string('b', 32) }, document, now).Commands.Count == 0
            && EncounterSourceBinding.Verify(runtime, execution with { ManagerGeneration = 3 }, document, now).Commands.Count == 0,
            "Execution provenance crossed a world, owner token or manager generation.");
        Check(EncounterSourceBinding.Verify(runtime, execution! with { ScriptIndex = 1 }, document, now).Commands.Count == 0,
            "Execution sidecar from a different script observation was accepted as the same capture.");
        var changed = ParseSource(source.Replace("int = 0", "int = 1", StringComparison.Ordinal));
        Check(EncounterSourceBinding.Verify(runtime, execution, changed, now) is { Status: EncounterSourceBindingStatus.Mismatch, Commands.Count: 0 },
            "Edited argument data still produced an exact execution marker.");
        var reordered = ParseSource(source.Replace("item[0] = { eventCall", "item[9] = { eventCall", StringComparison.Ordinal)
            .Replace("item[1] = { eventCall", "item[0] = { eventCall", StringComparison.Ordinal)
            .Replace("item[9] = { eventCall", "item[1] = { eventCall", StringComparison.Ordinal));
        Check(reordered.Scripts[0].Events.Count == 2 && !reordered.Scripts[0].BindingSupported
            && EncounterSourceBinding.Verify(runtime, execution, reordered, now).Status == EncounterSourceBindingStatus.Unavailable,
            "Noncanonical file order was discarded or presented as a verified execution ordinal.");
        Check(EncounterSourceBinding.Verify(runtime, execution! with { Enums = [] }, document, now).Status == EncounterSourceBindingStatus.Unavailable,
            "An enum symbol was interpreted without independently verified enum values.");
        var unsupported = ParseSource(source.Replace("item[0] = { eventCall", "item[0] = { futureControl = true; eventCall", StringComparison.Ordinal));
        Check(EncounterSourceBinding.Verify(runtime, execution, unsupported, now).Commands.All(item => item.Event.EventIndex == 1),
            "An unrecognized authored event control was silently ignored for an exact match.");
        var disabled = ParseSource(source.Replace("item[0] = { eventCall", "item[0] = { eventEnabled = false; eventCall", StringComparison.Ordinal));
        Check(EncounterSourceBinding.Verify(runtime, execution, disabled, now).Status == EncounterSourceBindingStatus.Mismatch,
            "Authored event flags differing from the observed loaded flags were ignored.");
        Check(ParseSource(source.Replace("eventDef = \"waitAIRemaining\";", "", StringComparison.Ordinal)).Scripts[0]
            .Events.All(item => !item.BindingSupported), "A fabricated unnamed-event display label became an exact binding candidate.");
        Check(EncounterExecutionSnapshot.Parse(lines.Select(line => line.Replace("waitAIRemaining\tmanager\texact", "waitAIRemaining\t\texact", StringComparison.Ordinal)).ToArray()) is null,
            "An exact dispatch descriptor with no resolved target name was accepted.");
        Check(EncounterSourceBinding.Verify(runtime with { Commands = [] }, execution, document, now).Status == EncounterSourceBindingStatus.Unavailable,
            "Foreign command origin keys were joined to another runtime capture.");
        var loop = lines.Append($"D\t23\t0\t0\twaitAIRemaining\treturned\texact\t{now.ToUnixTimeMilliseconds()}")
            .Select(line => line == "B\twait0\t21\texact" ? "B\twait0\t23\texact" : line).ToArray();
        Check(EncounterSourceBinding.Verify(runtime, EncounterExecutionSnapshot.Parse(loop), document, now)
            .Commands.Single(item => item.CommandKey == "wait0").Occurrence == 23, "Repeated source event occurrences were collapsed.");
        Check(EncounterExecutionSnapshot.Parse(lines.Append(lines[1]).ToArray()) is null
            && EncounterExecutionSnapshot.Parse(lines.Append("B\tmissing\t999\texact").ToArray()) is null
            && EncounterExecutionSnapshot.Parse(lines.Append("E\teEncounterSpawnType_t\tENCOUNTER_SPAWN_ANY\t0000000100000000\texact").ToArray()) is null,
            "Duplicate source/enum records or orphan command origins were accepted.");
        Check(EncounterExecutionSnapshot.Parse(lines.Select(line => line.StartsWith("T\t0\t0\t3\t", StringComparison.Ordinal)
                ? line.Replace("0000000000000001", "1", StringComparison.Ordinal) : line).ToArray()) is null,
            "Malformed scalar bit payload was accepted as exact.");
        Check(EncounterExecutionSnapshot.Parse(lines.Select(line => line.Replace("\t105\tint\tint\t", "\t102\tint\tint\t", StringComparison.Ordinal)).ToArray()) is null,
            "An exact integer value was accepted with a float engine type tag.");
        string path = Path.Combine(directory, "encounter-execution-1234.tsv");
        File.WriteAllLines(path, lines);
        Check(EncounterExecutionSnapshot.Read(directory, 1234, token, 7, 2)?.Origins.Count == 3
            && EncounterExecutionSnapshot.Read(directory, 1234, token, 7, 3) is null,
            "Production sidecar read lost its manager-generation boundary.");
        Console.WriteLine("PASS: encounter execution protocol, exact typed source matching, 64-bit enums, UTF-8 bytes, duplicate commands, loops, one-to-many origins, source changes and capture identity. Synthetic observations only.");
    }
}
