using LabPlus.Game;

namespace LabPlus;

internal sealed partial class EncounterInspectorForm
{
    private readonly UiEncounterTriggers _triggerView = new() { Presentation = "encounter-triggers" };
    private EncounterTriggerHighlightSession? _highlightSession;
    private EncounterHighlightContext? _highlightContext;
    private EncounterTriggerHighlightSnapshot? _highlightSnapshot;
    private EncounterHighlightTarget? _highlightTarget;
    private int _highlightBusy;
    private long _highlightIntent;

    private void InitializeTriggers(UiTab tab)
    {
        _highlightSession = new(_directory);
        tab.Controls.Add(_triggerView);
        _triggerView.Requested += (operation, key) =>
        {
            if (operation == "select") { Workspace?.Publish(); return; }
            if (operation == "source")
            {
                if (_triggerView.SelectedRow is { } row && _script?.Source.Select(row.Name, row.ClassName).Span is { } span)
                {
                    _flow.PauseFollowing();
                    _tabs.SelectedIndex = 0;
                    _sourceSelection.Text = $"Trigger declaration: {row.Name} · lines {span.FirstLine + 1}–{span.LastLine + 1}";
                    ShowSourceRange(_script.Source, span.FirstLine, span.LastLine);
                }
                Workspace?.Publish();
                return;
            }
            _ = ChangeHighlight(operation, key);
        };
    }

    private EncounterHighlightContext? CurrentHighlightContext => !IsDisposed && !_requiresSelection
        && _lastReady is { HasLevelIdentity: true } known && _gameProcess() == known.Process && _gameExecutable() == _executable
            ? new(known.Process, known.Map, known.WorldIdentity, known.ManagerId, known.ManagerGeneration) : null;

    private async Task RefreshTriggers()
    {
        if (_highlightBusy > 0 || IsDisposed || _highlightSession is null) return;
        var context = CurrentHighlightContext;
        if (context is null) { if (_highlightContext is not null) ClearTriggers(); return; }
        bool inspect = context != _highlightContext;
        if (inspect)
        {
            _highlightContext = context;
            _highlightSnapshot = null;
            _highlightTarget = null;
            _triggerView.Reset();
        }
        string viewContext = _triggerView.Context;
        long intent = _highlightIntent;
        _highlightBusy++;
        try
        {
            var snapshot = inspect ? await _highlightSession.InspectAsync(context) : await _highlightSession.RefreshAsync();
            if (IsDisposed || context != CurrentHighlightContext || viewContext != _triggerView.Context || intent != _highlightIntent) return;
            if (snapshot is not null && _highlightSession.IsCurrent(snapshot))
            {
                _highlightSnapshot = snapshot;
                if (snapshot.Status == "owner_lost") _highlightTarget = null;
            }
            UpdateTriggerView();
            Workspace?.Publish();
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            if (!IsDisposed && viewContext == _triggerView.Context)
            {
                _triggerView.Status = "Trigger observation unavailable: " + error.Message;
                _triggerView.SetRows(_triggerView.Rows.Select(row => row with { CanShow = false }).ToArray());
            }
        }
        finally { _highlightBusy--; }
    }

