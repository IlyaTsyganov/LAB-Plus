namespace LabPlus;

internal sealed record EncounterTriggerRow(string Key, string Role, string Name, string ClassName, string Identity,
    string ReferenceField, string SourceStatus, string Geometry, string Status, bool CanShow, bool SourceAvailable, bool Fresh = true);

internal sealed class UiEncounterTriggers : UiNode
{
    internal string Context { get; private set; } = Guid.NewGuid().ToString("N");
    internal IReadOnlyList<EncounterTriggerRow> Rows { get; private set; } = [];
    internal string Selected { get; private set; } = "";
    internal string Status { get; set; } = "Waiting for verified trigger relationships.";
    internal string WorldStatus { get; set; } = "No world highlight selected.";
    internal bool CanClear { get; set; }
    internal bool CanInspect { get; set; }
    internal event Action<string, string>? Requested;
    internal EncounterTriggerRow? SelectedRow => Rows.FirstOrDefault(row => row.Key == Selected);

    internal void Reset()
    {
        Context = Guid.NewGuid().ToString("N");
        Rows = [];
        Selected = "";
        CanClear = CanInspect = false;
        WorldStatus = "No world highlight selected.";
        Status = "Waiting for verified trigger relationships.";
    }

    internal void SetRows(IReadOnlyList<EncounterTriggerRow> rows)
    {
        Rows = rows;
        if (!rows.Any(row => row.Key == Selected)) Selected = rows.FirstOrDefault()?.Key ?? "";
    }

    internal void Input(string context, string operation, string key)
    {
        if (IsDisposed || !Enabled || context != Context) return;
        if (operation == "select" && Rows.Any(row => row.Key == key)) { Selected = key; Requested?.Invoke(operation, key); }
        else if (operation == "show" && Selected == key && SelectedRow?.CanShow == true) Requested?.Invoke(operation, key);
        else if (operation == "source" && Selected == key && SelectedRow?.SourceAvailable == true) Requested?.Invoke(operation, key);
        else if (operation == "clear" && CanClear) Requested?.Invoke(operation, "");
        else if (operation == "inspect" && CanInspect) Requested?.Invoke(operation, "");
    }
}
