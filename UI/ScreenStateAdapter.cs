using System.Drawing.Imaging;
using System.Reflection;
using System.Text.Json;

namespace LabPlus;

// Serialize headless screen state and dispatch actions. These nodes are plain
// data, with no native controls, handles, layout engine or second UI surface.
internal sealed class ScreenStateAdapter : IDisposable
{
    private readonly LabPlusForm _form;
    internal IEnumerable<UiNode> Roots => _form.Controls;
    private readonly Dictionary<string, UiNode> _controls = [];
    private readonly Dictionary<UiNode, string> _ids = [];
    private readonly Dictionary<string, UiTreeNode> _nodes = [];
    private readonly Dictionary<UiTreeNode, string> _nodeIds = [];
    private readonly Dictionary<UiNode, int> _limits = [];
    private readonly Dictionary<UiNode, (bool Dirty, string Image)> _pictures = [];
    private int _sequence;
    private bool _disposed;
    internal ScreenStateAdapter(LabPlusForm form) { _form = form; }
    private string Id(UiNode control)
    { if (_ids.TryGetValue(control, out string? id)) return id; id = "c" + ++_sequence; _ids.Add(control, id); _controls.Add(id, control); return id; }
    private string Id(UiTreeNode node)
    { if (_nodeIds.TryGetValue(node, out string? id)) return id; id = "n" + ++_sequence; _nodeIds.Add(node, id); _nodes.Add(id, node); return id; }
    internal object[] Snapshot(IEnumerable<UiNode> roots)
    {
        if (_disposed) return [];
        var attached = PruneDetachedState();
        return CaptureVisible(roots.Where(attached.Contains));
    }

    internal string[] RetainedIds()
    {
        if (_disposed) return [];
        // A custom screen may publish without projecting any controls. Ownership
        // must still follow its complete model, including hidden and inactive nodes.
        PruneDetachedState();
        var ids = new string[_controls.Count + _nodes.Count];
        _controls.Keys.CopyTo(ids, 0);
        _nodes.Keys.CopyTo(ids, _controls.Count);
        return ids;
    }

    private object[] CaptureVisible(IEnumerable<UiNode> roots) => roots
        .Where(c => !c.IsDisposed && c.Visible && (c is not UiText || !string.IsNullOrWhiteSpace(c.Text)))
        .Select(Capture).ToArray();

    private HashSet<UiNode> PruneDetachedState()
    {
        // The full screen owns lifetime. A partial snapshot, hidden panel,
        // inactive tab or collapsed tree branch must retain its existing state.
        var controls = new HashSet<UiNode>();
        var nodes = new HashSet<UiTreeNode>();
        CollectAttachedState(_form, controls, nodes);

        foreach (var control in _ids.Keys.Where(control => !controls.Contains(control)).ToArray())
        {
            _controls.Remove(_ids[control]);
            _ids.Remove(control);
            _limits.Remove(control);
            if (_pictures.Remove(control)) control.Invalidated -= InvalidatePicture;
        }
        foreach (var node in _nodeIds.Keys.Where(node => !nodes.Contains(node)).ToArray())
        {
            _nodes.Remove(_nodeIds[node]);
            _nodeIds.Remove(node);
        }
        return controls;
    }

    private static void CollectAttachedState(UiNode control, HashSet<UiNode> controls, HashSet<UiTreeNode> nodes)
    {
        if (control.IsDisposed || !controls.Add(control)) return;
        foreach (var child in control.Controls) CollectAttachedState(child, controls, nodes);
        if (control is UiTabs tabs)
            foreach (var page in tabs.TabPages) CollectAttachedState(page, controls, nodes);
        if (control is UiTree tree) CollectTreeNodes(tree.Nodes, nodes);
    }

    private static void CollectTreeNodes(UiTreeNodes children, HashSet<UiTreeNode> nodes)
    {
        foreach (var node in children)
            if (nodes.Add(node)) CollectTreeNodes(node.Nodes, nodes);
    }

