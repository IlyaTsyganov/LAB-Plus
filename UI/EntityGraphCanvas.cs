using System.Drawing.Drawing2D;
using System.Globalization;
using System.Text;
using System.Xml;
using LabPlus.Game;

namespace LabPlus;

internal sealed class EntityGraphCanvas : UiPlot
{
    private sealed record Target(RectangleF Bounds, string Key, bool Selected);
    private sealed record Connection(PointF Start, PointF First, PointF Second, PointF End, string Description);
    private const float NodeWidth = 220, NodeHeight = 42, RowGap = 10, ColumnGap = 72, HeaderHeight = 26;
    private EntityGraphSnapshot? _graph;
    private string? _selected;
    private string[] _incoming = [], _outgoing = [];
    private readonly List<Target> _targets = [];
    private readonly List<Connection> _connections = [];
    private EntityGraphProjection? _chain;
    private bool _chainMode, _modeChanged;
    private string GraphStatus => _chainMode && _chain is not null
        ? $"Full logic chain: {_chain.Nodes.Count}/{_chain.ConnectedNodes} nodes · {_chain.Edges.Count}/{_chain.ConnectedEdges} references" + (_chain.Limited ? " · LIMITED" : "")
        : $"Adjacent links: {_incoming.Length} incoming · {_outgoing.Length} outgoing";
    internal string Summary => GraphStatus;
    private readonly UiAction _fit = new() { Text = "Fit graph", Size = new Size(84, 26), FlatStyle = FlatStyle.Flat,
        BackColor = Color.FromArgb(55, 55, 55), ForeColor = Color.Gainsboro, UseVisualStyleBackColor = false };
    private readonly UiToolTip _tooltip = new();
    private RectangleF _bounds;
    private float _zoom = 1;
    private PointF _offset;
    private bool _autoFit = true, _panning, _browserPointer;
    private Point _dragPoint;
    private string? _hovered;
    private RectangleF Viewport => new(12, 36, Math.Max(1, ClientSize.Width - 24), Math.Max(1, ClientSize.Height - 66));
    public event Action<string>? NodeClicked;

