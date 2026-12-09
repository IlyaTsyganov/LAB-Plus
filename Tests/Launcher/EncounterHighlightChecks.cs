using LabPlus.Game;
using System.Globalization;

internal static class EncounterHighlightChecks
{
    internal static void Run(string root) => Exercise(root).GetAwaiter().GetResult();
    private static void Require(bool accepted, string message) { if (!accepted) throw new Exception(message); }
    private static async Task Exercise(string root)
    {
        using var growing = new GrowingStream();
        Require(EncounterTriggerHighlightSession.ReadBounded(growing, 64) is null && growing.BytesRead == 65,
            "A growing stream is bounded by bytes actually read, independently of file metadata.");
        using var invalidUtf8 = new MemoryStream([0xc3, 0x28]);
        Require(EncounterTriggerHighlightSession.ReadBounded(invalidUtf8, 64) is null, "Invalid UTF-8 cannot become a replacement-character identity.");
        string directory = Path.Combine(root, "encounter-highlight");
        var context = new EncounterHighlightContext(12, "test_map", "100:200", 8, 3);
        var target = new EncounterHighlightTarget(9, 4, "idEncounterTrigger_Commit");
        string request = Path.Combine(directory, "encounter-highlight-12.request"), ack = Path.Combine(directory, "encounter-highlight-12.tsv");
        using var first = new EncounterTriggerHighlightSession(directory);
        await first.InspectAsync(context);
        string[] fields = File.ReadAllText(request).TrimEnd('\n').Split('\t');
        Require(fields.Length == 13 && fields[5] == "inspect" && fields[12] == "", "Discovery must not acquire a target render lease.");
        await first.SelectAsync(context, target);
        string previousOwnedPin = File.ReadAllText(request);
        fields = File.ReadAllText(request).TrimEnd('\n').Split('\t');
        string Record(string token, string revision, long captured, string world = "100:200", string geometry = "bounds") =>
            $"#LABPLUS_ENCOUNTER_HIGHLIGHT_V1\t12\t{captured.ToString(CultureInfo.InvariantCulture)}\t{token}\t{revision}\tready\ttest_map\t{world}\t8\t3\t9\t4\tidEncounterTrigger_Commit\t{geometry}\tBounds only\t0\n" +
            "T\tCommit\tcommitTriggers\t9\t4\ttrigger\tidEncounterTrigger_Commit\tbounds\tavailable\n";
        long now = DateTimeOffset.UtcNow.ToUnixTimeMilliseconds();
        File.WriteAllText(ack, Record(fields[3], fields[4], now));
        var found = await first.RefreshAsync();
        Require(found?.Status == "ready" && found.Triggers.Single().RelationVerified && found.Geometry == "bounds", "Only a matching acknowledgement exposes the selected bounds.");
        Require(found!.IsFresh(found.Captured.AddMilliseconds(700)) && !found.HasFreshHighlight(found.Captured.AddMilliseconds(700)),
            "Retained discovery freshness cannot imply a still-live shorter render lease.");
        foreach (var malformed in new[] { Record(new string('f', 32), fields[4], now), Record(fields[3], "1", now),
            Record(fields[3], fields[4], now - 10001), Record(fields[3], fields[4], now, "100:201"), Record(fields[3], fields[4], now, geometry: "exact") })
        {
            File.WriteAllText(ack, malformed);
            Require(await first.RefreshAsync() is null, "Foreign, old revision, stale, wrong-world and unsupported geometry ack must be ignored.");
        }
        using var second = new EncounterTriggerHighlightSession(directory);
        await second.SelectAsync(context, target);
        string replacement = File.ReadAllText(request);
        using var third = new EncounterTriggerHighlightSession(directory);
        Require((await third.InspectAsync(context))?.Status == "owner_lost" && File.ReadAllText(request) == replacement,
            "Automatic discovery cannot take over another live owner's selection.");
        Require((await first.RefreshAsync())?.Status == "owner_lost" && File.ReadAllText(request) == replacement,
            "An old owner's renewal cannot take over a newer owner's pin.");
        await first.ClearAsync();
        Require(File.ReadAllText(request) == replacement, "Old cleanup must not remove another owner's selection.");
        await second.ClearAsync();
        Require(!File.Exists(request), "Clear removes only its owned request.");
        await first.SelectAsync(context, target);
        File.WriteAllText(request, previousOwnedPin);
        await first.ClearAsync();
        Require(!File.Exists(request), "Retiring an unpublished current revision also removes an earlier pin belonging to that same owner.");
        var oldSelection = first.SelectAsync(context, target);
        var replacementSelection = first.InspectAsync(context with { Process = 13 });
        await Task.WhenAll(oldSelection, replacementSelection);
        Require(!File.Exists(request) && File.Exists(Path.Combine(directory, "encounter-highlight-13.request")), "Process changes retire the old process lease.");
        Require(found is not null && !first.IsCurrent(found), "A late result cannot apply after a new revision/context.");
        await first.ClearAsync();
        string[] expired = replacement.TrimEnd('\n').Split('\t');
        expired[2] = DateTimeOffset.UtcNow.AddSeconds(-10).ToUnixTimeMilliseconds().ToString(CultureInfo.InvariantCulture);
        File.WriteAllText(request, string.Join('\t', expired) + "\n");
        await third.InspectAsync(context);
        Require(File.ReadAllText(request) != string.Join('\t', expired) + "\n", "Expired foreign leases cannot permanently block new discovery.");
        await third.ClearAsync();
        Console.WriteLine("PASS: encounter highlight session ownership, revisions, freshness, geometry contract and process cleanup.");
    }
    private sealed class GrowingStream : Stream
    {
        internal int BytesRead { get; private set; }
        public override bool CanRead => true;
        public override bool CanSeek => false;
        public override bool CanWrite => false;
        public override long Length => throw new NotSupportedException();
        public override long Position { get => throw new NotSupportedException(); set => throw new NotSupportedException(); }
        public override int Read(byte[] buffer, int offset, int count) { Array.Fill(buffer, (byte)'x', offset, count); BytesRead += count; return count; }
        public override void Flush() => throw new NotSupportedException();
        public override long Seek(long offset, SeekOrigin origin) => throw new NotSupportedException();
        public override void SetLength(long value) => throw new NotSupportedException();
        public override void Write(byte[] buffer, int offset, int count) => throw new NotSupportedException();
    }
}
