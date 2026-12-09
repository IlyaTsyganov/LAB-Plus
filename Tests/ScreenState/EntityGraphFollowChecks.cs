using LabPlus;
using LabPlus.Game;
using System.Drawing;
using System.Globalization;
using System.Windows.Forms;
using System.Xml.Linq;

internal static class EntityGraphFollowChecks
{
    internal static void CompleteLabelsAndStableViewportGeometry()
    {
        using var canvas = new EntityGraphCanvas();
        string name = string.Concat(Enumerable.Repeat("long_trigger_name_", 20));
        string className = string.Concat(Enumerable.Repeat("idLongEntityClass_", 18));
        var graph = new EntityGraphSnapshot(1234, DateTimeOffset.UtcNow, "live", "test/map", "100:200", 0, 0, 0, "100:3",
            new Dictionary<string, EntityGraphNode> { ["100:3"] = new("100:3", name, className, "") }, []);
        canvas.SetGraph(graph, "100:3");
        var svg = System.Xml.Linq.XDocument.Parse(canvas.BrowserSvg);
        var node = svg.Descendants().Single(element => element.Attribute("data-node")?.Value == "100:3");
        var labels = node.Descendants().Where(element => element.Name.LocalName == "text").Select(element => element.Value).ToArray();
        if (!labels.SequenceEqual(new[] { name, className }) || node.Descendants().Any(element => element.Name.LocalName == "clipPath")
            || (float)node.Elements().Single(element => element.Name.LocalName == "rect").Attribute("width")! <= 220)
            throw new Exception("A long graph entity name/class was truncated or kept inside a fixed-width node.");
        string transform = svg.Descendants().Single(element => element.Attribute("transform") is not null).Attribute("transform")!.Value;
        canvas.ResizeBrowserViewport(1200, 700);
        var resized = System.Xml.Linq.XDocument.Parse(canvas.BrowserSvg);
        if (resized.Descendants().Single(element => element.Attribute("transform") is not null).Attribute("transform")!.Value != transform)
            throw new Exception("Resizing graph viewport changed zoom or pan after automatic Fit.");
        canvas.SetGraph(graph with { Captured = graph.Captured.AddSeconds(1) }, "100:3");
        if (System.Xml.Linq.XDocument.Parse(canvas.BrowserSvg).Descendants().Single(element => element.Attribute("transform") is not null).Attribute("transform")!.Value != transform)
            throw new Exception("Refreshing the same graph reapplied Fit after a viewport resize.");
        using var form = new LabPlusForm();
        form.Controls.Add(canvas);
        using var projection = new ScreenStateAdapter(form);
        var state = System.Text.Json.JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots))[0];
        string id = state.GetProperty("id").GetString()!;
        canvas.Enabled = false;
        projection.Dispatch(System.Text.Json.JsonSerializer.SerializeToElement(new { id, action = "plot-viewport", width = 1400, height = 1500 }));
        if (canvas.Size != new System.Drawing.Size(1400, 1200)) throw new Exception("Disabled graph viewport layout did not accept bounded resize.");
        form.Controls.Remove(canvas);
        projection.Dispatch(System.Text.Json.JsonSerializer.SerializeToElement(new { id, action = "plot-viewport", width = 1000, height = 500 }));
        if (canvas.Size != new System.Drawing.Size(1400, 1200)) throw new Exception("A retired graph accepted queued viewport sizing.");
        using var chainCanvas = new EntityGraphCanvas { Size = new Size(1200, 500) };
        var chainNodes = Enumerable.Range(1, 205).ToDictionary(index => index + ":1", index => new EntityGraphNode(index + ":1", "node_" + index, "idTrigger", ""));
        var chainEdges = Enumerable.Range(1, 204).Select(index => new EntityGraphEdge(index + ":1", (index + 1) + ":1", "target", "Entity pointer")).ToArray();
        var chainGraph = graph with { Selected = "1:1", Nodes = chainNodes, Edges = chainEdges };
        chainCanvas.SetGraph(chainGraph, "1:1");
        chainCanvas.SetChainMode(true);
        chainCanvas.BrowserMouse("wheel", new MouseEventArgs(MouseButtons.None, 0, 600, 200, 120));
        chainCanvas.BrowserMouse("down", new MouseEventArgs(MouseButtons.Right, 1, 600, 200, 0));
        chainCanvas.BrowserMouse("move", new MouseEventArgs(MouseButtons.Right, 1, 635, 225, 0));
        chainCanvas.BrowserMouse("up", new MouseEventArgs(MouseButtons.Right, 1, 635, 225, 0));
        var beforeClick = XDocument.Parse(chainCanvas.BrowserSvg);
        string Transform(XDocument document) => document.Descendants().Single(element => element.Attribute("transform") is not null).Attribute("transform")!.Value;
        string Boxes(XDocument document) => string.Join(";", document.Descendants().Where(element => element.Attribute("data-node") is not null)
            .Select(element => element.Attribute("data-node")!.Value + ":" + string.Join(",", element.Elements().Single(child => child.Name.LocalName == "rect").Attributes().Where(attribute => attribute.Name.LocalName is "x" or "y" or "width" or "height"))));
        var box = beforeClick.Descendants().Single(element => element.Attribute("data-node")?.Value == "100:1").Elements().Single(element => element.Name.LocalName == "rect");
        float Number(string attribute) => float.Parse(box.Attribute(attribute)!.Value, CultureInfo.InvariantCulture);
        string[] components = Transform(beforeClick).Replace("translate(", "").Replace(") scale(", " ").Replace(")", "").Split(' ');
        float[] values = components.Select(value => float.Parse(value, CultureInfo.InvariantCulture)).ToArray();
        var point = Point.Round(new PointF(values[0] + (Number("x") + Number("width") / 2) * values[2], values[1] + (Number("y") + Number("height") / 2) * values[2]));
        string? clicked = null;
        chainCanvas.NodeClicked += key => { clicked = key; chainCanvas.SetGraph(chainGraph, key); };
        chainCanvas.BrowserMouse("click", new MouseEventArgs(MouseButtons.Left, 1, point.X, point.Y, 0));
        var afterClick = XDocument.Parse(chainCanvas.BrowserSvg);
        if (clicked != "100:1" || Transform(afterClick) != Transform(beforeClick) || Boxes(afterClick) != Boxes(beforeClick)
            || afterClick.Descendants().Single(element => element.Attribute("data-node")?.Value == "100:1").Elements().Single(element => element.Name.LocalName == "rect").Attribute("stroke")?.Value != "#ffd700")
            throw new Exception("Selecting a full-chain vertex reset zoom/pan, reshuffled the capped component, or failed to update its highlight.");
    }

    internal static void BackgroundRetentionDistinguishesRealTransitions()
    {
        var now = DateTimeOffset.UtcNow;
        const string key = "100:3";
        var nodes = new Dictionary<string, EntityGraphNode> { [key] = new(key, "trigger", "idTrigger", "") };
        var current = new EntityGraphSnapshot(1234, now, "live", "test/map", "100:200", 0, 0, 0, key, nodes, []);
        EntityGraphViewState Apply(EntityGraphSnapshot? next, GameWindowFocus focus, EntityGraphSnapshot? previous = null) =>
            EntityGraphFollowPolicy.Apply(previous ?? current, next, key, true, focus, now);
        void Check(bool success, string message) { if (!success) throw new Exception(message); }
        var emptyAim = current with { Selected = "" };
        Check(Apply(emptyAim, GameWindowFocus.Background) is { Selected: key, RetainedBackground: true }, "Alt-Tab cleared the last observed crosshair entity.");
        Check(Apply(emptyAim, GameWindowFocus.Foreground).Selected == key, "A foreground no-hit discarded the last observed entity before Alt-Tab.");
        Check(Apply(emptyAim, GameWindowFocus.Unknown).Selected == key, "Unknown focus discarded the last observed entity.");
        Check(Apply(null, GameWindowFocus.Background).Snapshot == current, "Unavailable background data discarded the retained graph.");
        Check(Apply(current with { Captured = now.AddMinutes(-1), Selected = "" }, GameWindowFocus.Background).Snapshot == current,
            "An old background publication replaced the last retained graph.");
        Check(Apply(emptyAim with { Nodes = new Dictionary<string, EntityGraphNode>() }, GameWindowFocus.Background).Selected is null,
            "A fresh confirmed missing entity retained an obsolete generation.");
        Check(Apply(current with { Phase = "loading", Nodes = new Dictionary<string, EntityGraphNode>(), Selected = "" }, GameWindowFocus.Background).Selected == key,
            "An ambiguous same-world scan transition discarded the last observed selection.");
        Check(Apply(current with { Phase = "loading", Map = "", MapIdentity = "0:0", Nodes = new Dictionary<string, EntityGraphNode>(), Selected = "" }, GameWindowFocus.Background).Selected == key,
            "An unknown loading identity was mistaken for a confirmed different world.");
        var changed = Apply(emptyAim with { MapIdentity = "100:300" }, GameWindowFocus.Background);
        Check(changed.Selected is null && !changed.RetainedBackground, "A world change was mistaken for a focus change.");
        Check(Apply(null, GameWindowFocus.Foreground) is { Snapshot: not null, RetainedObservation: true }, "Missing data discarded the explicitly retained last observation.");
        Check(Apply(current with { SelectionKind = "last-observed" }, GameWindowFocus.Foreground).RetainedObservation,
            "Native last-observed provenance was incorrectly displayed as a current crosshair hit.");
        Check(EntityGraphFollowPolicy.Apply(current, emptyAim with { Process = 4321 }, key, true, GameWindowFocus.Background, now).Selected is null,
            "Process change retained the old entity identity.");
    }
}
