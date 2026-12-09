
using System.Text.Json;
using LabPlus;
using LabPlus.Game;

internal static class SaveCategoryChecks
{
    internal static async Task Run(LabPlusForm main, PracticeSaveVault vault, string data)
    {
        const string category = "Moved route";
        var before = new PracticeSaveLibrary(data).Categorized(vault.List());
        async Task OpenCategoryPicker()
        {
            const string isOpen = "document.querySelector('[data-presentation=saves-category-menu]')?.innerText.trim().startsWith('Categories') === true";
            if (!JsonSerializer.Deserialize<bool>(await Script(main, isOpen)))
            {
                await Click(main, "Categories");
            }
            await Wait(main, isOpen, "The category picker did not open after one click.");
        }
        int trashAttempt = 0;
        async Task ClickCategoryTrash()
        {
            await OpenCategoryPicker();
            string result = await Script(main, """
                (() => {
                  const button = document.querySelector('button[aria-label="Delete category Moved route"]');
                  const picker = document.querySelector('[data-presentation=saves-folder-row] button');
                  const row = button?.closest('[data-presentation=saves-category-row]');
                  const option = row?.querySelector('[data-presentation=saves-category-active]');
                  const aggregateTrash = !!document.querySelector('button[aria-label="Delete category All checkpoints"]');
                  const trashIcon = !!button?.querySelector('.lr-trash-icon');
                  const folderIcon = !!picker?.querySelector('.lr-folder-icon');
                  const buttonRect = button?.getBoundingClientRect();
                  const pickerRect = picker?.getBoundingClientRect();
                  const optionRect = option?.getBoundingClientRect();
                  return {
                    valid: trashIcon && folderIcon && !!option
                      && buttonRect.left >= optionRect.right && buttonRect.width === pickerRect.width
                      && !aggregateTrash,
                    trashIcon, folderIcon, aggregateTrash,
                    button: button?.outerHTML, option: option?.outerHTML,
                    buttonRect, pickerRect, optionRect,
                    menuText: document.querySelector('[data-presentation=saves-category-menu]')?.innerText,
                    categoriesDisabled: [...document.querySelectorAll('button')]
                      .find(button => button.textContent.trim() === 'Categories')?.disabled
                  };
                })()
                """);
            using var report = JsonDocument.Parse(result);
            ++trashAttempt;
            if (!report.RootElement.GetProperty("valid").GetBoolean())
            {
                var model = main.Controls.OfType<PracticeSaveForm>().Select(saves => new
                {
                    saves.IsDisposed,
                    nodes = Descendants(saves).Where(node => node.Presentation == "saves-category-menu"
                        || node is UiAction && node.Text == "Categories")
                        .Select(node => new { node.Text, node.Presentation, node.Visible, node.Enabled })
                });
                throw new Exception($"Category trash is missing, misaligned, or offered for aggregate view. "
                    + $"Attempt {trashAttempt}; host enabled: {main.Host?.Enabled}; "
                    + $"model: {JsonSerializer.Serialize(model)}; browser: {result}");
            }
            await Script(main, """document.querySelector('button[aria-label="Delete category Moved route"]').click()""");
        }

        LabPlusForm? Dialog() => Application.OpenForms.OfType<WorkspaceHost>().Select(h => h.Screen).FirstOrDefault(s => s is WorkspaceMessageForm);
        async Task WaitForDialogClosed()
        {
            await Wait(() => Dialog() is null && main.Host is { IsDisposed: false, Enabled: true });
            await Wait(main, """
                [...document.querySelectorAll('button')]
                  .find(button => button.textContent.trim() === 'Categories')?.disabled === false
                  && !document.querySelector('[data-presentation=saves-category-menu]')
                """, "Saves did not become ready after the category dialog closed.");
        }
        await ClickCategoryTrash();
        await Wait(() => Dialog()?.Workspace?.Ready.IsCompletedSuccessfully == true);
        await Click(Dialog()!, "Cancel");
        await WaitForDialogClosed();
        if (new PracticeSaveLibrary(data).Category != category)
            throw new Exception("Cancel removed the selected category.");

        await ClickCategoryTrash();
        await Wait(() => Dialog()?.Workspace?.Ready.IsCompletedSuccessfully == true);
        await Click(Dialog()!, "Delete");
        await WaitForDialogClosed();
        if (new PracticeSaveLibrary(data).Category != PracticeSaveLibrary.All)
            throw new Exception("Deleting the selected category did not return to All checkpoints.");
        var library = new PracticeSaveLibrary(data);
        var after = library.Categorized(vault.List());
        if (after.Count != before.Count || library.Categories(after).Contains(category)
            || before.Any(s => !after.Any(a => a.Id == s.Id && a.Category ==
                (s.Category == category ? PracticeSaveLibrary.Uncategorized : s.Category))))
            throw new Exception("Deleting a category did not preserve all checkpoints or changed an unrelated category.");

        await OpenCategoryPicker();
        await Check(main, """
            document.querySelector('[data-presentation=saves-category-menu]').innerText.includes('Uncategorized')
              && !document.querySelector('button[aria-label="Delete category Uncategorized"]')
            """, "The fallback category is missing or deletable.");
        await Click(main, "Categories");
        await Wait(main, "!document.querySelector('[data-presentation=saves-category-menu]')",
            "The category picker did not close after one click.");
        Console.WriteLine("PASS: category trash layout and built-in protections, cancel, confirmed deletion, and checkpoint preservation.");
    }

    private static Task<string> Script(LabPlusForm form, string code) => form.Workspace!.Browser.ExecuteScriptAsync(code);

    private static async Task Click(LabPlusForm form, string label)
    {
        await Script(form, $"[...document.querySelectorAll('button')].find(button=>button.textContent.trim()==={JsonSerializer.Serialize(label)}).click()");
    }

    private static IEnumerable<UiNode> Descendants(UiNode node)
    {
        yield return node;
        foreach (var child in node.Controls)
        {
            foreach (var descendant in Descendants(child)) yield return descendant;
        }
    }

    private static async Task Check(LabPlusForm form, string code, string message)
    {
        if (!JsonSerializer.Deserialize<bool>(await Script(form, code))) throw new Exception(message);
    }

    private static async Task Wait(LabPlusForm form, string condition, string message)
    {
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            if (JsonSerializer.Deserialize<bool>(await Script(form, condition))) return;
            await Task.Delay(50);
        }
        throw new Exception(message);
    }

    private static async Task Wait(Func<bool> condition)
    {
        for (int attempt = 0; attempt < 100; ++attempt)
        {
            if (condition()) return;
            await Task.Delay(50);
        }
        throw new Exception("The category deletion dialog did not finish.");
    }
}
