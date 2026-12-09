using LabPlus;
using System.Drawing;
using System.Text.Json;

internal static class ProjectionPolicyChecks
{
    internal static void LongTextFollowsOwningScreenPolicy()
    {
        using var owner = new LabPlusForm();
        using var nested = new PolicyScreen { Visible = true, CollapseLongText = false };
        using var font = LabPlusTheme.Ui(9.5f);
        var outerNotes = new UiText { Text = new string('a', 221), Font = font };
        var innerNotes = new UiText { Text = new string('b', 221), Font = font };
        var shortNotes = new UiText { Text = new string('c', 220), Font = font };
        var largeNotes = new UiText { Text = new string('d', 221) };
        nested.Controls.Add(innerNotes);
        owner.Controls.AddRange([outerNotes, nested, shortNotes, largeNotes]);
        using var projection = new ScreenStateAdapter(owner);

        var before = Snapshot(projection);
        Require(Find(before, outerNotes.Text).GetProperty("collapsible").GetBoolean(),
            "The default screen no longer collapses small long notes.");
        Require(!Find(before, innerNotes.Text).GetProperty("collapsible").GetBoolean(),
            "An embedded screen could not keep its own long guidance visible.");
        Require(!Find(before, shortNotes.Text).GetProperty("collapsible").GetBoolean()
            && !Find(before, largeNotes.Text).GetProperty("collapsible").GetBoolean(),
            "The existing text-length or font-size collapse threshold changed.");

        nested.CollapseLongText = true;
        var after = Snapshot(projection);
        Require(Find(after, innerNotes.Text).GetProperty("collapsible").GetBoolean()
            && Find(after, innerNotes.Text).GetProperty("id").GetString()
                == Find(before, innerNotes.Text).GetProperty("id").GetString(),
            "A screen policy update was ignored or replaced the control identity.");
    }

    internal static void PlotsOwnLayoutAndPreserveCaptureOrder()
    {
        using var screen = new LabPlusForm();
        (UiPlot Plot, Size Expected)[] plots = [
            (new MotionPlot(), new(420, 300)),
            (new EntityGraphCanvas(), new(420, 420)),
            (new PlaneProjection("XY"), new(340, 280)),
            (new CustomLayoutPlot(), new(250, 160))
        ];
        for (int i = 0; i < plots.Length; i++)
        {
            plots[i].Plot.Text = "Plot " + i;
            plots[i].Plot.Size = new(420, 420);
            screen.Controls.Add(plots[i].Plot);
        }
        using var projection = new ScreenStateAdapter(screen);

        var first = Snapshot(projection);
        foreach (var (plot, expected) in plots)
        {
            var state = Find(first, plot.Text);
            Require(state.GetProperty("kind").GetString() == "canvas"
                && state.GetProperty("width").GetInt32() == 420
                && state.GetProperty("height").GetInt32() == 420,
                "A plot changed the dimensions captured before browser layout was applied.");
            Require(plot.Size == expected && plot.MaximumSize == new Size(0, plot.BrowserLayout.MaximumHeight)
                && ImageSize(state) == expected,
                "A plot's browser layout did not govern its rendered image dimensions.");
        }

        var second = Snapshot(projection);
        foreach (var (plot, expected) in plots)
        {
            var state = Find(second, plot.Text);
            Require(state.GetProperty("width").GetInt32() == expected.Width
                && state.GetProperty("height").GetInt32() == expected.Height
                && state.GetProperty("id").GetString() == Find(first, plot.Text).GetProperty("id").GetString(),
                "A later plot capture lost its applied dimensions or stable identity.");
        }
        Require(Find(second, "Fit graph").GetProperty("kind").GetString() == "button",
            "The graph's embedded browser action disappeared from its plot projection.");
    }

