using System.Buffers.Binary;
using System.Runtime.InteropServices;
using System.Text;
using System.Text.Json;

namespace LabPlus.Game;

public sealed record EntitySourceFileStamp(string Path, bool Exists, long Length, long WriteTicks)
{
    public static EntitySourceFileStamp Capture(string path)
    {
        var file = new FileInfo(path);
        return new(path, file.Exists, file.Exists ? file.Length : 0, file.Exists ? file.LastWriteTimeUtc.Ticks : 0);
    }
}
public sealed record LevelEntitySource(EntityTextDocument? Document, string Location, string Status)
{
    public IReadOnlyList<EntitySourceFileStamp> Files { get; init; } = [];
    public bool FilesChanged()
    {
        try { return Files.Any(stamp => EntitySourceFileStamp.Capture(stamp.Path) != stamp); }
        catch (Exception error) when (error is IOException or UnauthorizedAccessException) { return true; }
    }
}

// Read-only installation adapter. It never writes archives, overrides or game data.
// IDCL table layout was checked against EternalResourceExtractor extract.cpp
// b7a0363790927ee8ad40ba2e74868d47bed25501 (GPL-3.0); implementation is bounded
// independently. Decompression uses only the selected installation's Oodle library.
public static class LevelEntitySourceReader
{
    public const int MaximumBytes = 64 * 1024 * 1024;
    private static readonly UTF8Encoding Utf8 = new(false, true);

    public static LevelEntitySource Read(string executable, string map, CancellationToken cancellation = default)
    {
        var files = new List<EntitySourceFileStamp>();
        var result = ReadInstallation(executable, map, files, cancellation);
        if (result.Document is not null && (result with { Files = files }).FilesChanged())
            result = new(null, result.Location, "Entity source changed while it was read. Reload source to retry.");
        return result with { Files = files };
    }

    private static LevelEntitySource ReadInstallation(string executable, string map, List<EntitySourceFileStamp> files, CancellationToken cancellation)
    {
        try
        {
            if (string.IsNullOrWhiteSpace(executable) || !Path.IsPathFullyQualified(executable))
                return new(null, "", "Select a game executable to locate the current level source.");
            string root = Path.GetDirectoryName(Path.GetFullPath(executable))!;
            if (!ValidAsset(map)) return new(null, "", "The current map name is unavailable or invalid.");
            files.Add(EntitySourceFileStamp.Capture(Path.Combine(root, "oo2core_8_win64.dll")));
            string asset = "maps/" + map + ".entities";
            string loose = Under(root, "overrides/" + asset);
            files.Add(EntitySourceFileStamp.Capture(loose));
            if (File.Exists(loose)) return DecodeFile(loose, root, cancellation);
            string baseDirectory = Path.Combine(root, "base");
            string spec = Path.Combine(baseDirectory, "packagemapspec.json");
            files.Add(EntitySourceFileStamp.Capture(spec));
            if (!File.Exists(spec) || new FileInfo(spec).Length > 16 * 1024 * 1024)
                return new(null, "", "Package map metadata is missing. Open an extracted current-map .entities file.");
            using var specStream = Open(spec);
            if (specStream.Length > 16 * 1024 * 1024) throw new InvalidDataException("Package map metadata exceeds 16 MiB.");
            using var json = JsonDocument.Parse(ReadAt(specStream, 0, (int)specStream.Length));
            var maps = json.RootElement.GetProperty("maps").EnumerateArray().ToArray();
            var resourceFiles = json.RootElement.GetProperty("files").EnumerateArray().ToArray();
            int mapIndex = Array.FindIndex(maps, value => value.GetProperty("name").GetString() == map);
            if (mapIndex < 0) return new(null, "", "Current map is absent from this installation's package map.");
            var archives = new Dictionary<string, int>(StringComparer.OrdinalIgnoreCase);
            foreach (var reference in json.RootElement.GetProperty("mapFileRefs").EnumerateArray())
            {
                cancellation.ThrowIfCancellationRequested();
                if (reference.GetProperty("map").GetInt32() != mapIndex) continue;
                int file = reference.GetProperty("file").GetInt32();
                if (file < 0 || file >= resourceFiles.Length) throw new InvalidDataException("Invalid package file index.");
                string name = resourceFiles[file].GetProperty("name").GetString() ?? "";
                if (name.EndsWith(".resources", StringComparison.OrdinalIgnoreCase))
                {
                    string archive = Under(baseDirectory, name);
                    archives[archive] = Math.Min(file, archives.GetValueOrDefault(archive, int.MaxValue));
                }
            }
            string meta = Path.Combine(baseDirectory, "meta.resources");
            files.Add(EntitySourceFileStamp.Capture(meta));
            var masks = ReadContainerMasks(meta, root, cancellation);
            var matches = new List<(string Archive, int Priority, ResourceEntry Entry)>();
            foreach (var (archive, priority) in archives)
            {
                cancellation.ThrowIfCancellationRequested();
                files.Add(EntitySourceFileStamp.Capture(archive));
                if (!File.Exists(archive)) throw new InvalidDataException("A current-map resource archive is missing.");
                using var stream = Open(archive);
                var candidates = FindEntries(stream, asset, cancellation);
                if (candidates.Count == 0) continue;
                ulong hash = MetadataHash(stream);
                if (!masks.TryGetValue(hash, out byte[]? mask)) throw new InvalidDataException("Resource metadata has no matching container mask.");
                foreach (var entry in candidates)
                {
                    if (entry.Index / 8 >= mask.Length) throw new InvalidDataException("Container mask does not cover the resource entry.");
                    if ((mask[entry.Index / 8] & (1 << (int)(entry.Index % 8))) != 0) matches.Add((archive, priority, entry));
                }
            }
            // container.mask disables superseded assets, including exceptions to
            // package order. For mod-enabled duplicates the first files[] entry
            // has priority; numeric _patch suffixes never determine selection.
            if (matches.Count == 0) return new(null, "", "No enabled current-map entities asset was found. Open an extracted .entities file.");
            matches.Sort((first, second) => first.Priority.CompareTo(second.Priority));
            if (matches.Count > 1 && matches[0].Priority == matches[1].Priority)
                return new(null, "", "Multiple enabled entities assets have the same archive priority; source is ambiguous.");
            var match = matches[0];
            using var input = Open(match.Archive);
            byte[] bytes = ReadPayload(input, match.Entry, root);
            bytes = DecodeEntities(bytes, root);
            cancellation.ThrowIfCancellationRequested();
            return Parse(bytes, match.Archive + " → " + asset);
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or JsonException or KeyNotFoundException
            or InvalidOperationException or ArgumentException or FormatException or OverflowException or DllNotFoundException or EntryPointNotFoundException or BadImageFormatException)
        {
            return new(null, "", "Entity source unavailable: " + error.Message);
        }
    }

