using LabPlus;
using System.Text.Json;

internal static class SplitLayoutChecks
{
    internal static void WidthIsOptInBoundedAndOwnedByTheCurrentSplit()
    {
        using var form = new LabPlusForm();
        var plain = new UiSplit { SplitterDistance = 250 };
        var resizable = new UiSplit { BrowserResizableSplitter = true, SplitterDistance = 270, Panel1MinSize = 220, Panel2MinSize = 320 };
        var horizontal = new UiSplit { BrowserResizableSplitter = true, Orientation = Orientation.Horizontal, SplitterDistance = 200 };
        form.Controls.AddRange([plain, resizable, horizontal]);
        using var projection = new ScreenStateAdapter(form);
        var snapshots = JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots));
        string plainId = snapshots[0].GetProperty("id").GetString()!;
        string resizedId = snapshots[1].GetProperty("id").GetString()!;
        string horizontalId = snapshots[2].GetProperty("id").GetString()!;
        if (snapshots[0].GetProperty("splitResize").ValueKind != JsonValueKind.Null
            || snapshots[2].GetProperty("splitResize").ValueKind != JsonValueKind.Null)
            throw new Exception("A legacy or horizontal split acquired a new browser resize contract.");
        void Resize(string id, int distance, int extent) => projection.Dispatch(JsonSerializer.SerializeToElement(new
            { id, action = "split-width", distance, extent }));
        Resize(plainId, 500, 1000);
        Resize(horizontalId, 500, 1000);
        if (plain.SplitterDistance != 250 || horizontal.SplitterDistance != 200)
            throw new Exception("Opt-in width input changed an unrelated split.");
        Resize(resizedId, int.MinValue, 1000);
        if (resizable.SplitterDistance != 220) throw new Exception("The left pane crossed its minimum.");
        Resize(resizedId, int.MaxValue, 1000);
        if (resizable.SplitterDistance != 670) throw new Exception("The right pane crossed its minimum.");
        Resize(resizedId, 320, 1000);
        Resize(resizedId, 500, -100);
        Resize(resizedId, 500, int.MaxValue);
        if (resizable.SplitterDistance != 320) throw new Exception("Malformed browser extents changed the pane width.");
        resizable.Enabled = false;
        Resize(resizedId, 344, 1100);
        if (resizable.SplitterDistance != 344) throw new Exception("Presentation-only width sizing was disabled with game data.");
        resizable.Visible = false;
        projection.Snapshot(projection.Roots);
        resizable.Visible = true;
        var reprojected = JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots))[1];
        if (reprojected.GetProperty("id").GetString() != resizedId || reprojected.GetProperty("splitResize").GetProperty("distance").GetInt32() != 344)
            throw new Exception("A retained split lost its width or identity across projection.");
        form.Controls.Remove(resizable);
        Resize(resizedId, 400, 1100);
        if (resizable.SplitterDistance != 344) throw new Exception("A retired split accepted a queued width change.");
    }
}
