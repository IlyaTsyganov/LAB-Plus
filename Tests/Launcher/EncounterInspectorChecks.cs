using LabPlus.Game;

internal static class EncounterInspectorChecks
{
    private static void Check(bool value, string message)
    {
        if (!value) throw new Exception(message);
    }

    internal static void Run(string temporary)
    {
        var now = DateTimeOffset.FromUnixTimeMilliseconds(1_800_000_000_000);
        const string token = "0123456789abcdef0123456789abcdef";
        string Header(string phase = "live", string world = "12:34", string requestToken = token) =>
            $"#LABPLUS_ENCOUNTER_INSPECTOR_V1\t1234\t{now.ToUnixTimeMilliseconds()}\t{requestToken}\t{phase}\tgame/sp/map/map\t{world}\t7\t2\t0\t0\tencounter_a\tCopied observations";
        const string maintain = "C\tm1\t\tmaintain\tidEncounterEvent_MaintainAICount\t4\t12\t-1\t2\t0\t1\t0\tunknown\tCumulative spawns, not living count\tfodder";
        const string wait = "C\tw1\t\twait_kill_count\tidEncounterEvent_WaitKillCount\t5\t3\t?\t?\t-1\t-1\t-1\tpending\tThreshold only\tmain";
        const string actor = "A\tm1\t42\t3\tidAI2\timp_1\t100\t100\talive\tmaintain trackedActors\tValidated actor";
        string[] lines = [Header(), maintain, wait, actor];
        var snapshot = EncounterInspectorSnapshot.Parse(lines) ?? throw new Exception("Valid encounter-inspector contract rejected.");
        Check(snapshot is { Ready: true, ManagerId: 7, ManagerGeneration: 2, ScriptIndex: 0 }
            && snapshot.Commands[0] is { Progress: 12, Budget: -1, Tracked: 2, Target: 4 }
            && snapshot.Actors[0].Health == 100, "Maintain counts were conflated or identity lost.");
        Check(snapshot.IsFresh(now) && !snapshot.IsFresh(now.AddSeconds(3))
            && !snapshot.IsFresh(now.AddSeconds(-6)), "Inspector accepted stale/future data.");
        Check(EncounterInspectorSnapshot.Parse([Header(requestToken: "not-a-token")]) is null
            && EncounterInspectorSnapshot.Parse([Header(world: "0:34")]) is null
            && EncounterInspectorSnapshot.Parse([Header(phase: "loading"), maintain]) is null,
            "Invalid session/world or unavailable phase carried live rows.");
        Check(EncounterInspectorSnapshot.Parse([Header(), maintain, maintain]) is null
            && EncounterInspectorSnapshot.Parse([Header(), maintain, actor, actor]) is null
            && EncounterInspectorSnapshot.Parse([Header(), actor]) is null,
            "Duplicate command/actor or foreign command reference accepted.");
        Check(EncounterInspectorSnapshot.Parse([Header(), maintain.Replace("C\tm1\t\t", "C\tm1\tw1\t"),
                wait.Replace("C\tw1\t\t", "C\tw1\tm1\t")]) is null,
            "Recursive condition cycle accepted.");
        Check(EncounterInspectorSnapshot.Parse([Header(), maintain, actor.Replace("\t100\t100\talive", "\tNaN\t100\talive")]) is null
            && EncounterInspectorSnapshot.Parse([Header(), maintain, actor + "\textra"]) is null,
            "Nonfinite HP or partial row accepted.");
        Check(EncounterInspectorSnapshot.Parse([Header(), maintain, actor.Replace("\t100\t100\talive", "\t0\t100\talive")])?.Actors[0].State == "alive"
            && EncounterInspectorSnapshot.Parse([Header(), maintain, actor.Replace("\t100\t100\talive", "\t?\t100\talive")])?.Actors[0].Health is null,
            "Explicit live flag was replaced by a guessed HP predicate; zero component HP can be a boss phase.");
        Check(EncounterInspectorSnapshot.Parse([Header(), maintain.Replace("\t2\t0\t1\t0\tunknown", "\t-2\t0\t1\t0\tunknown")]) is null,
            "Negative tracked count accepted.");

        string directory = Path.Combine(temporary, "encounter-inspector");
        EncounterInspectorSnapshot.Request(directory, 1234, token, 7, 2, now);
        string request = Path.Combine(directory, "encounter-inspector-1234.request");
        Check(File.ReadAllText(request).TrimEnd() == $"#LABPLUS_ENCOUNTER_INSPECTOR_REQUEST_V1\t1234\t{now.ToUnixTimeMilliseconds()}\t{token}\t7\t2"
            && !File.Exists(request + ".tmp"), "Inspector request not scoped/atomically published.");
        File.WriteAllLines(Path.Combine(directory, "encounter-inspector-1234.tsv"), lines);
        Check(EncounterInspectorSnapshot.Read(directory, 1234, token, 7, 2) is not null
            && EncounterInspectorSnapshot.Read(directory, 1234, token, 7, 3) is null
            && EncounterInspectorSnapshot.Read(directory, 1234, new string('a', 32), 7, 2) is null,
            "Inspector replay crossed generation/session.");
        EncounterInspectorSnapshot.ClearRequest(directory, 1234, new string('a', 32));
        Check(File.Exists(request), "Old owner removed another inspector request.");
        EncounterInspectorSnapshot.ClearRequest(directory, 1234, token);
        Check(!File.Exists(request), "Inspector request remained after owner cleanup.");
        string nextToken = new string('b', 32);
        for (int attempt = 0; attempt < 32; attempt++)
        {
            EncounterInspectorSnapshot.Request(directory, 1234, token, 7, 2, now);
            Task.WhenAll(
                Task.Run(() => EncounterInspectorSnapshot.ClearRequest(directory, 1234, token)),
                Task.Run(() => EncounterInspectorSnapshot.Request(directory, 1234, nextToken, 8, 3, now))).GetAwaiter().GetResult();
            Check(File.Exists(request) && File.ReadAllText(request).Contains(nextToken, StringComparison.Ordinal),
                "Retired inspector cleanup deleted a concurrent replacement request.");
        }
        EncounterInspectorSnapshot.ClearRequest(directory, 1234, nextToken);

        var history = new EncounterObservationHistory();
        Check(history.Apply(snapshot, now).Single().State == "alive", "First actor observation lost.");
        var absent = snapshot with { Captured = now.AddMilliseconds(250), Actors = [] };
        Check(history.Apply(absent, absent.Captured).Single().State == "unobserved", "Disappearance was called death.");
        var dead = snapshot with { Captured = now.AddMilliseconds(500), Actors = [snapshot.Actors[0] with { Health = 0, State = "dead" }] };
        Check(history.Apply(dead, dead.Captured).Single().State == "dead", "Explicit death observation lost.");
        Check(history.Apply(absent with { Captured = now.AddMilliseconds(750) }, now.AddMilliseconds(750)).Single().State == "dead",
            "Confirmed death forgotten after corpse left lists.");
        var unreadableCorpse = dead with { Captured = now.AddMilliseconds(800), Actors = [dead.Actors[0] with { Health = null, State = "unknown" }] };
        Check(history.Apply(unreadableCorpse, unreadableCorpse.Captured).Single().State == "dead", "Unreadable corpse erased confirmed death.");
        Check(history.Apply(snapshot, now).Single().State == "dead", "Older observation overwrote current history.");
        var replacement = snapshot with { Captured = now.AddSeconds(1), Actors = [snapshot.Actors[0] with { Generation = 4 }] };
        var generations = history.Apply(replacement, replacement.Captured);
        Check(generations.Count == 2 && generations.Single(row => row.Generation == 3).State == "dead"
            && generations.Single(row => row.Generation == 4).State == "alive", "Reused actor slot inherited death.");
        var otherWorld = replacement with { Captured = now.AddMilliseconds(1250), WorldIdentity = "12:35", Actors = [] };
        Check(history.Apply(otherWorld, otherWorld.Captured).Count == 0, "History crossed map/world change.");
        history.Reset();
        history.Apply(snapshot, now);
        var staleWorld = otherWorld with { Captured = now.AddMinutes(-1) };
        Check(history.Apply(staleWorld, now).Count == 1, "Stale world snapshot cleared valid current history.");
        var foreignSession = snapshot with { Token = new string('b', 32), Actors = [] };
        Check(history.Apply(foreignSession, now).Count == 0, "History crossed inspector sessions.");

        var many = snapshot with { Actors = Enumerable.Range(0, EncounterInspectorSnapshot.MaximumActors)
            .Select(index => snapshot.Actors[0] with { Id = (uint)index }).ToArray() };
        history.Reset();
        history.Apply(many, now);
        many = many with { Captured = now.AddMilliseconds(250), Actors = [snapshot.Actors[0] with { Id = 9000 }] };
        Check(history.Apply(many, many.Captured).Count == EncounterInspectorSnapshot.MaximumActors && history.Limited
            && history.Actors.Any(row => row.Id == 9000), "Bounded history dropped current actor or grew indefinitely.");
        history.Reset();
        Check(history.Actors.Count == 0 && !history.Limited, "Inspector history did not release its session.");
        Console.WriteLine("PASS: encounter inspector protocol, token/generation/world boundaries, unknowns, cumulative counts, observed death and bounded history.");
    }
}