    internal override string BrowserSvg
    {
        get
        {
            var result = new StringBuilder();
            using var xml = XmlWriter.Create(result, new XmlWriterSettings { OmitXmlDeclaration = true });
            string Number(float value) => value.ToString("0.#####", CultureInfo.InvariantCulture);
            void Attribute(string name, float value) => xml.WriteAttributeString(name, Number(value));
            void Text(string value, float x, float y, string color)
            {
                xml.WriteStartElement("text"); Attribute("x", x); Attribute("y", y);
                xml.WriteAttributeString("fill", color); xml.WriteString(value); xml.WriteEndElement();
            }
            xml.WriteStartElement("svg", "http://www.w3.org/2000/svg");
            Attribute("width", Width); Attribute("height", Height);
            xml.WriteAttributeString("viewBox", $"0 0 {Width} {Height}");
            xml.WriteAttributeString("font-family", "Segoe UI, sans-serif");
            xml.WriteAttributeString("font-size", "13");
            xml.WriteStartElement("rect"); Attribute("width", Width); Attribute("height", Height);
            xml.WriteAttributeString("fill", "#232323"); xml.WriteEndElement();
            Text("Wheel: zoom · RMB: drag · LMB: select", 8, 22, "#aaaaaa");
            Text($"Zoom: {_zoom * 100:0.#}% · {GraphStatus}", 8, Height - 8, "#c0c0c0");
            xml.WriteStartElement("defs");
            xml.WriteStartElement("clipPath"); xml.WriteAttributeString("id", "viewport");
            xml.WriteStartElement("rect"); Attribute("x", Viewport.X); Attribute("y", Viewport.Y);
            Attribute("width", Viewport.Width); Attribute("height", Viewport.Height); xml.WriteEndElement(); xml.WriteEndElement();
            xml.WriteStartElement("marker"); xml.WriteAttributeString("id", "arrow");
            xml.WriteAttributeString("viewBox", "0 0 10 10"); xml.WriteAttributeString("refX", "10"); xml.WriteAttributeString("refY", "5");
            xml.WriteAttributeString("markerWidth", "6"); xml.WriteAttributeString("markerHeight", "6"); xml.WriteAttributeString("orient", "auto-start-reverse");
            xml.WriteStartElement("path"); xml.WriteAttributeString("d", "M 0 0 L 10 5 L 0 10 z"); xml.WriteAttributeString("fill", "#46bed2"); xml.WriteEndElement();
            xml.WriteEndElement(); xml.WriteEndElement();
            xml.WriteStartElement("g"); xml.WriteAttributeString("clip-path", "url(#viewport)");
            xml.WriteStartElement("g"); xml.WriteAttributeString("transform", $"translate({Number(_offset.X)} {Number(_offset.Y)}) scale({Number(_zoom)})");
            if (_graph is not null && _targets.Count > 0)
            {
                foreach (var connection in _connections)
                {
                    xml.WriteStartElement("path");
                    xml.WriteAttributeString("data-edge", connection.Description);
                    xml.WriteAttributeString("d", $"M {Number(connection.Start.X)} {Number(connection.Start.Y)} C {Number(connection.First.X)} {Number(connection.First.Y)} {Number(connection.Second.X)} {Number(connection.Second.Y)} {Number(connection.End.X)} {Number(connection.End.Y)}");
                    xml.WriteAttributeString("fill", "none");
                    xml.WriteAttributeString("stroke", "#46bed2"); xml.WriteAttributeString("stroke-width", "1.5");
                    xml.WriteAttributeString("marker-end", "url(#arrow)");
                    xml.WriteStartElement("title");
                    xml.WriteString(connection.Description);
                    xml.WriteEndElement();
                    xml.WriteEndElement();
                }
                if (_chainMode) Text("CONNECTED OBSERVED REFERENCES · STRUCTURAL/OWNER FIELDS INCLUDED", 0, 17, "#c0c0c0");
                else
                {
                    Text($"INCOMING ({_incoming.Length})", 0, 17, "#c0c0c0");
                    Text($"OUTGOING ({_outgoing.Length})", 2 * (NodeWidth + ColumnGap), 17, "#c0c0c0");
                }
                int index = 0;
                foreach (var target in _targets)
                {
                    var box = target.Bounds;
                    string clip = "node" + index++;
                    xml.WriteStartElement("clipPath"); xml.WriteAttributeString("id", clip);
                    xml.WriteStartElement("rect"); Attribute("x", box.X + 6); Attribute("y", box.Y);
                    Attribute("width", box.Width - 12); Attribute("height", box.Height); xml.WriteEndElement(); xml.WriteEndElement();
                    xml.WriteStartElement("g");
                    xml.WriteAttributeString("data-node", target.Key);
                    xml.WriteStartElement("title"); xml.WriteString($"{_graph.Nodes[target.Key].Display}\n{_graph.Nodes[target.Key].Class} · {target.Key}"); xml.WriteEndElement();
                    xml.WriteStartElement("rect"); Attribute("x", box.X); Attribute("y", box.Y);
                    Attribute("width", box.Width); Attribute("height", box.Height);
                    xml.WriteAttributeString("fill", target.Selected ? "#684c19" : "#2a414a");
                    xml.WriteAttributeString("stroke", target.Selected ? "#ffd700" : "#46bed2"); xml.WriteEndElement();
                    xml.WriteStartElement("g"); xml.WriteAttributeString("clip-path", $"url(#{clip})");
                    Text(_graph.Nodes[target.Key].Display, box.X + 6, box.Y + 26, "#dcdcdc");
                    xml.WriteEndElement(); xml.WriteEndElement();
                }
            }
            xml.WriteEndElement(); xml.WriteEndElement(); xml.WriteEndElement(); xml.Flush();
            return result.ToString();
        }
    }

