using LabPlus;
using LabPlus.Game;
using LabPlus.Configuration;
using System.Reflection;
using System.Text.Json;
using System.Collections.Concurrent;
using System.Diagnostics;

internal static class EncounterInspectorChecks
{
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;
    private static void Check(bool value, string message) { if (!value) throw new Exception(message); }
    private static T Field<T>(object instance, string name) => (T)instance.GetType().GetField(name, Private)!.GetValue(instance)!;
    private static ActiveEncounter Manager(uint id = 10, string name = "manager") => new(id, 3, name, "Test encounter", 1, 1, 0, 0, 0, 0, 2);

    internal static void RowToneDefaultsAndContextLifetime()
    {
        using var root = new LabPlusForm();
        var plain = new UiTable();
        plain.Columns.Add(new UiTableColumn { HeaderText = "Original" });
        plain.Rows.Add("Original row");
        root.Controls.Add(plain);
        using var adapter = new ScreenStateAdapter(root);
        var initial = JsonSerializer.SerializeToElement(adapter.Snapshot(root.Controls))[0];
        Check(plain.Rows[0].Tone == UiTableRowTone.Neutral && initial.GetProperty("rows")[0].GetProperty("tone").GetString() == "neutral",
            "Ordinary tables acquired an implicit row tone.");
        foreach (var tone in Enum.GetValues<UiTableRowTone>())
        {
            plain.Rows[0].Tone = tone;
            var state = JsonSerializer.SerializeToElement(adapter.Snapshot(root.Controls))[0];
            Check(state.GetProperty("rows")[0].GetProperty("tone").GetString() == tone.ToString().ToLowerInvariant(), "Prepared tone was not serialized.");
        }
        plain.Rows[0].Tone = UiTableRowTone.Accent;
        var changed = JsonSerializer.SerializeToElement(adapter.Snapshot(root.Controls))[0];
        Check(changed.GetProperty("rows")[0].GetProperty("tone").GetString() == "accent"
            && changed.GetProperty("rows")[0].GetProperty("values")[0].GetString() == "Original row",
            "Prepared row tone did not preserve the table contents.");
        string tableId = changed.GetProperty("id").GetString()!;
        root.Controls.Remove(plain);
        adapter.Dispatch(JsonSerializer.SerializeToElement(new { id = tableId, action = "row", row = 0, column = 0, tone = "positive" }));
        Check(plain.Rows[0].Tone == UiTableRowTone.Accent && plain.CurrentCell?.RowIndex == 0,
            "Retired browser input changed prepared row semantics.");
        plain.Dispose();

        using var form = new EncounterInspectorForm(Path.GetTempPath(), () => 0, null, Manager(), "test/map");
        var now = DateTimeOffset.UtcNow;
        var snapshot = new EncounterInspectorSnapshot(1234, now, new string('a', 32), "live", "test/map", "100:200", 10, 3, 0, 1, "manager", "Synthetic only",
            [new("m", "", "maintain", "idEncounterEvent_MaintainAICount", 3, 8, -1, 2, 0, 1, -1, "unknown", "Cumulative respawns are not alive", ""),
             new("w", "", "unknown_wait", "idEncounterEvent_CustomWait", null, null, null, null, -1, -1, -1, "unknown", "Evaluator not called", "")],
            [new("m", 30, 2, "idAI2", "imp", 60, 100, "alive", "tracked", "Observed HP"),
             new("m", 31, 2, "idAI2", "imp_dead", 0, 100, "dead", "tracked", "Explicit death")]);
        form.ApplySnapshot(snapshot);
        var commands = Field<UiEncounterFlow>(form, "_flow");
        var actors = Field<UiTable>(form, "_actors");
        Check(commands.Activities.Count == 2 && commands.Activities[1].Kind == "wait"
            && commands.Activities[0].Metrics.Any(metric => metric.Label == "Total spawn budget" && metric.Value == "Unlimited")
            && commands.Activities[0].Metrics.Any(metric => metric.Label == "Observed alive" && metric.Value == "≥ 1 observed"),
            "Unknown waits or partial observed-alive count were guessed or not accented.");
        Check(actors.Rows[0].Tone == UiTableRowTone.Positive && actors.Rows[1].Tone == UiTableRowTone.Negative,
            "Confirmed actor states did not have distinct prepared tones.");
        actors.CurrentCell = actors.Rows[0].Cells[0];
        var reordered = snapshot with { Captured = now.AddMilliseconds(5), Actors =
            [snapshot.Actors[0] with { State = "dead", Health = 0, Detail = "Selected actor death evidence" },
             snapshot.Actors[1], new("m", 33, 2, "idAI2", "another_alive", 80, 100, "alive", "tracked", "Another actor")] };
        form.ApplySnapshot(reordered);
        Check(actors.CurrentCell?.RowIndex == 1 && Field<UiText>(form, "_actorDetail").Text == "Selected actor death evidence",
            "Actor reorder moved selection to another identity or retained the wrong detail.");
        form.ApplySnapshot(snapshot with { Captured = now.AddMilliseconds(6), Phase = "read_error", Map = "", WorldIdentity = "",
            ManagerName = "", Commands = [], Actors = [] });
        Check(actors.RowCount == 3 && Field<IReadOnlyList<EncounterObservedActor>>(form, "_observed").Count(actor => actor.State == "dead") == 2
            && commands.Activities[0].Metrics.Any(metric => metric.Label == "Observed alive" && metric.Value == "Unavailable — last observation"),
            "A transient unknown-context read forgot deaths or presented a fresh zero alive count.");
        form.ApplySnapshot(reordered with { Captured = now.AddMilliseconds(7) });
        Check(Field<IReadOnlyList<EncounterObservedActor>>(form, "_observed").Single(actor => actor.Id == 30).FirstSeen == now,
            "Recovery restarted actor observation history.");
        form.ApplySnapshot(snapshot with { Captured = now.AddSeconds(-20), Map = "foreign/map", WorldIdentity = "300:400", ManagerName = "foreign" });
        Check(actors.RowCount == 3 && !Field<bool>(form, "_requiresSelection"), "Stale foreign identity changed the accepted context.");
        form.ApplySnapshot(snapshot with { Captured = now.AddMilliseconds(6), Map = "foreign/map", WorldIdentity = "300:400", ManagerName = "foreign" });
        Check(actors.RowCount == 3 && !Field<bool>(form, "_requiresSelection"), "Older but still fresh foreign identity cleared the latest accepted world.");
        form.ApplySnapshot(snapshot with { Commands = [snapshot.Commands[0] with { Progress = 0 }, snapshot.Commands[1]] });
        Check(commands.Activities[0].Metrics.Any(metric => metric.Label == "Cumulative (re)spawns" && metric.Value == "8"), "An older but fresh snapshot replaced current counters.");
        form.ApplySnapshot(snapshot with { Captured = now.AddMilliseconds(10), Actors = [] });
        Check(Field<IReadOnlyList<EncounterObservedActor>>(form, "_observed").Any(actor => actor.Id == 33 && actor.State == "unobserved"),
            "Disappearance was inferred to be death.");
        form.ApplySnapshot(snapshot with { Captured = now.AddMilliseconds(20), WorldIdentity = "100:300" });
        Check(commands.Activities.Count == 0 && actors.RowCount == 0 && Field<bool>(form, "_requiresSelection"),
            "A new world reused the selected manager identity or retained old rows.");
        form.BindManager(Manager(), "test/map");
        Check(!Field<bool>(form, "_requiresSelection"), "Explicit same-ID reselection did not reconnect after a world transition.");
        form.ApplySnapshot(snapshot with { ManagerName = "another_manager" });
        Check(commands.Activities.Count == 0 && Field<bool>(form, "_requiresSelection"), "A reused ID bound an unrelated manager name.");
        var source = Field<UiSourceText>(form, "_raw");
        source.ScrollColumn = 500;
        source.HighlightFirst = 5;
        source.HighlightLast = 6;
        typeof(EncounterInspectorForm).GetMethod("SetRaw", Private)!.Invoke(form, ["item[7] = { preserved = true; }"]);
        Check(source.ScrollLine == 0 && source.ScrollColumn == 0 && source.HighlightFirst == -1 && source.HighlightLast == -1,
            "A new raw event inherited horizontal scroll or declaration highlights from the previous source selection.");
        form.Dispose();
        Check(source.IsDisposed && Field<UiTabs>(form, "_tabs").TabPages.All(page => page.IsDisposed),
            "Closing inspector left hidden tab/source controls alive.");
        DelayedSourceCannotCrossProviderChange(snapshot);
    }

