using System.Globalization;
using LabPlus.Game;

namespace LabPlus;

// Owns one requested manager, its observation history and optional source read.
// Published native values remain distinct from authored source and missed history.
internal sealed class EncounterInspectorForm : LabPlusForm
{
    internal override WorkspaceScreenDescription WorkspaceDescription =>
        new("ENCOUNTER INSPECTOR", "Read one encounter's script, current commands and observed actors.");

    private readonly string _directory;
    private readonly Func<int> _gameProcess;
    private readonly Func<string> _gameExecutable;
    private readonly Func<string, string, CancellationToken, LevelEntitySource> _readSource;
    private readonly EncounterObservationHistory _history = new();
    private readonly System.Windows.Forms.Timer _timer = new() { Interval = UiRefreshCadence.LiveMilliseconds };
    private readonly UiText _status = new() { Text = "Waiting for the selected encounter…" };
    private readonly UiText _runtimeDetail = new();
    private readonly UiText _waitStatus = new() { ForeColor = Color.FromArgb(240, 205, 130) };
    private readonly UiText _sourceStatus = new() { Text = "Waiting for a current-level context." };
    private readonly UiText _actorStatus = new();
    private readonly UiText _actorDetail = new();
    private readonly UiTabs _tabs = new();
    private readonly UiTable _commands = Table("encounter-runtime", [("Current command", 220), ("Kind", 170), ("Target / threshold", 110), ("Observed counter", 120), ("Total budget", 100), ("Tracked references", 110), ("Observed alive", 180), ("Runtime label", 170), ("State / threshold", 350)]);
    private readonly UiTable _plan = Table("encounter-plan", [("Script", 75), ("Event", 75), ("Event definition", 230), ("Kind", 120), ("Authored arguments", 650)]);
    private readonly UiTable _actors = Table("encounter-actors", [("ID / generation", 130), ("Class", 200), ("Name", 230), ("Observed state", 140), ("HP", 120), ("Membership", 210), ("First / last seen (UTC)", 220)]);
    private readonly UiSourceText _raw = new();
    private readonly EntitySourceSearch _rawSearch;
    private ActiveEncounter _manager;
    private EncounterInspectorSnapshot? _snapshot;
    private EncounterInspectorSnapshot? _lastReady;
    private IReadOnlyList<EncounterRuntimeCommand> _runtime = [];
    private IReadOnlyList<EncounterObservedActor> _observed = [];
    private List<(int Script, EncounterScriptEvent Event)> _events = [];
    private EncounterScriptDocument? _script;
    private EntityTextDocument? _rawDocument;
    private LevelEntitySource? _sourceResult;
    private CancellationTokenSource? _sourceCancellation;
    private string _sourceKey = "", _runtimeKey = "", _token = Guid.NewGuid().ToString("N"), _executable = "";
    private string _sourceStatusBase = "Current-level script source unavailable in this context.";
    private bool _sourceAuthoredOnly;
    private long _sourceMetadataChecked;
    private int _process;
    private bool _busy;
    private string _expectedMap, _acceptedLevel = "";
    private bool _requiresSelection;
    private string _selectionReason = "";
    private bool _runtimeAvailable;
    private Task? _requestWork;

