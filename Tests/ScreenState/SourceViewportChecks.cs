using LabPlus;
using System.Text.Json;

internal static class SourceViewportChecks
{
    internal static void DocumentIdentityGuardsReadOnlyScrolling()
    {
        using var form = new LabPlusForm();
        var source = new UiSourceText { DocumentId = "first-document", TotalLines = 1000, FirstLine = 500, Lines = ["raw source"] };
        form.Controls.Add(source);
        using var projection = new ScreenStateAdapter(form);
        var state = JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots))[0];
        string id = state.GetProperty("id").GetString()!;
        if (state.GetProperty("kind").GetString() != "source" || state.GetProperty("lines").GetArrayLength() != 1)
            throw new Exception("Source projection expanded or replaced the supplied read-only window.");
        var requested = new List<int>();
        source.ViewportChanged += requested.Add;
        void Scroll(string document, int line) => projection.Dispatch(JsonSerializer.SerializeToElement(new
            { id, action = "source-scroll", document, line }));
        source.DocumentId = "replacement-document";
        Scroll("first-document", 700);
        if (requested.Count != 0) throw new Exception("A retired document changed the current source viewport.");
        Scroll("replacement-document", int.MaxValue);
        Scroll("replacement-document", -100);
        if (!requested.SequenceEqual(new[] { 999, 0 })) throw new Exception("Source scrolling did not respect document line bounds.");
        projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "text", value = "edited source" }));
        if (!source.Lines.SequenceEqual(new[] { "raw source" })) throw new Exception("Read-only source accepted an edit.");
        form.Controls.Remove(source);
        Scroll("replacement-document", 500);
        if (requested.Count != 2) throw new Exception("Removed source accepted queued scrolling.");
    }

    internal static void FillHeightIsExplicitAndViewportCapacityIsBounded()
    {
        using var form = new LabPlusForm();
        var fill = new UiSourceText { DocumentId = "current", FillAvailableHeight = true, TotalLines = 10000 };
        var manual = new UiSourceText { DocumentId = "manual" };
        form.Controls.AddRange([fill, manual]);
        using var projection = new ScreenStateAdapter(form);
        var state = JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots));
        string id = state[0].GetProperty("id").GetString()!;
        string manualId = state[1].GetProperty("id").GetString()!;
        if (!state[0].GetProperty("fillAvailableHeight").GetBoolean() || state[1].GetProperty("fillAvailableHeight").GetBoolean())
            throw new Exception("Responsive source height was not an explicit opt-in contract.");
        if (state[1].GetProperty("scrollContextLines").GetInt32() != 3 || state[1].GetProperty("revealScrollTarget").GetBoolean())
            throw new Exception("Ordinary source views changed their navigation context or outer scrolling defaults.");
        var reveal = new UiSourceText { ScrollContextLines = -2, RevealScrollTarget = true };
        form.Controls.Add(reveal);
        var revealState = JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots))[2];
        if (revealState.GetProperty("scrollContextLines").GetInt32() != 0 || !revealState.GetProperty("revealScrollTarget").GetBoolean())
            throw new Exception("Source target reveal was not explicit and bounded.");
        projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "source-height", height = 700 }));
        projection.Dispatch(JsonSerializer.SerializeToElement(new { id = manualId, action = "source-height", height = 700 }));
        if (fill.ViewportHeight != 320 || manual.ViewportHeight != 700)
            throw new Exception("Fill-height source accepted an independent height, or legacy manual sizing stopped working.");
        int requests = 0;
        fill.ViewportChanged += _ => requests++;
        projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "source-scroll", document = "retired", line = 100, lines = 900 }));
        if (requests != 0 || fill.WindowLines != 220) throw new Exception("A retired document changed responsive window capacity.");
        projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "source-scroll", document = "current", line = 100, lines = 500 }));
        if (requests != 1 || fill.WindowLines != 500) throw new Exception("A tall viewport did not request the complete visible window.");
        projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "source-scroll", document = "current", line = 100, lines = int.MaxValue }));
        if (fill.WindowLines != UiSourceText.MaximumWindowLines) throw new Exception("A browser request exceeded the bounded source window capacity.");
        var document = LabPlus.Game.EntityTextDocument.Parse("entity { entityDef test { class = \"idTrigger\"; } }\n"
            + string.Concat(Enumerable.Repeat("// source line\n", 1100)));
        if (document.Window(0, fill.WindowLines).Length != UiSourceText.MaximumWindowLines)
            throw new Exception("The document truncated the bounded tall-viewport request before rendering its visible lines.");
        projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "source-scroll", document = "current", line = 100, lines = -1 }));
        if (fill.WindowLines != 220) throw new Exception("A browser request removed the source viewport buffer.");
    }
}
