namespace LabPlus.Game;

public sealed record EncounterObservedActor(uint Id, uint Generation, string ClassName, string Name,
    double? Health, double? MaximumHealth, string State, string Membership, DateTimeOffset FirstSeen,
    DateTimeOffset LastSeen, string Detail);

// Observation history, not an engine event log. Absence never confirms a death;
// identity generations and the complete session/world key prevent reused slots
// from inheriting another actor's state.
public sealed class EncounterObservationHistory
{
    private readonly Dictionary<(uint, uint), EncounterObservedActor> _actors = [];
    private string _context = "";
    private DateTimeOffset _lastCapture;
    public bool Limited { get; private set; }
    public IReadOnlyList<EncounterObservedActor> Actors => _actors.Values
        .OrderBy(actor => actor.State == "alive" ? 0 : actor.State == "unknown" ? 1 : actor.State == "unobserved" ? 2 : 3)
        .ThenBy(actor => actor.Id).ThenBy(actor => actor.Generation).ToArray();

    public IReadOnlyList<EncounterObservedActor> Apply(EncounterInspectorSnapshot snapshot, DateTimeOffset now)
    {
        if (!snapshot.IsFresh(now) || snapshot.Captured < _lastCapture) return Actors;
        if (_context != snapshot.ContextKey)
        {
            Reset();
            _context = snapshot.ContextKey;
        }
        if (!snapshot.Ready || snapshot.Captured <= _lastCapture) return Actors;
        _lastCapture = snapshot.Captured;
        var seen = new HashSet<(uint, uint)>();
        foreach (var group in snapshot.Actors.GroupBy(actor => (actor.Id, actor.Generation)))
        {
            var row = group.First();
            var identity = (row.Id, row.Generation);
            seen.Add(identity);
            _actors.TryGetValue(identity, out var previous);
            bool conflict = group.Any(actor => actor.State != row.State || actor.ClassName != row.ClassName);
            string membership = string.Join(", ", group.Select(actor => actor.Membership).Where(value => value.Length > 0)
                .Distinct(StringComparer.Ordinal).Order(StringComparer.Ordinal));
            string state = conflict ? "unknown" : row.State;
            if (state == "unknown" && previous?.State == "dead") state = "dead";
            _actors[identity] = new(row.Id, row.Generation, row.ClassName, row.Name, conflict ? null : row.Health,
                row.MaximumHealth, state, membership, previous?.FirstSeen ?? snapshot.Captured,
                snapshot.Captured, conflict ? "Conflicting reads; actor state unavailable." : row.Detail);
        }
        foreach (var key in _actors.Keys.ToArray())
        {
            var actor = _actors[key];
            if (!seen.Contains(key) && actor.State != "dead")
            {
                _actors[key] = actor with { State = "unobserved", Detail = "No current observation. Disappearance does not confirm death." };
            }
        }
        if (_actors.Count > EncounterInspectorSnapshot.MaximumActors)
        {
            Limited = true;
            int excess = _actors.Count - EncounterInspectorSnapshot.MaximumActors;
            foreach (var actor in _actors.Values.OrderBy(actor => seen.Contains((actor.Id, actor.Generation)))
                .ThenBy(actor => actor.LastSeen).ThenBy(actor => actor.Id).ThenBy(actor => actor.Generation).Take(excess).ToArray())
            {
                _actors.Remove((actor.Id, actor.Generation));
            }
        }
        return Actors;
    }

    public void Reset()
    {
        _actors.Clear();
        _context = "";
        _lastCapture = default;
        Limited = false;
    }
}