    private Dictionary<string, object?> Capture(UiNode control)
    {
        control.TabStop = false;
        string id = Id(control); float scale = control.DeviceDpi / 96f;
        var node = new Dictionary<string, object?> { ["id"] = id, ["kind"] = "column", ["text"] = control.Text, ["enabled"] = control.Enabled, ["width"] = Math.Round(control.Width / scale), ["height"] = Math.Round(control.Height / scale), ["small"] = control.Font.SizeInPoints <= 9.5f, ["fill"]=control.Dock==DockStyle.Fill, ["presentation"]=control.Presentation };
        if (!string.IsNullOrWhiteSpace(control.ToolTipText)) node["tip"] = control.ToolTipText;
        switch (control)
        {
            case UiChoice radio:
                node["kind"] = "radio"; node["checked"] = radio.Checked; break;
            case UiToggle check:
                node["kind"] = "check"; node["checked"] = check.Checked; break;
            case UiAction button:
                node["kind"] = "button"; node["primary"] = button is WorkspaceButton { Primary: true }; node["icon"] = button.Icon; break;
            case UiText label:
                node["kind"] = "label"; node["heading"] = label.Font.SizeInPoints >= 15;
                node["collapsible"] = label.FindForm()?.WorkspaceDescription.CollapseLongText != false
                    && label.Font.SizeInPoints <= 9.5f && label.Text.Length > 220;
                node["small"] = label.Font.SizeInPoints <= 9.5f || label.Text.Length > 160; break;
            case UiSourceText source:
                node["kind"] = "source";
                node["document"] = source.DocumentId;
                node["totalLines"] = source.TotalLines;
                node["firstLine"] = source.FirstLine;
                node["lines"] = source.Lines;
                node["highlightFirst"] = source.HighlightFirst;
                node["highlightLast"] = source.HighlightLast;
                node["scrollLine"] = source.ScrollLine;
                node["scrollRevision"] = source.ScrollRevision;
                node["scrollColumn"] = source.ScrollColumn;
                node["scrollContextLines"] = Math.Clamp(source.ScrollContextLines, 0, 30);
                node["revealScrollTarget"] = source.RevealScrollTarget;
                node["findQuery"] = source.FindQuery;
                node["findCaseSensitive"] = source.FindCaseSensitive;
                node["findStatus"] = source.FindStatus;
                node["findBusy"] = source.FindBusy;
                node["matches"] = source.Matches.Select(match => new { line = match.Line, start = match.Start, length = match.Length, current = match.Current }).ToArray();
                node["viewportHeight"] = source.ViewportHeight;
                node["fillAvailableHeight"] = source.FillAvailableHeight;
                node["maximumWindowLines"] = UiSourceText.MaximumWindowLines;
                node["minimumHeight"] = UiSourceText.MinimumHeight;
                node["maximumHeight"] = UiSourceText.MaximumHeight;
                break;
            case UiEncounterFlow flow:
                node["kind"] = "encounter-flow";
                node["context"] = flow.Context;
                node["scripts"] = flow.SourceRows.GroupBy(row => row.Script).Select(group => new { index = group.Key, count = group.Count() }).ToArray();
                node["rows"] = flow.VisibleRows;
                node["activities"] = flow.Activities;
                node["dispatches"] = flow.Dispatches;
                node["binding"] = flow.Binding;
                node["bindingDetail"] = flow.BindingDetail;
                node["live"] = flow.Live;
                node["follow"] = flow.Follow;
                node["canFollow"] = flow.CanFollow;
                node["selected"] = flow.Selected;
                node["script"] = flow.Script;
                node["pinned"] = flow.Pinned;
                node["scrollRevision"] = flow.ScrollRevision;
                node["first"] = flow.First;
                node["total"] = flow.ScriptRows.Count;
                node["windowSize"] = UiEncounterFlow.WindowSize;
                break;
            case UiEncounterTriggers triggers:
                node["kind"] = "encounter-triggers";
                node["context"] = triggers.Context;
                node["rows"] = triggers.Rows;
                node["selected"] = triggers.Selected;
                node["status"] = triggers.Status;
                node["worldStatus"] = triggers.WorldStatus;
                node["canClear"] = triggers.CanClear;
                node["canInspect"] = triggers.CanInspect;
                break;
            case UiInput text:
                node["kind"] = text.Multiline ? "textarea" : "text"; node["value"] = text.Text;
                node["readonly"] = text.ReadOnly; node["maxLength"] = text.MaxLength;
                node["wrap"] = text.WordWrap;
                node["placeholder"] = text.PlaceholderText;
                break;
            case UiNumber numeric:
                node["kind"] = "number"; node["value"] = numeric.Value; node["minimum"] = numeric.Minimum; node["maximum"] = numeric.Maximum; node["step"] = numeric.Increment; break;
            case UiSelect combo:
                node["kind"] = combo.DropDownStyle == ComboBoxStyle.DropDownList ? "select" : "combo";
                node["items"] = combo.Items.Cast<object>().Select(combo.GetItemText).ToArray(); node["selected"] = combo.SelectedIndex; node["value"] = combo.Text; break;
            case UiCheckList list:
                node["kind"] = "checked-list"; node["items"] = list.Items.Cast<object>().Select(list.GetItemText).ToArray();
                node["selected"] = list.SelectedIndex; node["checks"] = Enumerable.Range(0, list.Items.Count).Select(list.GetItemChecked).ToArray(); break;
            case UiList list:
                node["kind"] = "list"; node["items"] = list.Items.Cast<object>().Select(list.GetItemText).ToArray(); node["selected"] = list.SelectedIndex; break;
            case UiRange track:
                node["kind"] = "slider"; node["minimum"] = track.Minimum; node["maximum"] = track.Maximum; node["value"] = track.Value; node["step"] = track.SmallChange; break;
            case UiTable grid:
                CaptureGrid(grid, node); break;
            case UiTree tree:
                node["kind"] = "tree"; node["checks"] = tree.CheckBoxes; node["nodes"] = CaptureTree(tree.Nodes); break;
            case UiTabs tabs:
                node["kind"] = "tabs"; node["items"] = tabs.TabPages.Cast<UiTab>().Select(p => p.Text).ToArray(); node["selected"] = tabs.SelectedIndex;
                node["children"] = tabs.SelectedTab is null ? [] : CaptureVisible(tabs.SelectedTab.Controls.Cast<UiNode>()); break;
            case UiSplit split:
                node["kind"] = "split"; node["vertical"] = split.Orientation == Orientation.Vertical;
                node["ratio"] = Math.Clamp(split.SplitterDistance / (double)Math.Max(1, split.Orientation == Orientation.Vertical ? split.Width : split.Height), .18, .82);
                node["splitResize"] = split.BrowserResizableSplitter && split.Orientation == Orientation.Vertical
                    ? new { distance = split.SplitterDistance, minimum = split.BrowserFirstMinimum,
                        secondMinimum = split.BrowserSecondMinimum, grip = UiSplit.BrowserSplitterWidth } : null;
                node["children"] = new[] { Capture(split.Panel1), Capture(split.Panel2) }; break;
            case UiToolbar flow:
                node["kind"] = flow.FlowDirection is FlowDirection.TopDown or FlowDirection.BottomUp ? "column" : "toolbar";
                node["children"] = CaptureVisible(flow.Controls.Cast<UiNode>()); break;
            case UiGrid table:
                node["kind"] = table.ColumnCount <= 1 ? "column" : "grid";
                var widths = new List<string>();
                for (int i = 0; i < table.ColumnCount; i++)
                {
                    var style = i < table.ColumnStyles.Count ? table.ColumnStyles[i] : null;
                    widths.Add(style?.SizeType == SizeType.Absolute ? "minmax(0," + Math.Max(100, Math.Round(style.Width / scale)).ToString(System.Globalization.CultureInfo.InvariantCulture) + "px)" : "minmax(0," + (style?.SizeType == SizeType.Percent ? Math.Max(1, style.Width) : 1).ToString(System.Globalization.CultureInfo.InvariantCulture) + "fr)");
                }
                node["columns"] = widths;
                node["children"] = table.Controls.Cast<UiNode>().Where(c => c.Visible && !c.IsDisposed).OrderBy(c => table.GetRow(c)).ThenBy(c => table.GetColumn(c)).Select(c =>
                { var child = Capture(c); child["row"] = table.GetRow(c) + 1; child["column"] = table.GetColumn(c) + 1; child["span"] = table.GetColumnSpan(c); return child; }).ToArray();
                break;
            case UiGroup group:
                node["kind"] = "group"; node["children"] = CaptureVisible(group.Controls.Cast<UiNode>()); break;
            case UiPlot plot:
                // Preserve the common snapshot dimensions captured before these limits.
                var layout = plot.BrowserLayout;
                if (layout.FixedWidth > 0) plot.Width = layout.FixedWidth;
                int cap = (int)(layout.MaximumHeight * scale);
                plot.MaximumSize = new Size(0, cap);
                if (plot.Height > cap) plot.Height = cap;
                node["kind"] = "canvas";
                node["image"] = Picture(plot);
                node["viewport"] = plot.BrowserViewport is { } viewport
                    ? new { width = plot.Width, height = plot.Height, minimum = viewport.MinimumHeight, maximum = viewport.MaximumHeight } : null;
                node["actions"] = CaptureVisible(plot.Controls);
                break;
            case UiStack panel:
                node["kind"] = "column"; node["children"] = CaptureVisible(panel.Controls.Cast<UiNode>()); break;
            default:
                node["children"] = CaptureVisible(control.Controls.Cast<UiNode>()); break;
        }
        return node;
    }

