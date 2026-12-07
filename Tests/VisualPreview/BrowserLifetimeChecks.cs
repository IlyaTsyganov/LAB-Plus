using LabPlus;
using Microsoft.Web.WebView2.Core;
using System.Text.Json;

internal static class BrowserLifetimeChecks
{
    internal static async Task Run(LabPlusForm owner)
    {
        using var screen = new LifetimeForm { ShowInTaskbar = false };
        screen.Show(owner);
        await Wait(() => screen.Workspace is not null, "The lifetime screen did not bind its presenter.");
        await screen.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
        await Wait(() => screen.Host is { Visible: true, Opacity: 1, FirstRevealWasReady: true },
            "The lifetime screen was not presented.");

        var core = screen.Workspace.Browser.CoreWebView2;
        var received = new List<JsonElement>();
        void Record(object? sender, CoreWebView2WebMessageReceivedEventArgs message)
        {
            using var document = JsonDocument.Parse(message.WebMessageAsJson);
            received.Add(document.RootElement.Clone());
        }
        core.WebMessageReceived += Record;
        await Script(screen, InstallScheduler);
        try
        {
            await HiddenAndInactiveControlsKeepIdentity(screen);
            await RemovedControlsReleaseResources(screen, received);
            await ReparentedHiddenControlsReleaseTheirOldAncestors(screen);
            await ChurnAndProjectionFreePublication(screen);
            await AssertCollected(screen, "lifetimeChecks.retired",
                "A removed browser control or auxiliary datalist remains rooted after collection.");
            Console.WriteLine("PASS: browser control ownership: hidden/tab identity, combo cleanup, canceled debounce, retired control/tree/key input, drag disposal and DOM collection after churn.");
        }
        finally
        {
            await Script(screen, "lifetimeChecks.restore(); delete globalThis.lifetimeChecks;");
            core.WebMessageReceived -= Record;
            screen.Close();
        }
    }

    private static async Task HiddenAndInactiveControlsKeepIdentity(LifetimeForm screen)
    {
        await Script(screen, """
            lifetimeChecks.hidden = document.querySelector('[data-presentation=lifetime-hidden-input]');
            lifetimeChecks.hiddenList = document.getElementById(document.querySelector('[data-presentation=lifetime-hidden-combo]').getAttribute('list'));
            lifetimeChecks.tab = document.querySelector('[data-presentation=lifetime-tab-input]');
            lifetimeChecks.hidden.value = 'Edited while hidden';
            lifetimeChecks.hidden.dispatchEvent(new Event('input', { bubbles: true }));
            """);
        screen.Hidden.Visible = false;
        screen.Workspace!.Publish(true);
        await WaitBrowser(screen, "!document.querySelector('[data-presentation=lifetime-hidden-input]')",
            "The hidden panel stayed visible.");
        await Script(screen, "lifetimeChecks.fireCaptured();");
        await Barrier(screen);
        Require(screen.HiddenInput.Text == "Edited while hidden", "Hiding an attached input canceled its pending edit.");

        screen.Hidden.Visible = true;
        screen.Workspace.Publish(true);
        await WaitBrowser(screen,
            "document.querySelector('[data-presentation=lifetime-hidden-input]') === lifetimeChecks.hidden && " +
            "document.getElementById(document.querySelector('[data-presentation=lifetime-hidden-combo]')?.getAttribute('list')) === lifetimeChecks.hiddenList",
            "A hidden attached control or its datalist lost browser identity.");
        await Script(screen, "document.querySelector('[data-presentation=lifetime-tabs] .control-tab-nav').children[1].click();");
        await Wait(() => screen.Tabs.SelectedIndex == 1, "The second tab did not open.");
        await WaitBrowser(screen, "!document.querySelector('[data-presentation=lifetime-tab-input]')", "The inactive tab stayed visible.");
        await Script(screen, "document.querySelector('[data-presentation=lifetime-tabs] .control-tab-nav').children[0].click();");
        await WaitBrowser(screen, "document.querySelector('[data-presentation=lifetime-tab-input]') === lifetimeChecks.tab",
            "An inactive tab lost its cached input.");
    }

