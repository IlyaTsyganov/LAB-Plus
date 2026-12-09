using LabPlus;
using LabPlus.Game;
using Microsoft.Web.WebView2.Core;
using System.Text.Json;

internal static class EntityFileLayoutChecks
{
    internal static async Task Run(LabPlusForm owner, string output)
    {
        string directory = Path.Combine(output, "entity-file-layout-" + Guid.NewGuid().ToString("N"));
        string executable = Path.Combine(directory, "DOOMEternalx64vk.exe");
        string map = "test/map";
        string PathFor(string level) => Path.Combine(directory, "overrides", "maps", level.Replace('/', Path.DirectorySeparatorChar) + ".entities");
        Directory.CreateDirectory(Path.GetDirectoryName(PathFor(map))!);
        string raw = "entity {\n entityDef first {\n class = \"idTrigger\";\n }\n}\n"
            + string.Concat(Enumerable.Range(0, 1200).Select(index => "// padding " + index + (index == 1180 ? " needle" : "") + "\n"))
            + "entity {\n entityDef later {\n class = \"idTrigger\";\n }\n}\n";
        File.WriteAllText(PathFor(map), raw);
        var opened = new List<string>();
        using var form = new EntityFileForm(opened.Add);
        var source = Descendants(form).OfType<UiSourceText>().Single();
        var context = new EntityFileContext(executable, 1234, map, "100:200", new("1:1", "first", "idTrigger", ""), false, false);
        int requests = 0;
        source.ViewportChanged += _ => requests++;
        form.Bind(context);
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
            using (var image = File.Create(Path.Combine(output, "entity-file-layout-failure.png")))
                await form.Workspace.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
            string diagnostic = await Script("JSON.stringify({height:innerHeight,width:innerWidth,rects:[...document.querySelectorAll('.research-content,#control-root,[data-presentation=entity-file-layout],.control-source-shell,.source-search,.control-source')].map(e=>[e.dataset.presentation||e.className,e.getBoundingClientRect().toJSON(),getComputedStyle(e).minHeight]),text:document.getElementById('control-root')?.textContent.slice(0,1500)})");
            throw new TimeoutException("Entity file responsive state did not arrive: " + expression + "; " + diagnostic);
        }
        async Task Capture(string name)
        {
            using var image = File.Create(Path.Combine(output, name + ".png"));
            await form.Workspace.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
        }
        try
        {
            await Browser("document.querySelector('.control-source .source-selected')?.textContent.includes('entity')===true");
            await Script("""
                (() => {
                  globalThis.sourceFillsParent=()=>{
                    const viewport=document.querySelector('.control-source').getBoundingClientRect();
                    const shell=document.querySelector('.control-source-shell').getBoundingClientRect();
                    const layout=document.querySelector('[data-presentation=entity-file-layout]').getBoundingClientRect();
                    return Math.abs(viewport.left-layout.left)<2&&Math.abs(viewport.right-layout.right)<2&&Math.abs(viewport.bottom-layout.bottom)<2&&Math.abs(shell.bottom-layout.bottom)<2&&viewport.height>=159;
                  };
                  globalThis.sourceViewportHeight=()=>document.querySelector('.control-source').clientHeight;
                  globalThis.sourceViewportWidth=()=>document.querySelector('.control-source').clientWidth;
                  globalThis.sourceBaselineHeight=sourceViewportHeight();globalThis.sourceBaselineWidth=sourceViewportWidth();
                })()
                """);
            await Browser("sourceFillsParent() && !document.querySelector('.source-height-grip:not([hidden])') && document.querySelector('.research-content').scrollHeight<=document.querySelector('.research-content').clientHeight+1");
            string notice = "To learn more about entity parameters, visit the DOOM Eternal Modding Wiki and search for the entity’s class name.";
            await Browser($"document.querySelector('[data-presentation=entity-file-help]').textContent==={JsonSerializer.Serialize(notice)} && document.querySelector('[data-presentation=entity-file-wiki-link]').title==='https://wiki.eternalmods.com/'");
            await Script("document.querySelector('[data-presentation=entity-file-wiki-link]').click()");
            await Wait(() => opened.Count == 1);
            if (opened[0] != "https://wiki.eternalmods.com/") throw new Exception("Wiki link did not preserve the fixed approved destination.");
            form.ClientSize = new(1380, 980);
            form.Workspace.Publish(true);
            await Browser("sourceFillsParent() && sourceViewportHeight()>sourceBaselineHeight+140 && sourceViewportWidth()>sourceBaselineWidth+250");
            form.ClientSize = new(1080, 780);
            form.Workspace.Publish(true);
            await Browser("sourceFillsParent() && Math.abs(sourceViewportHeight()-sourceBaselineHeight)<3 && Math.abs(sourceViewportWidth()-sourceBaselineWidth)<3");
            await Script("(() => {const input=document.querySelector('.source-search-input');input.focus();input.value='needle';input.dispatchEvent(new Event('input',{bubbles:true}));})()");
            await Wait(() => !source.FindBusy && source.FindQuery == "needle");
            await Browser("sourceFillsParent() && document.querySelector('.source-match-current')?.textContent==='needle' && document.querySelector('.control-source').scrollTop>22000");
            form.Bind(context with { Selected = new("2:1", "later", "idTrigger", "") });
            await Browser("[...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('entityDef later')) && sourceFillsParent()");
            foreach (double scale in new[] { 1d, 1.25, 1.5 })
            {
                form.Workspace.Browser.ZoomFactor = scale;
                await Browser("sourceFillsParent() && document.querySelector('.research-content').scrollWidth<=document.querySelector('.research-content').clientWidth+1 && !document.querySelector('.source-height-grip:not([hidden])')");
                await Script("document.querySelector('.source-search').scrollIntoView({block:'center'})");
                await Capture("entity-file-responsive-" + (int)(scale * 100));
            }
            form.Workspace.Browser.ZoomFactor = 1;
            // Windows caps this desktop's native window height. Emulate only
            // the tall browser viewport to exercise >220 visible source lines;
            // normal width/height and DPI cases above use actual native resizes.
            await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Emulation.setDeviceMetricsOverride",
                JsonSerializer.Serialize(new { width = 1080, height = 5400, deviceScaleFactor = 1, mobile = false }));
            await Browser("sourceFillsParent() && sourceViewportHeight()>4400 && Number(document.querySelector('.control-source').dataset.firstLine)<=Math.floor(document.querySelector('.control-source').scrollTop/20) && Number(document.querySelector('.control-source').dataset.lastLine)>=Math.min(1211,Math.floor(document.querySelector('.control-source').scrollTop/20)+Math.ceil(sourceViewportHeight()/20))");
            await Wait(() => source.WindowLines > 220);
            if (source.ViewportHeight != 320 || source.WindowLines > UiSourceText.MaximumWindowLines)
                throw new Exception("Responsive viewport size changed manual height or exceeded bounded virtual capacity.");
            // A short replacement file fits entirely in this viewport: a late
            // selected declaration must not leave the beginning as blank space.
            string smallMap = "test/small";
            File.WriteAllText(PathFor(smallMap), "entity { entityDef small_first { class = \"idTrigger\"; } }\n"
                + string.Concat(Enumerable.Range(0, 70).Select(index => "// padding " + index + "\n"))
                + "entity { entityDef small_later { class = \"idTrigger\"; } }\n");
            source.RequestFind("query", "", false);
            form.Bind(context with { Map = smallMap, MapIdentity = "300:400", Selected = new("3:1", "small_later", "idTrigger", "") });
            await Browser("sourceFillsParent() && document.querySelector('.source-line[data-line=\"0\"]')?.textContent.includes('small_first') && [...document.querySelectorAll('.source-selected')].some(line=>line.textContent.includes('small_later'))");
            await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Emulation.clearDeviceMetricsOverride", "{}");
            form.ClientSize = new(1080, 780);
            form.Workspace.Publish(true);
            await Browser("sourceFillsParent() && document.querySelector('.control-source').clientHeight<800");
            form.Bind(context with { Map = "test/missing", MapIdentity = "500:600", Selected = null });
            await Browser("sourceFillsParent() && document.querySelectorAll('.source-line').length===0 && !document.querySelector('.source-match-current')");
            form.ClientSize = new(1200, 920);
            form.Workspace.Publish(true);
            await Browser("sourceFillsParent() && sourceViewportHeight()>sourceBaselineHeight+100");
            int stableRequests = requests;
            await Task.Delay(350);
            if (requests > stableRequests + 1) throw new Exception("A settled responsive viewport kept requesting itself in a feedback loop.");
            await Capture("entity-file-responsive-missing");
            Console.WriteLine("PASS: Entity File source follows native parent width/height at 100/125/150%, has no manual grip, preserves search and exact selection; emulated tall/short virtual windows, missing data and bounded requests; approved Wiki notice opens only its fixed injected destination.");
        }
        finally
        {
            if (form.Workspace?.Browser.CoreWebView2 is { } core)
                await core.CallDevToolsProtocolMethodAsync("Emulation.clearDeviceMetricsOverride", "{}");
            form.Close();
            Directory.Delete(directory, recursive: true);
        }
    }

    private static IEnumerable<UiNode> Descendants(UiNode node) => node.Controls.SelectMany(child => new[] { child }.Concat(Descendants(child)));
    private static async Task Wait(Func<bool> ready)
    {
        for (int attempt = 0; attempt < 600; attempt++) { if (ready()) return; await Task.Delay(50); }
        throw new TimeoutException("Entity file responsive model did not reach the expected state.");
    }
}
