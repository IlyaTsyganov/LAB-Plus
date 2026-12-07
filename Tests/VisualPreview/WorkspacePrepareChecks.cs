using LabPlus;
using System.Reflection;

internal static class WorkspacePrepareChecks
{
    internal static async Task Run(LabPlusForm owner)
    {
        using var screen = new LabPlusForm { Text = "Preparation lifetime fixture" };
        var host = await WorkspaceWindows.Acquire(false);
        screen.Host = host;
        host.Bind(screen, new Size(640, 420), owner.Host);
        var presenter = new WorkspacePresenter(screen, host);
        screen.Workspace = presenter;
        var refresh = (System.Windows.Forms.Timer)typeof(WorkspacePresenter)
            .GetField("_refresh", BindingFlags.Instance | BindingFlags.NonPublic)!.GetValue(presenter)!;
        var capturing = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var completeCapture = new TaskCompletionSource(TaskCreationOptions.RunContinuationsAsynchronously);
        var preparation = presenter.Prepare(() =>
        {
            capturing.TrySetResult();
            return completeCapture.Task;
        });
        try
        {
            await capturing.Task.WaitAsync(TimeSpan.FromSeconds(30));
            Require(!refresh.Enabled && !presenter.Ready.IsCompleted,
                "Preparation did not pause before starting refresh or announcing readiness.");
            string stage = presenter.StartupStage;
            long milliseconds = presenter.PrepareMilliseconds;

            // Close through the real screen/host/presenter disposal chain while
            // the first-frame I/O is still pending, then let that I/O succeed.
            screen.Dispose();
            Require(host.IsDisposed && presenter.Ready.IsCanceled,
                "Screen disposal did not close its host and cancel pending readiness.");
            completeCapture.TrySetResult();
            await preparation.WaitAsync(TimeSpan.FromSeconds(10));
            Console.WriteLine($"Preparation after disposal: timerEnabled={refresh.Enabled}; "
                + $"readyCanceled={presenter.Ready.IsCanceled}; stage={presenter.StartupStage}; "
                + $"prepareMilliseconds={presenter.PrepareMilliseconds}.");
            Require(!refresh.Enabled, "A successful late capture restarted the disposed presenter timer.");
            Require(presenter.Ready.IsCanceled && presenter.StartupStage == stage
                && presenter.PrepareMilliseconds == milliseconds,
                "A successful late capture changed readiness or startup state after disposal.");
            bool capturedAgain = false;
            await presenter.Prepare(() =>
            {
                capturedAgain = true;
                return Task.CompletedTask;
            });
            Require(!capturedAgain && !refresh.Enabled && presenter.Ready.IsCanceled
                && presenter.StartupStage == stage && presenter.PrepareMilliseconds == milliseconds,
                "A disposed presenter accepted another preparation attempt.");
            Console.WriteLine("PASS: late first-frame completion and repeated preparation after disposal leave refresh stopped, readiness canceled and startup state unchanged.");
        }
        finally
        {
            completeCapture.TrySetResult();
            try
            {
                await preparation.WaitAsync(TimeSpan.FromSeconds(30));
            }
            finally
            {
                // Old production code can restart a timer already disposed by
                // the screen. Stop it explicitly even when the regression fails.
                refresh.Stop();
                refresh.Dispose();
                screen.Dispose();
                if (!host.IsDisposed) host.Dispose();
            }
        }
    }

    private static void Require(bool condition, string message)
    {
        if (!condition) throw new Exception(message);
    }
}