    private static async Task RemovedControlsReleaseResources(LifetimeForm screen, List<JsonElement> received)
    {
        var tree = JsonSerializer.SerializeToElement(screen.Workspace!.Projection.Snapshot([screen.Tree]));
        string leafId = tree[0].GetProperty("nodes")[0].GetProperty("nodes")[0].GetProperty("id").GetString()!;
        string[] oldIds = JsonSerializer.Deserialize<string[]>(await Script(screen, "lifetimeChecks.rememberCurrent()"))!;
        var oldInput = screen.Input;
        await Script(screen, """
            lifetimeChecks.oldInput = document.querySelector('[data-presentation=lifetime-input]');
            lifetimeChecks.oldList = document.getElementById(document.querySelector('[data-presentation=lifetime-combo]').getAttribute('list'));
            lifetimeChecks.oldTreeCheck = document.querySelector('[data-presentation=lifetime-tree] .tree-children input');
            lifetimeChecks.oldScroller = document.querySelector('[data-presentation=lifetime-table] .control-grid-table');
            lifetimeChecks.oldHeight = lifetimeChecks.oldScroller.style.height;
            lifetimeChecks.oldInput.value = 'Pending retired edit';
            lifetimeChecks.oldInput.dispatchEvent(new Event('input', { bubbles: true }));
            document.querySelector('[data-presentation=lifetime-table] .control-table-grip').dispatchEvent(
              new PointerEvent('pointerdown', { bubbles: true, button: 0, buttons: 1, pointerId: 10001, clientY: 100 }));
            """);
        screen.ReplaceControls();
        screen.Tree.Nodes[0].Nodes.Clear();
        screen.Workspace.Publish(true);
        await WaitBrowser(screen,
            "document.querySelector('[data-presentation=lifetime-input]') !== lifetimeChecks.oldInput && " +
            "document.querySelectorAll('datalist').length === 2",
            "Replacing a combo left its retired datalist in the document.");
        await Check(screen, "!lifetimeChecks.oldList.isConnected && lifetimeChecks.canceled.length > 0",
            "Retirement did not remove the combo sidecar or cancel its pending input timer.");

        int before = received.Count;
        await Script(screen, """
            lifetimeChecks.fireCaptured();
            lifetimeChecks.oldInput.value = 'Stale change';
            lifetimeChecks.oldInput.dispatchEvent(new Event('change', { bubbles: true }));
            document.body.append(lifetimeChecks.oldInput);
            lifetimeChecks.oldInput.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, key: 's', ctrlKey: true }));
            lifetimeChecks.oldInput.remove();
            lifetimeChecks.oldTreeCheck.checked = true;
            lifetimeChecks.oldTreeCheck.dispatchEvent(new Event('change', { bubbles: true }));
            window.dispatchEvent(new PointerEvent('pointermove', { buttons: 1, pointerId: 10001, clientY: 400 }));
            document.body.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, key: 's', ctrlKey: true }));
            """);
        await Barrier(screen);
        var retired = oldIds.Append(leafId).ToHashSet(StringComparer.Ordinal);
        Require(!received.Skip(before).Any(message =>
            message.TryGetProperty("id", out var id) && retired.Contains(id.GetString() ?? "")),
            "A retired control/tree/key callback still posted a browser action.");
        Require(oldInput.Text == "Input 0" && screen.FormShortcuts == 1,
            "Retirement changed an old model or disabled an ID-free form shortcut.");
        await Check(screen, "lifetimeChecks.oldScroller.style.height === lifetimeChecks.oldHeight",
            "A retired table retained its window-level drag handlers.");
        await Script(screen, """
            delete lifetimeChecks.oldInput;
            delete lifetimeChecks.oldList;
            delete lifetimeChecks.oldTreeCheck;
            delete lifetimeChecks.oldScroller;
            """);
    }

