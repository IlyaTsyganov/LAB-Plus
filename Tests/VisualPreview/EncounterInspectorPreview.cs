using LabPlus;
using LabPlus.Configuration;
using Microsoft.Web.WebView2.Core;
using System.Reflection;
using System.Runtime.InteropServices;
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
        File.WriteAllText(source, """
            entity {
              entityDef manager {
                class = "idEncounterManager";
                edit = {
                  exitTriggers = { marker = "keep authored exit fields"; }
                  encounterComponent = {
                    entityEvents = {
                      num = 1;
                      item[0] = {
                        entity = "manager";
                        events = {
                          num = 3;
                          item[0] = { eventCall = { eventDef = "maintainAICount"; args = { num = 1; item[0] = { int = -1; } } } }
                          item[1] = { eventCall = { eventDef = "waitAIRemaining"; args = { num = 4; item[0] = { eEncounterSpawnType_t = "ENCOUNTER_SPAWN_ANY"; } item[1] = { int = 0; } item[2] = { string = "main"; } item[3] = { bool = true; } } } }
                          item[2] = { eventCall = { eventDef = "customUnknownEvent"; args = { num = 1; item[0] = { string = "<script>globalThis.inspectorInjected=true</script>"; } } } future = { note = "preserve unknown fields"; } }
                        }
                      }
                    }
                  }
                }
              }
            }
            """);
        int process = 1234, stage = 0;
        string map = "test/map", world = "100:200", phase = "live";
        string request = Path.Combine(directory, "encounter-inspector-1234.request");
        string runtime = Path.Combine(directory, "encounter-inspector-1234.tsv");
        bool PublishManagers() => EntitySourceChecks.TryPublishSnapshot(Path.Combine(directory, "active-encounters-1234.tsv"),
            [$"#LABPLUS_ENCOUNTERS_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\tlive\t{map}\t0", "columns",
             "10\t3\tmanager\tTest encounter\t1\t1\t0\t0\t0\t0\t4"]);
        void Publish()
        {
            PublishManagers();
            string[] fields;
            try
            {
                if (!File.Exists(request)) return;
                fields = File.ReadAllText(request).TrimEnd('\r', '\n').Split('\t');
            }
            catch (IOException error) when ((error.HResult & 0xffff) is 2 or 32 or 33) { return; }
            if (fields.Length != 6) return;
            var lines = new List<string> { $"#LABPLUS_ENCOUNTER_INSPECTOR_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\t{fields[3]}\t{phase}\t{map}\t{world}\t10\t3\t0\t1\tmanager\tSynthetic inspector fixture" };
            if (phase is "live" or "paused")
            {
                lines.AddRange([
                    "C\tm\t\tmaintain\tidEncounterEvent_MaintainAICount\t3\t8\t-1\t3\t0\t1\t-1\tunknown\tCumulative respawns are distinct from tracked actors\t",
                    "C\tw\t\twait_multiple\tidEncounterEvent_WaitMultipleConditions\t2\t?\t?\t?\t-1\t1\t1\tunknown\tAND; native evaluator is not called\t",
                    "C\tw1\tw\twait_ai_remaining\tidEncounterEvent_WaitAIRemaining\t0\t1\t?\t?\t-1\t1\t1\tpending\tAI remaining threshold: 0\t",
                    "C\tw2\tw\tunknown_wait\tidEncounterEvent_CustomWait\t?\t?\t?\t?\t-1\t-1\t-1\tunknown\tUnknown wait preserved without calling evaluator\t",
                    "A\tm\t31\t2\tidAI2\tconfirmed_dead\t0\t100\tdead\tmaintain tracked\tExplicit death observation",
                    "A\tm\t32\t2\tidAI2\tunknown_hp\t?\t?\tunknown\tmaintain tracked\tHealth read unavailable"
                ]);
                if (stage == 0) lines.Add("A\tm\t30\t2\tidAI2\talive_imp\t60\t100\talive\tmaintain tracked\tVerified alive observation");
                else lines.Add("A\tm\t34\t2\tidAI2\tnew_spawn\t100\t100\talive\tmaintain tracked\tObserved after connection");
            }
            EntitySourceChecks.TryPublishSnapshot(runtime, lines.ToArray());
        }
        Check(PublishManagers(), "Initial encounter fixture publication failed.");
        using var writer = new System.Windows.Forms.Timer { Interval = 200 };
        writer.Tick += (_, _) => Publish();
        writer.Start();
        using var parent = new ActiveEncountersForm(new LabPlusSettings(), directory, () => { }, () => process, () => executable);
        parent.Show(owner);
        async Task Wait(Func<bool> ready)
        {
            var deadline = DateTime.UtcNow.AddSeconds(25);
            while (!ready() && DateTime.UtcNow < deadline) await Task.Delay(50);
            Check(ready(), "Encounter Inspector state did not arrive before its deadline.");
        }
        await Wait(() => parent.Workspace?.Ready.IsCompletedSuccessfully == true);
        await Wait(() => Field<UiTable>(parent, "_grid").RowCount == 1);
        var rowDeadline = DateTime.UtcNow.AddSeconds(20);
        while (JsonSerializer.Deserialize<bool?>(await parent.Workspace!.Browser.ExecuteScriptAsync("Boolean(document.querySelector('tbody tr[data-row] td'))")) != true)
        {
            Check(DateTime.UtcNow < rowDeadline, "Encounter manager DOM row was not published.");
            await Task.Delay(50);
        }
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
            {
                if (JsonSerializer.Deserialize<bool?>(await Script("Boolean(" + expression + ")")) == true) return;
                await Task.Delay(50);
            }
            string diagnostic = await Script("document.body.innerText");
            File.WriteAllText(Path.Combine(output, "encounter-inspector-failure.txt"), diagnostic);
            using (var image = File.Create(Path.Combine(output, "encounter-inspector-failure.png")))
                await form.Workspace!.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
            throw new TimeoutException("Encounter browser assertion: " + expression + "; " + diagnostic);
        }
        async Task Tab(string name)
        {
            await Script($"[...document.querySelectorAll('.control-tab-nav button')].find(e=>e.textContent==={JsonSerializer.Serialize(name)}).click()");
        }
        async Task Capture(string name)
        {
            using var image = File.Create(Path.Combine(output, name + ".png"));
            await form.Workspace!.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
        }
        try
        {
            await Browser("document.querySelectorAll('[data-presentation=encounter-runtime] tbody tr[data-row]').length===4 && document.body.innerText.includes('≥ 1 observed')");
            Check(form.ShowInTaskbar && form.Host!.ShowInTaskbar && form.Host.Owner is null && GetWindow(form.Handle, 4) == 0
                && (GetWindowLongPtr(form.Handle, -20).ToInt64() & 0x40000) != 0 && ReferenceEquals(form.WindowOwner, parent),
                "Inspector is not an independent native taskbar window with logical parent ownership.");
            await Browser("document.querySelectorAll('tr.table-tone-accent').length===3 && document.body.innerText.includes('↳ idEncounterEvent_WaitAIRemaining') && getComputedStyle(document.querySelector('tr.table-tone-accent td')).color==='rgb(240, 205, 130)'");
            await Capture("encounter-inspector-runtime");
            form.WindowState = FormWindowState.Minimized;
            Field<UiAction>(parent, "_inspect").PerformClick();
            await Wait(() => form.WindowState != FormWindowState.Minimized);
            Check(ReferenceEquals(form, Field<EncounterInspectorForm>(parent, "_inspector")), "Reopen duplicated a minimized inspector.");
            await Tab("Static script plan");
            await Browser("document.querySelectorAll('[data-presentation=encounter-plan] tbody tr[data-row]').length===3 && document.querySelector('.control-source')");
            await Script("document.querySelectorAll('[data-presentation=encounter-plan] tbody tr[data-row]')[2].querySelector('td').click()");
            await Browser("document.querySelector('.control-source').textContent.includes('preserve unknown fields') && globalThis.inspectorInjected!==true");
            await Script("[...document.querySelectorAll('button')].find(e=>e.textContent==='Show full manager source').click()");
            await Browser("document.querySelector('.control-source').textContent.includes('keep authored exit fields')");
            await Capture("encounter-inspector-script");
            await Script("document.querySelector('.control-source').scrollIntoView({block:'start'})");
            await Capture("encounter-inspector-script-raw");
            await Tab("Observed actors");
            await Browser("document.querySelectorAll('[data-presentation=encounter-actors] tbody tr[data-row]').length===3 && getComputedStyle(document.querySelector('tr.table-tone-positive td')).color==='rgb(140, 229, 160)' && getComputedStyle(document.querySelector('tr.table-tone-negative td')).color==='rgb(228, 154, 154)' && getComputedStyle(document.querySelector('tr.table-tone-muted td')).color==='rgb(154, 160, 168)'");
            stage = 1;
            await Browser("document.body.innerText.includes('new_spawn') && document.body.innerText.includes('unobserved') && document.querySelectorAll('[data-presentation=encounter-actors] tbody tr[data-row]').length===4");
            foreach (double scale in new[] { 1d, 1.25, 1.5 })
            {
                form.Workspace!.Browser.ZoomFactor = scale;
                await Browser("document.documentElement.scrollWidth<=innerWidth+1");
                await Capture("encounter-inspector-actors-" + (int)(scale * 100));
            }
            form.Workspace!.Browser.ZoomFactor = 1;
            world = "100:201";
            await Browser("document.body.innerText.includes('Select the current manager') && !document.body.innerText.includes('alive_imp')");
            Field<UiAction>(parent, "_inspect").PerformClick();
            await Wait(() => Field<UiTable>(form, "_commands").RowCount == 4);
            phase = "unsupported_profile";
            await Tab("Static script plan");
            await Browser("document.body.innerText.includes('Last known authored source; current context is unavailable') && document.querySelectorAll('[data-presentation=encounter-plan] tbody tr[data-row]').length===3");
            form.Close();
            Field<UiAction>(parent, "_inspect").PerformClick();
            form = Field<EncounterInspectorForm>(parent, "_inspector");
            await Wait(() => form.Workspace?.Ready.IsCompletedSuccessfully == true);
            await Tab("Static script plan");
            await Browser("document.body.innerText.includes('Authored source for selected manager') && document.querySelectorAll('[data-presentation=encounter-plan] tbody tr[data-row]').length===3");
            map = "test/other";
            await Browser("document.body.innerText.includes('map changed') && document.querySelectorAll('[data-presentation=encounter-plan] tbody tr[data-row]').length===0");
            bool cancel = true;
            parent.FormClosing += (_, e) => e.Cancel = cancel;
            parent.Close();
            Check(!parent.IsDisposed && !form.IsDisposed, "Canceled parent closing disposed inspector.");
            cancel = false;
            parent.Close();
            await Wait(() => form.IsDisposed && !File.Exists(request));
            Console.WriteLine("PASS: separate inspector taskbar/reuse/cleanup; actual request-token file protocol; live wait hierarchy, scoped maintain alive counts, authored unknown source, actor history, world/map guards and 100/125/150% rendering. No game session.");
        }
        finally { if (!parent.IsDisposed) parent.Close(); }
    }
}