    private void CaptureGrid(UiTable grid, Dictionary<string, object?> node)
    {
        node["kind"] = "table";
        var columns = grid.Columns.Cast<UiTableColumn>().Where(c => c.Visible).OrderBy(c => c.DisplayIndex).ToArray();
        node["columns"] = columns.Select(c => new
        {
            index = c.Index, text = c.HeaderText, width = c.UserWidth,
            minimum = Math.Clamp(c.MinimumWidth, 64, 2000), sortable = c.SortMode == DataGridViewColumnSortMode.Programmatic,
            sort = c.Index == grid.SortColumn ? grid.SortDirection.ToString().ToLowerInvariant() : "none"
        }).ToArray();
        node["resize"] = grid.ResizableHeight
            ? new { height = grid.ResizeHeight, minimum = UiTable.MinResizeHeight, maximum = UiTable.MaxResizeHeight } : null;
        int limit = _limits.GetValueOrDefault(grid, 200);
        var rows = new List<object>();
        for (int row = 0; row < Math.Min(limit, grid.RowCount); row++)
        {
            if (grid.Rows[row].IsNewRow) continue;
            var values = columns.Select(c => Convert.ToString(grid.Rows[row].Cells[c.Index].FormattedValue, System.Globalization.CultureInfo.CurrentCulture) ?? "").ToArray();
            rows.Add(new { index = row, values, titles=columns.Select(c=>grid.CellTip(row,c.Index)).ToArray(), selected = grid.Rows[row].Selected,
                subtitle=grid.Rows[row].Subtitle, note=grid.Rows[row].Note, unavailable=grid.Rows[row].Unavailable,
                tone=grid.Rows[row].Tone.ToString().ToLowerInvariant() });
        }
        node["rows"] = rows; node["total"] = grid.RowCount;
        node["selected"] = grid.CurrentCell?.RowIndex ?? -1;
        node["checks"] = grid.MultiSelect && grid.ShowSelectionChecks;
        node["selectionCount"] = grid.SelectedIndices.Count;
        node["empty"] = grid.EmptyText;
    }
    private object[] CaptureTree(UiTreeNodes nodes) => nodes.Cast<UiTreeNode>().Select(n => new
    { id = Id(n), text = n.Text, check = n.Checked, expanded = n.IsExpanded, hasChildren = n.Nodes.Count > 0, nodes = n.IsExpanded ? CaptureTree(n.Nodes) : [] }).Cast<object>().ToArray();

