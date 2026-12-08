using LabPlus;
using Microsoft.Web.WebView2.Core;
using System.Text.Json;

internal static class EntityGraphInteractionChecks
{
    internal static async Task Run(EntityGraphForm screen, string output)
    {
        Task<string> Script(string code) => screen.Workspace!.Browser.ExecuteScriptAsync(code);
        async Task Browser(string expression)
        {
            for (int attempt = 0; attempt < 400; attempt++)
            {
                if (JsonSerializer.Deserialize<bool?>(await Script(expression)) == true) return;
                await Task.Delay(50);
            }
            string diagnostic = await Script("JSON.stringify({click:globalThis.chainTestClick,transform:globalThis.chainTransform?.(),nodes:globalThis.graphXml?[...graphXml().querySelectorAll('[data-node]')].map(node=>[node.getAttribute('data-node'),node.querySelector('rect').getAttribute('stroke')]):[],source:[...document.querySelectorAll('.source-selected')].map(line=>line.textContent),text:document.getElementById('control-root')?.textContent.slice(0,1200)})");
            File.WriteAllText(Path.Combine(output, "entity-graph-interaction-failure.json"), diagnostic);
            using (var failure = File.Create(Path.Combine(output, "entity-graph-interaction-failure.png")))
                await screen.Workspace!.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, failure);
            throw new TimeoutException("Entity graph interaction did not arrive: " + expression + "; " + diagnostic);
        }
        await Script("""
            (() => {
            globalThis.chainTransform=()=>graphXml().querySelector('[transform]').getAttribute('transform');
            globalThis.chainBoxes=()=>JSON.stringify([...graphXml().querySelectorAll('[data-node]')].map(node=>{
              const box=node.querySelector('rect');return [node.getAttribute('data-node'),...['x','y','width','height'].map(name=>box.getAttribute(name))];}));
            globalThis.graphColumnsAligned=()=>{
              const left=document.querySelector('[data-presentation="entity-graph-entities"]').getBoundingClientRect();
              const right=document.querySelector('[data-presentation="entity-graph-detail-column"]').getBoundingClientRect();
              const source=document.querySelector('.control-source').closest('.control-group').getBoundingClientRect();
              return Math.abs(left.top-right.top)<2&&Math.abs(left.bottom-right.bottom)<2&&source.top>=left.bottom&&source.top-left.bottom<45;
            };
            document.querySelector('.graph-viewport').scrollIntoView({block:'center'});
            globalThis.chainBeforeZoom=chainTransform();
            const image=document.querySelector('.graph-viewport img'),r=image.getBoundingClientRect();
            image.dispatchEvent(new WheelEvent('wheel',{bubbles:true,cancelable:true,clientX:r.left+r.width/2,clientY:r.top+r.height/2,deltaY:-120}));
            })();
            """);
        await Browser("chainTransform()!==chainBeforeZoom && graphColumnsAligned()");
        string position = JsonSerializer.Deserialize<string>(await Script("JSON.stringify((()=>{const r=document.querySelector('.graph-viewport img').getBoundingClientRect();return {x:r.left+r.width/2,y:r.top+r.height/2};})())"))!;
        using (var point = JsonDocument.Parse(position))
        {
            double x = point.RootElement.GetProperty("x").GetDouble(), y = point.RootElement.GetProperty("y").GetDouble();
            await Script("globalThis.chainBeforePan=chainTransform()");
            foreach (var value in new[]
            {
                new { type = "mousePressed", x, y, button = "right", buttons = 2, clickCount = 1 },
                new { type = "mouseMoved", x = x + 30, y = y + 15, button = "right", buttons = 2, clickCount = 1 },
                new { type = "mouseReleased", x = x + 30, y = y + 15, button = "right", buttons = 0, clickCount = 1 }
            })
                await screen.Workspace!.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(value));
        }
        await Browser("chainTransform()!==chainBeforePan");
        await Script("""
            (() => {
            globalThis.chainBeforeClick=chainTransform();globalThis.chainBoxesBeforeClick=chainBoxes();
            const svg=graphXml(),box=svg.querySelector('[data-node="101:3"] rect');
            const values=chainTransform().match(/[-+]?\d*\.?\d+(?:e[-+]?\d+)?/gi).map(Number);
            const image=document.querySelector('.graph-viewport img'),r=image.getBoundingClientRect();
            const x=values[0]+(Number(box.getAttribute('x'))+Number(box.getAttribute('width'))/2)*values[2];
            const y=values[1]+(Number(box.getAttribute('y'))+Number(box.getAttribute('height'))/2)*values[2];
            globalThis.chainTestClick={values,x,y,width:svg.documentElement.getAttribute('width'),height:svg.documentElement.getAttribute('height'),image:{left:r.left,top:r.top,width:r.width,height:r.height}};
            image.dispatchEvent(new MouseEvent('click',{bubbles:true,button:0,clientX:r.left+x*r.width/Number(svg.documentElement.getAttribute('width')),clientY:r.top+y*r.height/Number(svg.documentElement.getAttribute('height'))}));
            })();
            """);
        await Browser("graphXml().querySelector('[data-node=\"101:3\"] rect').getAttribute('stroke')==='#ffd700' && [...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('entityDef later_entity'))");
        await Browser("chainTransform()===chainBeforeClick && chainBoxes()===chainBoxesBeforeClick");
        await Script("""
            (() => {
            globalThis.beforeGraphGripListHeight=document.querySelector('[data-presentation="entity-graph-entities"]').getBoundingClientRect().height;
            const grip=document.querySelector('.graph-viewport-grip');
            for(let i=0;i<3;i++)grip.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}));
            })();
            """);
        await Browser("graphColumnsAligned() && document.querySelector('[data-presentation=\"entity-graph-entities\"]').getBoundingClientRect().height>=beforeGraphGripListHeight+50 && chainTransform()===chainBeforeClick");
        await Script("""
            (() => {
            globalThis.beforeTableGripListHeight=document.querySelector('[data-presentation="entity-graph-entities"]').getBoundingClientRect().height;
            const grip=document.querySelector('[data-presentation="entity-graph-detail-column"] .control-table-grip');
            for(let i=0;i<3;i++)grip.dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}));
            })();
            """);
        await Browser("graphColumnsAligned() && document.querySelector('[data-presentation=\"entity-graph-entities\"]').getBoundingClientRect().height>=beforeTableGripListHeight+50");
        await Script("globalThis.beforeGraphWindowWidth=innerWidth");
        screen.ClientSize = new(1320, 850);
        screen.Workspace!.Publish(true);
        await Browser("innerWidth>beforeGraphWindowWidth && graphColumnsAligned() && chainTransform()===chainBeforeClick");
        await Script("globalThis.graphScaleOriginalWidth=innerWidth");
        foreach (double scale in new[] { 1.25, 1.5 })
        {
            await Script("globalThis.beforeGraphScaleWidth=innerWidth");
            screen.Workspace.Browser.ZoomFactor = scale;
            await Browser("innerWidth<beforeGraphScaleWidth && graphColumnsAligned()");
        }
        screen.Workspace.Browser.ZoomFactor = 1;
        await Browser("Math.abs(innerWidth-graphScaleOriginalWidth)<2 && graphColumnsAligned()");
        await Script("document.querySelector('[data-presentation=\"entity-graph-workspace\"]').scrollIntoView({block:'start'})");
        using (var image = File.Create(Path.Combine(output, "entity-graph-chain-stable-selection-list-height.png")))
            await screen.Workspace.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
        // Node clicks intentionally stop following. Restore it through the real
        // control event so subsequent native-observation checks remain separate.
        await Script("""
            (() => {
            const follow=[...document.querySelectorAll('.control-check')].find(label=>label.textContent.includes('Follow crosshair')).querySelector('input');
            follow.checked=true;follow.dispatchEvent(new Event('change',{bubbles:true}));
            })();
            """);
        Console.WriteLine("PASS: full-chain node click preserves zoom, pan and node coordinates while source/highlight update; entity list fills graph/table block through sizing and 125/150% browser scale.");
    }
}