    public static LevelEntitySource ReadExtracted(string path, string executable, CancellationToken cancellation = default)
    {
        var files = new List<EntitySourceFileStamp>();
        try
        {
            var stamp = EntitySourceFileStamp.Capture(path);
            files.Add(stamp);
            string root = Path.GetDirectoryName(Path.GetFullPath(executable))!;
            files.Add(EntitySourceFileStamp.Capture(Path.Combine(root, "oo2core_8_win64.dll")));
            var result = DecodeFile(path, root, cancellation);
            if (EntitySourceFileStamp.Capture(path) != stamp) result = new(null, path, "Entity source changed while it was read. Reload source to retry.");
            return result with { Files = files, Status = result.Document is not null
                ? "Manually selected extracted source — verify its map and installation. This is not a live runtime dump." : result.Status };
        }
        catch (Exception error) when (error is IOException or InvalidDataException or UnauthorizedAccessException or ArgumentException or DllNotFoundException or EntryPointNotFoundException or BadImageFormatException)
        { return new(null, path, "Entity source unavailable: " + error.Message) { Files = files }; }
    }

    private static LevelEntitySource DecodeFile(string path, string root, CancellationToken cancellation)
    {
        using var stream = Open(path);
        if (stream.Length > MaximumBytes) throw new InvalidDataException("Entity source exceeds 64 MiB.");
        byte[] bytes = ReadAt(stream, 0, (int)stream.Length);
        cancellation.ThrowIfCancellationRequested();
        return Parse(DecodeEntities(bytes, root), path);
    }

    private static LevelEntitySource Parse(byte[] bytes, string location)
    {
        string text = Utf8.GetString(bytes).TrimEnd('\0');
        if (text.Length > 0 && text[0] == '\uFEFF') text = text[1..];
        return new(EntityTextDocument.Parse(text), location, "Installation source — not a live runtime dump. Runtime-spawned entities may be absent.");
    }

    private static byte[] DecodeEntities(byte[] bytes, string root)
    {
        if (bytes.Length >= 16)
        {
            ulong size = BinaryPrimitives.ReadUInt64LittleEndian(bytes);
            ulong compressed = BinaryPrimitives.ReadUInt64LittleEndian(bytes.AsSpan(8));
            if (compressed == (ulong)bytes.Length - 16 && size > 0 && size <= MaximumBytes)
                return Decompress(bytes.AsSpan(16).ToArray(), (int)size, root);
        }
        if (bytes.AsSpan().Contains((byte)0)) throw new InvalidDataException("Unsupported binary entity encoding.");
        return bytes;
    }

