using LabPlus.Game;

namespace LabPlus;

// List presentation only. The form owns the rows and selection; the library
// supplies manual order between filtering and the optional column sort.
internal static class PracticeSaveListProjection
{
    internal static IEnumerable<PracticeSave> Filter(IEnumerable<PracticeSave> saves,
        string? account, string category, string search)
    {
        string query = search.Trim();
        return saves.Where(save => save.Account == account &&
            (category == PracticeSaveLibrary.All || save.Category.Equals(category, StringComparison.OrdinalIgnoreCase)) &&
            $"{save.Name} {save.Category} {save.Map}".Contains(query, StringComparison.OrdinalIgnoreCase));
    }

    internal static List<PracticeSave> Sort(IReadOnlyList<PracticeSave> ordered,
        int column, bool descending)
    {
        IEnumerable<PracticeSave> sorted = column switch
        {
            0 => SortBy(save => save.Name, StringComparer.CurrentCultureIgnoreCase),
            1 => SortBy(save => PracticeSaveSource.Campaign(save.SourceSlot), StringComparer.CurrentCultureIgnoreCase),
            2 => SortBy(save => save.Captured, Comparer<long>.Default),
            _ => ordered
        };
        return sorted.ToList();

        // LINQ's stable ordering preserves the supplied manual order for ties.
        IOrderedEnumerable<PracticeSave> SortBy<T>(Func<PracticeSave, T> key, IComparer<T> comparer) =>
            descending ? ordered.OrderByDescending(key, comparer) : ordered.OrderBy(key, comparer);
    }

    internal static IEnumerable<int> SelectedIndices(IReadOnlyList<PracticeSave> visible, ISet<string> selectedIds) =>
        Enumerable.Range(0, visible.Count).Where(index => selectedIds.Contains(visible[index].Id));
}
