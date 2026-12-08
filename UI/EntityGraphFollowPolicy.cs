using LabPlus.Game;

namespace LabPlus;

internal sealed record EntityGraphViewState(EntityGraphSnapshot? Snapshot, string? Selected, bool RetainedObservation, bool Background,
    bool ContextUnavailable = false)
{
    internal bool RetainedBackground => RetainedObservation && Background;
}

internal static class EntityGraphFollowPolicy
{
    internal static EntityGraphViewState Apply(EntityGraphSnapshot? previous, EntityGraphSnapshot? incoming,
        string? selected, bool follow, GameWindowFocus focus, DateTimeOffset now)
    {
        bool background = focus == GameWindowFocus.Background;
        bool processChanged = previous is not null && incoming is not null && previous.Process != incoming.Process;
        bool levelChanged = previous is not null && incoming is { HasLevelIdentity: true }
            && previous.HasLevelIdentity && (previous.Map != incoming.Map || previous.MapIdentity != incoming.MapIdentity);
        bool transition = processChanged || levelChanged;
        bool incomingReady = incoming is { Ready: true } && incoming.IsFresh(now);
        // Missing observations and a no-hit are not evidence that the last hit
        // ceased to exist. Native graph scans may also report loading while a
        // same-map entity list is resized; only a known new context retires it.
        if (!transition && !incomingReady && previous is { Ready: true })
        {
            return new(previous, selected is not null && previous.Nodes.ContainsKey(selected) ? selected : null, true, background, true);
        }
        if (incoming is not { Ready: true }) return new(incoming, null, false, background);
        if (transition) selected = null;
        bool retained = false;
        if (follow && incomingReady)
        {
            if (incoming.Selected.Length > 0)
            {
                selected = incoming.Selected;
                retained = incoming.SelectionKind == "last-observed";
            }
            else retained = selected is not null;
        }
        // A fresh complete map scan can prove removal or generation reuse.
        if (selected is not null && !incoming.Nodes.ContainsKey(selected)) selected = null;
        return new(incoming, selected, retained && selected is not null, background);
    }
}