    private async Task ChangeHighlight(string operation, string key)
    {
        if (IsDisposed || _highlightSession is null) return;
        var context = CurrentHighlightContext;
        if (context is null || context != _highlightContext) return;
        string viewContext = _triggerView.Context;
        long intent = ++_highlightIntent;
        _highlightBusy++;
        try
        {
            EncounterTriggerHighlightSnapshot? snapshot = null;
            if (operation == "show" && _triggerView.SelectedRow is { CanShow: true } row && row.Key == key
                && _highlightSnapshot is { } current && current.IsFresh(DateTimeOffset.UtcNow))
            {
                var match = current.Triggers.SingleOrDefault(item => TriggerKey(item) == key);
                if (match is null || !match.RelationVerified || match.Status != "available" || match.Geometry == "none") return;
                _highlightTarget = new(match.Id, match.Generation, match.ClassName);
                _triggerView.WorldStatus = $"Requested visual highlight: {match.Name}. Waiting for native geometry acknowledgement…";
                snapshot = await _highlightSession.SelectAsync(context, _highlightTarget);
            }
            else if (operation == "clear")
            {
                _highlightTarget = null;
                await _highlightSession.ClearAsync();
                if (IsDisposed || viewContext != _triggerView.Context || context != CurrentHighlightContext || intent != _highlightIntent) return;
                _highlightSnapshot = null;
                _triggerView.WorldStatus = "No world highlight selected.";
                snapshot = await _highlightSession.InspectAsync(context);
            }
            else if (operation == "inspect")
            {
                _highlightTarget = null;
                _highlightSnapshot = null;
                _triggerView.WorldStatus = "No world highlight selected.";
                snapshot = await _highlightSession.InspectAsync(context);
            }
            else return;
            if (IsDisposed || context != CurrentHighlightContext || viewContext != _triggerView.Context || intent != _highlightIntent) return;
            if (snapshot is not null && _highlightSession.IsCurrent(snapshot)) _highlightSnapshot = snapshot;
            UpdateTriggerView();
            Workspace?.Publish();
        }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException)
        {
            if (!IsDisposed && viewContext == _triggerView.Context) _triggerView.WorldStatus = "Highlight unavailable: " + error.Message;
        }
        finally { _highlightBusy--; }
    }

    private static string TriggerKey(EncounterTriggerObservation row) => $"{row.Id}:{row.Generation}:"
        + Convert.ToHexStringLower(System.Security.Cryptography.SHA256.HashData(
            System.Text.Encoding.UTF8.GetBytes(row.ClassName + "\n" + row.ReferenceField)));

    private void UpdateTriggerView()
    {
        if (IsDisposed) return;
        var context = CurrentHighlightContext;
        _triggerView.CanInspect = context is not null;
        var snapshot = _highlightSnapshot;
        bool fresh = context is not null && snapshot?.Context == context && snapshot.IsFresh(DateTimeOffset.UtcNow)
            && _highlightSession?.IsCurrent(snapshot) == true;
        if (snapshot is null)
        {
            _triggerView.SetRows([]);
            _triggerView.Status = context is null ? "Trigger relationships unavailable without a validated current world and manager."
                : "Waiting for verified trigger relationships and current geometry.";
        }
        else
        {
            _triggerView.Status = (fresh ? snapshot.Status : "Stale trigger observations — Show in world is unavailable") + " · " + snapshot.Detail;
            _triggerView.SetRows(snapshot.Triggers.Select(row =>
            {
                var declaration = _script?.Source.Select(row.Name, row.ClassName);
                bool exactDeclaration = declaration?.Span is not null;
                string source = exactDeclaration ? "Exact declaration in displayed file" : declaration?.Status ?? "Source declaration unavailable";
                return new EncounterTriggerRow(TriggerKey(row), row.Role, row.Name, row.ClassName, $"{row.Id} / {row.Generation}",
                    row.ReferenceField, source, row.Geometry, row.Status,
                    fresh && row.RelationVerified && row.Status == "available" && row.Geometry is "bounds" or "exact", exactDeclaration, fresh);
            }).ToArray());
        }
        _triggerView.CanClear = _highlightTarget is not null;
        if (_highlightTarget is not null && fresh && snapshot?.HasFreshHighlight(DateTimeOffset.UtcNow) == true)
            _triggerView.WorldStatus = $"World outline ready · {_highlightTarget.Id} / {_highlightTarget.Generation} · Bounds only. Visibility depends on the game camera and render state.";
        else if (_highlightTarget is not null && (!fresh || snapshot?.Status == "ready"))
            _triggerView.WorldStatus = "Selected highlight unavailable — no fresh native acknowledgement. Last observed bounds do not confirm a current overlay.";
        else if (snapshot?.Status == "owner_lost")
            _triggerView.WorldStatus = "Another inspector owns this highlight channel. Clear or close its selection, then refresh this trigger list.";
        else if (_highlightTarget is not null && snapshot is not null && fresh && snapshot.Status is not "ready")
            _triggerView.WorldStatus = "Selected highlight unavailable: " + snapshot.Detail;
        else if (_highlightTarget is null) _triggerView.WorldStatus = "No world highlight selected.";
    }

    private void ClearTriggers()
    {
        _highlightContext = null;
        _highlightIntent++;
        _highlightSnapshot = null;
        _highlightTarget = null;
        _triggerView.Reset();
        if (_highlightSession is not null) _ = ReleaseHighlight();
    }

    private async Task ReleaseHighlight()
    {
        try { if (_highlightSession is not null) await _highlightSession.ClearAsync(); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { }
    }
}
