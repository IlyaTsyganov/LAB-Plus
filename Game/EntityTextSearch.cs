namespace LabPlus.Game;

public sealed record EntityTextMatch(int Offset, int Length);
public sealed record EntityTextSearchResult(int Count, EntityTextMatch? First, EntityTextMatch? Last);

// Literal source search, independent of the entity parser and the visible window.
public static class EntityTextSearch
{
    public const int MaximumQueryLength = 512;

    public static EntityTextSearchResult Find(string text, string query, bool caseSensitive, CancellationToken cancellation = default)
    {
        if (query.Length == 0) return new(0, null, null);
        if (query.Length > MaximumQueryLength) throw new ArgumentOutOfRangeException(nameof(query));
        int count = 0;
        int first = -1, last = -1;
        var comparison = caseSensitive ? StringComparison.Ordinal : StringComparison.OrdinalIgnoreCase;
        int position = 0;
        while (position <= text.Length - query.Length)
        {
            cancellation.ThrowIfCancellationRequested();
            // Bound each uncancellable IndexOf call, retaining enough overlap for
            // a match whose start is at the end of the chunk.
            int starts = Math.Min(65536, text.Length - query.Length - position + 1);
            int found = text.IndexOf(query, position, starts + query.Length - 1, comparison);
            if (found < 0)
            {
                position += starts;
                continue;
            }
            last = found;
            if (first < 0) first = found;
            count++;
            position = found + 1;
        }
        cancellation.ThrowIfCancellationRequested();
        return new(count, first < 0 ? null : new(first, query.Length), last < 0 ? null : new(last, query.Length));
    }

    public static EntityTextMatch? Navigate(string text, string query, bool caseSensitive, int current, bool previous,
        CancellationToken cancellation = default)
    {
        if (query.Length == 0 || query.Length > MaximumQueryLength || query.Length > text.Length) return null;
        var comparison = caseSensitive ? StringComparison.Ordinal : StringComparison.OrdinalIgnoreCase;
        current = Math.Clamp(current, -1, text.Length);
        int maximum = text.Length - query.Length;
        int ScanForward(int from, int through)
        {
            while (from <= through)
            {
                cancellation.ThrowIfCancellationRequested();
                int starts = Math.Min(65536, through - from + 1);
                int found = text.IndexOf(query, from, starts + query.Length - 1, comparison);
                if (found >= 0) return found;
                from += starts;
            }
            return -1;
        }
        int ScanBackward(int from, int through)
        {
            while (from >= through)
            {
                cancellation.ThrowIfCancellationRequested();
                int starts = Math.Min(65536, from - through + 1);
                int found = text.LastIndexOf(query, from + query.Length - 1, starts + query.Length - 1, comparison);
                if (found >= 0) return found;
                from -= starts;
            }
            return -1;
        }
        int offset;
        if (previous)
        {
            offset = ScanBackward(Math.Min(maximum, current - 1), 0);
            if (offset < 0) offset = ScanBackward(maximum, Math.Max(0, current));
        }
        else
        {
            offset = ScanForward(Math.Max(0, current + 1), maximum);
            if (offset < 0) offset = ScanForward(0, Math.Min(maximum, current));
        }
        cancellation.ThrowIfCancellationRequested();
        return offset < 0 ? null : new(offset, query.Length);
    }
}
