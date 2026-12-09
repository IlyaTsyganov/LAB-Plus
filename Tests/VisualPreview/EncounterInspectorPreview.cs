using LabPlus;
using LabPlus.Configuration;
using LabPlus.Game;
using Microsoft.Web.WebView2.Core;
using System.Globalization;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

internal static class EncounterInspectorPreview
{
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;
    [DllImport("user32.dll")] private static extern nint GetWindow(nint window, uint command);
    [DllImport("user32.dll", EntryPoint = "GetWindowLongPtrW")] private static extern nint GetWindowLongPtr(nint window, int index);
    private static T Field<T>(object instance, string name) => (T)instance.GetType().GetField(name, Private)!.GetValue(instance)!;
    private static void Check(bool value, string message) { if (!value) throw new Exception(message); }

    internal static async Task Run(LabPlusForm owner, string output)
    {
        string directory = Path.Combine(output, "encounter-inspector-fixture-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        string executable = Path.Combine(directory, "installation", "DOOMEternalx64vk.exe");
        string source = Path.Combine(Path.GetDirectoryName(executable)!, "overrides", "maps", "test", "map.entities");
        Directory.CreateDirectory(Path.GetDirectoryName(source)!);
        static string Event(int index, string name, string arguments, string extra = "") =>
            $"item[{index}] = {{ eventCall = {{ eventDef = \"{name}\"; args = {{ {arguments} }} }} {extra} }}\n";
        const string maintain = "num = 1; item[0] = { int = -1; }";
        const string multiple = "num = 3; item[0] = { int = 2; } item[1] = { encounterLogicOperator_t = \"ENCOUNTER_LOGICAL_OP_AND\"; } item[2] = { bool = false; }";
        const string remaining = "num = 4; item[0] = { eEncounterSpawnType_t = \"ENCOUNTER_SPAWN_ANY\"; } item[1] = { int = 0; } item[2] = { string = \"main\"; } item[3] = { bool = true; }";
        var authored = new StringBuilder("""
            entity { entityDef manager { class = "idEncounterManager";
              edit = { exitTriggers = { marker = "keep authored exit fields"; }
                encounterComponent = { entityEvents = { num = 3;
                  item[0] = { entity = "manager"; events = { num = 260;
            """);
        for (int index = 0; index < 260; ++index)
            authored.Append(index switch
            {
                0 => Event(index, "maintainAICount", maintain),
                240 => Event(index, "waitMulitpleConditions", multiple),
                241 => Event(index, "waitAIRemaining", remaining),
                242 => Event(index, "customUnknownEvent", "num = 1; item[0] = { string = \"<script>globalThis.inspectorInjected=true</script>\"; }", "future = { note = \"preserve unknown fields\"; }"),
                _ => Event(index, "wait", "num = 1; item[0] = { float = 1; }")
            });
        authored.Append("} } item[1] = { entity = \"manager\"; events = { num = 0; } }\nitem[2] = { entity = \"manager\"; events = { num = 2;\n")
            .Append(Event(0, "waitMulitpleConditions", multiple)).Append(Event(1, "waitAIRemaining", remaining))
            .Append("} } } } } } }\n")
            .Append("entity { entityDef entry_volume { class = \"idEncounterTrigger_Commit\"; } }\n")
            .Append("entity { entityDef flag_trigger { class = \"idEncounterTrigger_RaiseUserFlag\"; } }\n");
        File.WriteAllText(source, authored.ToString());
        var parsedResult = EncounterScriptDocument.Parse(EntityTextDocument.Parse(authored.ToString()), "manager");
        var parsed = parsedResult.Document ?? throw new Exception("Scenario fixture source did not parse: " + parsedResult.Message);
        Check(parsed.Scripts.Select(item => item.Index).SequenceEqual([0, 1, 2])
            && parsed.Scripts.All(item => item.BindingSupported) && parsed.Scripts[1].Events.Count == 0,
            "Observed scenario fixture must preserve canonical counted script slots, including the empty middle script.");

        int process = 1234, stage = 0, scriptIndex = 0, bindingMode = 0;
        bool publishHighlight = true;
        string map = "test/map", world = "100:200", phase = "live";
        string request = Path.Combine(directory, "encounter-inspector-1234.request");
        string highlightRequest = Path.Combine(directory, "encounter-highlight-1234.request");
        string unrelatedHighlight = Path.Combine(directory, "level-state-highlight-1234.txt");
        File.WriteAllText(unrelatedHighlight, "Unrelated Level State owner");
        bool PublishManagers() => EntitySourceChecks.TryPublishSnapshot(Path.Combine(directory, "active-encounters-1234.tsv"),
            [$"#LABPLUS_ENCOUNTERS_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\tlive\t{map}\t0", "columns",
             "10\t3\tmanager\tTest encounter\t1\t1\t0\t0\t0\t0\t4"]);
        static string[]? RequestFields(string path, int count)
        {
            try
            {
                if (!File.Exists(path)) return null;
                string[] fields = File.ReadAllText(path).TrimEnd('\r', '\n').Split('\t');
                return fields.Length == count ? fields : null;
            }
            catch (IOException error) when ((error.HResult & 0xffff) is 2 or 32 or 33) { return null; }
        }
        void PublishHighlight(long now)
        {
            if (!publishHighlight) return;
            var fields = RequestFields(highlightRequest, 13);
            if (fields is null) return;
            bool pin = fields[5] == "pin";
            EntitySourceChecks.TryPublishSnapshot(Path.Combine(directory, "encounter-highlight-1234.tsv"),
                [$"#LABPLUS_ENCOUNTER_HIGHLIGHT_V1\t1234\t{now}\t{fields[3]}\t{fields[4]}\t{(pin ? "ready" : "inspected")}\t{fields[6]}\t{fields[7]}\t10\t3\t{fields[10]}\t{fields[11]}\t{fields[12]}\t{(pin ? "bounds" : "none")}\tSynthetic visual bounds acknowledgement\t0",
                 "T\tCommit\tcommitTriggers\t12\t4\tentry_volume\tidEncounterTrigger_Commit\tbounds\tavailable",
                 "T\tUser flag\tuserFlagTriggers\t13\t4\tflag_trigger\tidEncounterTrigger_RaiseUserFlag\tnone\tunavailable",
                 "T\tExit\texitTriggers\t12\t4\tentry_volume\tidEncounterTrigger_Commit\tbounds\tavailable"]);
        }
        void Publish()
        {
            PublishManagers();
            long now = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
            PublishHighlight(now);
            var fields = RequestFields(request, 6);
            if (fields is null) return;
            var lines = new List<string> { $"#LABPLUS_ENCOUNTER_INSPECTOR_V1\t1234\t{now}\t{fields[3]}\t{phase}\t{map}\t{world}\t10\t3\t{scriptIndex}\t1\tmanager\tSynthetic inspector fixture" };
            if (phase is "live" or "paused")
            {
                lines.AddRange([
                    "C\tm\t\tmaintain\tidEncounterEvent_MaintainAICount\t3\t8\t-1\t3\t0\t1\t-1\tunknown\tCumulative respawns are distinct from tracked actors\t",
                    "C\tw\t\twait_multiple\tidEncounterEvent_WaitMultipleConditions\t2\t?\t?\t?\t-1\t1\t1\tunknown\tAND; native evaluator is not called\t",
                    $"C\tw1\tw\twait_ai_remaining\tidEncounterEvent_WaitAIRemaining\t0\t{(stage == 0 ? 1 : 0)}\t?\t?\t-1\t1\t1\t{(stage == 0 ? "pending" : "met")}\tAI remaining threshold: 0\t",
                    "C\tw2\tw\tunknown_wait\tidEncounterEvent_CustomWait\t?\t?\t?\t?\t-1\t-1\t-1\tunknown\tUnknown wait preserved without calling evaluator\t",
                    "A\tm\t31\t2\tidAI2\tconfirmed_dead\t0\t100\tdead\tmaintain tracked\tExplicit death observation",
                    "A\tm\t32\t2\tidAI2\tunknown_hp\t?\t?\tunknown\tmaintain tracked\tHealth read unavailable"
                ]);
                lines.Add(stage == 0 ? "A\tm\t30\t2\tidAI2\talive_imp\t60\t100\talive\tmaintain tracked\tVerified alive observation"
                    : "A\tm\t34\t2\tidAI2\tnew_spawn\t100\t100\talive\tmaintain tracked\tObserved after connection");
            }
            EntitySourceChecks.TryPublishSnapshot(Path.Combine(directory, "encounter-inspector-1234.tsv"), lines.ToArray());
            var execution = new List<string> { $"#LABPLUS_ENCOUNTER_EXECUTION_V1\t1234\t{now}\t{fields[3]}\t{phase}\t{map}\t{world}\t10\t3\t{scriptIndex}\t{(bindingMode == 1 ? "unavailable" : "exact")}\tSynthetic observed provenance" };
            if (phase is "live" or "paused" && bindingMode != 1)
            {
                var addresses = new[] { (Script: 0, Event: 0, Occurrence: 100, Command: "m"),
                    (Script: scriptIndex, Event: scriptIndex == 0 ? 240 : 0, Occurrence: scriptIndex == 0 ? 101 : 103, Command: "w"),
                    (Script: scriptIndex, Event: scriptIndex == 0 ? 241 : 1, Occurrence: scriptIndex == 0 ? 102 : 104, Command: "w1") };
                foreach (var address in addresses)
                {
                    var item = parsed.Scripts.Single(item => item.Index == address.Script).Events.Single(item => item.Index == address.Event);
                    execution.Add($"P\t{address.Script}\t{address.Event}\t{item.Name}\tmanager\texact\t1\t0\t{item.Arguments.Count}");
                    foreach (var argument in item.Arguments)
                    {
                        string type = argument.Type, value = argument.Value, schema = type, kind = type, hex;
                        int tag = 105;
                        if (type == "bool") { tag = 98; hex = value == "true" ? "0000000000000001" : "0000000000000000"; }
                        else if (type == "string") { tag = 115; schema = "char*"; hex = Convert.ToHexStringLower(Encoding.UTF8.GetBytes(value)); }
                        else if (type == "int") hex = unchecked((ulong)long.Parse(value, CultureInfo.InvariantCulture)).ToString("x16", CultureInfo.InvariantCulture);
                        else { kind = "int"; hex = type == "encounterLogicOperator_t" ? "0000000000000000" : "0000000100000000"; }
                        if (bindingMode == 2 && address.Command == "m") hex = "0000000000000000";
                        execution.Add($"T\t{address.Script}\t{address.Event}\t{argument.Index}\t{tag}\t{schema}\t{kind}\t{hex}\t{value}\texact");
                    }
                    execution.Add($"D\t{address.Occurrence}\t{address.Script}\t{address.Event}\t{item.Name}\treturned\texact\t{now - 100}");
                    execution.Add($"B\t{address.Command}\t{address.Occurrence}\texact");
                }
                execution.Add("E\tencounterLogicOperator_t\tENCOUNTER_LOGICAL_OP_AND\t0000000000000000\texact");
                execution.Add("E\teEncounterSpawnType_t\tENCOUNTER_SPAWN_ANY\t0000000100000000\texact");
            }
            EntitySourceChecks.TryPublishSnapshot(Path.Combine(directory, "encounter-execution-1234.tsv"), execution.ToArray());
        }
        Check(PublishManagers(), "Initial encounter fixture publication failed.");
        // Avoid phase-locking this UI-thread producer to the form's 100 ms
        // reader; production publishes the pair independently on its worker.
        using var writer = new System.Windows.Forms.Timer { Interval = 150 };
        writer.Tick += (_, _) => Publish(); writer.Start();
        using var parent = new ActiveEncountersForm(new LabPlusSettings(), directory, () => { }, () => process, () => executable);
        parent.Show(owner);
        async Task Wait(Func<bool> ready)
        {
            var deadline = DateTime.UtcNow.AddSeconds(25);
            while (!ready() && DateTime.UtcNow < deadline) await Task.Delay(50);
            Check(ready(), "Encounter Inspector state did not arrive before its deadline.");
        }
        await Wait(() => parent.Workspace?.Ready.IsCompletedSuccessfully == true && Field<UiTable>(parent, "_grid").RowCount == 1);
        var rowDeadline = DateTime.UtcNow.AddSeconds(20);
        while (JsonSerializer.Deserialize<bool?>(await parent.Workspace!.Browser.ExecuteScriptAsync("Boolean(document.querySelector('tbody tr[data-row] td'))")) != true)
        { Check(DateTime.UtcNow < rowDeadline, "Encounter manager DOM row was not published."); await Task.Delay(50); }
        await parent.Workspace!.Browser.ExecuteScriptAsync("document.querySelector('tbody tr[data-row] td').click()");
        await Wait(() => Field<UiAction>(parent, "_inspect").Enabled);
        Field<UiAction>(parent, "_inspect").PerformClick();
        var form = Field<EncounterInspectorForm>(parent, "_inspector");
        await Wait(() => form.Workspace?.Ready.IsCompletedSuccessfully == true);
        Task<string> Script(string code) => form.Workspace!.Browser.ExecuteScriptAsync(code);
        async Task Browser(string expression)
        {
            var deadline = DateTime.UtcNow.AddSeconds(25);
            while (DateTime.UtcNow < deadline)
            { if (JsonSerializer.Deserialize<bool?>(await Script("Boolean(" + expression + ")")) == true) return; await Task.Delay(50); }
            string diagnostic = await Script("JSON.stringify({text:document.body.innerText,flow:(()=>{const r=document.querySelector('[data-event=\"0:240\"]')?.getBoundingClientRect(),p=document.querySelector('.ef-scenario-scroll');return {width:innerWidth,height:innerHeight,row:r&&{top:r.top,bottom:r.bottom,height:r.height},viewport:p&&{top:p.getBoundingClientRect().top,bottom:p.getBoundingClientRect().bottom,height:p.clientHeight,scroll:p.scrollTop}}})()})");
            File.WriteAllText(Path.Combine(output, "encounter-inspector-failure.txt"), diagnostic);
            using (var image = File.Create(Path.Combine(output, "encounter-inspector-failure.png")))
                await form.Workspace!.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
            throw new TimeoutException("Encounter browser assertion: " + expression + "; " + diagnostic);
        }
        async Task Tab(string name)
        {
            await Script($"(()=>{{const button=[...document.querySelectorAll('.control-tab-nav button')].find(e=>e.textContent==={JsonSerializer.Serialize(name)});button.click();button.scrollIntoView({{block:'start'}})}})()");
        }
        async Task Capture(string name)
        { using var image = File.Create(Path.Combine(output, name + ".png")); await form.Workspace!.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image); }
        const string visibleSourceHit = "(()=>{const e=document.querySelector('.control-source .source-selected'),s=document.querySelector('.control-source'),c=document.querySelector('.research-content');if(!e||!s||!c)return false;const r=e.getBoundingClientRect(),v=s.getBoundingClientRect(),p=c.getBoundingClientRect();return r.top>=Math.max(v.top,p.top)-1&&r.bottom<=Math.min(v.bottom,p.bottom)+1})()";
        async Task Jump()
        {
            var flow = Field<UiEncounterFlow>(form, "_flow");
            long revision = flow.ScrollRevision;
            var deadline = DateTime.UtcNow.AddSeconds(25);
            while (flow.ScrollRevision == revision && DateTime.UtcNow < deadline)
            {
                // A torn two-file observation intentionally disables navigation;
                // send the explicit click only after the control becomes ready.
                await Script("(()=>{const b=[...document.querySelectorAll('.ef-toolbar button')].find(e=>e.textContent==='Jump to active');if(b&&!b.disabled)b.click()})()");
                await Task.Delay(50);
            }
            Check(flow.ScrollRevision != revision, "An enabled Jump did not acknowledge a navigation request.");
        }
        try
        {
            await Browser("document.querySelector('.encounter-flow')?.dataset.binding==='Exact' && document.querySelector('.encounter-flow').dataset.selected==='0:240' && document.querySelectorAll('.ef-step').length<=160 && document.querySelector('.ef-scenario-scroll').scrollTop>1000");
            await Browser(visibleSourceHit + " && document.querySelector('.research-content').scrollTop<1 && document.querySelector('.ef-scenario').getBoundingClientRect().top>=document.querySelector('.research-content').getBoundingClientRect().top && document.querySelector('.ef-waits').getBoundingClientRect().height>40");
            await Capture("encounter-exact-source-default-size");
            Check(form.ShowInTaskbar && form.Host!.ShowInTaskbar && form.Host.Owner is null && GetWindow(form.Handle, 4) == 0
                && (GetWindowLongPtr(form.Handle, -20).ToInt64() & 0x40000) != 0 && ReferenceEquals(form.WindowOwner, parent), "Inspector must have an independent taskbar window and logical parent.");
            await Browser("document.querySelectorAll('.ef-waits .ef-activity').length===3 && document.querySelectorAll('.ef-maintains .ef-activity').length===1 && document.querySelectorAll('.ef-child-condition').length===2 && document.querySelector('.ef-right').textContent.includes('Unlimited') && document.querySelector('.ef-right').textContent.includes('≥ 1 observed') && document.querySelector('[data-event=\"0:240\"]').classList.contains('ef-wait-observed') && document.querySelector('.ef-waits').textContent.includes('AND')");
            foreach (double scale in new[] { 1d, 1.25, 1.5 })
            {
                form.Workspace!.Browser.ZoomFactor = scale;
                await Browser($"Math.abs(innerWidth-{(form.Workspace.Browser.ClientSize.Width / scale).ToString(CultureInfo.InvariantCulture)})<=2");
                await Script("document.querySelector('.encounter-flow').scrollIntoView({block:'start'})");
                await Jump();
                await Browser("document.documentElement.scrollWidth<=innerWidth+1");
                await Browser("[...document.querySelectorAll('.ef-waits,.ef-maintains')].every(e=>{const r=e.getBoundingClientRect(),p=document.querySelector('.ef-right').getBoundingClientRect();return r.height>=45&&r.top>=p.top&&r.bottom<=p.bottom+1})");
                await Browser("(()=>{const r=document.querySelector('[data-event=\"0:240\"]').getBoundingClientRect(),p=document.querySelector('.ef-scenario-scroll').getBoundingClientRect();return r.top>=p.top-1&&r.bottom<=p.bottom+1})()");
                await Browser(visibleSourceHit);
                await Capture("encounter-scenario-blockers-" + (int)(scale * 100));
            }
            form.Workspace!.Browser.ZoomFactor = 1;
            await Browser($"Math.abs(innerWidth-{form.Workspace.Browser.ClientSize.Width})<=2");
            await Jump();
            await Browser("(()=>{const r=document.querySelector('[data-event=\"0:240\"]').getBoundingClientRect(),p=document.querySelector('.ef-scenario-scroll').getBoundingClientRect();return r.top>=p.top-1&&r.bottom<=p.bottom+1})()");
            await Script("globalThis.stepNode=document.querySelector('[data-event=\"0:240\"]');globalThis.stepScroll=document.querySelector('.ef-scenario-scroll').scrollTop;globalThis.stepOuter=document.querySelector('.research-content').scrollTop");
            stage = 1;
            await Browser("document.querySelector('.ef-waits').textContent.includes('Tracked threshold met') && document.querySelector('[data-event=\"0:240\"]')===globalThis.stepNode && Math.abs(document.querySelector('.ef-scenario-scroll').scrollTop-globalThis.stepScroll)<1 && Math.abs(document.querySelector('.research-content').scrollTop-globalThis.stepOuter)<1 && document.querySelector('.encounter-flow').dataset.selected==='0:240'");
            await Script("document.querySelector('[data-event=\"0:225\"]').click()");
            await Browser("document.querySelector('.encounter-flow').dataset.follow==='false' && document.querySelector('.encounter-flow').dataset.selected==='0:225'");
            scriptIndex = 2;
            await Browser("document.querySelector('.ef-waits .ef-source-link').textContent.includes('2:0') && document.querySelector('.ef-maintains .ef-source-link').textContent.includes('0:0') && document.querySelector('.encounter-flow').dataset.selected==='0:225'");
            await Script("[...document.querySelectorAll('.ef-toolbar button')].find(e=>e.textContent==='Jump to active').click()");
            await Browser("document.querySelector('.encounter-flow').dataset.selected==='2:0' && document.querySelector('.encounter-flow').dataset.follow==='true'");
            await Script("document.querySelector('.ef-pin').click()");
            await Browser("document.querySelector('.ef-pinned').textContent.includes('2:0') && document.querySelector('.ef-pinned').textContent.includes('Manager exit is a separate state')");
            bindingMode = 1;
            await Browser("document.querySelector('.encounter-flow').dataset.binding==='Unavailable' && document.querySelectorAll('.ef-wait-observed,.ef-maintain-observed').length===0 && [...document.querySelectorAll('.ef-source-link')].every(e=>e.disabled) && document.querySelector('.ef-history').hidden && document.querySelectorAll('.ef-waits .ef-activity').length===3");
            bindingMode = 2;
            await Browser("document.querySelector('.encounter-flow').dataset.binding==='Mismatch' && document.querySelectorAll('.ef-wait-observed,.ef-maintain-observed').length===0");
            bindingMode = 0;
            await Browser("document.querySelector('.encounter-flow').dataset.binding==='Exact'");
            await Script("document.querySelector('[aria-label=\"Browse authored script\"]').value='0';document.querySelector('[aria-label=\"Browse authored script\"]').dispatchEvent(new Event('change',{bubbles:true}))");
            await Browser("document.querySelector('[data-event=\"0:0\"]') && document.querySelector('.encounter-flow').dataset.selected==='0:0'");
            await Script("[...document.querySelectorAll('.ef-pager button')].find(e=>e.textContent==='Next events').click()");
            await Browser("document.querySelector('[data-event=\"0:242\"]')");
            await Script("document.querySelector('[data-event=\"0:242\"]').click()");
            await Browser("document.querySelector('.control-source').textContent.includes('preserve unknown fields') && globalThis.inspectorInjected!==true && document.querySelector('.control-source .source-selected')");
            await Browser(visibleSourceHit);
            await Tab("Source");
            await Capture("encounter-unknown-event-source");
            await Script("(()=>{const input=document.querySelector('.source-search-input');input.value='entry_volume';input.dispatchEvent(new Event('input',{bubbles:true}));input.blur()})()");
            await Browser("document.querySelector('.source-search-status').textContent.startsWith('1 / 1') && document.querySelector('.source-match-current')?.textContent==='entry_volume' && document.querySelector('.encounter-flow').dataset.follow==='false'");
            await Script("[...document.querySelectorAll('button')].find(e=>e.textContent==='Show full manager source').click()");
            await Browser("document.querySelector('.control-source').textContent.includes('keep authored exit fields')");
            await Browser(visibleSourceHit);
            await Tab("Actors");
            await Browser("document.querySelectorAll('[data-presentation=encounter-actors] tbody tr[data-row]').length===4 && document.querySelector('tr.table-tone-positive') && document.querySelector('tr.table-tone-negative') && document.querySelector('tr.table-tone-muted')");
            await Capture("encounter-observed-actors");
            await Tab("Triggers");
            await Browser("document.querySelectorAll('.et-row').length===3 && new Set([...document.querySelectorAll('.et-row')].map(e=>e.dataset.trigger)).size===3 && [...document.querySelectorAll('.et-actions button')].find(e=>e.textContent==='Show in world')?.disabled===false && document.querySelector('.et-badges').textContent.includes('Exact declaration')");
            Check(RequestFields(highlightRequest, 13)?[5] == "inspect", "Browsing the inspector must not acquire a world render pin.");
            await Script("document.querySelectorAll('.et-row')[1].click()");
            await Browser("document.querySelector('.et-badges').textContent.includes('No drawable volume') && [...document.querySelectorAll('.et-actions button')].find(e=>e.textContent==='Show in world').disabled");
            await Script("document.querySelectorAll('.et-row')[0].click()");
            await Browser("![...document.querySelectorAll('.et-actions button')].find(e=>e.textContent==='Show in world').disabled");
            await Script("[...document.querySelectorAll('.et-actions button')].find(e=>e.textContent==='Show in world').click()");
            await Browser("document.querySelector('.et-world').textContent.includes('World outline ready') && document.querySelector('.et-world').textContent.includes('12 / 4')");
            Check(RequestFields(highlightRequest, 13)?[5] == "pin", "Explicit Show did not publish the owner-scoped pin request.");
            publishHighlight = false;
            await Browser("document.querySelector('.et-world').textContent.includes('no fresh native acknowledgement') && !document.querySelector('.et-world').textContent.includes('World outline ready') && ![...document.querySelectorAll('.et-actions button')].find(e=>e.textContent==='Clear highlight').disabled");
            publishHighlight = true;
            await Browser("document.querySelector('.et-world').textContent.includes('World outline ready')");
            await Script("document.querySelectorAll('.et-row')[1].click()");
            await Browser("document.querySelector('.et-world').textContent.includes('12 / 4') && [...document.querySelectorAll('.et-actions button')].find(e=>e.textContent==='Show in world').disabled");
            await Capture("encounter-trigger-bounds");
            await Script("globalThis.retiredTrigger=document.querySelector('.et-row')");
            await Script("[...document.querySelectorAll('.et-actions button')].find(e=>e.textContent==='Clear highlight').click()");
            await Browser("document.querySelector('.et-world').textContent.includes('No world highlight selected')");
            Check(File.ReadAllText(unrelatedHighlight) == "Unrelated Level State owner", "Encounter cleanup modified another tool's highlight channel.");
            form.WindowState = FormWindowState.Minimized;
            Field<UiAction>(parent, "_inspect").PerformClick();
            await Wait(() => form.WindowState != FormWindowState.Minimized);
            Check(ReferenceEquals(form, Field<EncounterInspectorForm>(parent, "_inspector")), "Reopen duplicated a minimized inspector.");
            world = "100:201";
            await Browser("document.body.innerText.includes('Select the current manager') && document.querySelectorAll('.ef-step').length===0 && document.querySelectorAll('.et-row').length===0");
            await Wait(() => !File.Exists(highlightRequest));
            await Script("globalThis.retiredTrigger.click()");
            Check(!File.Exists(highlightRequest), "Retired trigger row reacquired a highlight after a world transition.");
            Field<UiAction>(parent, "_inspect").PerformClick();
            await Browser("document.querySelector('.encounter-flow').dataset.binding==='Exact'");
            phase = "unsupported_profile";
            await Browser("document.querySelector('.encounter-flow').dataset.binding==='Unavailable' && document.querySelectorAll('.ef-step').length>0");
            form.Close();
            Field<UiAction>(parent, "_inspect").PerformClick();
            form = Field<EncounterInspectorForm>(parent, "_inspector");
            await Wait(() => form.Workspace?.Ready.IsCompletedSuccessfully == true);
            await Browser("document.body.innerText.includes('Authored source for selected manager') && document.querySelectorAll('.ef-step').length>0 && document.querySelectorAll('.ef-wait-observed,.ef-maintain-observed').length===0");
            map = "test/other";
            await Browser("document.body.innerText.includes('map changed') && document.querySelectorAll('.ef-step').length===0");
            bool cancel = true;
            parent.FormClosing += (_, e) => e.Cancel = cancel;
            parent.Close();
            Check(!parent.IsDisposed && !form.IsDisposed, "Canceled parent closing disposed inspector.");
            cancel = false; parent.Close();
            await Wait(() => form.IsDisposed && !File.Exists(request) && !File.Exists(highlightRequest));
            Console.WriteLine("PASS: Scenario + blockers real WebView; paired production file readers/typed binding, source paging/follow/manual pin/counter stability, persistent maintain origins, unavailable/mismatch fail-closed, unknown source escaping, actor history, explicit geometry/owned highlight, independent taskbar/reuse/cleanup, map/world guards, 100/125/150%. Synthetic observations only; no game session or render callback.");
        }
        finally { if (!parent.IsDisposed) parent.Close(); }
    }
}
