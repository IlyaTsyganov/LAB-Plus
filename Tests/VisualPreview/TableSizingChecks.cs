using LabPlus;
using System.Text.Json;

internal static class TableSizingChecks
{
    internal static async Task Run(LabPlusForm owner)
    {
        using var form = new LabPlusForm { Text = "Table sizing checks", ClientSize = new(850, 740) };
        var table = new UiTable();
        table.Columns.Add(new UiTableColumn { HeaderText = "Entity name" });
        table.Columns.Add(new UiTableColumn { HeaderText = "Class" });
        for (int i = 0; i < 20; i++) table.Rows.Add("entity_" + i, "idTrigger");
        form.Controls.Add(table);
        form.Show(owner);
        var deadline = DateTime.UtcNow.AddSeconds(30);
        while (form.Workspace is null && DateTime.UtcNow < deadline) await Task.Delay(20);
        await form.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
        Task<string> Script(string code) => form.Workspace.Browser.ExecuteScriptAsync(code);
        async Task Sync() { form.Workspace.Publish(true); await Task.Delay(250); }
        await Sync();
        await Script("""
            globalThis.column = () => document.querySelector('[data-resize-column="0"]');
            globalThis.tableBefore = document.querySelector('th[data-column="0"]').getBoundingClientRect().width;
            column().focus(); column().dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}));
            """);
        await Sync();
        if (table.Columns[0].UserWidth is not > 64 || table.Columns[1].UserWidth is null)
            throw new Exception("Column keyboard sizing did not reach the model.");
        if (!JsonSerializer.Deserialize<bool>(await Script("Math.abs(document.querySelector('th[data-column=\"0\"]').getBoundingClientRect().width - tableBefore - 16) < 2")))
            throw new Exception("Column size did not survive the next browser snapshot.");
        int width = table.Columns[0].UserWidth!.Value;
        await Script("""
            (() => {
              const grip = column(), r = grip.getBoundingClientRect(), x = r.left + r.width / 2, y = r.top + 10;
              grip.dispatchEvent(new PointerEvent('pointerdown',{button:0,buttons:1,pointerId:77,clientX:x,clientY:y,bubbles:true}));
              window.dispatchEvent(new PointerEvent('pointermove',{buttons:1,pointerId:77,clientX:x+80,clientY:y,bubbles:true}));
              window.dispatchEvent(new PointerEvent('pointerup',{button:0,pointerId:77,clientX:x+80,clientY:y,bubbles:true}));
            })()
            """);
        await Sync();
        if (table.Columns[0].UserWidth != width + 80) throw new Exception("Column drag did not preserve the requested delta.");
        await Script("""
            (() => {
              const grip = column(), r = grip.getBoundingClientRect(), x = r.left + r.width / 2, y = r.top + 10;
              grip.dispatchEvent(new PointerEvent('pointerdown',{button:0,buttons:1,pointerId:79,clientX:x,clientY:y,bubbles:true}));
              window.dispatchEvent(new PointerEvent('pointerup',{button:0,pointerId:79,clientX:x+700,clientY:y,bubbles:true}));
            })()
            """);
        await Sync();
        if (table.Columns[0].UserWidth != width + 780
            || JsonSerializer.Deserialize<double>(await Script("document.querySelector('tbody td').getBoundingClientRect().width")) < width + 778)
            throw new Exception("Legacy cell width constraints prevented a wide user column.");
        table.ResizeColumn(0, width + 80);
        await Sync();
        int height = table.ResizeHeight;
        await Script("document.querySelector('.control-table-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}))");
        await Sync();
        if (table.ResizeHeight != height + 24) throw new Exception("Ordinary table height could not be resized.");
        table.Enabled = false;
        await Sync();
        if (!JsonSerializer.Deserialize<bool>(await Script("getComputedStyle(column()).pointerEvents==='auto' && getComputedStyle(document.querySelector('.control-table-grip')).pointerEvents==='auto'")))
            throw new Exception("Disabled content blocked pointer access to layout grips.");
        await Script("column().dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}))");
        await Sync();
        if (table.Columns[0].UserWidth != width + 96 || table.RowCount != 20 || table.Rows[0].Cells[0].Value?.ToString() != "entity_0")
            throw new Exception("Disabled table sizing changed content or lost the requested width.");
        await Script("column().focus(); column().dispatchEvent(new PointerEvent('pointerdown',{button:0,buttons:1,pointerId:78,clientX:100,clientY:100,bubbles:true}))");
        form.Controls.Remove(table);
        await Sync();
        await Script("window.dispatchEvent(new PointerEvent('pointerup',{button:0,pointerId:78,clientX:300,clientY:100,bubbles:true}))");
        await Sync();
        if (table.Columns[0].UserWidth != width + 96) throw new Exception("Retired drag changed a detached table.");
        form.Close();
        Console.WriteLine("PASS: all-table height, pointer/keyboard column sizing, disabled layout, retained widths and retired drag cleanup.");
    }
}
