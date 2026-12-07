namespace LabPlus;

// Screen-owned presentation metadata, read with each state snapshot.
internal readonly record struct WorkspaceScreenDescription(
    string Title, string Subtitle = "", bool Dialog = false, bool CompactDialog = false,
    bool CollapseLongText = true);
