using LabPlus;
using LabPlus.Game;
using System.Text.Json;

internal static class SourceSearchChecks
{
    internal static void WholeFileLiteralNavigationAndCancellation()
    {
        string text = "ABC abc <script>\n" + new string('x', 65535) + "Needle" + new string('x', 65535) + "needle";
        var sensitive = EntityTextSearch.Find(text, "Needle", true);
        var insensitive = EntityTextSearch.Find(text, "needle", false);
        Require(sensitive.Count == 1 && insensitive.Count == 2, "Case-sensitive and ordinal case-insensitive search differ from the literal source.");
        Require(EntityTextSearch.Find(text, "<script>", true).Count == 1, "Search interpreted source markup instead of literal text.");
        Require(EntityTextSearch.Find("aaaa", "aa", true).Count == 3, "Overlapping literal occurrences were lost.");
        Require(EntityTextSearch.Find(text, "", false).Count == 0, "Empty query matched every source position.");
        Require(EntityTextSearch.Navigate(text, "needle", false, insensitive.Last!.Offset, false)?.Offset == insensitive.First!.Offset,
            "Next did not wrap to the first whole-file match.");
        Require(EntityTextSearch.Navigate(text, "needle", false, insensitive.First!.Offset, true)?.Offset == insensitive.Last!.Offset,
            "Previous did not wrap to the final whole-file match.");
        string common = new('=', 25001);
        var all = EntityTextSearch.Find(common, "=", true);
        Require(all.Count == 25001 && all.Last!.Offset == 25000
            && EntityTextSearch.Navigate(common, "=", true, 20000, false)?.Offset == 20001,
            "A bounded highlight cache truncated navigation or count after 20,000 occurrences.");
        string boundary = new string('x', 65535) + "needle" + new string('x', 65536) + "needle";
        var crossing = EntityTextSearch.Find(boundary, "needle", true);
        Require(crossing.Count == 2 && EntityTextSearch.Navigate(boundary, "needle", true, crossing.Last!.Offset, true)?.Offset == 65535,
            "Chunk overlap lost a literal match or backward navigation crossed its boundary incorrectly.");
        using var cancelled = new CancellationTokenSource();
        cancelled.Cancel();
        try { EntityTextSearch.Find(new string('x', 200000), "missing", false, cancelled.Token); throw new Exception("Cancelled search completed."); }
        catch (OperationCanceledException) { }
        try { EntityTextSearch.Navigate(boundary, "needle", false, -1, false, cancelled.Token); throw new Exception("Cancelled navigation completed."); }
        catch (OperationCanceledException) { }
    }

    internal static void SearchAndHeightRespectDocumentAndControlLifetime()
    {
        using var form = new LabPlusForm();
        var source = new UiSourceText { DocumentId = "one", TotalLines = 100 };
        form.Controls.Add(source);
        using var projection = new ScreenStateAdapter(form);
        var snapshot = JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots))[0];
        string id = snapshot.GetProperty("id").GetString()!;
        var requests = new List<UiSourceText.FindRequest>();
        source.FindRequested += requests.Add;
        void Find(string document, string operation, string query) => projection.Dispatch(JsonSerializer.SerializeToElement(new
            { id, action = "source-find", document, operation, query, caseSensitive = true }));
        source.DocumentId = "two";
        Find("one", "query", "old source");
        Find("two", "query", "<literal>");
        Find("two", "next", "<literal>");
        Find("two", "previous", "<literal>");
        Find("two", "query", new string('x', 513));
        Find("two", "open", "unsupported shortcut state");
        Require(requests.Count == 3 && requests.All(request => request.CaseSensitive)
            && requests.Select(request => request.Operation).SequenceEqual(new[] { "query", "next", "previous" }),
            "Search accepted an old document, oversized query or unsupported action, or lost navigation.");
        void Height(int height) => projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "source-height", height }));
        Height(int.MaxValue);
        Require(source.ViewportHeight == UiSourceText.MaximumHeight, "Source height exceeded its upper bound.");
        Height(-1);
        Require(source.ViewportHeight == UiSourceText.MinimumHeight, "Source height exceeded its lower bound.");
        Height(456);
        source.DocumentId = "three";
        Require(source.ViewportHeight == 456, "Document replacement reset the independent source viewport height.");
        form.Controls.Remove(source);
        Height(600);
        Find("three", "query", "removed");
        Require(source.ViewportHeight == 456 && requests.Count == 3, "A retired source control accepted queued height/search input.");
    }

    private static void Require(bool condition, string message)
    {
        if (!condition) throw new Exception(message);
    }
}
