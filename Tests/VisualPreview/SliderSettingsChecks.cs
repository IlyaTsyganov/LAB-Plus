using LabPlus;
using LabPlus.Configuration;
using System.Reflection;

internal static class SliderSettingsChecks
{
    internal static async Task Run(MainForm main, string data, Action<int> advanceClock)
    {
        var viewer = new SettingsStore(data);
        var hud = (LabPlus.Hud.Runtime.SettingsStore)typeof(MainForm).GetField("_hudStore", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(main)!;
        var distance = (UiNumber)typeof(MainForm).GetField("_distanceInput", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(main)!;
        main.FlushPendingSettings();
        string viewerBefore = File.ReadAllText(viewer.SettingsPath);
        string hudBefore = File.ReadAllText(hud.FilePath);
        await Script(main, "document.querySelector('[data-screen=Viewer]').click()");
        await Script(main, "(()=>{const e=document.querySelector('[data-setting=distance]');for(const value of [80,85,90,95]){e.value=value;e.dispatchEvent(new Event('input',{bubbles:true}));}})()");
        await Wait(() => distance.Value == 95);
        await Script(main, "document.querySelector('[data-screen=LAB]').click()");
        await Script(main, "(()=>{const e=document.querySelector('[data-lab=tintOpacity]');for(const value of [10,20,30,40]){e.value=value;e.dispatchEvent(new Event('input',{bubbles:true}));}})()");
        await Wait(() => hud.Snapshot().TintOpacity == 40);
        Require(File.ReadAllText(viewer.SettingsPath) == viewerBefore && File.ReadAllText(hud.FilePath) == hudBefore,
            "Browser range events wrote settings before the delay.");
        advanceClock(299); main.SaveDeferredSettingsIfDue();
        Require(File.ReadAllText(viewer.SettingsPath) == viewerBefore && File.ReadAllText(hud.FilePath) == hudBefore,
            "Browser sliders saved before 300 ms.");
        advanceClock(1);
        await Wait(() => viewer.Load().ViewDistanceMeters == 95 &&
            new LabPlus.Hud.Runtime.SettingsStore(Path.Combine(data, "hud")).Snapshot().TintOpacity == 40);
        await Script(main, "document.querySelector('[data-screen=Viewer]').click()");
        Console.WriteLine("PASS: real browser range bursts preview immediately and save after 300 ms.");
    }

    private static Task<string> Script(MainForm form, string code) => form.Workspace!.Browser.ExecuteScriptAsync(code);
    private static async Task Wait(Func<bool> ready)
    {
        for (int i = 0; i < 100 && !ready(); i++) await Task.Delay(20);
        Require(ready(), "The browser slider event did not reach the settings model.");
    }
    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }
}