    internal EncounterInspectorForm(string directory, Func<int> gameProcess, Func<string>? gameExecutable, ActiveEncounter manager,
        string expectedMap = "", Func<string, string, CancellationToken, LevelEntitySource>? sourceReader = null)
    {
        _directory = directory;
        _gameProcess = gameProcess;
        _gameExecutable = gameExecutable ?? (() => "");
        _readSource = sourceReader ?? LevelEntitySourceReader.Read;
        _manager = manager;
        _expectedMap = expectedMap;
        _rawSearch = new EntitySourceSearch(_raw, ShowRawWindow, () => Workspace?.Publish(true));
        Text = "LAB Plus — Encounter Inspector";
        ClientSize = new(1240, 850);
        MinimumSize = new(850, 600);
        StartPosition = FormStartPosition.CenterParent;
        BackColor = Color.FromArgb(35, 35, 35);
        ForeColor = Color.Gainsboro;
        Font = LabPlusTheme.Ui(10f);
        var layout = new UiStack { Dock = DockStyle.Fill, Padding = new(12) };
        var toolbar = new UiToolbar();
        var reload = new UiAction { Text = "Reload script source" };
        reload.Click += (_, _) => RefreshSource(force: true);
        toolbar.Controls.Add(reload);
        layout.Controls.AddRange([toolbar, _status, _tabs]);
        Controls.Add(layout);

        var runtime = new UiTab { Text = "Live commands / conditions" };
        runtime.Controls.AddRange([
            new UiText { Text = "Blocking waits / end conditions — current blocking commands, not a universal encounter-completed flag. Values marked — are unavailable." },
            _waitStatus, _commands, _runtimeDetail,
            new UiText { Text = "Maintain: target = desired concurrent AI; progress = cumulative respawns; budget = total respawn budget; tracked = manager references, not a confirmed living count. Waiting and initialized are native flags. No wait evaluator is called." }
        ]);
        var plan = new UiTab { Text = "Static script plan" };
        var fullSource = new UiAction { Text = "Show full manager source" };
        fullSource.Click += (_, _) => SetRaw(_script?.Raw(_script.Span) ?? "");
        plan.Controls.AddRange([
            _sourceStatus,
            new UiText { Text = "Authored configuration only. Row order is not verified execution progress. Spawn targets describe potential spawn locations, not live actor identities. Select a row to read its original source." },
            _plan, fullSource, _raw
        ]);
        var actors = new UiTab { Text = "Observed actors" };
        actors.Controls.AddRange([
            _actorStatus, _actors, _actorDetail,
            new UiText { Text = "History begins when this inspector connects. Disappearance is unobserved, not death. Dead requires an explicit game observation; unknown HP remains —. History clears when process, world or manager identity changes." }
        ]);
        _tabs.TabPages.AddRange([runtime, plan, actors]);
        _commands.VirtualMode = _plan.VirtualMode = _actors.VirtualMode = true;
        _commands.CellValueNeeded += (_, e) => { if (e.RowIndex < _runtime.Count) e.Value = RuntimeCell(_runtime[e.RowIndex], e.ColumnIndex); };
        _commands.CellToolTipTextNeeded += (_, e) => { if (e.RowIndex >= 0 && e.RowIndex < _runtime.Count) e.ToolTipText = _runtime[e.RowIndex].Detail; };
        _commands.SelectionChanged += (_, _) => ShowRuntimeDetail();
        _plan.CellValueNeeded += (_, e) =>
        {
            if (e.RowIndex >= _events.Count) return;
            var row = _events[e.RowIndex];
            e.Value = e.ColumnIndex switch { 0 => row.Script, 1 => row.Event.Index, 2 => row.Event.Name, 3 => row.Event.Kind.ToString(), 4 => Arguments(row.Event), _ => "" };
        };
        _plan.SelectionChanged += (_, _) => ShowEventSource();
        _actors.CellValueNeeded += (_, e) => { if (e.RowIndex < _observed.Count) e.Value = ActorCell(_observed[e.RowIndex], e.ColumnIndex); };
        _actors.CellToolTipTextNeeded += (_, e) => { if (e.RowIndex >= 0 && e.RowIndex < _observed.Count) e.ToolTipText = _observed[e.RowIndex].Detail; };
        _actors.SelectionChanged += (_, _) => ShowActorDetail();
        _raw.ViewportChanged += first => ShowRawWindow(first);
        _timer.Tick += async (_, _) => await RefreshSnapshot();
        Shown += async (_, _) => { _timer.Start(); await RefreshSnapshot(); };
    }

