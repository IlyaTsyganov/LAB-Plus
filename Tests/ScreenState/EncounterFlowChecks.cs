using LabPlus;
using System.Text.Json;

internal static class EncounterFlowChecks
{
    private static void Check(bool value, string message) { if (!value) throw new Exception(message); }

    internal static void FollowAndManualBrowsingUseVerifiedIdentity()
    {
        using var form = new LabPlusForm();
        var flow = new UiEncounterFlow();
        form.Controls.Add(flow);
        var rows = Enumerable.Range(0, 300).Select(index => new EncounterScenarioRow($"0:{index}", 0, index,
            100 + index * 6, "Wait", "wait", "float: 1", "BlockingWait")).Concat([
                new("2:0", 2, 0, 2000, "Wait", "wait", "float: 1", "BlockingWait")]).ToArray();
        flow.SetSource(rows);
        string context = flow.Context;
        EncounterActivityRow Wait(string key) => new("native_wait", "", 0, "Multiple conditions", "wait", "Wait observed",
            "AND. Threshold met is not wait release.", key, [new("Condition count", "2")]);
        EncounterDispatchRow[] dispatches = [new("42", "0:240", "Issued · observed", "12:00:00")];
        flow.SetObservations("Exact", "Verified observed events", true, rows, [Wait("0:240")], dispatches);
        Check(flow.Selected == "0:240" && flow.VisibleRows.Any(row => row.Key == flow.Selected) && flow.CanFollow,
            "Exact mapped wait was not revealed in its bounded source window.");
        long scroll = flow.ScrollRevision;
        flow.SetObservations("Exact", "Verified observed events", true, rows, [Wait("0:240") with { Metrics = [new("Counter", "3")] }], dispatches);
        Check(flow.ScrollRevision == scroll && flow.Selected == "0:240", "A counter update moved source selection or scroll.");
        flow.Input(context, "select", "0:225");
        Check(!flow.Follow && flow.Selected == "0:225", "Manual source selection did not pause following.");
        flow.SetObservations("Exact", "Verified observed events", true, rows, [Wait("0:241")], dispatches);
        Check(flow.Selected == "0:225" && flow.ScrollRevision == scroll, "Live activity overrode a pinned manual selection.");
        flow.Input(context, "jump", "");
        Check(flow.Follow && flow.Selected == "0:241" && flow.ScrollRevision > scroll, "Explicit jump did not reveal the observed wait.");
        scroll = flow.ScrollRevision;
        flow.SetObservations("Unavailable", "Paired files pending", false,
            rows.Select(row => row with { Wait = true, Maintain = true }).ToArray(), [Wait("0:241")], dispatches);
        Check(!flow.CanFollow && flow.Dispatches.Count == 0 && flow.SourceRows.All(row => !row.Wait && !row.Maintain)
            && flow.Activities.All(row => row.SourceKey is null), "Unavailable mapping retained a false source marker, history or link.");
        flow.SetObservations("Exact", "Recovered same observation", true, rows, [Wait("0:241")], dispatches);
        Check(flow.ScrollRevision == scroll, "Recovery of a temporary mapping gap jumped to the same wait again.");
        flow.Input(context, "pin", "0:241");
        Check(flow.Pinned == "0:241", "User finish-check pin was not explicit.");
        flow.Input(context, "script", "2");
        Check(flow.Script == 2 && flow.Selected == "2:0" && !flow.Follow && flow.Pinned == "0:241", "Browsing another script rewrote the user finish check or followed runtime implicitly.");
        flow.Input(context, "pin", "0:241");
        Check(flow.Pinned == "0:241", "Queued pin input acted on a different current source selection.");
        flow.SetSource(rows);
        string selected = flow.Selected;
        flow.Input(context, "select", "0:240");
        Check(flow.Selected == selected, "Input from a retired source context selected a new document's coincident event index.");
        using var adapter = new ScreenStateAdapter(form);
        var state = JsonSerializer.SerializeToElement(adapter.Snapshot(form.Controls))[0];
        string id = state.GetProperty("id").GetString()!;
        Check(state.GetProperty("rows").GetArrayLength() <= UiEncounterFlow.WindowSize, "Scenario projection emitted an unbounded manager document.");
        form.Controls.Remove(flow);
        adapter.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "encounter-flow", context = flow.Context, operation = "select", key = "0:240" }));
        Check(flow.Selected == selected, "A retired scenario node accepted queued navigation.");
        flow.Dispose();
    }

    internal static void TriggerActionsRequireCurrentAvailableSelection()
    {
        using var form = new LabPlusForm();
        var triggers = new UiEncounterTriggers();
        form.Controls.Add(triggers);
        triggers.SetRows([
            new("12:4", "Commit", "entry", "idEncounterTrigger_Commit", "12 / 4", "commitTriggers[0]", "Exact declaration", "bounds", "available", true, true),
            new("13:4", "User flag", "flag", "idEncounterTrigger_RaiseUserFlag", "13 / 4", "userFlagTriggers[0]", "Source unavailable", "none", "unavailable", false, false)
        ]);
        var calls = new List<string>();
        triggers.Requested += (operation, key) => calls.Add(operation + ":" + key);
        string context = triggers.Context;
        triggers.Input(context, "select", "13:4");
        triggers.Input(context, "show", "13:4");
        Check(calls.SequenceEqual(["select:13:4"]), "Selecting a trigger highlighted it or no-geometry Show was accepted.");
        triggers.Input(context, "select", "12:4");
        triggers.Input(context, "show", "13:4");
        triggers.Input(context, "show", "12:4");
        Check(calls.Last() == "show:12:4" && calls.Count == 3, "Show accepted a different/stale selected target.");
        triggers.CanClear = true;
        triggers.Input(context, "clear", "");
        Check(calls.Last() == "clear:", "Explicit clear did not request owned lease cleanup.");
        triggers.Reset();
        triggers.Input(context, "show", "12:4");
        Check(calls.Last() == "clear:", "A previous world/context reactivated a new highlight.");
    }
}