    public EntityGraphCanvas()
    {
        DoubleBuffered = true; BackColor = LabPlusTheme.Panel; TabStop = true;
        SetStyle(ControlStyles.Selectable | ControlStyles.ResizeRedraw, true);
        AccessibleName = "Entity reference graph";
        AccessibleDescription = "Wheel to zoom, hold right mouse button to pan, left-click to select. Fit graph shows the displayed graph.";
        Controls.Add(_fit); _fit.Click += (_, _) => FitGraph();
    }
    public void SetGraph(EntityGraphSnapshot? graph, string? selected)
    {
        bool newSelection = _modeChanged || _selected != selected || _graph?.Process != graph?.Process
            || _graph?.Map != graph?.Map || _graph?.MapIdentity != graph?.MapIdentity;
        _modeChanged = false;
        _graph = graph; _selected = selected;
        string[] incoming = Neighbors(true), outgoing = Neighbors(false);
        var chain = _chainMode ? EntityGraphProjection.Chain(graph, selected) : null;
        bool changed = newSelection || !_incoming.SequenceEqual(incoming) || !_outgoing.SequenceEqual(outgoing)
            || (chain is not null && (_chain is null || !chain.Nodes.SequenceEqual(_chain.Nodes)));
        _chain = chain;
        _incoming = incoming; _outgoing = outgoing;
        if (changed)
        {
            _targets.Clear(); _tooltip.SetToolTip(this, null); _hovered = null;
            if (chain is { Nodes.Count: > 0 })
            {
                int columns = chain.Nodes.Max(node => node.Layer) + 1;
                int rows = chain.Nodes.GroupBy(node => node.Layer).Max(layer => layer.Count());
                float height = rows * (NodeHeight + RowGap) - RowGap;
                _bounds = new(0, 0, columns * NodeWidth + (columns - 1) * ColumnGap + 80, HeaderHeight + height);
                foreach (var layer in chain.Nodes.GroupBy(node => node.Layer))
                {
                    float top = HeaderHeight + (rows - layer.Count()) * (NodeHeight + RowGap) / 2;
                    foreach (var node in layer)
                        _targets.Add(new(new(node.Layer * (NodeWidth + ColumnGap), top + node.Order * (NodeHeight + RowGap), NodeWidth, NodeHeight), node.Key, node.Key == selected));
                }
            }
            else if (graph is not null && selected is not null && graph.Nodes.ContainsKey(selected))
            {
                float rows = Math.Max(1, Math.Max(incoming.Length, outgoing.Length));
                float height = rows * (NodeHeight + RowGap) - RowGap;
                _bounds = new(0, 0, 3 * NodeWidth + 2 * ColumnGap, HeaderHeight + height);
                float middle = HeaderHeight + height / 2;
                void Side(string[] keys, float x)
                {
                    float top = middle - (keys.Length * (NodeHeight + RowGap) - RowGap) / 2;
                    for (int i = 0; i < keys.Length; ++i)
                        _targets.Add(new(new(x, top + i * (NodeHeight + RowGap), NodeWidth, NodeHeight), keys[i], false));
                }
                Side(incoming, 0); Side(outgoing, 2 * (NodeWidth + ColumnGap));
                _targets.Add(new(new(NodeWidth + ColumnGap, middle - NodeHeight / 2, NodeWidth, NodeHeight), selected, true));
            }
            else _bounds = RectangleF.Empty;
        }
        BuildConnections();
        if (newSelection) { _autoFit = true; StopPanning(); }
        if (_autoFit) UpdateFit();
        _fit.Enabled = _targets.Count > 0;
        Invalidate();
    }
    public void SetChainMode(bool enabled)
    {
        if (_chainMode == enabled) return;
        _chainMode = enabled;
        _modeChanged = true;
        SetGraph(_graph, _selected);
    }
    private void BuildConnections()
    {
        _connections.Clear();
        if (_graph is null || _targets.Count == 0) return;
        void Add(Target from, Target to, IEnumerable<EntityGraphEdge> edges)
        {
            var first = from.Bounds;
            var second = to.Bounds;
            bool sameColumn = first.Left == second.Left;
            bool forward = first.Left <= second.Left;
            var start = new PointF(forward ? first.Right : first.Left, first.Top + first.Height / 2);
            var end = new PointF(sameColumn ? second.Right : forward ? second.Left : second.Right, second.Top + second.Height / 2);
            float bend = sameColumn ? Math.Max(first.Right, second.Right) + 48 : (start.X + end.X) / 2;
            _connections.Add(new(start, new(bend, start.Y), new(bend, end.Y), end,
                $"{_graph.Nodes[from.Key].Display} → {_graph.Nodes[to.Key].Display}\n" + string.Join("\n", edges.Select(edge => edge.Field + " · " + edge.Evidence))));
        }
        if (_chainMode && _chain is not null)
        {
            var byKey = _targets.ToDictionary(target => target.Key, StringComparer.Ordinal);
            foreach (var pair in _chain.Edges.GroupBy(edge => (edge.From, edge.To))) Add(byKey[pair.Key.From], byKey[pair.Key.To], pair);
            return;
        }
        var center = _targets[^1];
        foreach (var target in _targets.Where(target => !target.Selected))
        {
            bool incoming = target.Bounds.Left < center.Bounds.Left;
            string from = incoming ? target.Key : center.Key, to = incoming ? center.Key : target.Key;
            Add(incoming ? target : center, incoming ? center : target, _graph.Edges.Where(edge => edge.From == from && edge.To == to));
        }
    }
    private string[] Neighbors(bool incoming) => _graph is null || _selected is null ? [] : _graph.Edges
        .Where(edge => incoming ? edge.To == _selected : edge.From == _selected)
        .Select(edge => incoming ? edge.From : edge.To).Distinct(StringComparer.Ordinal).Order(StringComparer.Ordinal).ToArray();
    public void FitGraph() { _autoFit = true; UpdateFit(); Invalidate(); }
    private float FitScale => _bounds.IsEmpty ? 1 : Math.Min(1, Math.Min(Viewport.Width / _bounds.Width, Viewport.Height / _bounds.Height));
    private void UpdateFit()
    {
        _zoom = FitScale;
        var view = Viewport;
        _offset = new(view.Left + (view.Width - _bounds.Width * _zoom) / 2, view.Top + (view.Height - _bounds.Height * _zoom) / 2);
    }
    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        if (_fit is null) return;
        _fit.Location = new(Math.Max(0, ClientSize.Width - _fit.Width - 8), 4);
        if (_autoFit) UpdateFit();
        Invalidate();
    }
    private PointF World(Point point) => new((point.X - _offset.X) / _zoom, (point.Y - _offset.Y) / _zoom);
    private Target? Hit(Point point)
    {
        if (!Viewport.Contains(point)) return null;
        var world = World(point);
        return _targets.LastOrDefault(target => target.Bounds.Contains(world));
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        var g = e.Graphics;
        TextRenderer.DrawText(g, "Wheel: zoom · RMB: drag · LMB: select", Font, new Rectangle(8, 5, Math.Max(1, ClientSize.Width - 108), 25), LabPlusTheme.Muted,
            TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        if (_graph is null || _targets.Count == 0) return;
        TextRenderer.DrawText(g, $"Zoom: {_zoom * 100:0.#}% · {GraphStatus}", Font,
            new Rectangle(8, ClientSize.Height - 25, Math.Max(1, ClientSize.Width - 16), 24), Color.Silver,
            TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix);
        var state = g.Save();
        try
        {
            g.SetClip(Viewport); g.TranslateTransform(_offset.X, _offset.Y); g.ScaleTransform(_zoom, _zoom);
            g.SmoothingMode = SmoothingMode.AntiAlias;
            using var arrow = new AdjustableArrowCap(4, 5);
            using var pen = new Pen(Color.FromArgb(70, 190, 210), 1.5f) { CustomEndCap = arrow };
            foreach (var connection in _connections) g.DrawBezier(pen, connection.Start, connection.First, connection.Second, connection.End);
            using var caption = new SolidBrush(Color.Silver);
            if (_chainMode) g.DrawString("CONNECTED OBSERVED REFERENCES", Font, caption, new PointF(0, 0));
            else
            {
                g.DrawString($"INCOMING ({_incoming.Length})", Font, caption, new PointF(0, 0));
                g.DrawString($"OUTGOING ({_outgoing.Length})", Font, caption, new PointF(2 * (NodeWidth + ColumnGap), 0));
            }
            using var format = new StringFormat { LineAlignment = StringAlignment.Center, Trimming = StringTrimming.EllipsisCharacter, FormatFlags = StringFormatFlags.NoWrap };
            using var text = new SolidBrush(ForeColor);
            using var nodeFill = new SolidBrush(Color.FromArgb(42, 65, 74));
            using var focusFill = new SolidBrush(Color.FromArgb(104, 76, 25));
            using var nodeBorder = new Pen(Color.FromArgb(70, 190, 210));
            using var focusBorder = new Pen(Color.Gold);
            foreach (var target in _targets)
            {
                var rect = target.Bounds;
                // Cull offscreen boxes; retain world bounds for transformed hit testing.
                var screen = new RectangleF(_offset.X + rect.X * _zoom, _offset.Y + rect.Y * _zoom, rect.Width * _zoom, rect.Height * _zoom);
                if (!screen.IntersectsWith(Viewport)) continue;
                g.FillRectangle(target.Selected ? focusFill : nodeFill, rect);
                g.DrawRectangle(target.Selected ? focusBorder : nodeBorder, rect.X, rect.Y, rect.Width, rect.Height);
                g.DrawString(_graph.Nodes[target.Key].Display, Font, text, RectangleF.Inflate(rect, -6, -3), format);
            }
        }
        finally { g.Restore(state); }
    }
    protected override void OnMouseEnter(EventArgs e) { base.OnMouseEnter(e); if (ContainsFocus || FindForm()?.ContainsFocus == true) Focus(); }
    protected override void OnMouseWheel(MouseEventArgs e)
    {
        base.OnMouseWheel(e);
        if (_targets.Count == 0 || !Viewport.Contains(e.Location) || _panning) return;
        var anchor = World(e.Location);
        float zoom = Math.Clamp(_zoom * (float)Math.Pow(1.2, e.Delta / 120d), Math.Max(.00001f, FitScale / 4), 4);
        _zoom = zoom; _offset = new(e.X - anchor.X * zoom, e.Y - anchor.Y * zoom); _autoFit = false;
        if (e is HandledMouseEventArgs handled) handled.Handled = true;
        _tooltip.SetToolTip(this, null); _hovered = null; Invalidate();
    }
    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e); if (!_browserPointer) Focus();
        if (e.Button != MouseButtons.Right || _targets.Count == 0 || !Viewport.Contains(e.Location)) return;
        _panning = true; _autoFit = false; _dragPoint = e.Location; if (!_browserPointer) Capture = true; Cursor = Cursors.SizeAll;
        _tooltip.SetToolTip(this, null); _hovered = null;
    }
    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        if (_panning)
        {
            _offset = new(_offset.X + e.X - _dragPoint.X, _offset.Y + e.Y - _dragPoint.Y); _dragPoint = e.Location;
            Invalidate(); return;
        }
        var target = Hit(e.Location); Cursor = target is null ? Cursors.Default : Cursors.Hand;
        if (_hovered == target?.Key) return;
        _hovered = target?.Key;
        var node = target is not null ? _graph?.Nodes[target.Key] : null;
        if (!_browserPointer) _tooltip.SetToolTip(this, node is null ? null : $"{node.Display}\n{node.Class} · {node.Key}");
    }
    protected override void OnMouseUp(MouseEventArgs e) { base.OnMouseUp(e); if (e.Button == MouseButtons.Right) StopPanning(); }
    protected override void OnMouseCaptureChanged(EventArgs e) { base.OnMouseCaptureChanged(e); if (!Capture) { _panning = false; Cursor = Cursors.Default; } }
    private void StopPanning() { _panning = false; Capture = false; Cursor = Cursors.Default; }
    protected override void OnMouseClick(MouseEventArgs e)
    {
        base.OnMouseClick(e);
        if (e.Button == MouseButtons.Left && !_panning && Hit(e.Location) is { } target) NodeClicked?.Invoke(target.Key);
    }
    internal override void BrowserMouse(string phase, MouseEventArgs e)
    {
        // The WebView owns OS pointer capture and keyboard focus. Reuse the same
        // graph navigation without giving its covered native control either.
        _browserPointer = true;
        try
        {
            switch (phase)
            {
                case "down": OnMouseDown(e); break;
                case "move": OnMouseMove(e); break;
                case "up": OnMouseUp(e); break;
                case "wheel": OnMouseWheel(e); break;
                case "click":
                    if (e.Button == MouseButtons.Left && _fit.Bounds.Contains(e.Location)) _fit.PerformClick();
                    else OnMouseClick(e);
                    break;
            }
        }
        finally { _browserPointer = false; }
    }
    protected override void Dispose(bool disposing) { if (disposing) _tooltip.Dispose(); base.Dispose(disposing); }
}