    private static UiTable Table(string presentation, (string Name, int Width)[] columns)
    {
        var table = new UiTable { ReadOnly = true, RowHeadersVisible = false, MultiSelect = false,
            SelectionMode = DataGridViewSelectionMode.FullRowSelect, ResizeHeight = 330, Presentation = presentation };
        foreach (var column in columns)
            table.Columns.Add(new UiTableColumn { HeaderText = column.Name, Width = column.Width, SortMode = DataGridViewColumnSortMode.NotSortable });
        return table;
    }

    internal void BindManager(ActiveEncounter manager, string expectedMap = "")
    {
        if (IsDisposed) return;
        if (!_requiresSelection && manager.Id == _manager.Id && manager.Generation == _manager.Generation
            && manager.Manager == _manager.Manager && _expectedMap == expectedMap) return;
        ReleaseRequest();
        _manager = manager;
        _expectedMap = expectedMap;
        _acceptedLevel = "";
        _requiresSelection = false;
        _selectionReason = "";
        _token = Guid.NewGuid().ToString("N");
        _process = 0;
        ClearObservations();
        _status.Text = "Encounter selection changed; waiting for its own fresh observation…";
        Workspace?.Publish(true);
    }

    private async Task RefreshSnapshot()
    {
        if (_busy || IsDisposed) return;
        _busy = true;
        try
        {
            int process = _gameProcess();
            string executable = _gameExecutable();
            if (process != _process || executable != _executable)
            {
                bool hadContext = _acceptedLevel.Length > 0;
                ReleaseRequest();
                _token = Guid.NewGuid().ToString("N");
                _process = process;
                _executable = executable;
                ClearObservations();
                if (hadContext)
                {
                    _requiresSelection = true;
                    _selectionReason = "Game process or installation changed. Select the current manager in Active encounters to reconnect.";
                }
            }
            if (process <= 0)
            {
                _status.Text = "The selected game is not running. Previous observations were cleared.";
                return;
            }
            if (_requiresSelection)
            {
                _status.Text = _selectionReason;
                return;
            }
            string token = _token;
            var manager = _manager;
            var work = Task.Run(() =>
            {
                EncounterInspectorSnapshot.Request(_directory, process, token, manager.Id, manager.Generation, DateTimeOffset.UtcNow);
                return (Snapshot: EncounterInspectorSnapshot.Read(_directory, process, token, manager.Id, manager.Generation),
                    Managers: ActiveEncounterSnapshot.Read(_directory, process));
            });
            _requestWork = work;
            var result = await work;
            if (IsDisposed || token != _token || _gameProcess() != process || _gameExecutable() != executable) return;
            if (result.Managers is { Ready: true } managers && managers.IsFresh(DateTimeOffset.UtcNow)
                && _expectedMap.Length > 0 && managers.Map.Length > 0 && managers.Map != _expectedMap)
            {
                RequireSelection("The selected manager's map changed. Select a current manager in Active encounters to reconnect.");
                return;
            }
            var snapshot = result.Snapshot;
            if (snapshot is null)
            {
                MarkUnavailable("No fresh inspector response — waiting for the compatible viewer callback. Any displayed values are the last observation.");
                return;
            }
            ApplySnapshot(snapshot);
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            if (!IsDisposed) MarkUnavailable("Inspector snapshot is temporarily unavailable; no missing value is treated as zero.");
        }
        finally
        {
            _busy = false;
            if (!IsDisposed) Workspace?.Publish();
        }
    }

