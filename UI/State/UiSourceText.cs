namespace LabPlus;

// A virtual read-only source viewport. Its screen owns the document and supplies
// bounded windows; browser scrolling never creates another persistence model.
internal sealed class UiSourceText : UiNode
{
    internal sealed record Match(int Line, int Start, int Length, bool Current);
    internal sealed record FindRequest(string Operation, string Query, bool CaseSensitive);
    internal string DocumentId { get; set; } = "";
    internal int TotalLines { get; set; }
    internal int FirstLine { get; set; }
    internal string[] Lines { get; set; } = [];
    internal int HighlightFirst { get; set; } = -1;
    internal int HighlightLast { get; set; } = -1;
    internal int ScrollLine { get; set; }
    internal long ScrollRevision { get; set; }
    internal int ScrollColumn { get; set; }
    internal int ScrollContextLines { get; init; } = 3;
    internal bool RevealScrollTarget { get; init; }
    internal string FindQuery { get; set; } = "";
    internal bool FindCaseSensitive { get; set; }
    internal string FindStatus { get; set; } = "Find literal text in the whole file.";
    internal bool FindBusy { get; set; }
    internal Match[] Matches { get; set; } = [];
    internal bool FillAvailableHeight { get; init; }
    internal int WindowLines { get; private set; } = 220;
    internal const int MaximumWindowLines = Game.EntityTextDocument.MaximumWindowLines;
    internal int ViewportHeight { get; private set; } = 320;
    internal const int MinimumHeight = 160, MaximumHeight = 900;
    internal event Action<int>? ViewportChanged;
    internal event Action<FindRequest>? FindRequested;
    internal void RequestViewport(int line, int lines = 220)
    {
        WindowLines = Math.Clamp(lines, 220, MaximumWindowLines);
        ViewportChanged?.Invoke(Math.Clamp(line, 0, Math.Max(0, TotalLines - 1)));
    }
    internal void RequestFind(string operation, string query, bool caseSensitive)
    {
        if (operation is not ("query" or "next" or "previous")
            || query.Length > Game.EntityTextSearch.MaximumQueryLength) return;
        FindRequested?.Invoke(new(operation, query, caseSensitive));
    }
    internal void ResizeViewport(int height)
    {
        if (!FillAvailableHeight) ViewportHeight = Math.Clamp(height, MinimumHeight, MaximumHeight);
    }
}