    private static async Task ReparentedHiddenControlsReleaseTheirOldAncestors(LifetimeForm screen)
    {
        var source = new UiStack { Presentation = "lifetime-old-parent" };
        var preserved = new UiStack { Presentation = "lifetime-preserved-panel" };
        preserved.Controls.Add(new UiInput { Text = "Preserved input", Presentation = "lifetime-preserved-input" });
        var sibling = new UiSelect { DropDownStyle = ComboBoxStyle.DropDown, Presentation = "lifetime-old-sibling" };
        sibling.Items.AddRange(["One", "Two"]);
        source.Controls.AddRange([preserved, sibling]);
        var target = new UiStack { Visible = false, Presentation = "lifetime-new-parent" };
        screen.Controls.AddRange([source, target]);
        screen.Workspace!.Publish(true);
        await WaitBrowser(screen, "!!document.querySelector('[data-presentation=lifetime-preserved-input]') && document.querySelectorAll('datalist').length === 3",
            "The reparenting fixture was not projected.");
        await Script(screen, """
            (() => {
              const parent = document.querySelector('[data-presentation=lifetime-old-parent]');
              const sibling = document.querySelector('[data-presentation=lifetime-old-sibling]');
              const list = document.getElementById(sibling.getAttribute('list'));
              lifetimeChecks.preservedPanel = document.querySelector('[data-presentation=lifetime-preserved-panel]');
              lifetimeChecks.preservedInput = document.querySelector('[data-presentation=lifetime-preserved-input]');
              lifetimeChecks.oldAncestors = [new WeakRef(parent), new WeakRef(sibling), new WeakRef(list)];
              lifetimeChecks.retired.push(...lifetimeChecks.oldAncestors);
            })();
            """);

        target.Controls.Add(preserved);
        screen.Controls.Remove(source);
        screen.Workspace.Publish(true);
        await WaitBrowser(screen, "!document.querySelector('[data-presentation=lifetime-old-parent]') && document.querySelectorAll('datalist').length === 2",
            "The removed parent or its combo sidecar remained in the visible document.");
        await Check(screen,
            "lifetimeChecks.preservedPanel.parentElement === null && lifetimeChecks.preservedInput.parentElement === lifetimeChecks.preservedPanel",
            "The preserved subtree still points to a retired parent or lost its internal hierarchy.");
        await AssertCollected(screen, "lifetimeChecks.oldAncestors",
            "A preserved hidden child still roots its retired DOM ancestor or siblings.");

        target.Visible = true;
        screen.Workspace.Publish(true);
        await WaitBrowser(screen,
            "document.querySelector('[data-presentation=lifetime-preserved-panel]') === lifetimeChecks.preservedPanel && " +
            "document.querySelector('[data-presentation=lifetime-preserved-input]') === lifetimeChecks.preservedInput && " +
            "lifetimeChecks.preservedInput.parentElement === lifetimeChecks.preservedPanel",
            "Reparenting a hidden subtree lost its DOM identities or internal hierarchy.");
    }

    private static async Task ChurnAndProjectionFreePublication(LifetimeForm screen)
    {
        for (int replacement = 0; replacement < 12; replacement++)
        {
            await Script(screen, "lifetimeChecks.rememberCurrent();");
            string previous = screen.Input.Text;
            screen.ReplaceControls();
            screen.Workspace!.Publish(true);
            await WaitBrowser(screen,
                "document.querySelector('[data-presentation=lifetime-input]')?.value !== " + JsonSerializer.Serialize(previous) +
                " && document.querySelectorAll('datalist').length === 2",
                "Control churn accumulated combo sidecars or failed to publish a replacement.");
        }

        await Script(screen, "lifetimeChecks.rememberCurrent();");
        screen.ProjectControls = false;
        screen.Workspace!.Publish(true);
        await WaitBrowser(screen, "document.getElementById('control-root').children.length === 0",
            "The custom snapshot did not stop projecting controls.");
        screen.RemoveReplaceableControls();
        // The form's JSON is unchanged. Ownership alone must trigger publication.
        screen.Workspace.Publish();
        await WaitBrowser(screen, "document.querySelectorAll('datalist').length === 1",
            "Skipping projection retained removed controls or hid an ownership-only state change.");
    }

