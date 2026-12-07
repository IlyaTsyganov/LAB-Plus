using LabPlus;
using LabPlus.Game;
using System.Globalization;

internal static class PracticeSaveListChecks
{
    internal static void FiltersAccountCategoryAndSearch()
    {
        PracticeSave[] saves =
        [
            Save("landing", "Landing Pad", "Routes", "Exultia", "GAME-AUTOSAVE0", 10),
            Save("other", "Other", "Practice", "ARC Complex", "GAME-AUTOSAVE1", 20),
            Save("foreign", "Landing Pad", "Routes", "Exultia", "GAME-AUTOSAVE0", 30) with { Account = "foreign" }
        ];

        ExpectIds(PracticeSaveListProjection.Filter(saves, "owner", PracticeSaveLibrary.All, ""), "landing", "other");
        ExpectIds(PracticeSaveListProjection.Filter(saves, null, PracticeSaveLibrary.All, ""));
        ExpectIds(PracticeSaveListProjection.Filter(saves, "missing", PracticeSaveLibrary.All, ""));
        ExpectIds(PracticeSaveListProjection.Filter(saves, "owner", "rOuTeS", ""), "landing");
        ExpectIds(PracticeSaveListProjection.Filter(saves, "owner", PracticeSaveLibrary.All, " PAD "), "landing");
        ExpectIds(PracticeSaveListProjection.Filter(saves, "owner", PracticeSaveLibrary.All, "PRACTICE"), "other");
        ExpectIds(PracticeSaveListProjection.Filter(saves, "owner", PracticeSaveLibrary.All, "arc"), "other");
        ExpectIds(PracticeSaveListProjection.Filter(saves, "owner", "Routes", "ARC"));
        ExpectIds(PracticeSaveListProjection.Filter(saves, "owner", PracticeSaveLibrary.All, "unknown"));
    }

    internal static void SortingPreservesManualOrderAndStableTies()
    {
        CultureInfo previous = CultureInfo.CurrentCulture;
        try
        {
            CultureInfo.CurrentCulture = CultureInfo.GetCultureInfo("en-US");
            PracticeSave[] manual =
            [
                Save("a", "Route", "Route", "Map", "DLC2-AUTOSAVE6", 30),
                Save("b", "route", "Route", "Map", "GAME-AUTOSAVE0", 10),
                Save("c", "Beta", "Route", "Map", "GAME-AUTOSAVE1", 10),
                Save("d", "Alpha", "Route", "Map", "DLC1-AUTOSAVE3", 20)
            ];
            ExpectIds(PracticeSaveListProjection.Sort(manual, -1, false), "a", "b", "c", "d");
            ExpectIds(PracticeSaveListProjection.Sort(manual, -1, true), "a", "b", "c", "d");
            ExpectIds(PracticeSaveListProjection.Sort(manual, 0, false), "d", "c", "a", "b");
            ExpectIds(PracticeSaveListProjection.Sort(manual, 0, true), "a", "b", "c", "d");
            ExpectIds(PracticeSaveListProjection.Sort(manual, 1, false), "b", "c", "d", "a");
            ExpectIds(PracticeSaveListProjection.Sort(manual, 1, true), "a", "d", "b", "c");
            ExpectIds(PracticeSaveListProjection.Sort(manual, 2, false), "b", "c", "d", "a");
            ExpectIds(PracticeSaveListProjection.Sort(manual, 2, true), "a", "d", "b", "c");
            ExpectIds(manual, "a", "b", "c", "d");

            CultureInfo.CurrentCulture = CultureInfo.GetCultureInfo("de-DE");
            PracticeSave[] accented =
            [
                manual[0] with { Id = "zed", Name = "Zed" },
                manual[1] with { Id = "accent", Name = "Änne" }
            ];
            ExpectIds(PracticeSaveListProjection.Sort(accented, 0, false), "accent", "zed");
        }
        finally
        {
            CultureInfo.CurrentCulture = previous;
        }
    }

    internal static void SelectionFollowsIdsAndDropsInvisibleRows()
    {
        PracticeSave[] saves =
        [
            Save("first", "Same name", "Routes", "Exultia", "GAME-AUTOSAVE0", 10),
            Save("chosen", "Same name", "Practice", "ARC Complex", "GAME-AUTOSAVE1", 20),
            Save("last", "Last", "Routes", "Exultia", "GAME-AUTOSAVE2", 30)
        ];
        var selected = new HashSet<string> { "chosen", "missing" };
        ExpectIndices(saves, selected, 1);
        var sorted = PracticeSaveListProjection.Sort(saves, 0, false);
        ExpectIndices(sorted, selected, 2);
        ExpectIndices([saves[2], saves[0]], selected);

        var filtered = PracticeSaveListProjection.Filter(saves, "owner", "Routes", "").ToArray();
        ExpectIndices(filtered, selected);
        // As in the form, the next publication starts from currently selected rows,
        // not a retained selection of archives hidden by the previous filter.
        var currentSelection = PracticeSaveListProjection.SelectedIndices(filtered, selected)
            .Select(index => filtered[index].Id).ToHashSet();
        ExpectIndices(saves, currentSelection);
        if (!selected.SetEquals(["chosen", "missing"]))
            throw new Exception("Projection changed the caller's selection.");
    }

    // Metadata-only fixtures: no archive, process or save-folder access is needed.
    private static PracticeSave Save(string id, string name, string category, string map, string slot, long captured) =>
        new("LABPLUS_PRACTICE_SAVE_V1", id, name, category, map, "Live checkpoint copy; 1.1", captured, "owner", slot, false, []);

    private static void ExpectIds(IEnumerable<PracticeSave> saves, params string[] expected)
    {
        string[] actual = saves.Select(save => save.Id).ToArray();
        if (!actual.SequenceEqual(expected))
            throw new Exception($"Expected checkpoint IDs [{string.Join(", ", expected)}], got [{string.Join(", ", actual)}].");
    }

    private static void ExpectIndices(IReadOnlyList<PracticeSave> visible, ISet<string> selected, params int[] expected)
    {
        int[] actual = PracticeSaveListProjection.SelectedIndices(visible, selected).ToArray();
        if (!actual.SequenceEqual(expected))
            throw new Exception($"Expected selection [{string.Join(", ", expected)}], got [{string.Join(", ", actual)}].");
    }
}