    private string Picture(UiPlot control)
    {
        if (!_pictures.TryGetValue(control, out var entry))
        {
            _pictures[control] = (true, "");
            control.Invalidated += InvalidatePicture;
            entry = (true, "");
        }
        if (!entry.Dirty) return entry.Image;
        if (control.Width <= 0 || control.Height <= 0) return "";
        if (control.BrowserSvg is { } svg)
        {
            string vector = "data:image/svg+xml;base64," + Convert.ToBase64String(System.Text.Encoding.UTF8.GetBytes(svg));
            _pictures[control] = (false, vector);
            return vector;
        }
        using var bitmap = new Bitmap(control.Width, control.Height);
        control.DrawToBitmap(bitmap, new Rectangle(Point.Empty, bitmap.Size));
        using var stream = new MemoryStream(); bitmap.Save(stream, ImageFormat.Png);
        string data = "data:image/png;base64," + Convert.ToBase64String(stream.ToArray());
        _pictures[control] = (false, data); return data;
    }

    private void InvalidatePicture(object? sender, EventArgs e)
    {
        if (!_disposed && sender is UiNode control && _pictures.TryGetValue(control, out var picture))
            _pictures[control] = (true, picture.Image);
    }

    internal void Dispatch(JsonElement message)
    {
        if (_disposed) return;
        PruneDetachedState();
        string id = message.GetProperty("id").GetString() ?? "";
        string action = message.GetProperty("action").GetString() ?? "";
        if (_nodes.TryGetValue(id, out var treeNode))
        {
            if (treeNode.TreeView is not { Enabled: true }) return;
            if (action == "expand") { if (treeNode.IsExpanded) treeNode.Collapse(); else treeNode.Expand(); }
            else if (action == "check") treeNode.Checked = message.GetProperty("value").GetBoolean();
            else if (action == "select") treeNode.TreeView.SelectedNode = treeNode;
            return;
        }
        if (!_controls.TryGetValue(id, out var control) || control.IsDisposed) return;
        if (!control.Enabled && action is not ("table-height" or "table-column" or "plot-viewport" or "source-height" or "split-width")) return;
        switch (action)
        {
            case "encounter-flow" when control is UiEncounterFlow flow:
                if (message.TryGetProperty("context", out var flowContext) && flowContext.ValueKind == JsonValueKind.String
                    && message.TryGetProperty("operation", out var flowOperation) && flowOperation.ValueKind == JsonValueKind.String
                    && message.TryGetProperty("key", out var flowKey) && flowKey.ValueKind == JsonValueKind.String
                    && flowKey.GetString()!.Length <= 160)
                    flow.Input(flowContext.GetString()!, flowOperation.GetString()!, flowKey.GetString()!);
                break;
            case "encounter-trigger" when control is UiEncounterTriggers triggers:
                if (message.TryGetProperty("context", out var triggerContext) && triggerContext.ValueKind == JsonValueKind.String
                    && message.TryGetProperty("operation", out var triggerOperation) && triggerOperation.ValueKind == JsonValueKind.String
                    && message.TryGetProperty("key", out var triggerKey) && triggerKey.ValueKind == JsonValueKind.String
                    && triggerKey.GetString()!.Length <= 320)
                    triggers.Input(triggerContext.GetString()!, triggerOperation.GetString()!, triggerKey.GetString()!);
                break;
            case "click" when control is UiAction button: button.PerformClick(); break;
            case "check" when control is UiChoice radio: radio.Checked = message.GetProperty("value").GetBoolean(); break;
            case "check" when control is UiToggle check: check.Checked = message.GetProperty("value").GetBoolean(); break;
            case "text" when control is UiInput text && !text.ReadOnly:
                string value = message.GetProperty("value").GetString() ?? "";
                text.Text = value[..Math.Min(value.Length, text.MaxLength > 0 ? text.MaxLength : 1_000_000)]; break;
            case "text" when control is UiSelect combo && combo.DropDownStyle != ComboBoxStyle.DropDownList: combo.Text = message.GetProperty("value").GetString() ?? ""; break;
            case "number" when control is UiNumber number:
                if (message.GetProperty("value").TryGetDecimal(out var numeric)) number.Value = Math.Clamp(numeric, number.Minimum, number.Maximum); break;
            case "number" when control is UiRange track:
                track.UserValue(message.GetProperty("value").GetInt32()); break;
            case "select" when control is UiSelect combo:
                int choice = message.GetProperty("value").GetInt32(); if (choice >= -1 && choice < combo.Items.Count) combo.SelectedIndex = choice; break;
            case "select" when control is UiList list:
                int selected = message.GetProperty("value").GetInt32(); if (selected >= -1 && selected < list.Items.Count) list.SelectedIndex = selected; break;
            case "item-check" when control is UiCheckList list:
                int index = message.GetProperty("index").GetInt32(); if (index >= 0 && index < list.Items.Count) list.SetItemChecked(index, message.GetProperty("value").GetBoolean()); break;
            case "select" when control is UiTabs tabs:
                int tab = message.GetProperty("value").GetInt32(); if (tab >= 0 && tab < tabs.TabCount) tabs.SelectedIndex = tab; break;
            case "row" or "row-double" when control is UiTable grid:
                int row = message.GetProperty("row").GetInt32();
                int column = message.TryGetProperty("column", out var c) ? c.GetInt32() : 0;
                if (row < 0 || row >= grid.RowCount || column < 0 || column >= grid.ColumnCount) return;
                if (grid.MultiSelect && grid.ShowSelectionChecks)
                    grid.SelectRow(row, column, message.TryGetProperty("ctrl", out var toggle) && toggle.GetBoolean(), message.TryGetProperty("shift", out var range) && range.GetBoolean());
                else { grid.CurrentCell = grid.Rows[row].Cells[column]; grid.Rows[row].Selected = true; }
                if (action == "row-double") grid.DoubleClickCell(row,column);
                break;
            case "table-column" when control is UiTable resizedColumn:
                if (message.TryGetProperty("column", out var resizeColumn) && resizeColumn.TryGetInt32(out int resizedColumnIndex)
                    && message.TryGetProperty("width", out var columnWidth) && columnWidth.TryGetInt32(out int width))
                    resizedColumn.ResizeColumn(resizedColumnIndex, width);
                break;
            case "table-height" when control is UiTable { ResizableHeight: true } resized:
                if (message.TryGetProperty("height", out var tableHeight) && tableHeight.TryGetInt32(out int height))
                    resized.RequestResize(height);
                break;
            case "sort" when control is UiTable sortGrid:
                if (message.TryGetProperty("column", out var sortColumn) && sortColumn.TryGetInt32(out int columnIndex))
                    sortGrid.RequestSort(columnIndex);
                break;
            case "row-check" when control is UiTable { MultiSelect: true, ShowSelectionChecks: true } checkGrid:
                int checkedRow = message.GetProperty("row").GetInt32();
                if (checkedRow >= 0 && checkedRow < checkGrid.RowCount) checkGrid.SelectRow(checkedRow, 0, toggle: true);
                break;
            case "rows-all" when control is UiTable { MultiSelect: true, ShowSelectionChecks: true } allGrid:
                allGrid.SelectAllRows(); break;
            case "more" when control is UiTable grid: _limits[grid] = Math.Min(grid.RowCount, _limits.GetValueOrDefault(grid, 200) + 200); break;
            case "mouse" when control is UiPlot plot:
                Mouse(plot, message);
                break;
            case "plot-viewport" when control is UiPlot { BrowserViewport: not null } resizedPlot:
                if (message.TryGetProperty("width", out var viewportWidth) && viewportWidth.TryGetInt32(out int plotWidth)
                    && message.TryGetProperty("height", out var viewportHeight) && viewportHeight.TryGetInt32(out int plotHeight))
                    resizedPlot.ResizeBrowserViewport(plotWidth, plotHeight);
                break;
            case "source-scroll" when control is UiSourceText source:
                if (message.TryGetProperty("document", out var document) && document.GetString() == source.DocumentId
                    && message.TryGetProperty("line", out var line) && line.TryGetInt32(out int firstLine))
                {
                    int sourceWindowLines = 220;
                    if (message.TryGetProperty("lines", out var requestedLines) && !requestedLines.TryGetInt32(out sourceWindowLines)) break;
                    source.RequestViewport(firstLine, sourceWindowLines);
                }
                break;
            case "source-find" when control is UiSourceText findSource:
                if (message.TryGetProperty("document", out var searchDocument) && searchDocument.GetString() == findSource.DocumentId
                    && message.TryGetProperty("operation", out var operation) && operation.ValueKind == JsonValueKind.String
                    && message.TryGetProperty("query", out var query) && query.ValueKind == JsonValueKind.String
                    && message.TryGetProperty("caseSensitive", out var matchCase) && matchCase.ValueKind is JsonValueKind.True or JsonValueKind.False)
                    findSource.RequestFind(operation.GetString()!, query.GetString()!, matchCase.GetBoolean());
                break;
            case "source-height" when control is UiSourceText resizedSource:
                if (message.TryGetProperty("height", out var sourceHeight) && sourceHeight.TryGetInt32(out int requestedSourceHeight))
                    resizedSource.ResizeViewport(requestedSourceHeight);
                break;
            case "split-width" when control is UiSplit resizedSplit:
                if (message.TryGetProperty("distance", out var splitDistance) && splitDistance.TryGetInt32(out int distance)
                    && message.TryGetProperty("extent", out var splitExtent) && splitExtent.TryGetInt32(out int extent))
                    resizedSplit.ResizeBrowserSplitter(distance, extent);
                break;
        }
        _form.Workspace?.Publish(true);
    }
    private void Mouse(UiPlot control, JsonElement message)
    {
        string phase = message.GetProperty("phase").GetString() ?? "";
        if (phase is not ("down" or "move" or "up" or "click" or "wheel")) return;
        int x = Math.Clamp((int)(message.GetProperty("x").GetDouble() * control.Width), 0, Math.Max(0, control.Width-1));
        int y = Math.Clamp((int)(message.GetProperty("y").GetDouble() * control.Height), 0, Math.Max(0, control.Height-1));
        int button = message.GetProperty("button").GetInt32();
        var buttons = button == 2 ? MouseButtons.Right : button == 1 ? MouseButtons.Left : MouseButtons.None;
        int delta = message.TryGetProperty("delta", out var wheel) ? Math.Clamp(wheel.GetInt32(), -1920, 1920) : 0;
        var args = new MouseEventArgs(buttons, phase is "down" or "click" ? 1 : 0, x, y, delta);
        control.BrowserMouse(phase, args);
        if (_pictures.TryGetValue(control, out var picture)) _pictures[control] = (true, picture.Image);
    }
    internal void Key(JsonElement message)
    {
        if (_disposed) return;
        PruneDetachedState();
        string? key = message.GetProperty("key").GetString();
        bool ctrl = message.TryGetProperty("ctrl", out var flag) && flag.GetBoolean();
        Keys code = key == "Enter" ? Keys.Enter : key == "Escape" ? Keys.Escape : ctrl && key is "s" or "S" ? Keys.S | Keys.Control : Keys.None;
        if (code == Keys.None) return;
        string id = message.GetProperty("id").GetString() ?? "";
        _controls.TryGetValue(id, out var control);
        if (id.Length > 0 && control is null) return;
        var form = control?.FindForm() ?? _form;
        if (code == Keys.Escape) { form.CancelButton?.PerformClick(); return; }
        if (form.WorkspaceDescription.Dialog && code == Keys.Enter)
        {
            form.AcceptButton?.PerformClick();
            return;
        }
        var args = new KeyEventArgs(code);
        if (control is { Enabled: true }) typeof(UiNode).GetMethod("OnKeyDown", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(control, [args]);
        if (!args.Handled) typeof(UiNode).GetMethod("OnKeyDown", BindingFlags.Instance | BindingFlags.NonPublic)!.Invoke(form, [args]);
    }
    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        foreach (var control in _pictures.Keys) control.Invalidated -= InvalidatePicture;
        _pictures.Clear();
        _limits.Clear();
        _controls.Clear();
        _ids.Clear();
        _nodes.Clear();
        _nodeIds.Clear();
    }
}