    private static async Task AssertCollected(LifetimeForm screen, string references, string message)
    {
        var core = screen.Workspace!.Browser.CoreWebView2;
        // WeakRef keeps targets alive until the current JavaScript job ends.
        // Cross renderer frame boundaries before collecting, without polling deref.
        string frameResponse = await core.CallDevToolsProtocolMethodAsync("Runtime.evaluate", JsonSerializer.Serialize(new
        {
            expression = "new Promise(resolve => requestAnimationFrame(() => { document.documentElement.getBoundingClientRect(); requestAnimationFrame(() => resolve(true)); }))",
            awaitPromise = true,
            returnByValue = true
        })).WaitAsync(TimeSpan.FromSeconds(30));
        using (var frames = JsonDocument.Parse(frameResponse))
        {
            Require(!frames.RootElement.TryGetProperty("exceptionDetails", out _) &&
                frames.RootElement.GetProperty("result").GetProperty("value").ValueKind == JsonValueKind.True,
                "The renderer did not cross the requested frame boundaries: " + frameResponse);
        }
        await core.CallDevToolsProtocolMethodAsync("HeapProfiler.collectGarbage", "{}").WaitAsync(TimeSpan.FromSeconds(15));
        string retained = JsonSerializer.Serialize(screen.Workspace.Projection.RetainedIds());
        string alive = await Script(screen, """
            (() => {
              const retained = RETAINED_IDS;
              return REFERENCE_ARRAY.flatMap((reference, index) => {
                const node = reference.deref();
                if (!node) return [];
                const chain = [];
                for (let parent = node.parentElement; parent; parent = parent.parentElement) {
                  chain.push({ tag: parent.tagName, id: parent.dataset.control, presentation: parent.dataset.presentation });
                }
                const fixtureRoots = Object.entries(lifetimeChecks).filter(([, value]) =>
                  value instanceof Node && (value === node || value.contains(node) || node.contains(value))).map(([name]) => name);
                return [{ index, id: node.dataset.control || node.id, kind: node.dataset.kind,
                  tag: node.tagName, presentation: node.dataset.presentation, connected: node.isConnected,
                  retained: retained.includes(node.dataset.control), chain, fixtureRoots }];
              });
            })()
            """.Replace("RETAINED_IDS", retained, StringComparison.Ordinal).Replace("REFERENCE_ARRAY", references, StringComparison.Ordinal));
        Require(alive == "[]", message + " Alive references: " + alive);
    }

    private static async Task Barrier(LifetimeForm screen)
    {
        int before = screen.Barriers;
        await Script(screen, "chrome.webview.postMessage({kind:'lifetime-barrier'});");
        await Wait(() => screen.Barriers > before, "Queued browser messages did not reach the screen.");
    }

    private static Task<string> Script(LabPlusForm screen, string script) => screen.Workspace!.Browser.ExecuteScriptAsync(script);

    private static async Task Check(LabPlusForm screen, string expression, string message)
    {
        Require(JsonSerializer.Deserialize<bool>(await Script(screen, expression)), message);
    }

    private static async Task Wait(Func<bool> ready, string message)
    {
        for (int attempt = 0; attempt < 600; attempt++)
        {
            if (ready()) return;
            await Task.Delay(50);
        }
        throw new TimeoutException(message);
    }

    private static async Task WaitBrowser(LabPlusForm screen, string expression, string message)
    {
        for (int attempt = 0; attempt < 600; attempt++)
        {
            if (JsonSerializer.Deserialize<bool>(await Script(screen, expression))) return;
            await Task.Delay(50);
        }
        throw new TimeoutException(message);
    }

    private static void Require(bool condition, string message)
    {
        if (!condition) throw new Exception(message);
    }

