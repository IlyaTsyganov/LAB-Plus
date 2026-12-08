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
}
