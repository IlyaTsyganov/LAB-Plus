namespace LabPlus;

// A virtual read-only source viewport. Its screen owns the document and supplies
// bounded windows; browser scrolling never creates another persistence model.
internal sealed class UiSourceText : UiNode
{
    internal string DocumentId { get; set; } = "";
    internal int TotalLines { get; set; }
    internal int FirstLine { get; set; }
    internal string[] Lines { get; set; } = [];
    internal int HighlightFirst { get; set; } = -1;
    internal int HighlightLast { get; set; } = -1;
    internal int ScrollLine { get; set; }
    internal long ScrollRevision { get; set; }
    internal event Action<int>? ViewportChanged;
    internal void RequestViewport(int line) => ViewportChanged?.Invoke(Math.Clamp(line, 0, Math.Max(0, TotalLines - 1)));
}