    internal void ApplySnapshot(EncounterInspectorSnapshot snapshot)
    {
        if (IsDisposed) return;
        bool fresh = snapshot.IsFresh(DateTimeOffset.UtcNow);
        if (!fresh)
        {
            MarkUnavailable("No fresh inspector data — retaining only the last accepted observation. Stale identities and counters were ignored.");
            return;
        }
        int actorIndex = _actors.CurrentCell?.RowIndex ?? -1;
        var selectedActor = actorIndex >= 0 && actorIndex < _observed.Count ? _observed[actorIndex] : null;
        int commandIndex = _commands.CurrentCell?.RowIndex ?? -1;
        string? selectedCommand = commandIndex >= 0 && commandIndex < _runtime.Count ? _runtime[commandIndex].Key : null;
        if (_snapshot is { } previous && snapshot.Captured < previous.Captured)
        {
            _status.Text = "An older capture was ignored; retaining the latest observed encounter values.";
            return;
        }
        if (snapshot.HasLevelIdentity && fresh)
        {
            string level = snapshot.Map + "\n" + snapshot.WorldIdentity;
            if ((snapshot.ManagerName.Length > 0 && snapshot.ManagerName != _manager.Manager) || (_expectedMap.Length > 0 && snapshot.Map != _expectedMap)
                || (_acceptedLevel.Length > 0 && _acceptedLevel != level))
            {
                RequireSelection("Manager or level identity changed. Select the current manager in Active encounters to reconnect.");
                return;
            }
            _acceptedLevel = level;
        }
        _snapshot = snapshot;
        _runtimeAvailable = snapshot.Ready;
        string key = _executable + "\n" + snapshot.ContextKey;
        if (snapshot.Ready && fresh && key != _runtimeKey)
        {
            _runtimeKey = key;
            _history.Reset();
            ClearSource();
        }
        _status.Text = $"{(fresh ? snapshot.Phase : "No fresh data — last snapshot")} · {snapshot.ManagerName} · ID {snapshot.ManagerId} / {snapshot.ManagerGeneration} · script {snapshot.ScriptIndex}\n{snapshot.Map} · {snapshot.Unavailable} unavailable reads · {snapshot.Detail}";
        if (snapshot.Ready && fresh)
        {
            _lastReady = snapshot;
            _runtime = snapshot.Commands;
            _observed = _history.Apply(snapshot, DateTimeOffset.UtcNow);
        }
        RefreshSource();
        _commands.CurrentCell = _actors.CurrentCell = null;
        _commands.RowCount = _runtime.Count;
        _actors.RowCount = _observed.Count;
        int nextCommand = selectedCommand is null ? -1 : _runtime.ToList().FindIndex(command => command.Key == selectedCommand);
        int nextActor = selectedActor is null ? -1 : _observed.ToList().FindIndex(actor => actor.Id == selectedActor.Id && actor.Generation == selectedActor.Generation);
        if (nextCommand >= 0) _commands.CurrentCell = _commands.Rows[nextCommand].Cells[0];
        if (nextActor >= 0) _actors.CurrentCell = _actors.Rows[nextActor].Cells[0];
        _actorStatus.Text = $"Observed since connection: {_observed.Count} actors · {_observed.Count(actor => actor.State == "alive")} last observed alive · {_observed.Count(actor => actor.State == "dead")} confirmed dead · {_observed.Count(actor => actor.State is "unobserved" or "unknown")} unobserved / unknown. {(fresh && snapshot.Ready ? "" : "Current actor state unavailable; last observed values.")} {(_history.Limited ? "History limit reached; older observations were discarded." : "")}";
        for (int i = 0; i < _runtime.Count; i++) _commands.Rows[i].Tone = IsWait(_runtime[i])
            ? UiTableRowTone.Accent : UiTableRowTone.Neutral;
        _waitStatus.Text = "Why waiting — observed wait commands: " + string.Join(" · ", _runtime
            .Where(IsWait).Select(command =>
                $"{command.TypeName}: {command.Threshold} (waiting {Flag(command.Waiting)})"));
        if (!_runtime.Any(IsWait))
            _waitStatus.Text = "Why waiting — no blocking wait command was observed. This does not prove encounter completion.";
        if (!fresh || !snapshot.Ready) _waitStatus.Text = "Current commands unavailable — last observed values. " + _waitStatus.Text;
        for (int i = 0; i < _observed.Count; i++)
        {
            _actors.Rows[i].Unavailable = _observed[i].State is "unobserved" or "unknown";
            _actors.Rows[i].Tone = _observed[i].State switch
            {
                "alive" => UiTableRowTone.Positive, "dead" => UiTableRowTone.Negative, _ => UiTableRowTone.Muted
            };
        }
        ShowRuntimeDetail();
        ShowActorDetail();
        _commands.Invalidate();
        _actors.Invalidate();
    }