    // Intercept only input's 70 ms scheduler. Canceled callbacks can be replayed
    // after retirement to cover a callback already queued by the browser.
    private const string InstallScheduler = """
        (() => {
          const originalSet = window.setTimeout;
          const originalClear = window.clearTimeout;
          const tasks = new Map();
          let next = -1;
          const checks = {
            retired: [],
            canceled: [],
            fireCaptured() {
              const callbacks = [...tasks.values()];
              tasks.clear();
              for (const callback of callbacks) callback();
            },
            rememberCurrent() {
              const input = document.querySelector('[data-presentation=lifetime-input]');
              const combo = document.querySelector('[data-presentation=lifetime-combo]');
              const table = document.querySelector('[data-presentation=lifetime-table]');
              const list = document.getElementById(combo.getAttribute('list'));
              for (const node of [input, combo, table, list]) this.retired.push(new WeakRef(node));
              return [input.dataset.control, combo.dataset.control, table.dataset.control];
            },
            restore() {
              tasks.clear();
              window.setTimeout = originalSet;
              window.clearTimeout = originalClear;
            }
          };
          window.setTimeout = function(callback, delay, ...args) {
            if (delay !== 70) return originalSet.call(window, callback, delay, ...args);
            const id = next--;
            tasks.set(id, () => callback(...args));
            return id;
          };
          window.clearTimeout = function(id) {
            if (tasks.has(id)) checks.canceled.push(id);
            else originalClear.call(window, id);
          };
          globalThis.lifetimeChecks = checks;
        })();
        """;

    private sealed class LifetimeForm : LabPlusForm
    {
        private readonly UiStack _replaceable = new();
        private int _generation;
        internal UiStack Hidden { get; } = new();
        internal UiInput HiddenInput { get; } = new() { Text = "Hidden input", Presentation = "lifetime-hidden-input" };
        internal UiTabs Tabs { get; } = new() { Presentation = "lifetime-tabs" };
        internal UiTree Tree { get; } = new() { CheckBoxes = true, Presentation = "lifetime-tree" };
        internal UiInput Input { get; private set; } = null!;
        internal int Barriers { get; private set; }
        internal int FormShortcuts { get; private set; }
        internal bool ProjectControls { get; set; } = true;

        internal LifetimeForm()
        {
            Text = "Browser ownership fixture";
            ClientSize = new Size(800, 740);
            Hidden.Controls.AddRange([HiddenInput, Combo("lifetime-hidden-combo")]);
            var first = new UiTab { Text = "First" };
            var second = new UiTab { Text = "Second" };
            first.Controls.Add(new UiInput { Text = "Tab input", Presentation = "lifetime-tab-input" });
            second.Controls.Add(new UiText { Text = "Second tab" });
            Tabs.TabPages.AddRange([first, second]);
            var branch = new UiTreeNode("Branch");
            branch.Nodes.Add(new UiTreeNode("Leaf"));
            branch.Expand();
            Tree.Nodes.Add(branch);
            Controls.AddRange([Hidden, Tabs, Tree, _replaceable]);
            ReplaceControls();
            KeyDown += (_, args) =>
            {
                if (args.Control && args.KeyCode == Keys.S) FormShortcuts++;
            };
        }

        internal void ReplaceControls()
        {
            _replaceable.Controls.Clear();
            Input = new UiInput { Text = "Input " + _generation++, Presentation = "lifetime-input" };
            var table = new UiTable { ResizableHeight = true, Presentation = "lifetime-table" };
            table.Columns.Add(new UiTableColumn { HeaderText = "Value" });
            table.RowCount = 1;
            table.Rows[0].Cells[0].Value = "Fixture row";
            _replaceable.Controls.AddRange([Input, Combo("lifetime-combo"), table]);
        }

        internal void RemoveReplaceableControls() => _replaceable.Controls.Clear();

        internal override object WorkspaceSnapshot(Func<IEnumerable<UiNode>, object[]> project) =>
            base.WorkspaceSnapshot(ProjectControls ? project : static _ => []);

        internal override void DispatchWorkspace(JsonElement message)
        {
            if (message.GetProperty("kind").GetString() == "lifetime-barrier") Barriers++;
        }

        private static UiSelect Combo(string presentation)
        {
            var combo = new UiSelect { DropDownStyle = ComboBoxStyle.DropDown, Presentation = presentation };
            combo.Items.AddRange(["One", "Two"]);
            return combo;
        }
    }
}
