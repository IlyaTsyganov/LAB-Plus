using LabPlus;
using System.Text.Json;

internal static class WorkspaceContractChecks
{
    internal static async Task Run(LabPlusForm owner)
    {
        using var screen = new CustomWorkspaceForm { ShowInTaskbar = false };
        screen.Show(owner);
        await Wait(() => screen.Workspace is not null);
        await screen.Workspace!.Ready.WaitAsync(TimeSpan.FromSeconds(30));
        await Wait(() => screen.Host is { Visible: true, Opacity: 1, FirstRevealWasReady: true });

        await Check(screen,
            "document.getElementById('tool-title').textContent==='SCREEN OWNED TITLE' && " +
            "document.getElementById('tool-subtitle').textContent==='A screen outside the presenter.' && " +
            "document.querySelector('.desktop-app').dataset.tool==='CustomWorkspaceForm'",
            "An unknown screen could not provide its own header and identity.");

        await Script(screen, "[...document.querySelectorAll('button')].find(button=>button.textContent.trim()==='Standard control').click()");
        await Wait(() => screen.Status.Text == "Control action received");
        await WaitForText(screen, "Control action received");

        await Script(screen, "chrome.webview.postMessage({kind:'custom-action',value:'Custom action received'})");
        await Wait(() => screen.Status.Text == "Custom action received");
        await WaitForText(screen, "Custom action received");
        await Check(screen, "document.getElementById('tool-title').textContent==='UPDATED SCREEN TITLE'",
            "An action did not republish the screen's changed metadata.");
        screen.Close();
        Console.WriteLine("PASS: an unknown screen owns its header and custom actions; standard controls retain browser dispatch.");
    }

    private static Task<string> Script(LabPlusForm screen, string code) => screen.Workspace!.Browser.ExecuteScriptAsync(code);

    private static async Task Check(LabPlusForm screen, string expression, string message)
    {
        if (JsonSerializer.Deserialize<bool>(await Script(screen, expression)) != true) throw new Exception(message);
    }

    private static async Task Wait(Func<bool> ready)
    {
        for (int attempt = 0; attempt < 600; attempt++)
        {
            if (ready()) return;
            await Task.Delay(50);
        }
        throw new TimeoutException("The screen contract browser action did not complete.");
    }

    private static async Task WaitForText(LabPlusForm screen, string text)
    {
        for (int attempt = 0; attempt < 600; attempt++)
        {
            if (JsonSerializer.Deserialize<bool>(await Script(screen,
                "document.getElementById('control-root').textContent.includes(" + JsonSerializer.Serialize(text) + ")")) == true) return;
            await Task.Delay(50);
        }
        throw new TimeoutException("The screen did not publish its action result to the browser.");
    }

    private sealed class CustomWorkspaceForm : LabPlusForm
    {
        private string _title = "SCREEN OWNED TITLE";
        internal UiText Status { get; } = new() { Text = "Initial state" };
        internal override WorkspaceScreenDescription WorkspaceDescription => new(_title, "A screen outside the presenter.");

        internal CustomWorkspaceForm()
        {
            Text = "Transport contract fixture";
            ClientSize = new Size(800, 740);
            var action = new UiAction { Text = "Standard control" };
            action.Click += (_, _) => Status.Text = "Control action received";
            Controls.AddRange([Status, action]);
        }

        internal override void DispatchWorkspace(JsonElement message)
        {
            if (message.GetProperty("kind").GetString() != "custom-action") return;
            Status.Text = message.GetProperty("value").GetString() ?? "";
            _title = "UPDATED SCREEN TITLE";
        }
    }
}