    private sealed class UiQueue : SynchronizationContext
    {
        private readonly ConcurrentQueue<(SendOrPostCallback Action, object? State)> _callbacks = new();
        public override void Post(SendOrPostCallback action, object? state) => _callbacks.Enqueue((action, state));
        internal void Until(Func<bool> done)
        {
            var deadline = Stopwatch.StartNew();
            while (!done())
            {
                while (_callbacks.TryDequeue(out var callback)) callback.Action(callback.State);
                if (deadline.Elapsed > TimeSpan.FromSeconds(10)) throw new TimeoutException("Delayed inspector source did not complete.");
                Thread.Yield();
            }
        }
    }

    private static void DelayedSourceCannotCrossProviderChange(EncounterInspectorSnapshot snapshot)
    {
        var previous = SynchronizationContext.Current;
        var queue = new UiQueue();
        SynchronizationContext.SetSynchronizationContext(queue);
        using var started = new ManualResetEventSlim();
        using var release = new ManualResetEventSlim();
        try
        {
            int process = 1234;
            string executable = "C:\\isolated\\original.exe";
            using var form = new EncounterInspectorForm(Path.GetTempPath(), () => process, () => executable, Manager(), "test/map",
                (_, _, _) =>
                {
                    started.Set();
                    release.Wait();
                    return new(EntityTextDocument.Parse("entity { entityDef manager { class = \"idEncounterManager\"; edit = { encounterComponent = { entityEvents = { num = 0; } } } } }"), "synthetic", "Synthetic only");
                });
            typeof(EncounterInspectorForm).GetField("_process", Private)!.SetValue(form, process);
            typeof(EncounterInspectorForm).GetField("_executable", Private)!.SetValue(form, executable);
            form.ApplySnapshot(snapshot with { Captured = DateTimeOffset.UtcNow });
            Check(started.Wait(TimeSpan.FromSeconds(5)), "Synthetic source operation never started.");
            process = 5678;
            executable = "C:\\isolated\\replacement.exe";
            release.Set();
            queue.Until(() => Field<CancellationTokenSource?>(form, "_sourceCancellation") is null);
            Check(Field<EncounterScriptDocument?>(form, "_script") is null,
                "A late source result crossed a selected process/installation change before the next timer poll.");
        }
        finally
        {
            release.Set();
            SynchronizationContext.SetSynchronizationContext(previous);
        }
    }