    private static string Number(int? value) => value?.ToString(CultureInfo.InvariantCulture) ?? "—";
    private static string Number(double? value) => value?.ToString("0.##", CultureInfo.InvariantCulture) ?? "—";
    private static bool IsWait(EncounterRuntimeCommand command) => command.Kind.StartsWith("wait_", StringComparison.Ordinal) || command.Kind == "unknown_wait";
    private object RuntimeCell(EncounterRuntimeCommand command, int column) => column switch
    {
        0 => CommandTitle(command), 1 => command.Kind, 2 => Number(command.Target), 3 => Number(command.Progress),
        4 => command.Budget == -1 ? "Unlimited" : Number(command.Budget), 5 => Number(command.Tracked),
        6 => ObservedAlive(command), 7 => command.RuntimeLabel,
        8 => $"waiting {Flag(command.Waiting)} · initialized {Flag(command.Initialized)} · disabled {Flag(command.Disabled)} · {command.Threshold}", _ => ""
    };
    private string CommandTitle(EncounterRuntimeCommand command)
    {
        int depth = 0;
        var current = command;
        while (current.ParentKey.Length > 0 && depth < EncounterInspectorSnapshot.MaximumCommands)
        {
            var parent = _runtime.FirstOrDefault(item => item.Key == current.ParentKey);
            if (parent is null) break;
            depth++;
            current = parent;
        }
        return new string(' ', Math.Min(depth, 8) * 2) + (depth > 0 ? "↳ " : "") + command.TypeName;
    }
    private string ObservedAlive(EncounterRuntimeCommand command)
    {
        if (command.Kind != "maintain" || _snapshot is null) return "—";
        if (!_runtimeAvailable || !_snapshot.Ready || !_snapshot.IsFresh(DateTimeOffset.UtcNow)) return "Unavailable — last observation";
        var members = _snapshot.Actors.Where(actor => actor.CommandKey == command.Key)
            .GroupBy(actor => (actor.Id, actor.Generation)).Select(group => group.First()).ToArray();
        int alive = members.Count(actor => actor.State == "alive"), unknown = members.Count(actor => actor.State == "unknown");
        bool partial = _snapshot.Unavailable > 0 || unknown > 0 || command.Tracked is { } tracked && tracked > members.Length;
        return $"{(partial ? "≥ " : "")}{alive} observed" + (unknown > 0 ? $" · {unknown} unknown" : "");
    }
    private static string Flag(int value) => value < 0 ? "—" : value == 0 ? "no" : "yes";
    private static object ActorCell(EncounterObservedActor actor, int column) => column switch
    {
        0 => $"{actor.Id} / {actor.Generation}", 1 => actor.ClassName, 2 => actor.Name, 3 => actor.State,
        4 => $"{Number(actor.Health)} / {Number(actor.MaximumHealth)}", 5 => actor.Membership,
        6 => $"{actor.FirstSeen:HH:mm:ss} / {actor.LastSeen:HH:mm:ss}", _ => ""
    };

    private void ShowRuntimeDetail()
    {
        int row = _commands.CurrentCell?.RowIndex ?? -1;
        _runtimeDetail.Text = row >= 0 && row < _runtime.Count
            ? $"{_runtime[row].Key} · parent {_runtime[row].ParentKey}\n{_runtime[row].Detail}"
            : "Select a current command for its evidence. Runtime commands are not mapped to source event indices without proof.";
    }

