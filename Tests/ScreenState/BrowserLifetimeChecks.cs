using LabPlus;
using System.Text.Json;

internal static class BrowserLifetimeChecks
{
    internal static void RetainedIdsFollowTheCompleteOwnerTree()
    {
        using var form = new LabPlusForm();
        using var adapter = new ScreenStateAdapter(form);
        var tabs = new UiTabs();
        var first = new UiTab();
        var second = new UiTab();
        var input = new UiInput { Text = "Retained input" };
        first.Controls.Add(input);
        tabs.TabPages.AddRange([first, second]);
        var tree = new UiTree();
        var branch = new UiTreeNode("Branch");
        var leaf = new UiTreeNode("Leaf");
        branch.Nodes.Add(leaf);
        branch.Expand();
        tree.Nodes.Add(branch);
        form.Controls.AddRange([tabs, tree]);

        var state = JsonSerializer.SerializeToElement(adapter.Snapshot(form.Controls));
        string inputId = state[0].GetProperty("children")[0].GetProperty("id").GetString()!;
        string leafId = state[1].GetProperty("nodes")[0].GetProperty("nodes")[0].GetProperty("id").GetString()!;
        string tabsId = state[0].GetProperty("id").GetString()!;

        input.Visible = false;
        tabs.SelectedIndex = 1;
        branch.Collapse();
        adapter.Snapshot(second.Controls);
        var retained = adapter.RetainedIds();
        Require(retained.Contains(inputId) && retained.Contains(leafId) && retained.Contains(tabsId),
            "Visibility, inactive tabs or a partial projection retired attached browser identities.");

        // No subsequent projection is required before publishing ownership.
        first.Controls.Remove(input);
        branch.Nodes.Clear();
        retained = adapter.RetainedIds();
        Require(!retained.Contains(inputId) && !retained.Contains(leafId) && retained.Contains(tabsId),
            "Ownership metadata retained controls or tree nodes removed since the last projection.");
        Require(retained.Distinct().Count() == retained.Length, "Ownership metadata contains duplicate identities.");

        adapter.Dispose();
        Require(adapter.RetainedIds().Length == 0, "A disposed adapter continued retaining browser identities.");
    }

    internal static void DisposedRootsArePrunedWithoutProjection()
    {
        using var form = new LabPlusForm();
        using var adapter = new ScreenStateAdapter(form);
        var panel = new UiStack();
        panel.Controls.Add(new UiInput { Text = "Temporary input" });
        form.Controls.Add(panel);
        adapter.Snapshot(form.Controls);
        Require(adapter.RetainedIds().Length == 2, "The fixture did not register its subtree.");
        panel.Dispose();
        Require(adapter.RetainedIds().Length == 0,
            "A screen that skipped projection retained a disposed subtree in its ownership metadata.");
    }

    private static void Require(bool condition, string message)
    {
        if (!condition) throw new Exception(message);
    }
}
