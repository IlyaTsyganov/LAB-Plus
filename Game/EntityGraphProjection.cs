namespace LabPlus.Game;

public sealed record EntityGraphPlacement(string Key, int Layer, int Order);
public sealed record EntityGraphProjection(IReadOnlyList<EntityGraphPlacement> Nodes,
    IReadOnlyList<EntityGraphEdge> Edges, int ConnectedNodes, int ConnectedEdges, bool Limited)
{
    public const int MaximumNodes = 200, MaximumEdges = 800;

    // Connected observed references, not an inferred execution graph. All field
    // kinds remain eligible because the transport does not establish their role.
    public static EntityGraphProjection Chain(EntityGraphSnapshot? graph, string? selected,
        int nodeLimit = MaximumNodes, int edgeLimit = MaximumEdges)
    {
        if (graph is not { Ready: true } || selected is null || !graph.Nodes.ContainsKey(selected))
            return new([], [], 0, 0, false);
        nodeLimit = Math.Clamp(nodeLimit, 1, MaximumNodes);
        edgeLimit = Math.Clamp(edgeLimit, 1, MaximumEdges);
        var adjacent = new Dictionary<string, List<string>>(StringComparer.Ordinal);
        void Link(string from, string to)
        {
            if (!adjacent.TryGetValue(from, out var neighbors)) adjacent[from] = neighbors = [];
            neighbors.Add(to);
        }
        foreach (var edge in graph.Edges)
        {
            if (!graph.Nodes.ContainsKey(edge.From) || !graph.Nodes.ContainsKey(edge.To)) continue;
            Link(edge.From, edge.To);
            Link(edge.To, edge.From);
        }
        var visited = new HashSet<string>(StringComparer.Ordinal) { selected };
        var queue = new Queue<string>();
        var component = new List<string>();
        queue.Enqueue(selected);
        while (queue.TryDequeue(out var key))
        {
            component.Add(key);
            if (!adjacent.TryGetValue(key, out var neighbors)) continue;
            foreach (string neighbor in neighbors.Order(StringComparer.Ordinal))
                if (visited.Add(neighbor)) queue.Enqueue(neighbor);
        }
        var admitted = component.Take(nodeLimit).ToHashSet(StringComparer.Ordinal);
        var allEdges = graph.Edges.Where(edge => visited.Contains(edge.From) && visited.Contains(edge.To))
            .OrderBy(edge => edge.From, StringComparer.Ordinal).ThenBy(edge => edge.To, StringComparer.Ordinal)
            .ThenBy(edge => edge.Field, StringComparer.Ordinal).ThenBy(edge => edge.Evidence, StringComparer.Ordinal).ToArray();
        var admittedEdges = allEdges.Where(edge => admitted.Contains(edge.From) && admitted.Contains(edge.To)).ToArray();
        var forward = admitted.ToDictionary(key => key, _ => new List<string>(), StringComparer.Ordinal);
        foreach (var edge in admittedEdges) forward[edge.From].Add(edge.To);

        // Condense strongly connected components before assigning layers. A cycle
        // never causes recursive traversal forever or duplicate node boxes.
        var indices = new Dictionary<string, int>(StringComparer.Ordinal);
        var low = new Dictionary<string, int>(StringComparer.Ordinal);
        var stack = new Stack<string>();
        var onStack = new HashSet<string>(StringComparer.Ordinal);
        var groups = new List<string[]>();
        int nextIndex = 0;
        void Visit(string key)
        {
            indices[key] = low[key] = nextIndex++;
            stack.Push(key);
            onStack.Add(key);
            foreach (string neighbor in forward[key].Distinct(StringComparer.Ordinal).Order(StringComparer.Ordinal))
            {
                if (!indices.ContainsKey(neighbor))
                {
                    Visit(neighbor);
                    low[key] = Math.Min(low[key], low[neighbor]);
                }
                else if (onStack.Contains(neighbor)) low[key] = Math.Min(low[key], indices[neighbor]);
            }
            if (low[key] != indices[key]) return;
            var group = new List<string>();
            string item;
            do
            {
                item = stack.Pop();
                onStack.Remove(item);
                group.Add(item);
            } while (item != key);
            groups.Add(group.Order(StringComparer.Ordinal).ToArray());
        }
        foreach (string key in admitted.Order(StringComparer.Ordinal))
            if (!indices.ContainsKey(key)) Visit(key);
        var groupByNode = new Dictionary<string, int>(StringComparer.Ordinal);
        for (int group = 0; group < groups.Count; group++)
            foreach (string key in groups[group]) groupByNode[key] = group;
        var successors = Enumerable.Range(0, groups.Count).Select(_ => new HashSet<int>()).ToArray();
        var indegree = new int[groups.Count];
        var layers = new int[groups.Count];
        foreach (var edge in admittedEdges)
        {
            int from = groupByNode[edge.From], to = groupByNode[edge.To];
            if (from != to && successors[from].Add(to)) indegree[to]++;
        }
        var ready = new Queue<int>(Enumerable.Range(0, groups.Count).Where(group => indegree[group] == 0));
        while (ready.TryDequeue(out int group))
        {
            foreach (int child in successors[group].Order())
            {
                layers[child] = Math.Max(layers[child], layers[group] + 1);
                if (--indegree[child] == 0) ready.Enqueue(child);
            }
        }
        var placements = new List<EntityGraphPlacement>();
        foreach (var layer in Enumerable.Range(0, groups.Count).GroupBy(group => layers[group]).OrderBy(layer => layer.Key))
        {
            int row = 0;
            foreach (int group in layer.OrderBy(group => groups[group][0], StringComparer.Ordinal))
                foreach (string key in groups[group]) placements.Add(new(key, layer.Key, row++));
        }
        return new(placements, admittedEdges.Take(edgeLimit).ToArray(), component.Count, allEdges.Length,
            component.Count > nodeLimit || admittedEdges.Length > edgeLimit || graph.Limited > 0);
    }
}
