using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;
using LabPlus;

internal static class TaskbarWindowChecks
{
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;
    private const long AppWindow = 0x40000, ToolWindow = 0x80;
    [DllImport("user32.dll", EntryPoint = "GetWindowLongPtrW")] private static extern nint GetWindowLongPtr(nint window, int index);
    [DllImport("user32.dll")] private static extern nint GetWindow(nint window, uint command);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] private static extern int GetWindowText(nint window, StringBuilder text, int length);
    private static void Check(bool value, string message) { if (!value) throw new Exception(message); }
    private static IEnumerable<LabPlusForm> Screens => Application.OpenForms.OfType<WorkspaceHost>().Select(host => host.Screen).OfType<LabPlusForm>().Distinct();
    private static async Task Wait(Func<bool> ready)
    {
        var deadline = DateTime.UtcNow.AddSeconds(35);
        while (!ready() && DateTime.UtcNow < deadline) await Task.Delay(50);
        Check(ready(), "Expected production workspace lifecycle did not complete.");
    }
    private static async Task Ready(LabPlusForm screen)
    {
        await Wait(() => screen.Host is { Visible: true, Opacity: 1 } && screen.Workspace?.Ready.IsCompletedSuccessfully == true);
        Check(screen.Host!.Controls.Count == 1 && screen.Host.Controls[0] == screen.Host.Browser && screen.Host.FirstRevealWasReady,
            "Taskbar presentation exposed an unprepared or duplicate native control tree.");
        string state = await screen.Workspace!.Browser.ExecuteScriptAsync("document.readyState");
        Check(JsonSerializer.Deserialize<string>(state) == "complete", "Taskbar handle setup lost the prepared WebView document.");
    }
    private static object Observe(LabPlusForm screen)
    {
        var host = screen.Host!;
        long styles = GetWindowLongPtr(host.Handle, -20).ToInt64();
        var caption = new StringBuilder(512); GetWindowText(host.Handle, caption, caption.Capacity);
        Check(screen.ShowInTaskbar && host.ShowInTaskbar && host.Owner is null && GetWindow(host.Handle, 4) == 0,
            "A production nonmodal screen is not an independently owned taskbar window: " + screen.GetType().Name);
        Check((styles & AppWindow) != 0 && (styles & ToolWindow) == 0 && caption.ToString() == screen.Text && caption.Length > 0,
            "Native taskbar styles or caption do not describe the production screen: " + screen.GetType().Name);
        return new { screen = screen.GetType().Name, title = caption.ToString(), host.ShowInTaskbar, nativeOwner = GetWindow(host.Handle, 4).ToInt64(), styles, host.WasPrewarmed, host.FirstRevealWasReady };
    }
    internal static async Task Run(MainForm main, string directory, string output)
    {
        // No ShowInTaskbar or native Owner overrides: exercise production
        // constructors and MainForm's actual tool-opening/cache paths.
        await Ready(main);
        var evidence = new List<object> { Observe(main) };
        var open = typeof(MainForm).GetMethod("OpenResearchTool", Private)!;
        string[] names = ["Movement lab…", "Entity links…", "Level state: before / after…", "Active encounters…",
            "Finisher Visualizer…", "Invisible numbers…", "Research points…", "Research recorder"];
        var tools = new List<LabPlusForm>();
        foreach (string name in names)
        {
            var before = Screens.ToHashSet(); open.Invoke(main, [name]);
            await Wait(() => Screens.Any(screen => !before.Contains(screen)));
            var tool = Screens.Single(screen => !before.Contains(screen)); tools.Add(tool);
            await Ready(tool); evidence.Add(Observe(tool));
            Check(ReferenceEquals(tool.WindowOwner, main), "Native independence lost the tool's logical lifetime owner.");
        }
        var graph = tools.OfType<EntityGraphForm>().Single();
        FindActions(graph).Single(action => action.Text == "Entity file").PerformClick();
        await Wait(() => Screens.Any(screen => screen.GetType().Name == "EntityFileForm"));
        var entityFile = Screens.Single(screen => screen.GetType().Name == "EntityFileForm");
        await Ready(entityFile); evidence.Add(Observe(entityFile));
        Check(ReferenceEquals(entityFile.WindowOwner, graph), "The entity file window lost its graph lifetime parent.");
        var embedded = (PracticeSaveForm)typeof(MainForm).GetMethod("EnsurePracticeSaves", Private)!.Invoke(main, null)!;
        Check(!embedded.TopLevel && embedded.Host is null, "The embedded Saves screen created a standalone taskbar host.");
        var movement = tools.OfType<MovementLabForm>().Single();
        FindActions(movement).Single(action => action.Text == "Surface projections…").PerformClick();
        await Wait(() => Screens.OfType<SupportPlaneForm>().Any());
        var support = Screens.OfType<SupportPlaneForm>().Single(); await Ready(support); evidence.Add(Observe(support));
        var points = tools.OfType<ResearchPointsForm>().Single();
        typeof(ResearchPointsForm).GetMethod("OpenVault", Private)!.Invoke(points, null);
        await Wait(() => Screens.OfType<PracticeSaveForm>().Any(screen => screen.Host is not null));
        var vault = Screens.OfType<PracticeSaveForm>().Single(screen => screen.Host is not null); await Ready(vault); evidence.Add(Observe(vault));
        Check(ReferenceEquals(support.WindowOwner, movement) && ReferenceEquals(vault.WindowOwner, points), "Nested tools lost their actual parent cleanup relationship.");
        Check(tools.Select(tool => tool.Host!.Text).Distinct().Count() == tools.Count, "Tool captions cannot identify individual taskbar entries.");
        foreach (var host in Application.OpenForms.OfType<WorkspaceHost>().Where(host => host.Screen is null))
            Check(!host.ShowInTaskbar && host.Opacity == 0 && (GetWindowLongPtr(host.Handle, -20).ToInt64() & AppWindow) == 0,
                "An unbound prewarm pool host is visible as a taskbar application window.");
        var toolHost = movement.Host!;
        main.WindowState = FormWindowState.Minimized;
        Check(toolHost.Visible && toolHost.WindowState != FormWindowState.Minimized, "Minimizing the main window hid its independent tool.");
        main.Activate(); await Wait(() => main.WindowState != FormWindowState.Minimized);
        movement.WindowState = FormWindowState.Minimized;
        open.Invoke(main, ["Movement lab…"]); await Wait(() => movement.WindowState != FormWindowState.Minimized);
        Check(ReferenceEquals(toolHost, movement.Host), "Reopening a minimized tool created a duplicate window.");
        movement.WindowState = FormWindowState.Maximized; movement.WindowState = FormWindowState.Minimized; movement.Activate();
        await Wait(() => movement.WindowState == FormWindowState.Maximized); movement.WindowState = FormWindowState.Normal;
        string oldCaption = movement.Text; movement.Text += " — caption update";
        Check(movement.Host!.Text == movement.Text, "Changing a model caption did not update its native taskbar label."); movement.Text = oldCaption;
        var modalResult = new TaskCompletionSource<DialogResult>(TaskCreationOptions.RunContinuationsAsynchronously);
        WorkspaceMessageForm? dialog = null;
        WorkspaceWindows.Dispatch(() =>
        {
            try { using var prompt = new WorkspaceMessageForm("Taskbar modal fixture", "Taskbar modal", MessageBoxButtons.OKCancel); dialog = prompt; modalResult.SetResult(prompt.ShowDialog(main)); }
            catch (Exception error) { modalResult.SetException(error); }
        });
        await Wait(() => dialog?.Host is { Visible: true, Modal: true });
        Check(!dialog!.Host!.ShowInTaskbar && ReferenceEquals(dialog.Host.Owner, main.Host) &&
            GetWindow(dialog.Host.Handle, 4) == main.Handle && (GetWindowLongPtr(dialog.Host.Handle, -20).ToInt64() & AppWindow) == 0,
            "An owned modal prompt appeared as a separate taskbar window.");
        dialog.Close(); Check(await modalResult.Task.WaitAsync(TimeSpan.FromSeconds(10)) == DialogResult.Cancel && main.Host!.Enabled,
            "Closing a modal prompt changed cancel/owner re-enable semantics.");
        using var lifetime = new LabPlusForm { Text = "Logical owner fixture" };
        using var child = new LabPlusForm { Text = "Logical child fixture" };
        lifetime.Show(main); await Ready(lifetime); child.Show(lifetime); await Ready(child);
        bool cancelClose = true; lifetime.FormClosing += (_, e) => e.Cancel = cancelClose;
        lifetime.Close(); Check(!lifetime.IsDisposed && !child.IsDisposed && child.Host!.Visible, "A canceled parent close disposed an independent tool.");
        cancelClose = false; lifetime.Close(); Check(lifetime.IsDisposed && child.IsDisposed && child.Host!.IsDisposed, "Accepted parent closure leaked a child window.");
        using var preparingOwner = new LabPlusForm { Text = "Preparing owner fixture" };
        using var preparingChild = new LabPlusForm { Text = "Preparing child fixture" };
        preparingOwner.Show(main); await Ready(preparingOwner);
        int lateShown = 0;
        preparingChild.Shown += (_, _) => ++lateShown;
        preparingChild.Load += (_, _) => preparingOwner.Close();
        preparingChild.Show(preparingOwner);
        await Wait(() => preparingOwner.IsDisposed && preparingChild.IsDisposed && preparingChild.Host?.IsDisposed == true);
        Check(lateShown == 0, "A child window became visible after its logical owner closed during preparation.");
        await Capture(main, output, "taskbar-main"); await Capture(movement, output, "taskbar-movement");
        // Parent cleanup is model lifetime based, not HWND owner based.
        points.Close(); Check(vault.IsDisposed, "Closing research points leaked its independent archive window.");
        movement.Close(); Check(support.IsDisposed, "Closing movement lab leaked its independent support window.");
        graph.Close(); Check(entityFile.IsDisposed, "Closing Entity Links leaked its separate entity file window.");
        foreach (var tool in tools) if (!tool.IsDisposed) tool.Close();
        File.WriteAllText(Path.Combine(output, "taskbar-hosts.json"), JsonSerializer.Serialize(evidence, new JsonSerializerOptions { WriteIndented = true }));
        Console.WriteLine("PASS: production taskbar host styles/captions/owners, prepared pooled WebViews, independent minimize/restore, modal Cancel and logical-parent cleanup.");
    }
    private static IEnumerable<UiAction> FindActions(UiNode node) => node.Controls.SelectMany(child => (child is UiAction action ? new[] { action } : []).Concat(FindActions(child)));
    private static async Task Capture(LabPlusForm screen, string output, string name)
    {
        string result = await screen.Workspace!.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Page.captureScreenshot", "{\"format\":\"png\",\"fromSurface\":true}");
        using var json = JsonDocument.Parse(result);
        File.WriteAllBytes(Path.Combine(output, name + ".png"), Convert.FromBase64String(json.RootElement.GetProperty("data").GetString()!));
    }
}
