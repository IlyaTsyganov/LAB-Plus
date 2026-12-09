using LabPlus.Game;

namespace LabPlus;

// The screen owns the immutable document, query, asynchronous work and cursor.
// Only bounded visible highlights cross the browser boundary.
internal sealed class EntitySourceSearch : IDisposable
{
    private readonly UiSourceText _source;
    private readonly Action<int> _showWindow;
    private readonly Action _publish;
    private EntityTextDocument? _document;
    private EntityTextSearchResult? _result;
    private EntityTextMatch? _current;
    private CancellationTokenSource? _cancellation;
    private int _index;
    private bool _disposed;
    private const int MaximumVisibleHighlights = 2000;

    internal EntitySourceSearch(UiSourceText source, Action<int> showWindow, Action publish)
    {
        _source = source;
        _showWindow = showWindow;
        _publish = publish;
        source.FindRequested += Request;
    }

    internal void SetDocument(EntityTextDocument? document)
    {
        Cancel();
        _document = document;
        _result = null;
        _current = null;
        _index = 0;
        _source.Matches = [];
        _source.FindBusy = false;
        _source.FindStatus = document is null ? "No current-level source is available." : "Find literal text in the whole file.";
        if (document is not null && _source.FindQuery.Length > 0) Start(count: true, previous: false);
    }

    private void Request(UiSourceText.FindRequest request)
    {
        if (_disposed) return;
        bool changed = _source.FindQuery != request.Query || _source.FindCaseSensitive != request.CaseSensitive;
        _source.FindQuery = request.Query;
        _source.FindCaseSensitive = request.CaseSensitive;
        if (changed || _result is null)
        {
            Start(count: true, previous: request.Operation == "previous");
        }
        else if (request.Operation is "next" or "previous")
        {
            Start(count: false, previous: request.Operation == "previous");
        }
    }

    private void Cancel()
    {
        _cancellation?.Cancel();
        // The asynchronous operation disposes its own source after it completes.
        _cancellation = null;
    }

    private void Start(bool count, bool previous)
    {
        Cancel();
        if (_document is null || _source.FindQuery.Length == 0)
        {
            _result = null;
            _current = null;
            _source.Matches = [];
            _source.FindBusy = false;
            _source.FindStatus = _document is null ? "No current-level source is available." : "Enter text to search the whole file.";
            return;
        }
        if (count)
        {
            _result = null;
            _current = null;
            _source.Matches = [];
        }
        _source.FindBusy = true;
        _source.FindStatus = count ? "Searching the whole file…" : "Finding the next match…";
        var cancellation = new CancellationTokenSource();
        _cancellation = cancellation;
        _ = Search(_document, _source.DocumentId, _source.FindQuery, _source.FindCaseSensitive, count, previous, cancellation);
    }

    private async Task Search(EntityTextDocument document, string documentId, string query, bool caseSensitive,
        bool count, bool previous, CancellationTokenSource cancellation)
    {
        try
        {
            var token = cancellation.Token;
            if (count) await Task.Delay(150, token);
            int currentOffset = _current?.Offset ?? -1;
            var previousResult = _result;
            var work = await Task.Run(() =>
            {
                var result = count ? EntityTextSearch.Find(document.Text, query, caseSensitive, token) : previousResult!;
                var match = count ? previous ? result.Last : result.First
                    : EntityTextSearch.Navigate(document.Text, query, caseSensitive, currentOffset, previous, token);
                return (result, match);
            }, token);
            if (_disposed || token.IsCancellationRequested || !ReferenceEquals(_cancellation, cancellation)
                || !ReferenceEquals(_document, document) || _source.DocumentId != documentId) return;
            _result = work.result;
            _current = work.match;
            _index = count ? previous ? Math.Max(0, _result.Count - 1) : 0
                : _result.Count == 0 ? 0 : (_index + (previous ? _result.Count - 1 : 1)) % _result.Count;
            _source.FindBusy = false;
            if (_current is { } match)
            {
                int line = document.LineAtOffset(match.Offset);
                _source.ScrollLine = line;
                _source.ScrollColumn = match.Offset - document.LineOffset(line);
                _source.ScrollRevision++;
                _showWindow(Math.Max(0, line - 30));
            }
            RefreshHighlights();
            _publish();
        }
        catch (OperationCanceledException) when (cancellation.IsCancellationRequested) { }
        finally
        {
            if (ReferenceEquals(_cancellation, cancellation)) _cancellation = null;
            cancellation.Dispose();
        }
    }

    internal void RefreshHighlights()
    {
        _source.Matches = [];
        if (_source.FindBusy || _document is null || _result is null || _source.FindQuery.Length == 0) return;
        var highlights = new List<UiSourceText.Match>();
        bool limited = false;
        var comparison = _source.FindCaseSensitive ? StringComparison.Ordinal : StringComparison.OrdinalIgnoreCase;
        for (int index = 0; index < _source.Lines.Length && !limited; index++)
        {
            string line = _source.Lines[index];
            int position = 0;
            while (position <= line.Length - _source.FindQuery.Length)
            {
                int found = line.IndexOf(_source.FindQuery, position, comparison);
                if (found < 0) break;
                if (highlights.Count == MaximumVisibleHighlights) { limited = true; break; }
                int number = _source.FirstLine + index;
                int offset = _document.LineOffset(number) + found;
                highlights.Add(new(number, found, _source.FindQuery.Length, _current?.Offset == offset));
                position = found + 1;
            }
        }
        if (_current is { } current)
        {
            int line = _document.LineAtOffset(current.Offset);
            if (line >= _source.FirstLine && line < _source.FirstLine + _source.Lines.Length
                && !highlights.Any(match => match.Current))
                highlights.Add(new(line, current.Offset - _document.LineOffset(line), current.Length, true));
        }
        _source.Matches = highlights.ToArray();
        _source.FindStatus = _result.Count == 0 ? "No matches in the whole file."
            : $"{_index + 1:N0} / {_result.Count:N0} matches" + (limited ? " · visible highlights limited to 2,000; navigation covers every match." : "");
    }

    public void Dispose()
    {
        if (_disposed) return;
        _disposed = true;
        _source.FindRequested -= Request;
        Cancel();
        _document = null;
        _result = null;
        _current = null;
    }
}
