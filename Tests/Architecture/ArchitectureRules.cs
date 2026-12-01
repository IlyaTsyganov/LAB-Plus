namespace LabPlus.ArchitectureTests;

internal static class ArchitectureRules
{
    // Namespace ownership, not source-file spelling, defines the managed modules.
    private static readonly (string Namespace, string Owner)[] Owners = [
        ("LabPlus.Configuration", "Configuration"),
        ("LabPlus.Game", "Game"),
        ("LabPlus.Hud.Models", "Hud.Models"),
        ("LabPlus.Hud.Diagnostics", "Hud.Diagnostics"),
        ("LabPlus.Hud.Memory", "Hud.Memory"),
        ("LabPlus.Hud.Overlay", "Hud.Overlay"),
        ("LabPlus.Hud.Runtime", "Hud.Runtime"),
        ("LabPlus.Updates", "Updates"),
        ("LabPlus.UI", "Presentation")
    ];
    private static readonly Dictionary<string, string[]> Allowed = new(StringComparer.Ordinal)
    {
        ["Configuration"] = [],
        ["Game"] = ["Configuration"],
        ["Hud.Models"] = [],
        ["Hud.Diagnostics"] = [],
        ["Hud.Memory"] = ["Hud.Models", "Hud.Diagnostics"],
        ["Hud.Overlay"] = ["Hud.Memory", "Hud.Models", "Hud.Diagnostics"],
        ["Hud.Runtime"] = ["Game", "Hud.Memory", "Hud.Overlay", "Hud.Models", "Hud.Diagnostics"],
        ["Updates"] = [],
        ["Presentation"] = ["Configuration", "Game", "Hud.Models", "Hud.Diagnostics", "Hud.Memory", "Hud.Overlay", "Hud.Runtime", "Updates"]
    };

    internal static string? Owner(Type type)
    {
        string? ns = type.Namespace;
        if (ns == "LabPlus") return "Presentation";
        return Owners.FirstOrDefault(entry => InNamespace(ns, entry.Namespace)).Owner;
    }

    internal static IReadOnlyList<string> Validate(IEnumerable<Type> types, IReadOnlyList<Dependency> dependencies)
    {
        var failures = new SortedSet<string>(StringComparer.Ordinal);
        foreach (Type type in types)
        {
            if (Owner(type) is not null || IsCompilerStorage(type)) continue;
            failures.Add($"Unmapped application type: {type.FullName}. Assign its namespace an architecture owner.");
        }

        var edges = new Dictionary<(string Source, string Target), Dependency>();
        foreach (Dependency dependency in dependencies)
        {
            string? source = Owner(dependency.Source);
            if (source is null) continue;
            if (source != "Presentation" && IsUiFramework(dependency.Target))
                failures.Add(Describe(dependency, source, "UI framework") + "; UI belongs to Presentation.");
            string? target = Owner(dependency.Target);
            if (target is null || source == target) continue;
            edges.TryAdd((source, target), dependency);
            if (!Allowed[source].Contains(target, StringComparer.Ordinal))
                failures.Add(Describe(dependency, source, target) + "; dependency direction is not allowed.");
        }
        foreach (string cycle in FindCycles(edges.Keys)) failures.Add("Component cycle: " + cycle);
        return failures.ToArray();
    }

    private static string Describe(Dependency dependency, string source, string target) =>
        $"{source} -> {target}: {dependency.Source.FullName}.{dependency.Site} references {dependency.Target.FullName}";
    private static bool InNamespace(string? actual, string expected) => actual == expected || actual?.StartsWith(expected + ".", StringComparison.Ordinal) == true;
    private static bool IsUiFramework(Type type) => InNamespace(type.Namespace, "System.Windows.Forms") || InNamespace(type.Namespace, "Microsoft.Web.WebView2");
    private static bool IsCompilerStorage(Type type)
    {
        if (type.Namespace is not null) return false;
        Type root = type;
        while (root.DeclaringType is { } parent) root = parent;
        return root.Name.StartsWith("<PrivateImplementationDetails>", StringComparison.Ordinal) ||
            root.IsDefined(typeof(System.Runtime.CompilerServices.CompilerGeneratedAttribute), inherit: false) ||
            (root.Name.StartsWith("<>y__InlineArray", StringComparison.Ordinal) &&
             root.IsDefined(typeof(System.Runtime.CompilerServices.InlineArrayAttribute), inherit: false));
    }

    internal static IReadOnlyList<string> FindCycles(IEnumerable<(string Source, string Target)> dependencies)
    {
        var graph = dependencies.GroupBy(edge => edge.Source).ToDictionary(group => group.Key,
            group => group.Select(edge => edge.Target).Distinct().Order(StringComparer.Ordinal).ToArray(), StringComparer.Ordinal);
        var state = new Dictionary<string, int>(StringComparer.Ordinal);
        var path = new List<string>();
        var cycles = new SortedSet<string>(StringComparer.Ordinal);
        foreach (string owner in graph.Keys.Order(StringComparer.Ordinal)) Visit(owner);
        return cycles.ToArray();

        void Visit(string owner)
        {
            if (state.GetValueOrDefault(owner) != 0) return;
            state[owner] = 1; path.Add(owner);
            foreach (string target in graph.GetValueOrDefault(owner) ?? [])
            {
                if (state.GetValueOrDefault(target) == 1)
                {
                    int start = path.IndexOf(target);
                    cycles.Add(string.Join(" -> ", path.Skip(start).Append(target)));
                }
                else Visit(target);
            }
            path.RemoveAt(path.Count - 1); state[owner] = 2;
        }
    }
}
