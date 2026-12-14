using LabPlus.Game;
using System.IO.MemoryMappedFiles;

internal static class PlayerGalleryChecks
{
    internal static void Run()
    {
        int process = Environment.ProcessId;
        using var mapping = MemoryMappedFile.CreateNew($@"Local\LABPlus.PlayerStates.1.{process}", 16 + 10 * (16 + 384 * 216 * 4));
        using var view = mapping.CreateViewAccessor();
        const int offset = 16 + 9 * (16 + 384 * 216 * 4);
        view.Write(0, 1);
        view.Write(4, 0x3153504c);
        view.Write(8, 44L);
        view.Write(offset, 10L);
        view.Write(offset + 8, 1);
        view.Write(offset + 12, 72f);
        view.Write(offset + 16, (byte)121);
        if (PlayerStateGallery.Read(process, default).Slots?.Length != 0) throw new Exception("Torn gallery accepted");
        view.Write(0, 2);
        var first = PlayerStateGallery.Read(process, default);
        if (first.Slots is not [{ Slot: 10, Health: 72, Pixels: [121, ..] }])
            throw new Exception("Gallery dimensions, pixels or slot mapping failed");
        if (PlayerStateGallery.Read(process, first.Version).Slots != null) throw new Exception("Unchanged gallery reloaded");
        view.Write(offset, 11L);
        view.Write(offset + 8, 0);
        view.Write(0, 4);
        if (PlayerStateGallery.Read(process, first.Version).Slots is not [{ Revision: 11, Pixels: null }])
            throw new Exception("Stale picture after overwrite");
        view.Write(offset + 12, float.NaN);
        view.Write(0, 6);
        if (PlayerStateGallery.Read(process, default).Slots?.Length != 0) throw new Exception("Invalid slot accepted");
        Console.WriteLine("PASS: fixed-size player gallery, torn write, cache, invalidation and stale image rejection.");
    }
}
