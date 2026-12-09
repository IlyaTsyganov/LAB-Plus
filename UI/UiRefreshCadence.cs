namespace LabPlus;

// Live LAB observations share a 10 Hz polling target. Completion publishes the
// prepared result immediately; the generic workspace fallback and Collision
// Viewer discovery/geometry schedules retain their existing cadence.
internal static class UiRefreshCadence
{
    internal const int LiveMilliseconds = 100;
}
