namespace LabPlus.Hud.Memory;

internal sealed record MetricsLayout(int Function, int FpsFormat, int LastFormat, int FirstReturn, int LastReturn, float SmallScale)
{
    internal static readonly byte[] Prologue = Convert.FromHexString("4C8BDC5355565741564881EC70080000");
}
