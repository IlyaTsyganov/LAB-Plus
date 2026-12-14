using System.IO.MemoryMappedFiles;

namespace LabPlus.Game;

internal sealed record PlayerThumbnail(int Slot, ulong Revision, float Health, byte[]? Pixels);
internal readonly record struct GalleryVersion(int Process, ulong Session, int Sequence);

// Read-only, fixed-size projection of statePreview::Gallery. Frames are BGRA8.
// The game never supplies a path, encoded image, size or command to execute.
internal static class PlayerStateGallery
{
    internal const int Width = 384, Height = 216;
    internal const int PixelBytes = Width * Height * 4;
    internal const int SlotBytes = PixelBytes + 16;
    internal const int Capacity = 16 + 10 * SlotBytes;

    internal static (GalleryVersion Version, PlayerThumbnail[]? Slots) Read(int process, GalleryVersion previous)
    {
        if (process <= 0) return (default, []);
        try
        {
            using var mapping = MemoryMappedFile.OpenExisting($@"Local\LABPlus.PlayerStates.1.{process}",
                MemoryMappedFileRights.Read);
            using var view = mapping.CreateViewAccessor(0, Capacity, MemoryMappedFileAccess.Read);
            int sequence = view.ReadInt32(0);
            Thread.MemoryBarrier();
            if ((sequence & 1) != 0 || view.ReadUInt32(4) != 0x3153504c) return (default, []);
            var version = new GalleryVersion(process, view.ReadUInt64(8), sequence);
            if (version == previous) return (previous, null);
            var results = new List<PlayerThumbnail>();
            for (int index = 0; index < 10; index++)
            {
                int offset = 16 + index * SlotBytes;
                ulong revision = view.ReadUInt64(offset);
                if (revision == 0) continue;
                int ready = view.ReadInt32(offset + 8);
                float health = view.ReadSingle(offset + 12);
                if (ready is not (0 or 1) || !(health > 0 && health <= 10000)) return (default, []);
                byte[]? pixels = null;
                if (ready == 1)
                {
                    pixels = new byte[PixelBytes];
                    if (view.ReadArray(offset + 16, pixels, 0, pixels.Length) != pixels.Length) return (default, []);
                }
                results.Add(new(index + 1, revision, health, pixels));
            }
            Thread.MemoryBarrier();
            return view.ReadInt32(0) == sequence ? (version, results.ToArray()) : (default, []);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or ArgumentException)
        {
            return (default, []);
        }
    }
}
