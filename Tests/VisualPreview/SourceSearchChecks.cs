using LabPlus;
using LabPlus.Game;
using Microsoft.Web.WebView2.Core;
using System.Text.Json;

internal static class SourceSearchChecks
{
    internal static async Task Run(LabPlusForm owner, string output)
    {
        using var form = new LabPlusForm { Text = "Entity source search checks", ClientSize = new(1100, 780) };
        var source = new UiSourceText { DocumentId = "first", HighlightFirst = 0, HighlightLast = 5 };
        form.Controls.Add(source);
        string raw = "entity {\n entityDef test {\n class = \"idTrigger\";\n // Needle <script>globalThis.sourceInjected=true</script>\n }\n}\n"
            + string.Concat(Enumerable.Range(0, 25005).Select(index => "// = line " + index + "\n"))
            + "// needle at the final line\n";
        EntityTextDocument? document = EntityTextDocument.Parse(raw);
        EntitySourceSearch? search = null;
        void Window(int line)
        {
            if (document is null) return;
            source.FirstLine = Math.Clamp(line, 0, document.LineCount - 1);
            source.Lines = document.Window(source.FirstLine);
            search?.RefreshHighlights();
        }
        using var session = new EntitySourceSearch(source, Window, () => form.Workspace?.Publish(true));
        search = session;
        source.ViewportChanged += Window;
        source.TotalLines = document.LineCount;
        session.SetDocument(document);
        Window(0);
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
            throw new TimeoutException("Source search browser state did not arrive: " + expression);
        }
        async Task Query(string query)
        {
            await Script($"(() => {{ const input=document.querySelector('.source-search-input');input.focus();input.value={JsonSerializer.Serialize(query)};input.dispatchEvent(new Event('input',{{bubbles:true}})); }})()");
            await Wait(() => !source.FindBusy && source.FindQuery == query);
            await Browser("document.querySelector('.source-search-status').getAttribute('aria-busy')==='false'");
        }
        async Task Capture(string name)
        {
            using var image = File.Create(Path.Combine(output, name + ".png"));
            await form.Workspace.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
        }
        try
        {
            await Browser("document.querySelector('.source-search-input') !== null && document.querySelector('.source-height-grip') !== null");
            await Script("(() => { const input=document.querySelector('.source-search-input');input.focus();input.value='Needle';input.dispatchEvent(new Event('input',{bubbles:true}));input.blur(); })()");
            // A snapshot arriving before the debounce/ack must not replace the
            // typed query merely because the user already left the field.
            form.Workspace.Publish(true);
            await Wait(() => !source.FindBusy && source.FindQuery == "Needle");
            await Browser("document.querySelector('.source-search-input').value==='Needle'");
            await Query("needle");
            await Browser("document.querySelector('.source-search-status').textContent.startsWith('1 / 2') && document.querySelector('.source-match-current')?.textContent==='Needle'");
            await Browser("document.querySelectorAll('.source-selected').length>0 && !globalThis.sourceInjected && !document.querySelector('.control-source script')");
            await Script("document.querySelector('.source-search-next').click()");
            await Wait(() => !source.FindBusy && source.ScrollLine > 25000);
            await Browser("Number(document.querySelector('.source-match-current').closest('.source-line').dataset.line)>25000 && document.querySelector('.control-source').scrollTop>490000 && document.querySelector('.source-search-status').textContent.startsWith('2 / 2')");
            await Script("document.querySelector('.source-search-next').click()");
            await Wait(() => !source.FindBusy && source.ScrollLine == 3);
            await Script("document.querySelector('.source-search-previous').click()");
            await Wait(() => !source.FindBusy && source.ScrollLine > 25000);
            await Script("document.querySelector('.source-search-case input').click()");
            await Wait(() => !source.FindBusy && source.FindCaseSensitive && source.FindStatus.StartsWith("1 / 1"));
            await Browser("document.querySelector('.source-match-current')?.textContent==='needle'");
            await Query("=");
            await Wait(() => source.FindStatus.Contains("25") && !source.FindBusy);
            await Script("document.querySelector('.source-search-previous').click()");
            await Wait(() => !source.FindBusy && source.ScrollLine > 25000);
            await Browser("Number(document.querySelector('.source-match-current').closest('.source-line').dataset.line)>25000");
            await Query("<script>");
            await Browser("document.querySelector('.source-match-current')?.textContent==='<script>' && !globalThis.sourceInjected && !document.querySelector('.control-source script')");
            await Query("missing literal");
            await Browser("document.querySelector('.source-search-status').textContent==='No matches in the whole file.' && !document.querySelector('.source-match')");
            await Query("");
            await Browser("!document.querySelector('.source-match')");

            int height = source.ViewportHeight;
            await Script("document.querySelector('.source-height-grip').focus();document.querySelector('.source-height-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}))");
            await Wait(() => source.ViewportHeight == height + 24);
            await Script("document.querySelector('.source-height-grip').scrollIntoView({block:'center'})");
            await Browser("getComputedStyle(document.querySelector('.source-height-grip')).pointerEvents!=='none' && document.querySelector('.source-height-grip').getBoundingClientRect().width>100");
            string position = JsonSerializer.Deserialize<string>(await Script("JSON.stringify((()=>{const r=document.querySelector('.source-height-grip').getBoundingClientRect();return {x:r.left+r.width/2,y:r.top+r.height/2};})())"))!;
            using (var point = JsonDocument.Parse(position))
            {
                double x = point.RootElement.GetProperty("x").GetDouble(), y = point.RootElement.GetProperty("y").GetDouble();
                int before = source.ViewportHeight;
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mousePressed", x, y, button = "left", buttons = 1, clickCount = 1 }));
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mouseMoved", x, y = y + 80, button = "left", buttons = 1 }));
                await form.Workspace.Browser.CoreWebView2.CallDevToolsProtocolMethodAsync("Input.dispatchMouseEvent", JsonSerializer.Serialize(new { type = "mouseReleased", x, y = y + 80, button = "left", buttons = 0, clickCount = 1 }));
                await Wait(() => source.ViewportHeight == before + 80);
            }
            source.Enabled = false;
            form.Workspace.Publish(true);
            await Browser("getComputedStyle(document.querySelector('.source-height-grip')).pointerEvents!=='none' && document.querySelector('.source-search-input').disabled");
            height = source.ViewportHeight;
            await Script("document.querySelector('.source-height-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}))");
            await Wait(() => source.ViewportHeight == height + 24);
            source.Enabled = true;
            form.Workspace.Publish(true);

            // Cancel a debounced old-document query before a replacement arrives.
            source.RequestFind("query", "Needle", true);
            int retainedHeight = source.ViewportHeight;
            document = EntityTextDocument.Parse("entity {\n entityDef replacement {\n class = \"idTrigger\";\n // replacement only\n }\n}\n");
            source.DocumentId = "replacement";
            source.TotalLines = document.LineCount;
            source.ScrollLine = 0;
            source.ScrollRevision++;
            session.SetDocument(document);
            Window(0);
            form.Workspace.Publish(true);
            await Wait(() => !source.FindBusy && source.FindStatus == "No matches in the whole file.");
            await Browser("document.querySelector('.control-source').dataset.document==='replacement' && !document.querySelector('.source-match')");
            if (source.ViewportHeight != retainedHeight) throw new Exception("Reload reset the user's source height.");
            await Query("replacement only");
            await Browser("document.querySelector('.source-match-current')?.textContent==='replacement only'");
            foreach (double scale in new[] { 1.25, 1.5 })
            {
                form.Workspace.Browser.ZoomFactor = scale;
                await Script("document.querySelector('.source-search').scrollIntoView({block:'center'})");
                await Browser("document.querySelector('.source-search').scrollWidth<=document.querySelector('.source-search').clientWidth+1 && document.querySelector('.source-search-next').getBoundingClientRect().width>=document.querySelector('.source-search-next').scrollWidth-1");
                await Capture("entity-source-search-" + (int)(scale * 100));
            }
            form.Workspace.Browser.ZoomFactor = 1;
            session.SetDocument(null);
            document = null;
            source.DocumentId = "unavailable";
            source.TotalLines = 0;
            source.Lines = [];
            form.Workspace.Publish(true);
            await Browser("document.querySelector('.source-search-status').textContent==='No current-level source is available.' && !document.querySelector('.source-match')");
            await Script("globalThis.retiredSource=document.querySelector('.control-source-shell');retiredSource.querySelector('.source-search-input').value='retired';retiredSource.querySelector('.source-search-input').dispatchEvent(new Event('input',{bubbles:true}));");
            form.Controls.Remove(source);
            form.Workspace.Publish(true);
            await Browser("!document.querySelector('.control-source-shell')");
            await Script("retiredSource.querySelector('.source-search-next').click();retiredSource.querySelector('.source-height-grip').dispatchEvent(new KeyboardEvent('keydown',{key:'ArrowDown',bubbles:true}));");
            await Task.Delay(250);
            if (source.FindQuery != "replacement only" || source.ViewportHeight != retainedHeight) throw new Exception("Retired source listeners changed the model.");
            Console.WriteLine("PASS: visible whole-file literal search, case toggle, >20k matches, Next/Previous wrap, exact safe highlights, asynchronous document cancellation, source height pointer/keyboard/DPI and retired controls.");
        }
        finally { form.Close(); }
    }

    private static async Task Wait(Func<bool> ready)
    {
        for (int attempt = 0; attempt < 600; attempt++) { if (ready()) return; await Task.Delay(50); }
        throw new TimeoutException("Source search model did not reach the expected state.");
    }
}
