using LabPlus.Hud.Memory;
using System.Collections.Concurrent;
using System.Threading.Channels;

internal static class CvarSamplerTests
{
    internal static void Run(Action<bool, string> check) => Exercise(check).GetAwaiter().GetResult();

    private static async Task Exercise(Action<bool, string> check)
    {
        var reads = Channel.CreateUnbounded<TaskCompletionSource<IReadOnlyList<CvarDifference>>>();
        var pauses = Channel.CreateUnbounded<(int Milliseconds, CancellationToken Token, TaskCompletionSource Resume)>();
        var pending = new ConcurrentBag<TaskCompletionSource<IReadOnlyList<CvarDifference>>>();
        long now = 0;
        int active = 0, overlap = 0, warnings = 0, closing = 0;
        async Task<IReadOnlyList<CvarDifference>> Read()
        {
            if (Volatile.Read(ref closing) != 0) return [];
            if (Interlocked.Increment(ref active) != 1) Interlocked.Exchange(ref overlap, 1);
            var response = new TaskCompletionSource<IReadOnlyList<CvarDifference>>(TaskCreationOptions.RunContinuationsAsynchronously);
            pending.Add(response);
            reads.Writer.TryWrite(response);
            try { return await response.Task; }
            finally { Interlocked.Decrement(ref active); }
        }
        Task Pause(int milliseconds, CancellationToken token)
        {
            var resume = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            pauses.Writer.TryWrite((milliseconds, token, resume));
            return resume.Task.WaitAsync(token);
        }
        async Task<T> Next<T>(ChannelReader<T> reader) => await reader.ReadAsync().AsTask().WaitAsync(TimeSpan.FromSeconds(5));
        CvarDifference[] Values(string value) => [new("timescale", value, "1", 4)];

        var sampler = new ProtectedCvarSampler(Read, () => Volatile.Read(ref now), Pause, _ => Interlocked.Increment(ref warnings));
        bool disposed = false;
        try
        {
            var first = await Next(reads.Reader);
            now = 25;
            first.SetResult(Values("0.5"));
            var pause = await Next(pauses.Reader);
            check(sampler.Snapshot.Single().Value == "0.5" && now + pause.Milliseconds == 100,
                "A completed cvar value is published immediately and read cost is included in the 100 ms cadence");

            now = 100;
            pause.Resume.SetResult();
            var second = await Next(reads.Reader);
            check(sampler.Snapshot.Single().Value == "0.5" && active == 1 && !reads.Reader.TryRead(out _),
                "A pending cvar read retains the last complete page and cannot overlap another read");
            now = 125;
            second.SetResult(Values("0.25"));
            pause = await Next(pauses.Reader);
            check(sampler.Snapshot.Single().Value == "0.25" && now < 500 && now + pause.Milliseconds == 200,
                "A second live cvar change reaches the HUD before the former 500 ms polling boundary");
            var published = sampler.Snapshot;

            now = 200;
            pause.Resume.SetResult();
            var slow = await Next(reads.Reader);
            now = 450;
            slow.SetResult(Values("0.25"));
            pause = await Next(pauses.Reader);
            check(ReferenceEquals(published, sampler.Snapshot) && pause.Milliseconds > 0 && pause.Milliseconds <= 100 && overlap == 0,
                "Slow reads coalesce equal snapshots and yield without queued catch-up reads");

            now += pause.Milliseconds;
            pause.Resume.SetResult();
            (await Next(reads.Reader)).SetException(new IOException("fixture unavailable"));
            pause = await Next(pauses.Reader);
            check(sampler.Snapshot.Count == 0 && warnings == 1 && pause.Milliseconds >= 500,
                "An unavailable registry withdraws stale cvar rows and backs off instead of polling failures at 10 Hz");
            now += pause.Milliseconds;
            pause.Resume.SetResult();
            (await Next(reads.Reader)).SetException(new IOException("fixture still unavailable"));
            pause = await Next(pauses.Reader);
            check(warnings == 1 && pause.Milliseconds >= 500, "Repeated cvar failures retain their backoff without repeating warnings");

            now += pause.Milliseconds;
            pause.Resume.SetResult();
            (await Next(reads.Reader)).SetResult(Values("0.75"));
            pause = await Next(pauses.Reader);
            check(sampler.Snapshot.Single().Value == "0.75" && pause.Milliseconds <= 100,
                "A successful retry restores fast publication after a failed registry read");

            now += pause.Milliseconds;
            pause.Resume.SetResult();
            var retiring = await Next(reads.Reader);
            var cancelled = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
            using var registration = pause.Token.Register(() => cancelled.TrySetResult());
            var dispose = Task.Run(sampler.Dispose);
            await cancelled.Task.WaitAsync(TimeSpan.FromSeconds(5));
            retiring.SetResult(Values("0.1"));
            await dispose.WaitAsync(TimeSpan.FromSeconds(5));
            disposed = true;
            check(sampler.Snapshot.Single().Value == "0.75" && !reads.Reader.TryRead(out _) && overlap == 0,
                "Cancellation waits for the current bounded read, suppresses its late result, and starts no more work");
        }
        finally
        {
            Volatile.Write(ref closing, 1);
            foreach (var response in pending) response.TrySetResult([]);
            if (!disposed) sampler.Dispose();
        }
    }
}
