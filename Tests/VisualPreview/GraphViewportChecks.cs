using LabPlus;
using LabPlus.Game;
using Microsoft.Web.WebView2.Core;
using System.Text.Json;

internal static class GraphViewportChecks
{
    internal static async Task Run(LabPlusForm owner, string output)
    {
        string name = string.Concat(Enumerable.Repeat("long_trigger_name_", 14));
        string className = string.Concat(Enumerable.Repeat("idLongEntityClass_", 12));
        var graph = new EntityGraphSnapshot(1234, DateTimeOffset.UtcNow, "live", "test/map", "100:200", 0, 0, 0, "100:3",
            new Dictionary<string, EntityGraphNode> { ["100:3"] = new("100:3", name, className, "") }, []);
        using var form = new LabPlusForm { Text = "Entity graph viewport checks", ClientSize = new(1000, 740) };
        var canvas = new EntityGraphCanvas();
        canvas.SetGraph(graph, "100:3");
        form.Controls.Add(canvas);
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
            throw new TimeoutException("Graph viewport browser state did not arrive: " + expression);
        }
        try
        {
            await Browser("document.querySelector('.graph-viewport-grip') !== null");
            await Browser("Math.round(document.querySelector('.graph-viewport').clientWidth) === Number(new DOMParser().parseFromString(new TextDecoder().decode(Uint8Array.from(atob(document.querySelector('.graph-viewport img').src.split(',')[1]), c=>c.charCodeAt(0))),'image/svg+xml').documentElement.getAttribute('width'))");
            await Script("""
                globalThis.graphSvg = () => new DOMParser().parseFromString(new TextDecoder().decode(Uint8Array.from(atob(document.querySelector('.graph-viewport img').src.split(',')[1]), c=>c.charCodeAt(0))),'image/svg+xml');
                const svg=graphSvg().documentElement;
                svg.style.position='fixed';svg.style.left='-100000px';svg.style.visibility='hidden';
                document.body.append(svg);
                const node=svg.querySelector('[data-node]'), box=node.querySelector('rect');
                globalThis.graphLabelsFit=[...node.querySelectorAll('text')].every(text=>text.getComputedTextLength()+24<=Number(box.getAttribute('width')));
                svg.remove();
                globalThis.graphOriginalTransform=graphSvg().querySelector('[transform]').getAttribute('transform');
                globalThis.graphOriginalNodeWidth=graphSvg().querySelector('[data-node] rect').getAttribute('width');
                globalThis.graphOriginalViewportWidth=document.querySelector('.graph-viewport').clientWidth;
                """);
            if (JsonSerializer.Deserialize<bool>(await Script("graphLabelsFit")) != true) throw new Exception("A full entity name/class extends beyond its SVG box.");
            if (!canvas.BrowserSvg.Contains(name) || !canvas.BrowserSvg.Contains(className)) throw new Exception("Graph omitted full label text.");
            form.ClientSize = new(1250, 850);
            form.Workspace.Publish(true);
            await Browser("document.querySelector('.graph-viewport').clientWidth>graphOriginalViewportWidth && Number(graphSvg().documentElement.getAttribute('width'))===Math.round(document.querySelector('.graph-viewport').clientWidth)");
            await Browser("graphSvg().querySelector('[transform]').getAttribute('transform')===graphOriginalTransform && graphSvg().querySelector('[data-node] rect').getAttribute('width')===graphOriginalNodeWidth");
            int height = canvas.Height;
            await Script("document.querySelector('.graph-viewport-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}))");
            await Wait(() => canvas.Height == height + 20);
            await Browser("graphSvg().querySelector('[transform]').getAttribute('transform')===graphOriginalTransform");
            await Script("document.querySelector('.graph-viewport-grip').scrollIntoView({block:'center'})");
            string serialized = JsonSerializer.Deserialize<string>(await Script("JSON.stringify((()=>{const r=document.querySelector('.graph-viewport-grip').getBoundingClientRect();return {x:r.left+r.width/2,y:r.top+r.height/2};})())"))!;
            using (var position = JsonDocument.Parse(serialized))
            {
                double x = position.RootElement.GetProperty("x").GetDouble(), y = position.RootElement.GetProperty("y").GetDouble();
                int before = canvas.Height;
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mousePressed", x, y, button = "left", buttons = 1, clickCount = 1 }));
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mouseMoved", x, y = y + 80, button = "left", buttons = 1 }));
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mouseReleased", x, y = y + 80, button = "left", buttons = 0, clickCount = 1 }));
                await Wait(() => canvas.Height == before + 80);
                await Script("document.querySelector('.graph-viewport-grip').scrollIntoView({block:'center'})");
                string moved = JsonSerializer.Deserialize<string>(await Script("JSON.stringify((()=>{const r=document.querySelector('.graph-viewport-grip').getBoundingClientRect();return {x:r.left+r.width/2,y:r.top+r.height/2};})())"))!;
                using var second = JsonDocument.Parse(moved);
                x = second.RootElement.GetProperty("x").GetDouble();
                y = second.RootElement.GetProperty("y").GetDouble();
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mousePressed", x, y, button = "left", buttons = 1, clickCount = 1 }));
                await Script("globalThis.beforeBlurGraphHeight=document.querySelector('.graph-viewport').style.height;window.dispatchEvent(new Event('blur'))");
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mouseMoved", x, y = y + 40, button = "left", buttons = 1 }));
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mouseReleased", x, y = y + 40, button = "left", buttons = 0, clickCount = 1 }));
                await Browser("document.querySelector('.graph-viewport').style.height===beforeBlurGraphHeight");
            }
            await Browser("graphSvg().querySelector('[transform]').getAttribute('transform')===graphOriginalTransform");
            canvas.Enabled = false;
            form.Workspace.Publish(true);
            await Browser("document.querySelector('.graph-canvas').getAttribute('aria-disabled')==='true' && getComputedStyle(document.querySelector('.graph-viewport-grip')).pointerEvents!=='none' && getComputedStyle(document.querySelector('.graph-viewport img')).pointerEvents==='none'");
            height = canvas.Height;
            await Script("document.querySelector('.graph-viewport-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}))");
            await Wait(() => canvas.Height == height + 20);
            await Script("document.querySelector('.graph-viewport').scrollIntoView({block:'center'})");
            using var image = File.Create(Path.Combine(output, "entity-graph-viewport-full-labels.png"));
            await form.Workspace.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
            Console.WriteLine("PASS: full SVG name/class fit, outer-width and height-grip/keyboard viewport resize preserve zoom, pan and node dimensions.");
        }
        finally { form.Close(); }
    }

    private static async Task Wait(Func<bool> ready)
    {
        for (int attempt = 0; attempt < 600; attempt++) { if (ready()) return; await Task.Delay(50); }
        throw new TimeoutException("Graph viewport model did not reach the expected state.");
    }
}
