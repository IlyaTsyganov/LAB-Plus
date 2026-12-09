using LabPlus.Game;

namespace LabPlus;

internal sealed partial class EncounterInspectorForm
{
    private EncounterExecutionSnapshot? _execution;
    private IReadOnlyList<EncounterScenarioRow> _authoredRows = [];

    private static string EventTitle(string name) => name switch
    {
        "spawnSingleAI" => "Spawn AI",
        "maintainAICount" => "Maintain AI count",
        "stopMaintainingAICount" => "Stop replenishing AI",
        "waitAIRemaining" => "Wait for remaining AI",
        "waitKillCount" => "Wait for kill count",
        "waitMaintainComplete" => "Wait for remaining spawn budget",
        "waitMulitpleConditions" => "Wait for multiple conditions",
        "waitForEventFlag" => "Wait for event flag",
        "proceedToNextScript" => "Proceed to next script",
        "wait" => "Wait",
        _ => name.Length > 0 ? name : "Unrecognized source event"
    };

    private void UpdateFlow()
    {
        bool live = _runtimeAvailable && _snapshot?.IsFresh(DateTimeOffset.UtcNow) == true;
        var binding = EncounterSourceBinding.Verify(live ? _snapshot : null, _execution, _script);
        bool exact = live && binding.Status == EncounterSourceBindingStatus.Exact;
        var availableRows = _authoredRows.Select(row => row.Key).ToHashSet(StringComparer.Ordinal);
        var origins = exact ? binding.Commands.Where(origin => availableRows.Contains(origin.Event.Key))
            .GroupBy(origin => origin.CommandKey).ToDictionary(group => group.Key, group => group.First(), StringComparer.Ordinal) : [];
        var byEvent = origins.Values.GroupBy(origin => origin.Event.Key)
            .ToDictionary(group => group.Key, group => group.Select(origin => origin.CommandKey).ToHashSet(StringComparer.Ordinal), StringComparer.Ordinal);
        var issued = exact ? binding.Dispatches.GroupBy(dispatch => dispatch.Event.Key)
            .ToDictionary(group => group.Key, group => group.Count(), StringComparer.Ordinal) : [];
        var rows = _authoredRows.Select(row =>
        {
            var commands = byEvent.TryGetValue(row.Key, out var keys) ? _runtime.Where(command => keys.Contains(command.Key)).ToArray() : [];
            bool wait = commands.Any(IsWait), maintain = commands.Any(command => command.Kind == "maintain");
            string observation = !exact ? "Not mapped" : wait ? "Wait observed" : maintain ? "Maintain observed"
                : commands.Length > 0 ? "Observed command" : issued.TryGetValue(row.Key, out int count) ? $"Issued · observed {count}×" : "Not observed";
            return row with { Observation = observation, Wait = wait, Maintain = maintain };
        }).ToArray();
        var activities = _runtime.Select(command =>
        {
            string? sourceKey = origins.TryGetValue(command.Key, out var origin) ? origin.Event.Key : null;
            bool wait = IsWait(command), maintain = command.Kind == "maintain";
            var metrics = new List<EncounterActivityMetric>();
            if (maintain)
            {
                metrics.Add(new("Desired concurrent", Number(command.Target)));
                metrics.Add(new("Observed alive", ObservedAlive(command)));
                metrics.Add(new("Cumulative (re)spawns", Number(command.Progress)));
                metrics.Add(new("Total spawn budget", command.Budget == -1 ? "Unlimited" : Number(command.Budget)));
                metrics.Add(new("Tracked references", Number(command.Tracked)));
                metrics.Add(new("Initialized / respawn wait", $"{Flag(command.Initialized)} / {Flag(command.Waiting)}"));
            }
            else
            {
                string target = command.Kind switch { "wait_maintain_complete" => "Remaining spawn budget target", "wait_multiple" => "Condition count", "wait_kill_count" => "Kill target", _ => "Target / threshold" };
                metrics.Add(new(target, Number(command.Target)));
                if (command.Progress is not null) metrics.Add(new("Observed counter", Number(command.Progress)));
                if (command.Tracked is not null) metrics.Add(new("Tracked references", Number(command.Tracked)));
                metrics.Add(new("Threshold observation", !live ? "Unavailable" : command.Threshold switch
                {
                    "met" => command.Kind == "wait_ai_remaining" ? "Tracked threshold met" : "Threshold met",
                    "pending" => "Threshold pending", _ => "Evaluation unavailable"
                }));
            }
            if (command.RuntimeLabel.Length > 0) metrics.Add(new("Runtime label", command.RuntimeLabel));
            string title = command.TypeName.StartsWith("idEncounterEvent_", StringComparison.Ordinal)
                ? command.TypeName["idEncounterEvent_".Length..] : command.TypeName;
            string status = !live ? "Last observation · current unavailable" : wait ? "Wait observed"
                : maintain ? command.Disabled == 1 ? "Replenishment disabled · observed" : "Maintain observed" : "Observed command";
            return new EncounterActivityRow(command.Key, command.ParentKey, CommandDepth(command), title,
                wait ? "wait" : maintain ? "maintain" : "other", status, command.Detail, sourceKey, metrics);
        }).ToArray();
        var dispatches = exact ? binding.Dispatches.OrderBy(dispatch => dispatch.Observed).ThenBy(dispatch => dispatch.Occurrence).TakeLast(256)
            .Select(dispatch => new EncounterDispatchRow(dispatch.Occurrence.ToString(System.Globalization.CultureInfo.InvariantCulture),
                dispatch.Event.Key, $"Issued · observed · {dispatch.EventName}", dispatch.Observed.ToLocalTime().ToString("HH:mm:ss.fff"))).ToArray() : [];
        _flow.SetObservations(binding.Status.ToString(), binding.Detail, live, rows, activities, dispatches);
    }
}
