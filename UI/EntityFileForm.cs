using LabPlus.Game;

namespace LabPlus;

// A value snapshot from Entity Links. This window owns its document, controls,
// search and asynchronous reads; it never borrows the graph's control tree.
internal sealed record EntityFileContext(string Executable, int Process, string Map, string MapIdentity,
    EntityGraphNode? Selected, bool RetainedObservation, bool ContextUnavailable)
{
    internal string Key => $"{Executable}\n{Process}\n{MapIdentity}\n{Map}";
}

internal sealed class EntityFileForm : LabPlusForm
{
    private const string EntityWikiUrl = "https://wiki.eternalmods.com/";
    private readonly Action<string> _openLink;
    internal override WorkspaceScreenDescription WorkspaceDescription =>
        new("ENTITY FILE", "Read the current level's entity source and selected declaration.");

    private readonly UiSourceText _source = new() { Dock = DockStyle.Fill, FillAvailableHeight = true };
    private readonly UiText _contextStatus = new() { Presentation = "entity-source-status" };
    private readonly UiText _sourceStatus = new() { Text = "Waiting for a fresh current-level snapshot.", Presentation = "entity-source-status" };
    private readonly UiText _sourceSelection = new() { Text = "Select an entity in Entity Links to locate its exact declaration.", Presentation = "entity-source-status" };
    private readonly EntitySourceSearch _sourceSearch;
    private EntityFileContext? _context;
    private EntityTextDocument? _sourceDocument;
    private LevelEntitySource? _sourceResult;
    private string _sourceContext = "", _sourceSelectionKey = "", _manualSourcePath = "";
    private CancellationTokenSource? _sourceCancellation;

    internal EntityFileForm() : this(url => System.Diagnostics.Process.Start(
        new System.Diagnostics.ProcessStartInfo(url) { UseShellExecute = true })) { }

    internal EntityFileForm(Action<string> openLink)
    {
        _openLink = openLink;
        Text = "LAB Plus — Entity file";
        ClientSize = new Size(1080, 780);
        MinimumSize = new Size(760, 540);
        StartPosition = FormStartPosition.CenterParent;
        BackColor = Color.FromArgb(35, 35, 35);
        ForeColor = Color.Gainsboro;
        Font = LabPlusTheme.Ui(10f);
        AutoScaleMode = AutoScaleMode.Font;
        _sourceSearch = new EntitySourceSearch(_source, ShowSourceWindow, () => Workspace?.Publish(true));
        var layout = new UiStack { Dock = DockStyle.Fill, Padding = new Padding(12), Presentation = "entity-file-layout" };
        var toolbar = new UiToolbar { WrapContents = true };
        var reload = new UiAction { Text = "Reload source", AutoSize = true };
        reload.Click += (_, _) => RefreshSource(force: true);
        var openSource = new UiAction { Text = "Open extracted .entities…", AutoSize = true };
        openSource.Click += async (_, _) => await OpenSource();
        var selectedSource = new UiAction { Text = "Go to selected entity", AutoSize = true };
        selectedSource.Click += (_, _) => SyncSourceSelection(forceScroll: true);
        var installationSource = new UiAction { Text = "Use installation source", AutoSize = true };
        installationSource.Click += (_, _) => { _manualSourcePath = ""; RefreshSource(force: true); };
        toolbar.Controls.AddRange([reload, openSource, selectedSource, installationSource]);
        var help = new UiToolbar { WrapContents = true, Presentation = "entity-file-help" };
        var wiki = new UiAction { Text = "DOOM Eternal Modding Wiki", Presentation = "entity-file-wiki-link", ToolTipText = EntityWikiUrl };
        wiki.Click += (_, _) => OpenEntityWiki();
        help.Controls.AddRange([
            new UiText { Text = "To learn more about entity parameters, visit the " },
            wiki,
            new UiText { Text = " and search for the entity’s class name." }
        ]);
        layout.Controls.AddRange([toolbar, help, _contextStatus, _sourceStatus, _sourceSelection, _source]);
        Controls.Add(layout);
        _source.ViewportChanged += ShowSourceWindow;
    }

    private void OpenEntityWiki()
    {
        try
        {
            _openLink(EntityWikiUrl);
        }
        catch (Exception error) when (error is InvalidOperationException or System.ComponentModel.Win32Exception)
        {
            WorkspaceDialog.Show(this, error.Message, "Unable to open link", MessageBoxButtons.OK, MessageBoxIcon.Error);
        }
    }

    internal void Bind(EntityFileContext? context)
    {
        if (IsDisposed) return;
        bool changed = _context != context;
        _context = context;
        _contextStatus.Text = context is null ? "Waiting for a current-level context from Entity Links."
            : (context.ContextUnavailable ? "Current context unavailable — showing the last known entity source."
                : context.RetainedObservation ? "Last observed volume — retained declaration selection."
                : "Following the selected entity in Entity Links.") + $"\n{context.Map} · process {context.Process}";
        RefreshSource();
        SyncSourceSelection();
        if (changed) Workspace?.Publish(true);
    }

    private string SourceContext => _context?.Key ?? "";