    [UnmanagedFunctionPointer(CallingConvention.Cdecl)]
    private delegate long OodleDecompress(byte[] input, long inputSize, byte[] output, long outputSize,
        int fuzzSafe, int checkCrc, int verbosity, nint decodeBuffer, long decodeSize, nint callback, nint callbackUser,
        nint scratch, long scratchSize, int threadPhase);

    private static byte[] Decompress(byte[] input, int size, string root)
    {
        if (size <= 0 || size > MaximumBytes || input.Length > MaximumBytes) throw new InvalidDataException("Invalid decompressed entity size.");
        string library = Path.Combine(root, "oo2core_8_win64.dll");
        if (!File.Exists(library)) throw new InvalidDataException("The selected installation's Oodle library is missing.");
        nint module = NativeLibrary.Load(library, typeof(LevelEntitySourceReader).Assembly,
            DllImportSearchPath.UseDllDirectoryForDependencies | DllImportSearchPath.System32);
        try
        {
            var decode = Marshal.GetDelegateForFunctionPointer<OodleDecompress>(NativeLibrary.GetExport(module, "OodleLZ_Decompress"));
            var output = new byte[size];
            if (decode(input, input.Length, output, size, 1, 0, 0, 0, 0, 0, 0, 0, 0, 3) != size)
                throw new InvalidDataException("Oodle did not return the declared entity size.");
            return output;
        }
        finally { NativeLibrary.Free(module); }
    }

    private sealed record ResourceEntry(long Offset, int CompressedSize, int Size, byte Compression, uint Index);

    private static byte[] ReadPayload(FileStream stream, ResourceEntry entry, string root)
    {
        byte[] bytes = ReadAt(stream, entry.Offset, entry.CompressedSize);
        if (entry.Compression == 0)
        {
            if (entry.Size != bytes.Length) throw new InvalidDataException("Uncompressed resource size mismatch.");
            return bytes;
        }
        if (entry.Compression is not (2 or 4)) throw new InvalidDataException("Unsupported resource compression mode.");
        int prefix = entry.Compression == 4 ? 12 : 0;
        if (bytes.Length <= prefix) throw new InvalidDataException("Truncated resource compression header.");
        return Decompress(bytes.AsSpan(prefix).ToArray(), entry.Size, root);
    }

    private static Dictionary<ulong, byte[]> ReadContainerMasks(string path, string root, CancellationToken cancellation)
    {
        using var stream = Open(path);
        var entries = FindEntries(stream, "generated/buildgame/container.mask", cancellation);
        if (entries.Count != 1) throw new InvalidDataException("The installation's container mask is missing or ambiguous.");
        byte[] bytes = ReadPayload(stream, entries[0], root);
        using var input = new MemoryStream(bytes, writable: false);
        using var reader = new BinaryReader(input);
        reader.ReadUInt32(); // DOOM Eternal timestamp; idTech8's different format is unsupported.
        uint count = reader.ReadUInt32();
        if (count is 0 or > 16384) throw new InvalidDataException("Invalid container mask count.");
        var result = new Dictionary<ulong, byte[]>();
        for (uint index = 0; index < count; index++)
        {
            cancellation.ThrowIfCancellationRequested();
            ulong hash = reader.ReadUInt64();
            uint words = reader.ReadUInt32();
            if (words is 0 or > 16384 || words * 8L > input.Length - input.Position)
                throw new InvalidDataException("Invalid container mask size.");
            if (!result.TryAdd(hash, reader.ReadBytes((int)words * 8))) throw new InvalidDataException("Duplicate archive hash in container mask.");
        }
        if (input.Position != input.Length) throw new InvalidDataException("Unexpected trailing container mask data.");
        return result;
    }

