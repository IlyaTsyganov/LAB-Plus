using LabPlus;
using System.Text.Json;

internal static class TableSizingChecks
{
    internal static void SizingPreservesRowsAndRejectsRetiredInput()
    {
        using var form = new LabPlusForm();
        var table = new UiTable();
        table.Columns.Add(new UiTableColumn { HeaderText = "Name", MinimumWidth = 90 });
        table.Columns.Add(new UiTableColumn { HeaderText = "Hidden", Visible = false });
        table.Rows.Add("Original", "Private");
        form.Controls.Add(table);
        using var projection = new ScreenStateAdapter(form);
        var state = JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots))[0];
        string id = state.GetProperty("id").GetString()!;
        void Size(int column, int width) => projection.Dispatch(JsonSerializer.SerializeToElement(new
            { id, action = "table-column", column, width }));
        void Height(int height) => projection.Dispatch(JsonSerializer.SerializeToElement(new
            { id, action = "table-height", height }));
        if (state.GetProperty("resize").GetProperty("height").GetInt32() != table.ResizeHeight)
            throw new Exception("Ordinary tables do not expose height resizing.");
        table.Enabled = false;
        Size(0, -50); Height(int.MaxValue);
        if (table.Columns[0].UserWidth != 90 || table.ResizeHeight != UiTable.MaxResizeHeight)
            throw new Exception("Read-only layout resizing did not enforce limits.");
        Size(1, 200); Size(-1, 300); Size(int.MaxValue, 100);
        if (table.Columns[1].UserWidth is not null || table.Rows[0].Cells[0].Value?.ToString() != "Original")
            throw new Exception("Resizing touched hidden columns or table content.");
        Size(0, int.MaxValue);
        if (table.Columns[0].UserWidth != 2000) throw new Exception("Unbounded column width accepted.");
        form.Controls.Remove(table);
        Size(0, 100); Height(200);
        if (table.Columns[0].UserWidth != 2000 || table.ResizeHeight != UiTable.MaxResizeHeight)
            throw new Exception("Retired table accepted queued layout input.");
    }
}
