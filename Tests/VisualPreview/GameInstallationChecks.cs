using LabPlus;
using LabPlus.Configuration;
using Microsoft.Web.WebView2.Core;
using System.Buffers.Binary;
using System.Reflection;
using System.Text.Json;

internal static class GameInstallationChecks
{
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;

    internal static async Task Run(MainForm main, string directory, string output)
    {
        var settings = (LabPlusSettings)typeof(MainForm).GetField("_settings", Private)!.GetValue(main)!;
        var hud = (LabPlus.Hud.Runtime.SettingsStore)typeof(MainForm).GetField("_hudStore", Private)!.GetValue(main)!;
        var originalInstallations = JsonSerializer.Deserialize<List<GameInstallation>>(JsonSerializer.Serialize(settings.GameInstallations))!;
        string originalSelected = settings.SelectedGameInstallationId;
        string originalLegacyPath = settings.GameExecutablePath;
        bool originalWorkaround = settings.AltTabDossierWorkaroundEnabled;
        var store = new SettingsStore(directory);
        string firstPath = Path.Combine(directory, "profile-first", "DOOMEternalx64vk.exe");
        string secondPath = Path.Combine(directory, "profile-second", "DOOMEternalx64vk.exe");
        WriteExecutable(firstPath, 0x5ec7deca, 0x1d551000, 0x339b10);
        WriteExecutable(secondPath, 0x607e69b0, 0x1b5dd000, 0x31f940);
        try
        {
            // Exercise the file-picker's owning operation with synthetic files.
            // Browser selection, naming and removal below use actual WebView events.
            Add(main, firstPath);
            var first = settings.SelectedGameInstallation!;
            Add(main, secondPath);
            var second = settings.SelectedGameInstallation!;
            await Script(main, "document.querySelector('[data-screen=Viewer]').click()");
            await Publish(main);
            await Check(main, "document.getElementById('game-installation').selectedOptions[0].textContent==='5.1'",
                "The main tab did not display the detected selected version.");
            await Check(main, "[...document.querySelectorAll('[data-screen]')].map(button=>button.dataset.screen).join(',')==='Viewer,Research,Saves,LAB,Other'",
                "Other is missing from the main navigation.");
            await Script(main, "document.querySelector('[data-screen=LAB]').click()");
            await Check(main, "!document.querySelector('.lr-installations') && !document.querySelector('[data-preference=altTabDossierWorkaroundEnabled]')",
                "Installation or input settings remain in LAB.");
            await Script(main, "document.querySelector('[data-screen=Other]').click()");
            await Check(main, "document.querySelector('[data-screen=Other]').getAttribute('aria-current')==='page' && document.querySelectorAll('.lr-installations,.lr-input-options').length===2 && !document.querySelector('.lr-installations summary')",
                "Other did not expose both settings sections directly.");
            await Select(main, first.Id);
            await Script(main, "(()=>{const name=document.querySelector('[data-game-installation=rename]');name.value='Practice <1.1>';name.dispatchEvent(new Event('change',{bubbles:true}));})()");
            await Wait(() => store.Load().SelectedGameInstallation?.Name == "Practice <1.1>");
            await Check(main, "document.querySelector('select[data-game-installation]').selectedOptions[0].textContent==='Practice <1.1>' && document.querySelectorAll('.lr-installations practice').length===0",
                "The browser did not safely render a custom profile name.");
            await Script(main, "document.querySelector('[data-preference=altTabDossierWorkaroundEnabled]').click()");
            await Wait(() => store.Load().AltTabDossierWorkaroundEnabled != originalWorkaround);
            await Script(main, "document.querySelector('[data-screen=Viewer]').click()");
            await Select(main, second.Id);
            if (hud.Snapshot().GamePath != secondPath) throw new Exception("Main-tab selection did not retarget attachment.");
            using (var reopened = new MainForm { ShowInTaskbar = false })
            {
                reopened.Show(main);
                await Ready(reopened);
                await Check(reopened, "(()=>{const select=document.getElementById('game-installation');return select.value===" +
                    JsonSerializer.Serialize(second.Id) + " && [...select.options].some(option=>option.textContent==='Practice <1.1>');})()",
                    "Restart lost the selected installation or custom display name.");
                await Script(reopened, "document.querySelector('[data-screen=Other]').click()");
                await Check(reopened, "document.querySelector('[data-preference=altTabDossierWorkaroundEnabled]').checked===" +
                    JsonSerializer.Serialize(!originalWorkaround), "Restart lost the independent Other input preference.");
                await Select(reopened, first.Id);
                await ShowInstallations(reopened);
                await Capture(reopened, output, "game-installations");
                foreach (double zoom in new[] { 1.25, 1.5 })
                {
                    reopened.Workspace!.Browser.ZoomFactor = zoom;
                    await ShowInstallations(reopened);
                    await Check(reopened, "document.documentElement.scrollWidth<=document.documentElement.clientWidth+1",
                        "Game installation controls overflow horizontally at browser zoom " + zoom);
                    await Capture(reopened, output, "game-installations-" + (int)(zoom * 100));
                    await Script(reopened, "document.querySelector('.lr-input-options').scrollIntoView({block:'end'})");
                    await Check(reopened, "(()=>{const input=document.querySelector('[data-preference=altTabDossierWorkaroundEnabled]'),r=input.getBoundingClientRect();return r.width>0&&r.top>=0&&r.bottom<=innerHeight&&document.documentElement.scrollWidth<=document.documentElement.clientWidth+1;})()",
                        "Other input option is unavailable or overflows at browser zoom " + zoom);
                    await Capture(reopened, output, "other-input-" + (int)(zoom * 100));
                }
                reopened.Close();
            }
            await Migration(main, directory, firstPath);
            File.Delete(firstPath);
            await Select(main, first.Id);
            await Check(main, "labplusSnapshot().state.gameVersion==='Unavailable' && document.getElementById('game-installation').title===" + JsonSerializer.Serialize(firstPath),
                "A missing selected executable was silently replaced or shown as available.");
            if (settings.SelectedGameInstallation?.Name != "Practice <1.1>") throw new Exception("Missing file erased its custom name.");
            await Script(main, "document.querySelector('[data-screen=Other]').click()");
            await Script(main, "document.querySelector('[data-game-installation=remove]').click()");
            await Wait(() => settings.GameInstallations.All(item => item.Id != first.Id));
            await Select(main, second.Id);
            await Script(main, "document.querySelector('[data-game-installation=remove]').click()");
            await Wait(() => settings.GameInstallations.All(item => item.Id != second.Id));
            await Script(main, "chrome.webview.postMessage({kind:'game-installation',action:'select',id:" + JsonSerializer.Serialize(first.Id) + "})");
            await Publish(main);
            if (settings.SelectedGameInstallationId == first.Id) throw new Exception("Removed installation accepted a stale browser event.");
            Console.WriteLine("PASS: Other main navigation, settings moved out of LAB, actual WebView installation selection, detected naming, rename, restart persistence, legacy migration, missing paths, removal and 125%/150% layout. No game launched.");
        }
        finally
        {
            settings.GameInstallations = originalInstallations;
            settings.SelectedGameInstallationId = originalSelected;
            settings.GameExecutablePath = originalLegacyPath;
            settings.AltTabDossierWorkaroundEnabled = originalWorkaround;
            typeof(MainForm).GetMethod("UpdateGameSelection", Private)!.Invoke(main, null);
            typeof(MainForm).GetMethod("SaveSettings", Private)!.Invoke(main, null);
            await Script(main, "document.querySelector('[data-screen=Viewer]').click()");
            await Publish(main);
        }
    }