    private static ulong MetadataHash(FileStream stream)
    {
        byte[] header = ReadAt(stream, 0, 128);
        int shift = BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(4)) == 13 ? 4 : 0;
        long start = checked((long)BinaryPrimitives.ReadUInt64LittleEndian(header.AsSpan(80 + shift)));
        long end = checked((long)BinaryPrimitives.ReadUInt64LittleEndian(header.AsSpan(88 + shift))
            + BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(36 + shift)) * 32L
            + BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(40 + shift)) * 4L
            + BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(44 + shift)) * 8L + 4);
        long length = end - start;
        if (length <= 64 || length > MaximumBytes) throw new InvalidDataException("Resource metadata hash range is invalid.");
        byte[] metadata = ReadAt(stream, start, (int)length);
        if (!metadata.AsSpan(metadata.Length - 4).SequenceEqual("IDCL"u8)) throw new InvalidDataException("Resource metadata terminator is invalid.");
        return ResourceMetadataHash.Compute(metadata);
    }

    private static List<ResourceEntry> FindEntries(FileStream stream, string asset, CancellationToken cancellation)
    {
        byte[] header = ReadAt(stream, 0, 128);
        if (!header.AsSpan(0, 4).SequenceEqual("IDCL"u8)) throw new InvalidDataException("Unsupported resource signature.");
        uint version = BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(4));
        if (version is not (12 or 13)) throw new InvalidDataException("Unsupported resource version.");
        int shift = version == 13 ? 4 : 0;
        ulong U64(int position) => BinaryPrimitives.ReadUInt64LittleEndian(header.AsSpan(position + shift));
        uint count = BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(32 + shift));
        uint dummyCount = BinaryPrimitives.ReadUInt32LittleEndian(header.AsSpan(40 + shift));
        long namesOffset = checked((long)U64(64)), infoOffset = checked((long)U64(80));
        long idsOffset = checked((long)U64(96) + dummyCount * 4L);
        if (count > 500000) throw new InvalidDataException("Resource entry limit exceeded.");
        ulong nameCount = BinaryPrimitives.ReadUInt64LittleEndian(ReadAt(stream, namesOffset, 8));
        if (nameCount > 1000000) throw new InvalidDataException("Resource name limit exceeded.");
        var matches = new List<ResourceEntry>();
        // Read only relevant name IDs and bounded strings, never map or copy the archive.
        for (uint index = 0; index < count; index++)
        {
            if ((index & 255) == 0) cancellation.ThrowIfCancellationRequested();
            byte[] row = ReadAt(stream, checked(infoOffset + index * 144L), 144);
            ulong nameIdIndex = BinaryPrimitives.ReadUInt64LittleEndian(row.AsSpan(32));
            ulong nameId = BinaryPrimitives.ReadUInt64LittleEndian(ReadAt(stream, checked(idsOffset + ((long)nameIdIndex + 1) * 8), 8));
            if (nameId >= nameCount) throw new InvalidDataException("Invalid resource name index.");
            ulong namePosition = BinaryPrimitives.ReadUInt64LittleEndian(ReadAt(stream, checked(namesOffset + 8 + (long)nameId * 8), 8));
            long nameStart = checked(namesOffset + 8 + (long)nameCount * 8 + (long)namePosition);
            int available = (int)Math.Min(1024, stream.Length - nameStart);
            byte[] name = ReadAt(stream, nameStart, available);
            int end = Array.IndexOf(name, (byte)0);
            if (end < 0) throw new InvalidDataException("Unterminated resource name.");
            if (Utf8.GetString(name, 0, end) != asset) continue;
            long offset = checked((long)BinaryPrimitives.ReadUInt64LittleEndian(row.AsSpan(56)));
            int compressedSize = checked((int)BinaryPrimitives.ReadUInt64LittleEndian(row.AsSpan(64)));
            int size = checked((int)BinaryPrimitives.ReadUInt64LittleEndian(row.AsSpan(72)));
            if (compressedSize <= 0 || compressedSize > MaximumBytes || size <= 0 || size > MaximumBytes)
                throw new InvalidDataException("Entity resource size limit exceeded.");
            matches.Add(new(offset, compressedSize, size, row[112], index));
        }
        return matches;
    }

    private static FileStream Open(string path) => new(path, FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete);
    private static byte[] ReadAt(FileStream stream, long offset, int size)
    {
        if (offset < 0 || size < 0 || offset > stream.Length || size > stream.Length - offset)
            throw new InvalidDataException("Resource range lies outside the file.");
        stream.Position = offset;
        var bytes = new byte[size]; stream.ReadExactly(bytes); return bytes;
    }
    private static bool ValidAsset(string path) => path.Length is > 0 and < 512 && !path.Contains('\\')
        && path.Split('/').All(part => part.Length > 0 && part is not ("." or "..") && part.All(c => char.IsAsciiLetterOrDigit(c) || c is '_' or '-'));
    private static string Under(string root, string relative)
    {
        if (!ValidAsset(relative[..Math.Max(0, relative.LastIndexOf('.'))])) throw new InvalidDataException("Invalid resource path.");
        string full = Path.GetFullPath(Path.Combine(root, relative.Replace('/', Path.DirectorySeparatorChar)));
        if (!full.StartsWith(Path.GetFullPath(root).TrimEnd(Path.DirectorySeparatorChar) + Path.DirectorySeparatorChar, StringComparison.OrdinalIgnoreCase))
            throw new InvalidDataException("Resource path leaves the installation.");
        return full;
    }
}
