using LabPlus;
using LabPlus.Game;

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
        Check(Apply(emptyAim, GameWindowFocus.Foreground).Selected is null, "A genuine foreground loss of volume aim retained the previous entity.");
        Check(Apply(emptyAim, GameWindowFocus.Unknown).Selected is null, "Unknown focus was presented as a verified background retention.");
        Check(Apply(null, GameWindowFocus.Background).Snapshot == current, "Unavailable background data discarded the retained graph.");
        Check(Apply(current with { Captured = now.AddMinutes(-1), Selected = "" }, GameWindowFocus.Background).Snapshot == current,
            "An old background publication replaced the last retained graph.");
        Check(Apply(emptyAim with { Nodes = new Dictionary<string, EntityGraphNode>() }, GameWindowFocus.Background).Selected is null,
            "A fresh confirmed missing entity retained an obsolete generation.");
        Check(Apply(current with { Phase = "loading", Nodes = new Dictionary<string, EntityGraphNode>(), Selected = "" }, GameWindowFocus.Background).Selected is null,
            "Loading retained the old world selection.");
        var changed = Apply(emptyAim with { MapIdentity = "100:300" }, GameWindowFocus.Background);
        Check(changed.Selected is null && !changed.RetainedBackground, "A world change was mistaken for a focus change.");
        Check(Apply(null, GameWindowFocus.Foreground).Snapshot is null, "Foreground missing data was silently marked as live.");
        Check(EntityGraphFollowPolicy.Apply(current, emptyAim with { Process = 4321 }, key, true, GameWindowFocus.Background, now).Selected is null,
            "Process change retained the old entity identity.");
    }
}
