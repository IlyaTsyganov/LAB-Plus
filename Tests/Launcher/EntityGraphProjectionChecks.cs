using LabPlus.Game;

internal static class EntityGraphProjectionChecks
{
    internal static void Run()
    {
        var nodes = Enumerable.Range(1, 8).ToDictionary(index => index + ":1", index => new EntityGraphNode(index + ":1", "node" + index, "idTrigger", ""));
        EntityGraphEdge Edge(int from, int to, string field = "target") => new(from + ":1", to + ":1", field, "Entity pointer");
        var edges = new[] { Edge(1, 2), Edge(2, 3), Edge(3, 4), Edge(2, 5), Edge(5, 6), Edge(6, 5), Edge(4, 7), Edge(6, 7), Edge(1, 2, "owners[0]") };
        var graph = new EntityGraphSnapshot(1234, DateTimeOffset.UtcNow, "live", "test/map", "100:200", 0, 0, 0, "3:1", nodes, edges);
        var chain = EntityGraphProjection.Chain(graph, "3:1");
        void Check(bool success, string message) { if (!success) throw new Exception(message); }
        Check(chain.Nodes.Count == 7 && chain.Nodes.Select(node => node.Key).Distinct().Count() == 7 && chain.Edges.Count == 9,
            "Connected chain lost a remote hop, duplicated shared/cyclic nodes or dropped an observed field.");
        Check(!chain.Nodes.Any(node => node.Key == "8:1") && !chain.Limited, "Chain included an unrelated component or falsely reported limits.");
        var byKey = chain.Nodes.ToDictionary(node => node.Key);
        Check(byKey["1:1"].Layer < byKey["2:1"].Layer && byKey["3:1"].Layer < byKey["4:1"].Layer,
            "Acyclic reference layers lost direction or collapsed to adjacent-only layout.");
        Check(byKey["5:1"].Layer == byKey["6:1"].Layer && byKey["5:1"].Order != byKey["6:1"].Order,
            "Strongly connected cycle was duplicated or overlapped.");
        Check(chain.Nodes.GroupBy(node => (node.Layer, node.Order)).All(group => group.Count() == 1), "Distinct chain nodes overlap in layout slots.");
        var reordered = EntityGraphProjection.Chain(graph with { Edges = edges.Reverse().ToArray() }, "3:1");
        Check(chain.Nodes.SequenceEqual(reordered.Nodes) && chain.Edges.SequenceEqual(reordered.Edges), "Equivalent graph order changed the chain layout or arrows.");
        var limited = EntityGraphProjection.Chain(graph, "3:1", 3, 2);
        Check(limited.Nodes.Count == 3 && limited.Nodes.Any(node => node.Key == "3:1") && limited.Edges.Count <= 2 && limited.Limited && limited.ConnectedNodes == 7
            && limited.Edges.All(edge => limited.Nodes.Any(node => node.Key == edge.From) && limited.Nodes.Any(node => node.Key == edge.To)),
            "Chain limits hid truncation or created a dangling displayed arrow.");
        Check(EntityGraphProjection.Chain(graph with { Limited = 1 }, "3:1").Limited, "Native scan limits were advertised as a complete chain.");
        var reversedNodes = nodes.Reverse().ToDictionary(pair => pair.Key, pair => pair.Value);
        Check(chain.Nodes.SequenceEqual(EntityGraphProjection.Chain(graph with { Nodes = reversedNodes }, "3:1").Nodes), "Dictionary insertion order changed chain placement.");
        var self = EntityGraphProjection.Chain(graph with { Edges = [Edge(1, 1)] }, "1:1");
        Check(self.Nodes.Count == 1 && self.Edges.Count == 1, "A self-cycle duplicated or removed its node.");
        var many = EntityGraphProjection.Chain(graph with { Edges = Enumerable.Range(0, 900).Select(index => Edge(1, 2, "field" + index)).ToArray() }, "1:1");
        Check(many.Nodes.Count == 2 && many.Edges.Count == 800 && many.ConnectedEdges == 900 && many.Limited, "800-field display cap hid truncation or changed its connected count.");
        Check(EntityGraphProjection.Chain(graph with { Phase = "loading" }, "3:1").Nodes.Count == 0
            && EntityGraphProjection.Chain(graph, "missing").Nodes.Count == 0, "Loading/missing selection retained an old chain.");
        Check(EntityGraphSnapshot.Parse([$"#LABPLUS_GRAPH_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\tlive\ttest/map\t100:200\t0\t0\t0\t1:1",
            "N\t1:1\tillegal\u0001name\tidTrigger\t"]) is null, "Graph transport accepted control characters that cannot be represented in SVG text.");
        string header = $"#LABPLUS_GRAPH_V1\t1234\t{DateTimeOffset.UtcNow.ToUnixTimeMilliseconds()}\tlive\ttest/map\t100:200\t0\t0\t0\t1:1";
        string row = "N\t1:1\tlast_trigger\tidTrigger\t";
        Check(EntityGraphSnapshot.Parse([header, row]) is { SelectionKind: "crosshair", HasLevelIdentity: true }, "Legacy ten-column graph header stopped parsing.");
        Check(EntityGraphSnapshot.Parse([header + "\tlast-observed", row]) is { SelectionKind: "last-observed" }, "Retained native selection provenance was lost.");
        Check(EntityGraphSnapshot.Parse([header + "\tguessed", row]) is null, "Unknown graph selection provenance was accepted.");
        Console.WriteLine("PASS: full observed entity chain, transitive hops, SCC cycles/shared nodes, direction, stable layout and explicit limits.");
    }
}