    private static async Task Migration(MainForm owner, string directory, string path)
    {
        string migrationDirectory = Path.Combine(directory, "profile-migration");
        Directory.CreateDirectory(migrationDirectory);
        var store = new SettingsStore(migrationDirectory);
        File.WriteAllText(store.SettingsPath, JsonSerializer.Serialize(new { GameExecutablePath = path, ViewDistanceMeters = 175 }));
        string? previous = Environment.GetEnvironmentVariable("LABPLUS_DATA_DIRECTORY");
        MainForm migrated;
        try
        {
            Environment.SetEnvironmentVariable("LABPLUS_DATA_DIRECTORY", migrationDirectory);
            migrated = new MainForm { ShowInTaskbar = false };
        }
        finally { Environment.SetEnvironmentVariable("LABPLUS_DATA_DIRECTORY", previous); }
        using (migrated)
        {
            migrated.Show(owner);
            await Ready(migrated);
            await Check(migrated, "document.getElementById('game-installation').options.length===1 && document.getElementById('game-installation').selectedOptions[0].textContent==='1.1'",
                "The old single-path config was not detected and selected in the real main tab.");
            await Script(migrated, "document.querySelector('[data-screen=Other]').click()");
            await Script(migrated, "(()=>{const name=document.querySelector('[data-game-installation=rename]');name.value='Migrated';name.dispatchEvent(new Event('change',{bubbles:true}));})()");
            await Wait(() => store.Load().SelectedGameInstallation?.Name == "Migrated");
            if (store.Load().ViewDistanceMeters != 175 || store.Load().GameExecutablePath != path || store.Load().GameInstallations.Count != 1)
                throw new Exception("The migrated profile overwrote unrelated preferences or duplicated its path.");
            migrated.Close();
        }
    }

