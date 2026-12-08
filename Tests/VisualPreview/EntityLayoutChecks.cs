using LabPlus;
using Microsoft.Web.WebView2.Core;
using System.Text.Json;

internal static class EntityLayoutChecks
{
    internal static async Task Run(LabPlusForm owner, string output)
    {
        string directory = Path.Combine(output, "entity-layout-fixture-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        string path = Path.Combine(directory, "entity-graph-1234.tsv");
        bool WriteSnapshot()
        {
            var rows = new List<string> { $"#LABPLUS_GRAPH_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\tlive\ttest/map\t100:200\t0\t0\t0\t100:3\tcrosshair" };
            for (int index = 0; index < 350; index++) rows.Add($"N\t{100 + index}:3\ttrigger_{index}\tidTrigger\tTrigger");
            // Many reference fields exercise table scrolling without forcing a
            // 350-node star into the graph's small initial viewport.
            for (int index = 1; index < 350; index++) rows.Add($"E\t100:3\t101:3\ttargets[{index}]\tEntity pointer");
            for (int index = 2; index < 349; index++) rows.Add($"E\t{100 + index}:3\t{101 + index}:3\ttarget\tEntity pointer");
            return EntitySourceChecks.TryPublishSnapshot(path, rows.ToArray());
        }
        if (!WriteSnapshot()) throw new Exception("Initial layout fixture publication failed.");
        using var writer = new System.Windows.Forms.Timer { Interval = 500 };
        writer.Tick += (_, _) => WriteSnapshot();
        writer.Start();
        using var form = new EntityGraphForm(directory, () => 1234) { ClientSize = new(1360, 980) };
        var split = Descendants(form).OfType<UiSplit>().Single();
        var table = Descendants(form).OfType<UiTable>().Single();
        var canvas = Descendants(form).OfType<EntityGraphCanvas>().Single();
        form.Show(owner);
        await Wait(() => form.Workspace is not null);
        await form.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
        Task<string> Script(string code) => form.Workspace.Browser.ExecuteScriptAsync(code);
        async Task Browser(string expression)
        {
            for (int attempt = 0; attempt < 400; attempt++)
            {
                if (JsonSerializer.Deserialize<bool?>(await Script(expression)) == true) return;
                await Task.Delay(50);
            }
            string diagnostic = await Script("JSON.stringify({height:innerHeight,width:innerWidth,rects:[...document.querySelectorAll('.research-content,#control-root,[data-presentation=entity-graph-layout],[data-presentation=entity-graph-workspace],[data-presentation=entity-graph-entities],[data-presentation=entity-graph-detail-column],[data-presentation=entity-graph-details-grid],[data-presentation=entity-graph-edges]')].map(e=>[e.dataset.presentation||e.className,e.getBoundingClientRect().toJSON(),getComputedStyle(e).minHeight,getComputedStyle(e).display]),text:document.getElementById('control-root')?.textContent.slice(0,800)})");
            File.WriteAllText(Path.Combine(output, "entity-layout-failure.json"), diagnostic);
            using (var image = File.Create(Path.Combine(output, "entity-layout-failure.png")))
                await form.Workspace.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
            throw new TimeoutException("Entity layout state did not arrive: " + expression + "; " + diagnostic);
        }
        async Task Capture(string name)
        {
            using var image = File.Create(Path.Combine(output, name + ".png"));
            await form.Workspace.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
        }
        async Task Pointer(string type, double x, double y, int buttons)
        {
            await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent",
                JsonSerializer.Serialize(new { type, x, y, button = "left", buttons, clickCount = 1 }));
        }
        try
        {
            await Browser("document.querySelector('.control-split-grip') && document.querySelector('.graph-viewport img')?.src.startsWith('data:image/svg+xml;base64,') && document.querySelectorAll('.control-list-row').length>300 && document.querySelectorAll('[data-presentation=entity-graph-edges] tbody tr').length>100");
            await Script("""
                (() => {
                  globalThis.layoutSvg=()=>new DOMParser().parseFromString(new TextDecoder().decode(Uint8Array.from(atob(document.querySelector('.graph-viewport img').src.split(',')[1]),c=>c.charCodeAt(0))),'image/svg+xml');
                  globalThis.layoutTransform=()=>layoutSvg().querySelector('[transform]').getAttribute('transform');
                  globalThis.layoutBoxes=()=>JSON.stringify([...layoutSvg().querySelectorAll('[data-node] rect')].map(box=>['x','y','width','height'].map(name=>box.getAttribute(name))));
                  globalThis.layoutAligned=()=>{
                    const left=document.querySelector('[data-presentation=entity-graph-entities]').getBoundingClientRect();
                    const right=document.querySelector('[data-presentation=entity-graph-detail-column]').getBoundingClientRect();
                    const table=document.querySelector('[data-presentation=entity-graph-edges]').getBoundingClientRect();
                    return Math.abs(left.top-right.top)<2&&Math.abs(left.bottom-table.bottom)<2&&Math.abs(left.bottom-right.bottom)<2;
                  };
                  globalThis.layoutTableHeight=()=>document.querySelector('[data-presentation=entity-graph-edges]').getBoundingClientRect().height;
                  globalThis.layoutListHeight=()=>document.querySelector('[data-presentation=entity-graph-entities]').getBoundingClientRect().height;
                  globalThis.layoutBeforeZoom=layoutTransform();
                  const image=document.querySelector('.graph-viewport img'),r=image.getBoundingClientRect();
                  image.dispatchEvent(new WheelEvent('wheel',{bubbles:true,cancelable:true,clientX:r.left+r.width/2,clientY:r.top+r.height/2,deltaY:-120}));
                })()
                """);
            await Browser("layoutTransform()!==layoutBeforeZoom && layoutAligned()");
            await Script("globalThis.layoutStableTransform=layoutTransform();globalThis.layoutStableBoxes=layoutBoxes();globalThis.layoutInitialList=layoutListHeight();globalThis.layoutInitialTable=layoutTableHeight();");
            await Browser("Number(document.querySelector('.control-split-grip').getAttribute('aria-valuenow'))===270");
            form.ClientSize = new(1180, 740);
            form.Workspace.Publish(true);
            await Browser("layoutAligned() && layoutTableHeight()>=111 && document.querySelector('.research-content').scrollWidth<=document.querySelector('.research-content').clientWidth+1 && layoutTransform()===layoutStableTransform && layoutBoxes()===layoutStableBoxes");
            await Script("document.querySelector('.research-content').scrollTop=0");
            await Capture("entity-layout-default");
            form.ClientSize = new(1360, 980);
            form.Workspace.Publish(true);
            await Browser("layoutAligned() && Math.abs(layoutListHeight()-layoutInitialList)<3 && Math.abs(layoutTableHeight()-layoutInitialTable)<3 && layoutTransform()===layoutStableTransform");
            form.ClientSize = new(1360, 1140);
            form.Workspace.Publish(true);
            await Browser("layoutAligned() && layoutListHeight()>layoutInitialList+100 && layoutTableHeight()>layoutInitialTable+100 && layoutTransform()===layoutStableTransform && layoutBoxes()===layoutStableBoxes");
            await Browser("document.querySelector('.research-content').scrollHeight<=document.querySelector('.research-content').clientHeight+1");
            await Capture("entity-layout-large");
            form.ClientSize = new(1360, 980);
            form.Workspace.Publish(true);
            await Browser("layoutAligned() && Math.abs(layoutListHeight()-layoutInitialList)<3 && Math.abs(layoutTableHeight()-layoutInitialTable)<3 && layoutTransform()===layoutStableTransform");
            int graphHeight = canvas.Height;
            await Script("document.querySelector('.graph-viewport-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}))");
            await Wait(() => canvas.Height == graphHeight + 20);
            await Browser("layoutAligned() && Math.abs(layoutListHeight()-layoutInitialList)<3 && Math.abs(layoutTableHeight()-(layoutInitialTable-20))<3 && layoutTransform()===layoutStableTransform");
            if (table.ResizableHeight) throw new Exception("Entity reference table retained a competing manual height owner.");
            await Browser("!document.querySelector('[data-presentation=entity-graph-detail-column] .control-table-grip') && document.querySelectorAll('[data-presentation=entity-graph-edges] .table-column-grip').length===4");
            await Script("globalThis.layoutRightX=document.querySelector('.graph-viewport').getBoundingClientRect().left;document.querySelector('.control-split-grip').scrollIntoView({block:'center'})");
            string position = JsonSerializer.Deserialize<string>(await Script("JSON.stringify((()=>{const r=document.querySelector('.control-split-grip').getBoundingClientRect();return {x:r.left+r.width/2,y:r.top+r.height/2};})())"))!;
            using (var point = JsonDocument.Parse(position))
            {
                double x = point.RootElement.GetProperty("x").GetDouble(), y = point.RootElement.GetProperty("y").GetDouble();
                int before = split.SplitterDistance;
                await Pointer("mousePressed", x, y, 1);
                await Pointer("mouseMoved", x + 80, y, 1);
                await Pointer("mouseReleased", x + 80, y, 0);
                await Wait(() => split.SplitterDistance == before + 80);
            }
            await Browser("Math.abs(document.querySelector('.graph-viewport').getBoundingClientRect().left-(layoutRightX+80))<2 && layoutAligned() && layoutTransform()===layoutStableTransform && layoutBoxes()===layoutStableBoxes");
            position = JsonSerializer.Deserialize<string>(await Script("JSON.stringify((()=>{const r=document.querySelector('.control-split-grip').getBoundingClientRect();return {x:r.left+r.width/2,y:r.top+r.height/2};})())"))!;
            using (var point = JsonDocument.Parse(position))
            {
                double x = point.RootElement.GetProperty("x").GetDouble(), y = point.RootElement.GetProperty("y").GetDouble();
                int before = split.SplitterDistance;
                await Pointer("mousePressed", x, y, 1);
                await Script("window.dispatchEvent(new Event('blur'))");
                await Pointer("mouseMoved", x + 80, y, 1);
                await Pointer("mouseReleased", x + 80, y, 0);
                await Browser("layoutAligned() && layoutTransform()===layoutStableTransform");
                if (split.SplitterDistance != before) throw new Exception("A blurred split drag remained active.");
            }
            int width = split.SplitterDistance;
            await Script("document.querySelector('.control-split-grip').focus();document.querySelector('.control-split-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}))");
            await Wait(() => split.SplitterDistance == width + 24);
            await Script("document.querySelector('.control-split-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'Home',bubbles:true}))");
            await Wait(() => split.SplitterDistance == 220);
            await Script("document.querySelector('.control-split-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'End',bubbles:true}))");
            await Browser("Math.abs(document.querySelector('.control-split-second').getBoundingClientRect().width-320)<2 && layoutAligned() && layoutTransform()===layoutStableTransform");
            await Script("document.querySelector('.control-split-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'Home',bubbles:true}))");
            await Wait(() => split.SplitterDistance == 220);
            split.Enabled = false;
            form.Workspace.Publish(true);
            await Browser("document.querySelector('.control-split').getAttribute('aria-disabled')==='true' && getComputedStyle(document.querySelector('.control-split-grip')).pointerEvents!=='none'");
            await Script("document.querySelector('.control-split-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}))");
            await Wait(() => split.SplitterDistance == 244);
            split.Enabled = true;
            form.Workspace.Publish(true);
            await Script("document.querySelector('.control-split-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'Home',bubbles:true}))");
            await Wait(() => split.SplitterDistance == 220);
            split.Visible = false;
            form.Workspace.Publish(true);
            await Browser("!document.querySelector('.control-split-grip')");
            split.Visible = true;
            form.Workspace.Publish(true);
            await Browser("Number(document.querySelector('.control-split-grip').getAttribute('aria-valuenow'))===220 && layoutAligned() && layoutTransform()===layoutStableTransform");
            foreach (double scale in new[] { 1.25, 1.5 })
            {
                form.Workspace.Browser.ZoomFactor = scale;
                await Browser("layoutAligned() && document.querySelector('.control-split-first').getBoundingClientRect().width>=219 && document.querySelector('.control-split-second').getBoundingClientRect().width>=319 && document.querySelector('.research-content').scrollWidth<=document.querySelector('.research-content').clientWidth+1 && layoutTransform()===layoutStableTransform && layoutBoxes()===layoutStableBoxes");
                await Script("document.querySelector('[data-presentation=entity-graph-workspace]').scrollIntoView({block:'start'})");
                await Capture("entity-layout-" + (int)(scale * 100));
            }
            form.Workspace.Browser.ZoomFactor = 1;
            form.ClientSize = new(1180, 660);
            form.Workspace.Publish(true);
            await Browser("layoutAligned() && layoutTableHeight()>=111 && layoutTransform()===layoutStableTransform && layoutBoxes()===layoutStableBoxes");
            await Capture("entity-layout-small");
            width = split.SplitterDistance;
            await Script("globalThis.retiredSplit=document.querySelector('.control-split');globalThis.retiredGrip=retiredSplit.querySelector('.control-split-grip');retiredGrip.dispatchEvent(new PointerEvent('pointerdown',{button:0,buttons:1,pointerId:9999,clientX:200,clientY:200,bubbles:true}));");
            split.Parent!.Controls.Remove(split);
            form.Workspace.Publish(true);
            await Browser("!document.querySelector('.control-split-grip')");
            await Script("window.dispatchEvent(new PointerEvent('pointermove',{buttons:1,pointerId:9999,clientX:800,clientY:200,bubbles:true}));retiredGrip.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowRight',bubbles:true}));");
            await Task.Delay(150);
            if (split.SplitterDistance != width) throw new Exception("Retired split drag/keyboard listeners changed model width.");
            Console.WriteLine("PASS: Entity Links list and table fill and track outer height; graph grip redistributes remaining table space; bounded splitter pointer/keyboard, retained/retired controls and 125/150% preserve graph transform and node geometry.");
        }
        finally
        {
            writer.Stop();
            form.Close();
            Directory.Delete(directory, recursive: true);
        }
    }

    private static IEnumerable<UiNode> Descendants(UiNode node) => node.Controls.SelectMany(child => new[] { child }.Concat(Descendants(child)));
    private static async Task Wait(Func<bool> ready)
    {
        for (int attempt = 0; attempt < 600; attempt++) { if (ready()) return; await Task.Delay(50); }
        throw new TimeoutException("Entity layout model did not reach the expected state.");
    }
}
