namespace LabPlus;

internal sealed record EncounterScenarioRow(string Key, int Script, int Event, int Line, string Title,
    string Command, string Arguments, string Kind, string Observation = "Not observed", bool Wait = false, bool Maintain = false);
internal sealed record EncounterActivityMetric(string Label, string Value);
internal sealed record EncounterActivityRow(string Key, string Parent, int Depth, string Title, string Kind,
    string Status, string Detail, string? SourceKey, IReadOnlyList<EncounterActivityMetric> Metrics);
internal sealed record EncounterDispatchRow(string Key, string SourceKey, string Label, string Time);

// Owns browsing/following a prepared scenario. Runtime/source compatibility is
// decided by Game; this node only validates input against its current view.
internal sealed class UiEncounterFlow : UiNode
{
    internal const int WindowSize = 160;
    internal string Context { get; private set; } = Guid.NewGuid().ToString("N");
    internal IReadOnlyList<EncounterScenarioRow> SourceRows { get; private set; } = [];
    internal IReadOnlyList<EncounterActivityRow> Activities { get; private set; } = [];
    internal IReadOnlyList<EncounterDispatchRow> Dispatches { get; private set; } = [];
    internal string Binding { get; private set; } = "Unavailable";
    internal string BindingDetail { get; private set; } = "Waiting for verified runtime/source binding.";
    internal bool Live { get; private set; }
    internal bool Follow { get; private set; } = true;
    internal string Selected { get; private set; } = "";
    internal int Script { get; private set; } = -1;
    internal string Pinned { get; private set; } = "";
    internal string FollowAnchor { get; private set; } = "";
    internal long ScrollRevision { get; private set; }
    internal int First { get; private set; }
    private string _lastFollowAnchor = "";
    internal event Action? SelectionChanged;
    internal event Action? LocationRequested;
    internal event Action? ViewChanged;

    internal EncounterScenarioRow? SelectedRow => SourceRows.FirstOrDefault(row => row.Key == Selected);
    internal EncounterScenarioRow? PinnedRow => SourceRows.FirstOrDefault(row => row.Key == Pinned);
    internal IReadOnlyList<EncounterScenarioRow> ScriptRows => SourceRows.Where(row => row.Script == Script).ToArray();
    internal IReadOnlyList<EncounterScenarioRow> VisibleRows => ScriptRows.Skip(First).Take(WindowSize).ToArray();
    internal bool CanFollow => Binding == "Exact" && FollowAnchor.Length > 0 && Live;

    internal void SetSource(IReadOnlyList<EncounterScenarioRow> rows)
    {
        Context = Guid.NewGuid().ToString("N");
        SourceRows = rows.Select(row => row with { Wait = false, Maintain = false, Observation = "Not mapped" }).ToArray();
        Activities = Activities.Select(row => row with { SourceKey = null }).ToArray();
        Selected = rows.FirstOrDefault()?.Key ?? "";
        Script = rows.FirstOrDefault()?.Script ?? -1;
        First = 0;
        Pinned = FollowAnchor = "";
        _lastFollowAnchor = "";
        Binding = "Unavailable";
        Dispatches = [];
        Follow = true;
        ScrollRevision++;
        SelectionChanged?.Invoke();
    }

    internal void SetObservations(string binding, string detail, bool live, IReadOnlyList<EncounterScenarioRow> rows,
        IReadOnlyList<EncounterActivityRow> activities, IReadOnlyList<EncounterDispatchRow> dispatches)
    {
        Binding = binding;
        BindingDetail = detail;
        Live = live;
        bool mapped = binding == "Exact" && live;
        SourceRows = mapped ? rows : rows.Select(row => row with { Wait = false, Maintain = false, Observation = "Not mapped" }).ToArray();
        Activities = mapped ? activities : activities.Select(row => row with { SourceKey = null }).ToArray();
        Dispatches = mapped ? dispatches : [];
        FollowAnchor = mapped
            ? activities.Where(row => row.Kind is "wait" && row.SourceKey is not null)
                .OrderBy(row => row.Depth).Select(row => row.SourceKey!).FirstOrDefault() ?? ""
            : "";
        if (CanFollow)
        {
            if (Follow && _lastFollowAnchor != FollowAnchor) Select(FollowAnchor, scroll: true);
            _lastFollowAnchor = FollowAnchor;
        }
    }

    internal void PauseFollowing()
    {
        if (!Follow) return;
        Follow = false;
        ViewChanged?.Invoke();
    }

    internal void Input(string context, string operation, string key)
    {
        if (IsDisposed || !Enabled || context != Context) return;
        string previous = Selected;
        switch (operation)
        {
            case "select" when SourceRows.Any(row => row.Key == key):
                Follow = false;
                Select(key, scroll: false);
                break;
            case "locate" when SourceRows.Any(row => row.Key == key):
                Follow = false;
                Select(key, scroll: true);
                break;
            case "script" when int.TryParse(key, out int script) && SourceRows.Any(row => row.Script == script):
                Follow = false;
                Script = script;
                First = 0;
                Select(SourceRows.First(row => row.Script == script).Key, scroll: true);
                break;
            case "follow" when CanFollow:
            case "jump" when CanFollow:
                Follow = true;
                Select(FollowAnchor, scroll: true);
                break;
            case "browse": PauseFollowing(); break;
            case "pin" when Selected == key && SelectedRow is { Kind: "BlockingWait" }:
                Pinned = Pinned == Selected ? "" : Selected;
                break;
            case "previous" when First > 0:
                Follow = false;
                First = Math.Max(0, First - WindowSize);
                ScrollRevision++;
                break;
            case "next" when First + WindowSize < ScriptRows.Count:
                Follow = false;
                First = Math.Min(Math.Max(0, ScriptRows.Count - 1), First + WindowSize);
                ScrollRevision++;
                break;
            default: return;
        }
        if (Selected == previous && operation is "jump" or "follow" or "locate") LocationRequested?.Invoke();
        ViewChanged?.Invoke();
    }

    private void Select(string key, bool scroll)
    {
        var row = SourceRows.FirstOrDefault(row => row.Key == key);
        if (row is null) return;
        bool changed = Selected != key;
        if (Script != row.Script) First = 0;
        Selected = key;
        Script = row.Script;
        if (scroll)
        {
            var scriptRows = ScriptRows;
            int index = scriptRows.ToList().FindIndex(item => item.Key == key);
            if (index < First || index >= First + WindowSize) First = Math.Max(0, index - 30);
            ScrollRevision++;
        }
        if (changed) SelectionChanged?.Invoke();
    }
}