    private void ShowActorDetail()
    {
        int row = _actors.CurrentCell?.RowIndex ?? -1;
        _actorDetail.Text = row >= 0 && row < _observed.Count ? _observed[row].Detail : "Select an observed actor for its evidence.";
    }

    private void ClearObservations()
    {
        _snapshot = null;
        _runtimeAvailable = false;
        _lastReady = null;
        _runtimeKey = "";
        _history.Reset();
        _runtime = [];
        _observed = [];
        _commands.RowCount = _actors.RowCount = 0;
        _actorStatus.Text = "No observations in this context.";
        _actorDetail.Text = "";
        _runtimeDetail.Text = "";
        _waitStatus.Text = "";
        ClearSource();
    }

    private void ClearSource()
    {
        _sourceCancellation?.Cancel();
        _sourceCancellation = null;
        _sourceKey = "";
        _sourceResult = null;
        _script = null;
        _events = [];
        _plan.RowCount = 0;
        _sourceStatus.Text = "Current-level script source unavailable in this context.";
        _sourceStatusBase = _sourceStatus.Text;
        _sourceAuthoredOnly = false;
        SetRaw("");
    }

    private void RefreshSource(bool force = false)
    {
        if (_snapshot is not { } snapshot || _requiresSelection) return;
        bool authoredOnly = _lastReady is null && !snapshot.Ready;
        if (authoredOnly && (snapshot.Phase is not ("unsupported_profile" or "metadata_unavailable")
            || _expectedMap.Length == 0)) return;
        var known = _lastReady ?? snapshot;
        if (!authoredOnly && _lastReady is null && (!snapshot.Ready || !snapshot.IsFresh(DateTimeOffset.UtcNow))) return;
        string map = authoredOnly ? _expectedMap : known.Map;
        string manager = authoredOnly ? _manager.Manager : known.ManagerName;
        string key = _executable + "\n" + (authoredOnly ? $"{_process}\n{_token}\n{map}\n{manager}\nauthored" : known.ContextKey);
        long now = Environment.TickCount64;
        if (!force && key == _sourceKey)
        {
            if (now - _sourceMetadataChecked < 1000) { UpdateSourceStatus(); return; }
            _sourceMetadataChecked = now;
            if (_sourceResult?.FilesChanged() != true) { UpdateSourceStatus(); return; }
        }
        ClearSource();
        _sourceMetadataChecked = now;
        _sourceKey = key;
        _sourceAuthoredOnly = authoredOnly;
        _sourceStatusBase = authoredOnly ? "Reading authored source for the selected manager; runtime inspection is unavailable…"
            : "Reading exact encounter manager from the current-level source…";
        UpdateSourceStatus();
        string executable = _executable;
        var cancellation = new CancellationTokenSource();
        _sourceCancellation = cancellation;
        _ = LoadSource(map, manager, executable, _process, key, cancellation);
    }

    private void UpdateSourceStatus()
    {
        _sourceStatus.Text = (_sourceAuthoredOnly ? $"Authored source for selected manager on {_expectedMap}; runtime state is unavailable.\n"
            : _runtimeAvailable && _snapshot is { Ready: true } current && current.IsFresh(DateTimeOffset.UtcNow) ? ""
            : "Last known authored source; current context is unavailable.\n") + _sourceStatusBase;
    }

    private void MarkUnavailable(string message)
    {
        _runtimeAvailable = false;
        _status.Text = message;
        if (!_waitStatus.Text.StartsWith("Current commands unavailable", StringComparison.Ordinal))
            _waitStatus.Text = "Current commands unavailable — last observed values. " + _waitStatus.Text;
        if (!_actorStatus.Text.Contains("Current actor state unavailable", StringComparison.Ordinal))
            _actorStatus.Text += " Current actor state unavailable; last observed values.";
        UpdateSourceStatus();
        _commands.Invalidate();
    }

    private void RequireSelection(string message)
    {
        ReleaseRequest();
        _requiresSelection = true;
        ClearObservations();
        _selectionReason = message;
        _status.Text = message;
    }

