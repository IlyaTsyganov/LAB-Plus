using LabPlus.Game;

namespace LabPlus;

internal sealed record EntityGraphViewState(EntityGraphSnapshot? Snapshot, string? Selected, bool RetainedBackground);

internal static class EntityGraphFollowPolicy
{
    internal static EntityGraphViewState Apply(EntityGraphSnapshot? previous, EntityGraphSnapshot? incoming,
        string? selected, bool follow, GameWindowFocus focus, DateTimeOffset now)
    {
        bool background = focus == GameWindowFocus.Background;
        bool sameProcess = previous is not null && (incoming is null || previous.Process == incoming.Process);
        bool explicitTransition = incoming is not null && (incoming.Phase == "loading"
            || (previous is not null && incoming.Map.Length > 0 && incoming.MapIdentity.Length > 0
                && (previous.Map != incoming.Map || previous.MapIdentity != incoming.MapIdentity)));
        bool incomingReady = incoming is { Ready: true } && incoming.IsFresh(now);
        if (background && sameProcess && !explicitTransition && previous is { Ready: true } && !incomingReady)
        {
            return new(previous, selected is not null && previous.Nodes.ContainsKey(selected) ? selected : null, true);
        }
        if (incoming is not { Ready: true }) return new(incoming, null, false);
        if (previous is null || previous.Process != incoming.Process || explicitTransition) selected = null;
        if (follow && incomingReady)
        {
            if (incoming.Selected.Length > 0) selected = incoming.Selected;
            else if (!background) selected = null;
        }
        if (selected is not null && !incoming.Nodes.ContainsKey(selected)) selected = null;
        return new(incoming, selected, background && selected is not null);
    }
}
