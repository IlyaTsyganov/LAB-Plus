using LabPlus;

internal static class DeferredSaveChecks
{
    internal static void BurstSavesLatestValue()
    {
        long now = 0;
        int value = 0;
        var writes = new List<int>();
        using var save = new DeferredSave(() => writes.Add(value), () => now);
        for (int i = 1; i <= 100; i++)
        {
            value = i;
            save.Schedule();
            now += 10;
            save.SaveIfDue();
        }
        Require(writes.Count == 0, "A moving slider wrote settings.");
        now = 1289; save.SaveIfDue();
        Require(writes.Count == 0, "The deadline was not reset by the latest movement.");
        now = 1290; save.SaveIfDue(); save.SaveIfDue(); save.Flush();
        Require(writes.SequenceEqual([100]), "The burst did not save its latest value exactly once.");
    }

    internal static void ImmediateSaveAndDisposalFlush()
    {
        long now = 0;
        int writes = 0;
        var save = new DeferredSave(() => writes++, () => now);
        save.Schedule(); save.SaveNow();
        now = 1000; save.SaveIfDue(); save.Flush();
        Require(writes == 1, "An immediate save left a duplicate pending write.");
        save.Schedule(); save.Dispose();
        Require(writes == 2, "Disposal dropped the last edit.");
        save.Schedule(); save.SaveNow(); save.Flush(); save.SaveIfDue(); save.Dispose();
        Require(writes == 2, "A disposed saver performed another write.");
    }

    internal static void FailedWriteCanBeRetried()
    {
        long now = 0;
        int attempts = 0;
        bool fail = true;
        using var save = new DeferredSave(() => { attempts++; if (fail) throw new IOException("Fixture failure"); }, () => now);
        save.Schedule(); now = 300;
        try { save.SaveIfDue(); throw new Exception("Write failure was hidden."); }
        catch (IOException) { }
        for (int i = 0; i < 20; i++) { now += 50; save.SaveIfDue(); }
        Require(attempts == 1, "A failed save was retried on every timer tick.");
        fail = false; save.Flush(); save.Flush();
        Require(attempts == 2, "The failed edit was lost or saved twice on retry.");
    }

    internal static void EditsDuringSaveRemainPending()
    {
        long now = 0;
        int writes = 0;
        DeferredSave? save = null;
        using (save = new DeferredSave(() => { if (++writes == 1) save!.Schedule(); }, () => now))
        {
            save.Schedule(); now = 300; save.SaveIfDue();
            now = 599; save.SaveIfDue();
            Require(writes == 1, "A new edit lost its own delay.");
            now = 600; save.SaveIfDue(); save.Flush();
            Require(writes == 2, "An edit made during a save was dropped.");
        }
    }

    private static void Require(bool condition, string message) { if (!condition) throw new Exception(message); }
}