    private static void Add(MainForm form, string path) => typeof(MainForm).GetMethod("AddGameInstallation", Private)!.Invoke(form, [path]);
    private static Task<string> Script(MainForm form, string code) => form.Workspace!.Browser.ExecuteScriptAsync(code);
    private static async Task Publish(MainForm form)
    {
        form.Workspace!.Publish(true);
        await Wait(async () => JsonSerializer.Deserialize<string>(await Script(form, "labplusSnapshot().state.selectedGameInstallationId")) ==
            ((LabPlusSettings)typeof(MainForm).GetField("_settings", Private)!.GetValue(form)!).SelectedGameInstallationId);
    }
    private static async Task Select(MainForm form, string id)
    {
        await Script(form, "(()=>{const select=document.querySelector('select[data-game-installation]');select.value=" + JsonSerializer.Serialize(id) + ";select.dispatchEvent(new Event('change',{bubbles:true}));})()");
        await Wait(() => ((LabPlusSettings)typeof(MainForm).GetField("_settings", Private)!.GetValue(form)!).SelectedGameInstallationId == id);
        await Publish(form);
    }
    private static async Task Ready(MainForm form)
    {
        await Wait(() => form.Workspace is not null);
        await form.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
        await Wait(() => form.Host is { Visible: true, Opacity: 1 });
        await Publish(form);
    }
    private static async Task Check(MainForm form, string expression, string message)
    {
        await Wait(async () => JsonSerializer.Deserialize<bool>(await Script(form, expression)) == true, message);
    }
    private static Task Wait(Func<bool> ready) => Wait(() => Task.FromResult(ready()));
    private static async Task Wait(Func<Task<bool>> ready, string message = "Installation browser operation timed out.")
    {
        long deadline = Environment.TickCount64 + 30000;
        while (Environment.TickCount64 < deadline)
        {
            if (await ready()) return;
            await Task.Delay(50);
        }
        throw new TimeoutException(message);
    }
    private static async Task ShowInstallations(MainForm form)
    {
        await Script(form, "document.querySelector('.lr-installations').scrollIntoView({block:'start'})");
        await Check(form, "['select[data-game-installation]','input[data-game-installation=rename]','[data-action=choose]','[data-game-installation=remove]'].every(selector=>{const r=document.querySelector(selector).getBoundingClientRect();return r.width>0&&r.top>=0&&r.bottom<=innerHeight;})",
            "Other installation selection, name, add and remove controls are not visible.");
        await Check(form, "[...document.querySelectorAll('.lr-installation-controls .lr-btn')].every(button=>{const box=button.getBoundingClientRect(),style=getComputedStyle(button),range=document.createRange();range.selectNodeContents(button);const text=range.getBoundingClientRect();return text.left>=box.left+parseFloat(style.paddingLeft)-0.5&&text.right<=box.right-parseFloat(style.paddingRight)+0.5;})",
            "An installation button is too narrow for its visible text.");
        await Check(form, "(()=>{const boxes=[...document.querySelectorAll('.lr-installation-controls select,.lr-installation-controls button')].map(e=>e.getBoundingClientRect());return boxes.every((a,i)=>boxes.every((b,j)=>i===j||a.bottom<=b.top||b.bottom<=a.top||a.right<=b.left||b.right<=a.left));})()",
            "Installation selection and action controls overlap.");
    }
    private static async Task Capture(MainForm form, string output, string name)
    {
        using var image = File.Create(Path.Combine(output, name + ".png"));
        await form.Workspace!.Browser.CoreWebView2.CapturePreviewAsync(CoreWebView2CapturePreviewImageFormat.Png, image);
    }
    private static void WriteExecutable(string path, uint timestamp, uint imageSize, uint fingerprintRva)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        byte[] image = new byte[0x400];
        void U16(int offset, ushort value) => BinaryPrimitives.WriteUInt16LittleEndian(image.AsSpan(offset), value);
        void U32(int offset, uint value) => BinaryPrimitives.WriteUInt32LittleEndian(image.AsSpan(offset), value);
        U16(0, 0x5a4d); U32(0x3c, 0x80); U32(0x80, 0x4550);
        U16(0x84, 0x8664); U16(0x86, 1); U32(0x88, timestamp); U16(0x94, 0xf0); U16(0x96, 0x22);
        U16(0x98, 0x20b); U32(0xb8, 0x1000); U32(0xbc, 0x200);
        U32(0xd0, imageSize); U32(0xd4, 0x200); U32(0x104, 16);
        ".text"u8.CopyTo(image.AsSpan(0x188));
        U32(0x190, 0x200); U32(0x194, fingerprintRva); U32(0x198, 0x200); U32(0x19c, 0x200);
        new byte[] { 0x48, 0x89, 0x5c, 0x24, 0x08, 0x57, 0x48, 0x83, 0xec, 0x20 }.CopyTo(image, 0x200);
        File.WriteAllBytes(path, image);
    }
}