    internal static void UnknownPlotsReceiveValidatedPointerInput()
    {
        using var screen = new LabPlusForm();
        var standard = new PointerPlot { Text = "Standard pointer plot", Size = new(100, 80) };
        var custom = new CustomPointerPlot { Text = "Custom pointer plot", Size = new(100, 80) };
        screen.Controls.AddRange([standard, custom]);
        using var projection = new ScreenStateAdapter(screen);
        var state = Snapshot(projection);
        MouseInput[] expected = [
            new("down", MouseButtons.Right, 1, 0, 79, 1920),
            new("move", MouseButtons.Left, 0, 50, 20, 0),
            new("up", MouseButtons.Left, 0, 99, 0, -1920),
            new("click", MouseButtons.None, 1, 20, 24, -120),
            new("wheel", MouseButtons.None, 0, 80, 32, 120)
        ];
        foreach (var plot in new[] { standard, custom })
        {
            string id = Find(state, plot.Text).GetProperty("id").GetString()!;
            Send("down", -.5, 2, 2, 5000);
            projection.Dispatch(JsonSerializer.SerializeToElement(new
                { id, action = "mouse", phase = "move", x = .506, y = .259, button = 1 }));
            Send("up", 1, 0, 1, -9999);
            Send("click", .2, .3, 5, -120);
            Send("wheel", .8, .4, 0, 120);
            Require(plot.Input.SequenceEqual(expected),
                "An unknown plot lost a pointer phase, coordinate clamp, button mapping or wheel limit.");
            Snapshot(projection);
            Require(plot.Paints == 2, "Validated pointer input did not invalidate the cached plot image.");
            int paints = plot.Paints;

            // Invalid phases have no coordinate fields: validation must stop before decoding them.
            projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "mouse", phase = "unknown" }));
            Snapshot(projection);
            Require(plot.Input.Count == expected.Length && plot.Paints == paints,
                "An unknown pointer phase reached the plot or dirtied its image.");
            plot.Enabled = false;
            Send("down", .5, .5, 1, 0);
            screen.Controls.Remove(plot);
            Send("down", .5, .5, 1, 0);
            Require(plot.Input.Count == expected.Length, "Disabled or detached plots still received pointer input.");

            void Send(string phase, double x, double y, int button, int delta) =>
                projection.Dispatch(JsonSerializer.SerializeToElement(new { id, action = "mouse", phase, x, y, button, delta }));
        }
        Require(custom.BrowserCalls == expected.Length, "The adapter bypassed a plot's browser-input override.");
        standard.Dispose();
        custom.Dispose();
    }

    internal static void DialogKeyboardHandlingFollowsMetadata()
    {
        using var screen = new PolicyScreen { IsDialog = true };
        var input = new UiInput();
        var accept = new UiAction();
        var cancel = new UiAction();
        int accepted = 0, canceled = 0, inputKeys = 0, formKeys = 0;
        accept.Click += (_, _) => accepted++;
        cancel.Click += (_, _) => canceled++;
        input.KeyDown += (_, _) => inputKeys++;
        screen.KeyDown += (_, _) => formKeys++;
        screen.Controls.AddRange([input, accept, cancel]);
        screen.AcceptButton = accept;
        screen.CancelButton = cancel;
        using var projection = new ScreenStateAdapter(screen);
        string id = Snapshot(projection)[0].GetProperty("id").GetString()!;
        void Key(string key) => projection.Key(JsonSerializer.SerializeToElement(new { id, key }));

        Key("Enter");
        Require(accepted == 1 && inputKeys == 0 && formKeys == 0,
            "An unknown dialog did not route Enter exclusively to its accept action.");
        screen.AcceptButton = null;
        Key("Enter");
        screen.AcceptButton = accept;
        accept.Enabled = false;
        Key("Enter");
        Require(accepted == 1 && inputKeys == 0 && formKeys == 0,
            "A missing or disabled dialog accept action fell through to another key handler.");

        accept.Enabled = true;
        screen.IsDialog = false;
        Key("Enter");
        Key("Escape");
        Require(accepted == 1 && canceled == 1 && inputKeys == 1 && formKeys == 1,
            "Ordinary screen Enter or the existing Escape/cancel behavior changed.");

        using var message = new WorkspaceMessageForm("Message", "Known dialog", MessageBoxButtons.OKCancel);
        using var messageProjection = new ScreenStateAdapter(message);
        messageProjection.Key(JsonSerializer.SerializeToElement(new { id = "", key = "Enter" }));
        Require(message.DialogResult == DialogResult.OK, "The existing message dialog lost its Enter accept result.");
    }

    private static JsonElement Snapshot(ScreenStateAdapter projection) =>
        JsonSerializer.SerializeToElement(projection.Snapshot(projection.Roots));

    private static JsonElement Find(JsonElement value, string text)
    {
        foreach (var node in value.EnumerateArray())
        {
            if (node.GetProperty("text").GetString() == text) return node;
            foreach (string children in new[] { "children", "actions" })
            {
                if (node.TryGetProperty(children, out var nested))
                {
                    var found = Find(nested, text);
                    if (found.ValueKind != JsonValueKind.Undefined) return found;
                }
            }
        }
        return default;
    }

    private static Size ImageSize(JsonElement state)
    {
        string image = state.GetProperty("image").GetString()!;
        using var stream = new MemoryStream(Convert.FromBase64String(image[(image.IndexOf(',') + 1)..]));
        if (image.StartsWith("data:image/svg+xml;", StringComparison.Ordinal))
        {
            var svg = System.Xml.Linq.XDocument.Load(stream).Root!;
            Require(!svg.Descendants().Any(node => node.Name.LocalName == "image"), "Graph SVG contains an embedded raster image.");
            return new Size((int)svg.Attribute("width")!, (int)svg.Attribute("height")!);
        }
        using var bitmap = Image.FromStream(stream);
        return bitmap.Size;
    }

    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }

    private sealed class PolicyScreen : LabPlusForm
    {
        internal bool CollapseLongText { get; set; } = true;
        internal bool IsDialog { get; set; }
        internal override WorkspaceScreenDescription WorkspaceDescription =>
            new("Unknown policy screen", Dialog: IsDialog, CollapseLongText: CollapseLongText);
    }

    private sealed class CustomLayoutPlot : UiPlot
    {
        internal override UiPlotLayout BrowserLayout => new(250, 160);
    }

    private record MouseInput(string Phase, MouseButtons Button, int Clicks, int X, int Y, int Delta);

    private class PointerPlot : UiPlot
    {
        internal List<MouseInput> Input { get; } = [];
        internal int Paints { get; private set; }
        protected override void OnPaint(PaintEventArgs e) => Paints++;
        protected override void OnMouseDown(MouseEventArgs e) => Record("down", e);
        protected override void OnMouseMove(MouseEventArgs e) => Record("move", e);
        protected override void OnMouseUp(MouseEventArgs e) => Record("up", e);
        protected override void OnMouseClick(MouseEventArgs e) => Record("click", e);
        protected override void OnMouseWheel(MouseEventArgs e) => Record("wheel", e);
        private void Record(string phase, MouseEventArgs e) => Input.Add(new(phase, e.Button, e.Clicks, e.X, e.Y, e.Delta));
    }

    private sealed class CustomPointerPlot : PointerPlot
    {
        internal int BrowserCalls { get; private set; }
        internal override void BrowserMouse(string phase, MouseEventArgs e)
        {
            BrowserCalls++;
            base.BrowserMouse(phase, e);
        }
    }
}
