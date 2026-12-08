using LabPlus;
using LabPlus.Game;
using System.Collections.Concurrent;
using System.Diagnostics;
using System.Reflection;

internal static class EntityFileChecks
{
    private const BindingFlags Private = BindingFlags.Instance | BindingFlags.NonPublic;
    private static T? Field<T>(object instance, string name) => (T?)instance.GetType().GetField(name, Private)!.GetValue(instance);
    private static IEnumerable<UiNode> Descendants(UiNode node) => node.Controls.SelectMany(child => new[] { child }.Concat(Descendants(child)));
    private static void Require(bool value, string message) { if (!value) throw new Exception(message); }

    internal static void WikiNoticeOpensOnlyItsFixedDestination()
    {
        var opened = new List<string>();
        using var form = new EntityFileForm(opened.Add);
        var help = Descendants(form).Single(node => node.Presentation == "entity-file-help");
        Require(string.Concat(help.Controls.Select(node => node.Text)) ==
            "To learn more about entity parameters, visit the DOOM Eternal Modding Wiki and search for the entity’s class name.",
            "Entity file did not display the approved class-documentation notice.");
        var link = help.Controls.OfType<UiAction>().Single();
        using var projection = new ScreenStateAdapter(form);
        var snapshot = System.Text.Json.JsonSerializer.SerializeToElement(projection.Snapshot(help.Controls));
        string id = snapshot[1].GetProperty("id").GetString()!;
        var request = System.Text.Json.JsonSerializer.SerializeToElement(new
            { id, action = "click", url = "https://example.invalid/ignored" });
        projection.Dispatch(request);
        Require(opened.SequenceEqual(new[] { "https://wiki.eternalmods.com/" }),
            "The documentation action accepted a browser-supplied destination or did not open the fixed wiki.");
        help.Controls.Remove(link);
        projection.Dispatch(request);
        Require(opened.Count == 1, "A retired documentation link accepted queued input.");
        link.Dispose();
    }

    // Keep asynchronous presentation continuations on this fixture's explicit
    // UI queue without starting a browser/native host or depending on sleeps.
    private sealed class UiQueue : SynchronizationContext
    {
        private readonly ConcurrentQueue<(SendOrPostCallback Callback, object? State)> _callbacks = new();
        public override void Post(SendOrPostCallback callback, object? state) => _callbacks.Enqueue((callback, state));
        internal void Until(Func<bool> complete)
        {
            var deadline = Stopwatch.StartNew();
            while (!complete())
            {
                while (_callbacks.TryDequeue(out var callback)) callback.Callback(callback.State);
                if (deadline.Elapsed > TimeSpan.FromSeconds(10)) throw new TimeoutException("Entity file presentation work did not finish.");
                Thread.Yield();
            }
            while (_callbacks.TryDequeue(out var finalCallback)) finalCallback.Callback(finalCallback.State);
        }
    }

    internal static void SourceWindowLifetimeAndContextRebinding()
    {
        string? previousMode = Environment.GetEnvironmentVariable("LABPLUS_STATE_TESTS");
        var previousContext = SynchronizationContext.Current;
        var queue = new UiQueue();
        Environment.SetEnvironmentVariable("LABPLUS_STATE_TESTS", "1");
        SynchronizationContext.SetSynchronizationContext(queue);
        try
        {
            using var graph = new EntityGraphForm(Path.GetTempPath(), () => 0);
            var action = Descendants(graph).OfType<UiAction>().Single(node => node.Text == "Entity file");
            Require(!Descendants(graph).OfType<UiSourceText>().Any(), "Entity Links still owns embedded source controls.");
            action.PerformClick();
            var first = Field<EntityFileForm>(graph, "_entityFile")!;
            action.PerformClick();
            Require(ReferenceEquals(first, Field<EntityFileForm>(graph, "_entityFile")) && first.Visible,
                "Repeated Entity file action created a second source window.");
            var firstSource = Descendants(first).OfType<UiSourceText>().Single();
            first.Close();
            Require(first.IsDisposed && firstSource.IsDisposed && Field<EntityFileForm>(graph, "_entityFile") is null && !graph.IsDisposed,
                "Closing Entity file failed to retire its controls or closed the graph.");
            action.PerformClick();
            var second = Field<EntityFileForm>(graph, "_entityFile")!;
            var source = Descendants(second).OfType<UiSourceText>().Single();
            Require(!ReferenceEquals(first, second) && !ReferenceEquals(firstSource, source), "Reopen reparented retired source controls.");

            var context = new EntityFileContext("", 1234, "test/map", "100:200", new("1:1", "exact", "idTrigger", ""), false, false);
            second.Bind(context);
            queue.Until(() => Field<CancellationTokenSource>(second, "_sourceCancellation") is null);
            using var started = new ManualResetEventSlim();
            using var release = new ManualResetEventSlim();
            var document = EntityTextDocument.Parse("entity { entityDef exact { class = \"idTrigger\"; } }");
            Func<CancellationToken, LevelEntitySource> delayed = _ =>
            {
                started.Set();
                release.Wait(); // Deliberately complete after cancellation to test the publication guard.
                return new(document, "synthetic", "delayed old source");
            };
            var pending = (Task)typeof(EntityFileForm).GetMethod("LoadSource", Private)!.Invoke(second, [context.Key, delayed])!;
            try
            {
                queue.Until(() => started.IsSet);
                second.Bind(context with { Map = "test/other", MapIdentity = "300:400", Selected = null });
                string replacementDocument = source.DocumentId;
                release.Set();
                queue.Until(() => pending.IsCompleted && Field<CancellationTokenSource>(second, "_sourceCancellation") is null);
                pending.GetAwaiter().GetResult();
                Require(source.TotalLines == 0 && source.DocumentId == replacementDocument && Field<EntityTextDocument>(second, "_sourceDocument") is null,
                    "A late old-map source read repopulated a replacement context.");
            }
            finally { release.Set(); }
            graph.Dispose();
            Require(second.IsDisposed && source.IsDisposed && Field<EntityTextDocument>(second, "_sourceDocument") is null,
                "Graph disposal retained its source window/document.");
        }
        finally
        {
            SynchronizationContext.SetSynchronizationContext(previousContext);
            Environment.SetEnvironmentVariable("LABPLUS_STATE_TESTS", previousMode);
        }
    }
}