    private void ClearSource(string context)
    {
        if (context != _sourceContext) _manualSourcePath = "";
        _sourceCancellation?.Cancel();
        _sourceCancellation?.Dispose();
        _sourceCancellation = null;
        _sourceContext = context;
        _sourceDocument = null;
        _sourceSearch.SetDocument(null);
        _sourceResult = null;
        _sourceSelectionKey = "";
        _source.DocumentId = Guid.NewGuid().ToString("N");
        _source.TotalLines = 0;
        _source.FirstLine = 0;
        _source.Lines = [];
        _source.HighlightFirst = _source.HighlightLast = -1;
        _source.ScrollLine = 0;
        _source.ScrollColumn = 0;
        _source.ScrollRevision++;
        _sourceSelection.Text = "Select an entity to locate its exact declaration.";
    }

    private void RefreshSource(bool force = false)
    {
        string context = SourceContext;
        if (!force && context == _sourceContext && _sourceResult?.FilesChanged() != true) return;
        ClearSource(context);
        if (context.Length == 0)
        {
            _sourceStatus.Text = "Waiting for a fresh current-level snapshot. Previous source was cleared.";
            return;
        }
        string executable = (_context?.Executable ?? ""), map = _context!.Map;
        string manual = _manualSourcePath;
        _sourceStatus.Text = "Reading current-level entity source…";
        _ = LoadSource(context, token => manual.Length > 0 ? LevelEntitySourceReader.ReadExtracted(manual, executable, token)
            : LevelEntitySourceReader.Read(executable, map, token));
    }

    private async Task LoadSource(string context, Func<CancellationToken, LevelEntitySource> read)
    {
        var cancellation = new CancellationTokenSource();
        _sourceCancellation = cancellation;
        var token = cancellation.Token;
        try
        {
            var result = await Task.Run(() => read(token), token);
            if (IsDisposed || cancellation.IsCancellationRequested || context != _sourceContext || context != SourceContext) return;
            _sourceDocument = result.Document;
            _sourceResult = result;
            _source.TotalLines = result.Document?.LineCount ?? 0;
            _sourceSearch.SetDocument(result.Document);
            _sourceStatus.Text = result.Status + (result.Location.Length > 0 ? "\n" + result.Location : "");
            ShowSourceWindow(0);
            SyncSourceSelection();
            Workspace?.Publish(true);
        }
        catch (OperationCanceledException) when (cancellation.IsCancellationRequested) { }
        finally
        {
            if (ReferenceEquals(_sourceCancellation, cancellation)) _sourceCancellation = null;
            cancellation.Dispose();
        }
    }

    private async Task OpenSource()
    {
        string context = SourceContext;
        if (context.Length == 0) return;
        using var dialog = new OpenFileDialog { Filter = "Extracted level entities (*.entities)|*.entities", Title = "Open the current level's extracted entity source" };
        if (dialog.ShowDialog(this) != DialogResult.OK) return;
        if (IsDisposed || context != SourceContext || _context is null) return;
        string expected = Path.GetFileName(_context!.Map) + ".entities";
        if (!string.Equals(Path.GetFileName(dialog.FileName), expected, StringComparison.OrdinalIgnoreCase))
        {
            _sourceStatus.Text = "The file name must match the current map: " + expected;
            return;
        }
        string executable = (_context?.Executable ?? ""), path = dialog.FileName;
        ClearSource(context);
        _manualSourcePath = path;
        _sourceStatus.Text = "Reading extracted current-level entity source…";
        await LoadSource(context, token => LevelEntitySourceReader.ReadExtracted(path, executable, token));
    }

    private void ShowSourceWindow(int line)
    {
        if (_sourceDocument is null) return;
        _source.FirstLine = Math.Clamp(line, 0, Math.Max(0, _sourceDocument.LineCount - 1));
        _source.Lines = _sourceDocument.Window(_source.FirstLine, _source.WindowLines);
        _sourceSearch.RefreshHighlights();
    }

    private void SyncSourceSelection(bool forceScroll = false)
    {
        var node = _context?.Selected;
        string key = _sourceDocument is not null && SourceContext == _sourceContext && node is not null ? $"{node.Key}\n{node.Name}\n{node.Class}" : "";
        if (!forceScroll && _sourceSelectionKey == key) return;
        _sourceSelectionKey = key;
        _source.HighlightFirst = _source.HighlightLast = -1;
        if (key.Length == 0 || node is null || _sourceDocument is null)
        {
            _sourceSelection.Text = "Select an entity to locate its exact declaration.";
            return;
        }
        var match = _sourceDocument.Select(node.Name, node.Class);
        _sourceSelection.Text = match.Status;
        if (match.Span is not { } span) return;
        _source.HighlightFirst = span.FirstLine;
        _source.HighlightLast = span.LastLine;
        _source.ScrollLine = span.FirstLine;
        _source.ScrollColumn = 0;
        _source.ScrollRevision++;
        ShowSourceWindow(Math.Max(0, span.FirstLine - 30));
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            _context = null;
            ClearSource("");
            _sourceSearch.Dispose();
        }
        base.Dispose(disposing);
    }
}