    internal static void ManagerSelectionDoesNotDriftAndChildIsReused()
    {
        string? mode = Environment.GetEnvironmentVariable("LABPLUS_STATE_TESTS");
        Environment.SetEnvironmentVariable("LABPLUS_STATE_TESTS", "1");
        try
        {
            string directory = Path.Combine(Path.GetTempPath(), "labplus-inspector-" + Guid.NewGuid().ToString("N"));
            using var form = new ActiveEncountersForm(new LabPlusSettings(), directory, () => { }, () => 0);
            var grid = Field<UiTable>(form, "_grid");
            void Set(params ActiveEncounter[] rows)
            {
                typeof(ActiveEncountersForm).GetField("_snapshot", Private)!.SetValue(form,
                    new ActiveEncounterSnapshot(1234, DateTimeOffset.UtcNow, "live", "test/map", 0, rows));
                typeof(ActiveEncountersForm).GetMethod("Filter", Private)!.Invoke(form, null);
            }
            Set(Manager(10, "B") with { Label = "B" }, Manager(11, "A") with { Label = "A" });
            grid.CurrentCell = grid.Rows[1].Cells[0];
            Set(Manager(10, "B") with { Label = "A" }, Manager(11, "A") with { Label = "Z" });
            Check(grid.CurrentCell?.RowIndex == 0, "Manager selection followed row index instead of exact ID/generation/name.");
            var open = Field<UiAction>(form, "_inspect");
            open.PerformClick();
            var first = Field<EncounterInspectorForm>(form, "_inspector");
            open.PerformClick();
            Check(ReferenceEquals(first, Field<EncounterInspectorForm>(form, "_inspector")), "Repeated open duplicated the inspector window.");
            Set(Manager(11, "A"));
            Check(grid.CurrentCell is null && !open.Enabled, "A missing selected manager changed to another row implicitly.");
            form.Dispose();
            Check(first.IsDisposed, "Disposing Active encounters left its inspector alive.");
        }
        finally { Environment.SetEnvironmentVariable("LABPLUS_STATE_TESTS", mode); }
    }
}
