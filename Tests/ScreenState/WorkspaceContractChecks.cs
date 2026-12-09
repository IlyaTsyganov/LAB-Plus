using LabPlus;
using System.Text.Json;

internal static class WorkspaceContractChecks
{
    internal static void DefaultScreenPreservesProtocolAndCurrentRoots()
    {
        using var screen = new LabPlusForm { Text = "LAB Plus — Original caption" };
        using var projection = new ScreenStateAdapter(screen);
        Func<IEnumerable<UiNode>, object[]> project = projection.Snapshot;
        var old = new UiText { Text = "Original content" };
        screen.Controls.Add(old);

        var state = Snapshot(screen, project);
        Require(state.EnumerateObject().Select(property => property.Name).ToHashSet().SetEquals(
            ["appVersion", "title", "subtitle", "tool", "dialog", "compactDialog", "tree"]),
            "The standard window changed its browser state contract.");
        Require(state.GetProperty("title").GetString() == "Original caption" &&
            state.GetProperty("subtitle").GetString() == "" &&
            state.GetProperty("tool").GetString() == nameof(LabPlusForm) &&
            !state.GetProperty("dialog").GetBoolean() && !state.GetProperty("compactDialog").GetBoolean(),
            "The default window changed its caption, identity or dialog flags.");

        screen.Text = "LAB Plus — Updated caption";
        screen.Controls.Remove(old);
        screen.Controls.Add(new UiText { Text = "Replacement content" });
        state = Snapshot(screen, project);
        Require(state.GetProperty("title").GetString() == "Updated caption" &&
            state.GetProperty("tree").GetArrayLength() == 1 &&
            state.GetProperty("tree")[0].GetProperty("text").GetString() == "Replacement content",
            "The screen contract retained a previous caption or root collection.");
    }

    internal static void ScreenOverridesOwnStateAndActions()
    {
        using LabPlusForm screen = new CustomScreen();
        using var projection = new ScreenStateAdapter(screen);
        Func<IEnumerable<UiNode>, object[]> project = projection.Snapshot;

        screen.DispatchWorkspace(JsonSerializer.SerializeToElement(new { kind = "custom-action", value = "Changed by screen" }));
        var state = Snapshot(screen, project);
        Require(state.GetProperty("customValue").GetString() == "Changed by screen" &&
            state.GetProperty("tree")[0].GetProperty("text").GetString() == "Changed by screen",
            "A screen could not own its state and actions through the base contract.");
        Require(!state.TryGetProperty("title", out _), "The contract imposed a standard window schema on a custom screen.");
    }

    internal static void DialogMetadataTracksCaptionAndCompactState()
    {
        using var dialog = new WorkspaceMessageForm("Message", "LAB Plus — Initial dialog", MessageBoxButtons.OK);
        using var projection = new ScreenStateAdapter(dialog);
        Func<IEnumerable<UiNode>, object[]> project = projection.Snapshot;

        var before = Snapshot(dialog, project);
        Require(before.GetProperty("dialog").GetBoolean() && !before.GetProperty("compactDialog").GetBoolean(),
            "A regular message lost its dialog state.");
        dialog.Text = "LAB Plus — Updated dialog";
        dialog.Compact = true;
        var after = Snapshot(dialog, project);
        Require(after.GetProperty("title").GetString() == "Updated dialog" && after.GetProperty("compactDialog").GetBoolean(),
            "Dialog metadata was frozen before its caption or compact state changed.");
    }

    private static JsonElement Snapshot(LabPlusForm screen, Func<IEnumerable<UiNode>, object[]> project) =>
        JsonSerializer.SerializeToElement(screen.WorkspaceSnapshot(project), WorkspacePresenter.Json);

    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }

    private sealed class CustomScreen : LabPlusForm
    {
        private readonly UiText _value = new() { Text = "Initial value" };
        internal CustomScreen() => Controls.Add(_value);
        internal override object WorkspaceSnapshot(Func<IEnumerable<UiNode>, object[]> project) =>
            new { customValue = _value.Text, tree = project(Controls) };
        internal override void DispatchWorkspace(JsonElement message)
        {
            if (message.GetProperty("kind").GetString() == "custom-action")
                _value.Text = message.GetProperty("value").GetString() ?? "";
        }
    }
}