    private async Task LoadSource(string map, string manager, string executable, int process, string key, CancellationTokenSource cancellation)
    {
        var token = cancellation.Token;
        try
        {
            var loaded = await Task.Run(() =>
            {
                var source = _readSource(executable, map, token);
                var parsed = source.Document is null ? null : EncounterScriptDocument.Parse(source.Document, manager, token);
                return (source, parsed);
            }, token);
            if (IsDisposed || cancellation.IsCancellationRequested || key != _sourceKey
                || _gameProcess() != process || _gameExecutable() != executable) return;
            _sourceResult = loaded.source;
            _script = loaded.parsed?.Document;
            _sourceStatusBase = loaded.source.Status + "\n" + (loaded.parsed?.Message ?? "No readable source; live observations remain available.");
            if (_script?.Diagnostics.Count > 0) _sourceStatusBase += "\n" + string.Join(" · ", _script.Diagnostics.Take(12));
            UpdateSourceStatus();
            _events = _script?.Scripts.SelectMany(script => script.Events.Select(item => (script.Index, item))).ToList() ?? [];
            _plan.RowCount = _events.Count;
            if (_events.Count > 0) _plan.CurrentCell = _plan.Rows[0].Cells[0];
            ShowEventSource();
            Workspace?.Publish(true);
        }
        catch (OperationCanceledException) when (cancellation.IsCancellationRequested) { }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException or InvalidDataException)
        {
            if (!IsDisposed && key == _sourceKey && _gameProcess() == process && _gameExecutable() == executable)
            {
                _sourceStatusBase = "Script source could not be read: " + error.Message;
                UpdateSourceStatus();
            }
        }
        finally
        {
            if (ReferenceEquals(_sourceCancellation, cancellation)) _sourceCancellation = null;
            cancellation.Dispose();
        }
    }

    private static string Arguments(EncounterScriptEvent item) => string.Join(" · ", item.Arguments.Select(argument => $"[{argument.Index}] {argument.Type}: {argument.Value}"));
    private void ShowEventSource()
    {
        int row = _plan.CurrentCell?.RowIndex ?? -1;
        SetRaw(_script is not null && row >= 0 && row < _events.Count ? _script.Raw(_events[row].Event.Span) : "");
    }
    private void SetRaw(string text)
    {
        _rawDocument = text.Length == 0 ? null : EntityTextDocument.PlainText(text);
        _raw.DocumentId = Guid.NewGuid().ToString("N");
        _raw.TotalLines = _rawDocument?.LineCount ?? 0;
        _raw.ScrollLine = 0;
        _raw.ScrollColumn = 0;
        _raw.HighlightFirst = _raw.HighlightLast = -1;
        _raw.ScrollRevision++;
        _rawSearch.SetDocument(_rawDocument);
        ShowRawWindow(0);
    }
    private void ShowRawWindow(int first)
    {
        _raw.FirstLine = first;
        _raw.Lines = _rawDocument?.Window(first, _raw.WindowLines) ?? [];
        _rawSearch.RefreshHighlights();
    }

    private void ReleaseRequest()
    {
        int process = _process;
        string token = _token;
        var pending = _requestWork;
        if (process <= 0) return;
        _ = Task.Run(async () =>
        {
            // A close must not delete first and then let an already queued read
            // publish a request. The bounded file operation completes before
            // token-checked cleanup; newer manager requests remain untouched.
            try
            {
                if (pending is not null) await pending;
            }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
            try { EncounterInspectorSnapshot.ClearRequest(_directory, process, token); }
            catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
        });
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            _timer.Dispose();
            _rawSearch.Dispose();
            ReleaseRequest();
            _sourceCancellation?.Cancel();
            _sourceCancellation = null;
            foreach (var page in _tabs.TabPages) page.Dispose();
        }
        base.Dispose(disposing);
    }
}
