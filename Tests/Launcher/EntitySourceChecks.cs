using LabPlus.Game;
using System.Text;
using System.Text.Json;

internal static class EntitySourceChecks
{
    private const string Source = "Version 7\r\nHierarchyVersion 1\r\n// entityDef wrong { }\r\nentity/*comment*/ {\r\n layers { \"x } {\" }\r\n entityDef exact_trigger {\r\n class = \"idTrigger\";\r\n edit = { target = \"near_trigger\"; text = \"entityDef fake { }\"; }\r\n }\r\n}\r\nentity { entityDef near_trigger { class = \"idAI2\"; } }\r\n";
    private static void Check(bool success, string message) { if (!success) throw new Exception(message); }

    internal static void Run()
    {
        var document = EntityTextDocument.Parse(Source);
        Check(document.Text == Source && document.EntityCount == 2 && document.LineCount == 12, "Entity source was modified or declarations were inferred from strings/comments.");
        var selected = document.Select("exact_trigger", "idTrigger").Span;
        Check(selected is { FirstLine: 3, LastLine: 9 }, "Exact source selection did not include the outer entity block.");
        Check(document.Select("exact", "idTrigger").Span is null && document.Select("near_trigger", "idTrigger").Span is null,
            "Source highlight used substring or class-mismatched identity.");
        Check(document.Select("fake", "idTrigger").Span is null, "Source highlight selected a declaration inside a quoted string.");
        Check(EntityTextDocument.Parse("entity { entityDef trigger { class=\"idTrigger\"; } sibling { class=\"idAI2\"; } }").Select("trigger", "idTrigger").Span is not null,
            "A sibling block overwrote the declared entity class.");
        Check(EntityTextDocument.Parse(Source + "entity { entityDef exact_trigger { class = \"idTrigger\"; } }").Select("exact_trigger", "idTrigger").Span is null,
            "Ambiguous source identifier produced a false exact highlight.");
        Check(document.Window(6, 2).SequenceEqual(new[] { " class = \"idTrigger\";", " edit = { target = \"near_trigger\"; text = \"entityDef fake { }\"; }" }), "Source window changed raw lines or offsets.");
        foreach (string invalid in new[] { Source + "{", "entity { entityDef x { class=\"idAI2\"; }", "entity { /* unfinished", "entity { entityDef x { class = \"unterminated" })
        {
            bool rejected = false;
            try { EntityTextDocument.Parse(invalid); } catch (InvalidDataException) { rejected = true; }
            Check(rejected, "Incomplete entity source was accepted.");
        }
        string directory = Path.Combine(Path.GetTempPath(), "labplus-entities-" + Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(directory);
        try
        {
            string executable = Path.Combine(directory, "DOOMEternalx64vk.exe"), map = "game/sp/test/test";
            string baseDirectory = Path.Combine(directory, "base"); Directory.CreateDirectory(baseDirectory);
            void Spec(params string[] archives) => File.WriteAllText(Path.Combine(baseDirectory, "packagemapspec.json"), JsonSerializer.Serialize(new
            {
                files = archives.Select(name => new { name }), maps = new[] { new { name = map } },
                mapFileRefs = archives.Select((_, file) => new { file, map = 0 })
            }));
            Spec("test.resources");
            string archive = Path.Combine(baseDirectory, "test.resources");
            WriteArchive(archive, "maps/" + map + ".entities", Source);
            void Masks(params (string Path, bool Enabled)[] archives)
            {
                using var buffer = new MemoryStream();
                using var writer = new BinaryWriter(buffer, Encoding.UTF8, leaveOpen: true);
                writer.Write(1700000000u); writer.Write(archives.Length);
                foreach (var (path, enabled) in archives)
                {
                    byte[] content = File.ReadAllBytes(path);
                    writer.Write(ResourceMetadataHash.Compute(content.AsSpan(256, 164)));
                    writer.Write(1u); writer.Write(enabled ? 1UL : 0UL);
                }
                writer.Flush();
                WriteArchive(Path.Combine(baseDirectory, "meta.resources"), "generated/buildgame/container.mask", buffer.ToArray());
            }
            Masks((archive, true));
            var packed = LevelEntitySourceReader.Read(executable, map);
            Check(packed.Document?.EntityCount == 2 && packed.Location.Contains("test.resources") && !packed.FilesChanged(), "Current-map packed entity lookup failed.");
            Check(LevelEntitySourceReader.Read(executable, "../test").Document is null, "Map traversal was accepted.");
            Check(LevelEntitySourceReader.Read(executable, "game/sp/other/other").Document is null, "Another map borrowed the previous document.");
            Check(LevelEntitySourceReader.Read(Path.Combine(directory, "other", "DOOMEternalx64vk.exe"), map).Document is null, "Another installation borrowed the previous source.");
            File.SetLastWriteTimeUtc(archive, DateTime.UtcNow.AddSeconds(5));
            Check(packed.FilesChanged(), "Resource replacement did not invalidate the document source.");
            string patch = Path.Combine(baseDirectory, "patch.resources");
            WriteArchive(patch, "maps/" + map + ".entities", Source + "// patch version\n");
            Spec("test.resources", "patch.resources");
            Masks((archive, false), (patch, true));
            Check(LevelEntitySourceReader.Read(executable, map).Location.StartsWith(patch, StringComparison.Ordinal), "Disabled higher-priority source overrode the enabled container-mask candidate.");
            Masks((archive, true), (patch, true));
            Check(LevelEntitySourceReader.Read(executable, map).Location.StartsWith(archive, StringComparison.Ordinal), "Enabled duplicate did not follow package files[] priority.");
            Spec("patch.resources", "test.resources");
            Check(LevelEntitySourceReader.Read(executable, map).Location.StartsWith(patch, StringComparison.Ordinal), "Package priority was inferred from patch names or references instead of files[].");
            Masks((archive, false), (patch, false));
            Check(LevelEntitySourceReader.Read(executable, map).Document is null, "All-disabled assets produced a false active source.");
            File.WriteAllText(archive, "truncated");
            Check(LevelEntitySourceReader.Read(executable, map).Document is null, "Corrupt archive silently fell back to another source.");
            string extracted = Path.Combine(directory, "test.entities"); File.WriteAllText(extracted, Source);
            var loose = LevelEntitySourceReader.ReadExtracted(extracted, executable);
            Check(loose.Document?.Text == Source, "Extracted current-level source failed.");
            File.Delete(extracted);
            Check(loose.FilesChanged(), "Missing source file retained a valid stamp.");
            File.WriteAllText(Path.Combine(baseDirectory, "packagemapspec.json"), "{\"files\":[],\"maps\":[],\"mapFileRefs\":");
            Check(LevelEntitySourceReader.Read(executable, map).Document is null, "Malformed package metadata escaped the read boundary.");
            Spec("test.resources");
            using var cancellation = new CancellationTokenSource(); cancellation.Cancel();
            bool canceled = false;
            try { LevelEntitySourceReader.Read(executable, map, cancellation.Token); } catch (OperationCanceledException) { canceled = true; }
            Check(canceled, "Entity source cancellation was masked as successful output.");
        }
        finally { Directory.Delete(directory, recursive: true); }
        Console.WriteLine("PASS: entity source parser, exact unique/class identity, bounded windows, archive validation, map/installation isolation and invalidation.");
    }

    internal static void Probe(string executable, string map)
    {
        var result = LevelEntitySourceReader.Read(executable, map);
        if (result.Document is not { } document) throw new Exception(result.Status);
        Console.WriteLine($"PASS: read-only entity source: {document.EntityCount} declarations / {document.LineCount} lines; first window {document.Window(0).Length} lines; unchanged source files={!result.FilesChanged()}.");
    }

    private static void WriteArchive(string path, string asset, string text) => WriteArchive(path, asset, Encoding.UTF8.GetBytes(text));
    private static void WriteArchive(string path, string asset, byte[] bytes)
    {
        using var stream = new FileStream(path, FileMode.Create, FileAccess.Write);
        using var writer = new BinaryWriter(stream, Encoding.UTF8, leaveOpen: true);
        stream.SetLength(512);
        stream.Position = 0; writer.Write("IDCL"u8); writer.Write(12u);
        stream.Position = 32; writer.Write(1u);
        stream.Position = 44; writer.Write(2u);
        stream.Position = 64; writer.Write(128L);
        stream.Position = 80; writer.Write(256L);
        stream.Position = 88; writer.Write(400L);
        stream.Position = 96; writer.Write(400L);
        stream.Position = 128; writer.Write(1L); writer.Write(0L); writer.Write(Encoding.UTF8.GetBytes(asset)); writer.Write((byte)0);
        stream.Position = 288; writer.Write(0L);
        stream.Position = 312; writer.Write(512L); writer.Write((long)bytes.Length); writer.Write((long)bytes.Length);
        stream.Position = 408; writer.Write(0L);
        stream.Position = 416; writer.Write("IDCL"u8);
        stream.Position = 512; writer.Write(bytes);
    }
}
