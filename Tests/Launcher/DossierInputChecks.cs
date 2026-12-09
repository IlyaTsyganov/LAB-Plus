using LabPlus.Game;

internal static class DossierInputChecks
{
    internal static void Run()
    {
        static void Check(bool value, string message)
        {
            if (!value) throw new Exception(message);
        }
        static ReleasedAltKey Observe(AltTabDossierPolicy policy, long time, bool focus,
            ReleasedAltKey alt = ReleasedAltKey.None, bool tab = false, bool shortcut = false,
            bool enabled = true, bool windows11 = true) =>
            policy.Observe(enabled, windows11, new(focus, alt, tab, shortcut), time);

        var policy = new AltTabDossierPolicy();
        Observe(policy, 0, true);
        Observe(policy, 50, true, ReleasedAltKey.Left, tab: true);
        Observe(policy, 100, false, ReleasedAltKey.Left, tab: true);
        Observe(policy, 150, false);
        Check(Observe(policy, 200, true) == 0, "Focus regain must wait for a quiet input interval.");
        Check(Observe(policy, 299, true) == 0, "No Alt release before the quiet interval.");
        Check(Observe(policy, 300, true) == ReleasedAltKey.Left, "Alt-Tab should release only the observed left Alt.");
        Check(Observe(policy, 350, true) == 0, "One focus roundtrip must request only one release.");

        policy.Reset();
        Observe(policy, 0, true);
        Observe(policy, 50, false);
        Observe(policy, 100, true);
        Check(Observe(policy, 300, true) == 0, "Ordinary focus switches must not synthesize modifier releases.");

        policy.Reset();
        Observe(policy, 0, true, ReleasedAltKey.Right, shortcut: true);
        Observe(policy, 50, false, ReleasedAltKey.Right);
        Observe(policy, 100, true);
        Check(Observe(policy, 300, true) == 0, "AltGr / Ctrl-Alt input must not arm the workaround.");

        policy.Reset();
        Observe(policy, 0, true, ReleasedAltKey.Left);
        Observe(policy, 50, false, ReleasedAltKey.Left);
        Observe(policy, 100, true, ReleasedAltKey.Left);
        Check(Observe(policy, 300, true, ReleasedAltKey.Left) == 0, "Physically held Alt must be preserved.");
        Observe(policy, 350, true, tab: true);
        Check(Observe(policy, 500, true, tab: true) == 0, "Dossier Tab must never be released or intercepted.");
        Observe(policy, 550, true);
        Check(Observe(policy, 650, true) == ReleasedAltKey.Left, "Release can follow actual shortcut release and quiet time.");

        policy.Reset();
        Observe(policy, 0, true, ReleasedAltKey.Right);
        Observe(policy, 50, false, ReleasedAltKey.Right);
        Observe(policy, 100, true, ReleasedAltKey.Right);
        Check(Observe(policy, 1700, true) == 0, "Long deliberate modifier use after returning must expire the attempt.");
        Check(Observe(policy, 1900, true) == 0, "An expired attempt must not later revive.");

        foreach (bool windows11 in new[] { false, true })
        {
            policy.Reset();
            Observe(policy, 0, true, ReleasedAltKey.Left);
            Observe(policy, 50, false, ReleasedAltKey.Left);
            Observe(policy, 100, true);
            Observe(policy, 150, true, enabled: !windows11, windows11: windows11);
            Check(Observe(policy, 300, true) == 0, "Disable or unsupported OS must clear a pending attempt.");
        }
        policy.Reset();
        Observe(policy, 0, true, ReleasedAltKey.Left);
        Observe(policy, 1000, false);
        Observe(policy, 1050, true);
        Check(Observe(policy, 1250, true) == 0, "A stale last Alt sample must not arm a later focus switch.");
        policy.Reset();
        Observe(policy, 0, true, ReleasedAltKey.Left | ReleasedAltKey.Right);
        Observe(policy, 50, false, ReleasedAltKey.Left | ReleasedAltKey.Right);
        Observe(policy, 100, true);
        Check(Observe(policy, 300, true) == 0, "Ambiguous two-Alt chords must not schedule sequential releases.");
        foreach (var changed in new[]
        {
            new DossierWindowInput(new(2), 7, 0, false, false),
            new DossierWindowInput(new(1), 8, 0, false, false),
            new DossierWindowInput(new(1), 7, ReleasedAltKey.Left, false, false),
            new DossierWindowInput(new(1), 7, 0, true, false),
            new DossierWindowInput(new(1), 7, 0, false, true)
        })
        {
            long now = 0;
            int sent = 0;
            var input = new DossierWindowInput(new(1), 7, ReleasedAltKey.Left, false, false);
            var reads = new Queue<DossierWindowInput>();
            var adapter = new GameDossierInputWorkaround(_ => { },
                () => reads.Count > 0 ? reads.Dequeue() : input,
                (_, _) => { sent++; return false; }, () => true, () => now);
            adapter.Update(true, 7);
            now = 50; input = input with { Window = IntPtr.Zero, Process = 0 }; adapter.Update(true, 7);
            now = 100; input = new(new(1), 7, 0, false, false); adapter.Update(true, 7);
            now = 200; reads.Enqueue(input); reads.Enqueue(changed); adapter.Update(true, 7);
            Check(sent == 0, "Changed foreground HWND/PID/Alt/Tab/shortcut must cancel at the delivery boundary.");
            now = 300; adapter.Update(true, 7);
            Check(sent == 0, "Canceled boundary repair must not retry later.");
        }
        {
            long now = 0;
            int sent = 0, reads = 0;
            bool windows11 = true;
            var input = new DossierWindowInput(new(1), 7, ReleasedAltKey.Right, false, false);
            var adapter = new GameDossierInputWorkaround(_ => { }, () => { reads++; return input; },
                (_, key) => { Check(key == ReleasedAltKey.Right, "Only the observed Alt side is released."); sent++; return false; },
                () => windows11, () => now);
            adapter.Update(true, 7);
            now = 50; input = input with { Window = IntPtr.Zero, Process = 0 }; adapter.Update(true, 7);
            now = 100; input = new(new(1), 7, 0, false, false); adapter.Update(true, 7);
            now = 200; adapter.Update(true, 7);
            now = 300; adapter.Update(true, 7);
            Check(sent == 1, "Failed/timed-out delivery must not retry.");
            int previousReads = reads;
            adapter.Update(false, 7); windows11 = false; adapter.Update(true, 7); adapter.Update(true, 0);
            Check(reads == previousReads, "Disabled, unsupported OS and absent game must never read or send keyboard input.");
        }
        {
            long now = 0;
            int sent = 0;
            var input = new DossierWindowInput(new(1), 7, ReleasedAltKey.Left, false, false);
            var adapter = new GameDossierInputWorkaround(_ => { }, () => input,
                (_, _) => { sent++; return true; }, () => true, () => now);
            adapter.Update(true, 7);
            now = 50; input = input with { Window = IntPtr.Zero, Process = 0 }; adapter.Update(true, 7);
            now = 100; input = new(new(2), 8, 0, false, false); adapter.Update(true, 8);
            now = 300; adapter.Update(true, 8);
            Check(sent == 0, "Changing game identity clears an old game's pending correction.");
        }
        Console.WriteLine("PASS: dossier Alt-Tab input policy (synthetic focus/key observations; no keyboard input sent)");
    }
}
