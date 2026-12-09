using LabPlus;
using Microsoft.Web.WebView2.Core;
using System.ComponentModel;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text.Json;

internal static class EntitySourceChecks
{
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;
    internal static async Task Run(LabPlusForm owner, string outputDirectory)
    {
        await GraphViewportChecks.Run(owner, outputDirectory);
        string fixture = Path.Combine(outputDirectory, "entity-source-fixture-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(fixture);
        CheckAtomicSnapshotPublication(fixture);
        string installation = Path.Combine(fixture, "first"), map = "game/sp/test/test", identity = "100:200";
        string executable = Path.Combine(installation, "DOOMEternalx64vk.exe");
        string SourcePath(string root, string level) => Path.Combine(root, "overrides", "maps", level.Replace('/', Path.DirectorySeparatorChar) + ".entities");
        string source = "Version 7\nHierarchyVersion 1\nentity {\n entityDef exact_trigger {\n class = \"idTrigger\";\n edit = { target = \"later_entity\"; text = \"<script>globalThis.sourceInjected=true</script>\"; }\n }\n}\n"
            + string.Concat(Enumerable.Range(0, 700).Select(index => "// raw line " + index + "\n"))
            + "entity {\n entityDef later_entity {\n class = \"idEncounterManager\";\n }\n}\n";
        string original = SourcePath(installation, map);
        Directory.CreateDirectory(Path.GetDirectoryName(original)!);
        File.WriteAllText(original, source);
        // EntityGraphForm binds before Show. A fast read can therefore finish
        // before the source's first browser projection and DOM attachment.
        using (var preloaded = new EntityFileForm())
        {
            preloaded.Bind(new(executable, 1234, map, identity,
                new LabPlus.Game.EntityGraphNode("101:3", "later_entity", "idEncounterManager", "Encounter"), false, false));
            var viewport = Descendants(preloaded).OfType<UiSourceText>().Single();
            await Wait(() => viewport.TotalLines > 700 && viewport.ScrollLine > 700);
            preloaded.Show(owner);
            await Wait(() => preloaded.Workspace is not null);
            await preloaded.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
            await WaitBrowser(preloaded, "document.querySelector('.control-source').scrollTop>12000 && [...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('entityDef later_entity'))",
                Path.Combine(outputDirectory, "entity-source-preloaded-failure"));
            preloaded.Close();
        }
        int process = 1234;
        var focus = LabPlus.Game.GameWindowFocus.Foreground;
        string aimed = "100:3";
        string selectionKind = "crosshair";
        bool publishGraph = true;
        string snapshot = Path.Combine(fixture, "entity-graph-1234.tsv");
        bool WriteSnapshot() => TryPublishSnapshot(snapshot,
        [
            $"#LABPLUS_GRAPH_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\tlive\t{map}\t{identity}\t0\t0\t0\t{aimed}\t{selectionKind}",
            "N\t100:3\texact_trigger\tidTrigger\tTrigger",
            "N\t101:3\tlater_entity\tidEncounterManager\tEncounter",
            "N\t102:3\trelay_2\tidTrigger\tRelay",
            "N\t103:3\trelay_3\tidTrigger\tRelay",
            "E\t100:3\t101:3\ttarget\tEntity pointer",
            "E\t101:3\t102:3\trelays[0]\tEntity pointer",
            "E\t102:3\t103:3\ttarget\tEntity pointer",
            "E\t103:3\t101:3\towners[0]\tEntity pointer"
        ]);
        if (!WriteSnapshot()) throw new Exception("Initial graph fixture snapshot publication failed.");
        using var writer = new System.Windows.Forms.Timer { Interval = 500 };
        writer.Tick += (_, _) => { if (publishGraph) WriteSnapshot(); }; writer.Start();
        using var screen = new EntityGraphForm(fixture, () => process, () => executable, _ => focus) { ShowInTaskbar = false };
        EntityFileForm? file = null;
        try
        {
            screen.Show(owner);
            await Wait(() => screen.Workspace is not null);
            await screen.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
            await Check(screen, "!document.querySelector('.control-source') && [...document.querySelectorAll('button')].filter(button=>button.textContent==='Entity file').length===1", "Entity source remained embedded in the graph or its toolbar action was duplicated.");
            await Script(screen, "[...document.querySelectorAll('button')].find(button=>button.textContent==='Entity file').click()");
            await Wait(() => CurrentFile(screen) is { IsDisposed: false });
            file = CurrentFile(screen)!;
            await Wait(() => file.Workspace is not null);
            await file.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
            await Script(screen, "[...document.querySelectorAll('button')].find(button=>button.textContent==='Entity file').click()");
            await WaitBrowser(file, "document.querySelector('.control-source .source-selected')?.textContent.includes('entity') === true");
            if (!ReferenceEquals(file, CurrentFile(screen))) throw new Exception("Repeated Entity file action created a second window.");
            await Check(file!, "!globalThis.sourceInjected && document.querySelectorAll('.control-source script').length===0", "Entity text was interpreted as browser markup.");
            await Check(screen, "document.querySelector('.control-canvas img').src.startsWith('data:image/svg+xml;base64,')", "Graph browser projection is still raster.");
            await Script(screen, "globalThis.graphBefore = document.querySelector('.control-canvas img').src;");
            await Script(file, "globalThis.sourceOld=document.querySelector('.control-source').dataset.document;");
            await Check(screen, """
                (() => {
                  const svg = new DOMParser().parseFromString(atob(graphBefore.split(',')[1]), 'image/svg+xml');
                  return svg.querySelectorAll('path').length > 1 && svg.querySelectorAll('text').length > 2 && !svg.querySelector('image');
                })()
                """, "SVG graph lost vector arrows/text or embedded a bitmap.");
            await Script(screen, """
                (() => { const image=document.querySelector('.control-canvas img'), r=image.getBoundingClientRect();
                  image.dispatchEvent(new WheelEvent('wheel',{bubbles:true,cancelable:true,clientX:r.left+r.width/2,clientY:r.top+r.height/2,deltaY:-120})); })()
                """);
            await WaitBrowser(screen, "document.querySelector('.control-canvas img').src !== graphBefore");
            await Check(screen, "document.querySelector('.control-canvas img').src.startsWith('data:image/svg+xml;base64,')", "Zoom replaced the vector graph with a bitmap.");
            await Script(screen, """
                globalThis.graphXml = () => new DOMParser().parseFromString(new TextDecoder().decode(Uint8Array.from(atob(document.querySelector('.control-canvas img').src.split(',')[1]), c=>c.charCodeAt(0))), 'image/svg+xml');
                globalThis.graphMode = [...document.querySelectorAll('select')].find(select=>[...select.options].some(option=>option.text==='Full logic chain'));
                graphMode.selectedIndex=1; graphMode.dispatchEvent(new Event('change',{bubbles:true}));
                """);
            await WaitBrowser(screen, "graphXml().querySelectorAll('g[data-node]').length===4");
            await Check(screen, "graphXml().querySelectorAll('g[data-node=\"103:3\"]').length===1 && [...graphXml().querySelectorAll('path[data-edge]')].some(path=>path.getAttribute('data-edge').includes('relay_3 → later_entity'))",
                "Full logic chain lost the third hop, duplicated a cycle node or omitted the actual back edge.");
            await Check(screen, "document.getElementById('control-root').textContent.includes('including structural/owner fields') && document.getElementById('control-root').textContent.includes('Not execution order')",
                "Full-chain mode implied execution order or hid structural references.");
            await EntityGraphInteractionChecks.Run(screen, file, outputDirectory);
            await Wait(() => Descendants(screen).OfType<UiToggle>().Single(node => node.Text == "Follow crosshair").Checked);
            await Refresh(screen);
            foreach (double scale in new[] { 1d, 1.25, 1.5 })
            {
                screen.Workspace.Browser.ZoomFactor = scale;
                await Script(screen, "document.querySelector('.control-canvas').scrollIntoView({block:'center'})");
                await Check(screen, "document.querySelector('.control-canvas img').src.startsWith('data:image/svg+xml;base64,') && [...document.querySelectorAll('.desktop-app,.lr-workspace,.research-content')].every(e=>e.scrollWidth<=e.clientWidth+1)", "Scaled graph lost vector output or overflowed its workspace.");
                await Capture(screen, Path.Combine(outputDirectory, "entity-graph-vector-" + (int)(scale * 100) + ".png"));
            }
            screen.Workspace.Browser.ZoomFactor = 1;
            await Script(screen, "graphMode.selectedIndex=0;graphMode.dispatchEvent(new Event('change',{bubbles:true}))");
            await WaitBrowser(screen, "graphXml().querySelectorAll('g[data-node]').length===2");
            aimed = "";
            WriteSnapshot();
            await Refresh(screen);
            await WaitBrowser(screen, "document.getElementById('control-root').textContent.includes('Last observed volume') && graphXml().querySelectorAll('g[data-node]').length===2");
            await WaitBrowser(file!, "document.querySelectorAll('.source-selected').length>0");
            focus = LabPlus.Game.GameWindowFocus.Background;
            aimed = "100:3";
            selectionKind = "last-observed";
            WriteSnapshot();
            await Refresh(screen);
            await WaitBrowser(screen, "document.getElementById('control-root').textContent.includes('Last observed volume')");
            await WaitBrowser(file!, "document.querySelectorAll('.source-selected').length>0");
            publishGraph = false;
            File.Delete(snapshot);
            await Refresh(screen);
            await WaitBrowser(screen, "graphXml().querySelectorAll('g[data-node]').length===2");
            await WaitBrowser(file!, "document.querySelectorAll('.source-selected').length>0");
            focus = LabPlus.Game.GameWindowFocus.Foreground;
            publishGraph = true;
            aimed = "";
            selectionKind = "crosshair";
            WriteSnapshot();
            await Refresh(screen);
            await WaitBrowser(screen, "graphXml().querySelectorAll('g[data-node]').length===2");
            await WaitBrowser(file!, "document.querySelectorAll('.source-selected').length>0");
            aimed = "100:3";
            WriteSnapshot();
            await Refresh(screen);
            await WaitBrowser(screen, "graphXml().querySelectorAll('g[data-node]').length===2");
            await WaitBrowser(file!, "document.querySelectorAll('.source-selected').length>0");
            var list = Descendants(screen).OfType<UiList>().Single(node => node is not UiSelect);
            int later = list.Items.Cast<LabPlus.Game.EntityGraphNode>().ToList().FindIndex(node => node.Name == "later_entity");
            await Script(screen, $"document.querySelectorAll('.control-list [data-index]')[{later}]?.click()");
            // Select through the production browser protocol; list markup may change.
            string listId = await ReadString(screen, "document.querySelector('.control-list').dataset.control");
            await Script(screen, $"chrome.webview.postMessage({{kind:'control',id:{JsonSerializer.Serialize(listId)},action:'select',value:{later}}})");
            await WaitBrowser(file!, "document.querySelector('.control-source .source-selected')?.textContent.includes('entity') && document.querySelector('.control-source').scrollTop > 12000");
            await Check(file!, "[...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('entityDef later_entity')) && ![...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('exact_trigger'))", "Source selection did not match the exact graph entity.");
            await Script(file!, "document.querySelector('.control-source').scrollTop=0");
            await WaitBrowser(file!, "document.querySelector('.source-line[data-line=\"0\"]')?.textContent.includes('Version 7') === true");
            await Script(file!, "[...document.querySelectorAll('button')].find(button=>button.textContent==='Go to selected entity').click()");
            await WaitBrowser(file!, "document.querySelector('.control-source').scrollTop>12000 && [...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('later_entity'))");
            await Script(file!, "document.querySelector('.control-source').scrollIntoView({block:'center'})");
            await Capture(file!, Path.Combine(outputDirectory, "entity-source-selection.png"));

            var retiredFile = file!;
            string retiredDocument = await ReadString(retiredFile, "document.querySelector('.control-source').dataset.document");
            await Script(retiredFile, "setTimeout(()=>document.querySelector('[data-window=\"close\"]').click(),0)");
            await Wait(() => retiredFile.IsDisposed && CurrentFile(screen) is null);
            if (screen.IsDisposed) throw new Exception("Closing Entity file closed its graph owner.");
            await Script(screen, "[...document.querySelectorAll('button')].find(button=>button.textContent==='Entity file').click()");
            await Wait(() => CurrentFile(screen) is { IsDisposed: false });
            file = CurrentFile(screen)!;
            await Wait(() => file.Workspace is not null);
            await file.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
            await WaitBrowser(file, "document.querySelector('.control-source').scrollTop>12000 && [...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('entityDef later_entity'))",
                Path.Combine(outputDirectory, "entity-source-reopen-failure"));
            if (ReferenceEquals(file, retiredFile) || await ReadString(file, "document.querySelector('.control-source').dataset.document") == retiredDocument)
                throw new Exception("Reopening Entity file reused retired controls/document instead of rebinding the current graph selection.");
            await Script(file, "globalThis.sourceOld=document.querySelector('.control-source').dataset.document");
            file.WindowState = System.Windows.Forms.FormWindowState.Minimized;
            await Script(screen, "[...document.querySelectorAll('button')].find(button=>button.textContent==='Entity file').click()");
            await Wait(() => file.WindowState != System.Windows.Forms.FormWindowState.Minimized);
            if (!ReferenceEquals(file, CurrentFile(screen))) throw new Exception("Activating a minimized Entity file created another instance.");

            // Exercise the file-picker result with a fictional chosen path, then
            // use actual browser actions for reload and switching back.
            string manual = Path.Combine(fixture, "manual", "test.entities");
            Directory.CreateDirectory(Path.GetDirectoryName(manual)!);
            string manualText = source.Replace("class = \"idEncounterManager\";", "class = \"idEncounterManager\"; // manual revision 1");
            File.WriteAllText(manual, manualText);
            typeof(EntityFileForm).GetField("_manualSourcePath", Private)!.SetValue(file, manual);
            typeof(EntityFileForm).GetMethod("RefreshSource", Private)!.Invoke(file, [true]);
            await WaitBrowser(file!, "document.getElementById('control-root').textContent.includes('Manually selected extracted source') && document.querySelector('.control-source').textContent.includes('manual revision 1')");
            File.WriteAllText(manual, manualText.Replace("revision 1", "revision 2 updated"));
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelector('.control-source').textContent.includes('manual revision 2 updated')");
            await Script(file!, "globalThis.manualDocument=document.querySelector('.control-source').dataset.document;[...document.querySelectorAll('button')].find(button=>button.textContent==='Reload source').click()");
            await WaitBrowser(file!, "document.querySelector('.control-source').dataset.document!==manualDocument && document.querySelector('.control-source').textContent.includes('manual revision 2 updated')");
            File.Delete(manual);
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelectorAll('.source-line').length===0");
            File.WriteAllText(manual, manualText.Replace("revision 1", "revision 3 recovered"));
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelector('.control-source').textContent.includes('manual revision 3 recovered')");
            await Script(file!, "[...document.querySelectorAll('button')].find(button=>button.textContent==='Use installation source').click()");
            await WaitBrowser(file!, "document.getElementById('control-root').textContent.includes('Installation source — not a live runtime dump') && document.querySelectorAll('.source-line').length>0 && !document.querySelector('.control-source').textContent.includes('manual revision')");

            // Installation changes clear the old document even with the same PID/map.
            executable = Path.Combine(fixture, "missing-installation", "DOOMEternalx64vk.exe");
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelectorAll('.source-line').length===0 && document.querySelector('.control-source').dataset.document!==sourceOld");
            await Check(file!, "!document.querySelector('.source-selected')", "Installation change retained a previous source highlight.");
            executable = Path.Combine(installation, "DOOMEternalx64vk.exe");
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelectorAll('.source-line').length>0");
            File.Delete(original);
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelectorAll('.source-line').length===0");
            File.WriteAllText(original, source);
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelectorAll('.source-line').length>0");
            map = "game/sp/other/other"; identity = "300:400"; WriteSnapshot();
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelectorAll('.source-line').length===0 && !document.querySelector('.source-selected')");
            process = 0;
            await Refresh(screen);
            await WaitBrowser(file!, "document.querySelectorAll('.source-line').length===0");
            screen.Close();
            await Wait(() => file!.IsDisposed);
            Console.WriteLine("PASS: separate Entity file window open/activate, graph/inspector declaration synchronization, source lifetime and real WebView SVG graph/zoom, Adjacent links / Full logic chain third-hop/cycle mode, literal source, exact highlight/scroll, full-file virtual navigation and map/installation/missing-file/process reset.");
        }
        finally
        {
            writer.Stop();
            screen.Close();
            Directory.Delete(fixture, recursive: true);
        }
    }

    private static EntityFileForm? CurrentFile(EntityGraphForm graph) =>
        (EntityFileForm?)typeof(EntityGraphForm).GetField("_entityFile", Private)!.GetValue(graph);

    private static IEnumerable<UiNode> Descendants(UiNode node) => node.Controls.SelectMany(child => new[] { child }.Concat(Descendants(child)));
    [DllImport("kernel32.dll", EntryPoint = "MoveFileExW", CharSet = CharSet.Unicode, SetLastError = true, ExactSpelling = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    private static extern bool MoveSnapshot(string source, string destination, uint flags);

    internal static bool TryPublishSnapshot(string path, string[] lines)
    {
        // Match native writeEntityGraph: fully close a temporary snapshot before
        // replacement. A concurrent production reader may briefly deny rename;
        // retain the previous complete publication and retry on the next tick.
        string temporary = path + ".tmp";
        File.WriteAllLines(temporary, lines);
        if (MoveSnapshot(temporary, path, 1 /* MOVEFILE_REPLACE_EXISTING */)) return true;
        int error = Marshal.GetLastWin32Error();
        // MoveFileEx can return access denied for a reader that shares Read but
        // not Delete, as exercised below. Initial publication must succeed and
        // all later state assertions await publication, so a permanent denial
        // still fails the scenario rather than being presented as success.
        if (error is 5 or 32 or 33) return false;
        throw new Win32Exception(error, "Unable to publish the isolated graph fixture snapshot.");
    }
    private static void CheckAtomicSnapshotPublication(string directory)
    {
        string path = Path.Combine(directory, "atomic-publication-check.tsv");
        if (!TryPublishSnapshot(path, ["old complete snapshot"])) throw new Exception("Initial fixture publication failed.");
        using (var reader = new FileStream(path, FileMode.Open, FileAccess.Read, FileShare.Read))
        {
            if (TryPublishSnapshot(path, ["new complete snapshot"]) || File.ReadAllText(path).TrimEnd() != "old complete snapshot")
                throw new Exception("A sharing conflict did not preserve the previous complete fixture snapshot.");
        }
        if (!TryPublishSnapshot(path, ["new complete snapshot"]) || File.ReadAllText(path).TrimEnd() != "new complete snapshot")
            throw new Exception("Fixture snapshot publication did not recover after the reader closed.");
        Console.WriteLine("PASS: fixture snapshot publication is atomic; a Windows sharing conflict preserves the old snapshot and retries after the reader closes.");
    }
    private static async Task Refresh(EntityGraphForm screen)
    {
        await Wait(() => !(bool)typeof(EntityGraphForm).GetField("_busy", Private)!.GetValue(screen)!);
        await (Task)typeof(EntityGraphForm).GetMethod("RefreshSnapshot", Private)!.Invoke(screen, null)!;
        screen.Workspace!.Publish(true);
    }
    private static Task<string> Script(LabPlusForm screen, string code) => screen.Workspace!.Browser.ExecuteScriptAsync(code);
    private static async Task<string> ReadString(LabPlusForm screen, string expression) => JsonSerializer.Deserialize<string>(await Script(screen, expression))!;
    private static async Task Check(LabPlusForm screen, string expression, string message)
    { if (JsonSerializer.Deserialize<bool?>(await Script(screen, expression)) != true) throw new Exception(message); }
    private static async Task WaitBrowser(LabPlusForm screen, string expression, string? failurePath = null)
    {
        for (int attempt = 0; attempt < 400; attempt++)
        {
            if (JsonSerializer.Deserialize<bool?>(await Script(screen, expression)) == true) return;
            await Task.Delay(50);
        }
        string diagnostic = await Script(screen, "JSON.stringify({source:(()=>{const e=document.querySelector('.control-source');return e?{top:e.scrollTop,height:e.clientHeight,total:e.scrollHeight,document:e.dataset.document,revision:e.dataset.scrollRevision,first:e.dataset.firstLine,last:e.dataset.lastLine,lines:e.dataset.totalLines,selected:[...e.querySelectorAll('.source-selected')].map(n=>n.textContent),codeTop:e.querySelector('.source-lines')?.style.top}:null})(),text:document.getElementById('control-root')?.textContent.slice(0,1200)})");
        if (failurePath is not null)
        {
            var model = Descendants(screen).OfType<UiSourceText>().Select(source => new { source.DocumentId, source.FirstLine, source.TotalLines,
                source.ScrollLine, source.ScrollRevision, source.HighlightFirst, source.HighlightLast });
            File.WriteAllText(failurePath + ".json", JsonSerializer.Serialize(new { model, browser = diagnostic }));
            await Capture(screen, failurePath + ".png");
        }
        throw new TimeoutException("Entity source browser state did not arrive: " + expression + "; " + diagnostic);
    }
    private static async Task Wait(Func<bool> ready)
    {
        for (int attempt = 0; attempt < 600; attempt++) { if (ready()) return; await Task.Delay(50); }
        throw new TimeoutException("Entity source screen did not become ready.");
    }
    private static async Task Capture(LabPlusForm screen, string path)
    {
        using var stream = File.Create(path);
        await screen.Workspace!.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, stream);
    }
}
