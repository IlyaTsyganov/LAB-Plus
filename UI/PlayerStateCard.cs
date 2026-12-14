using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using LabPlus.Game;

namespace LabPlus;

internal sealed record PlayerStateCard(int Slot, string Revision, int Health, string? Picture)
{
    internal static PlayerStateCard Create(PlayerThumbnail item)
    {
        string? picture = null;
        if (item.Pixels is { Length: PlayerStateGallery.PixelBytes } pixels) picture = Encode(pixels);
        return new(item.Slot, item.Revision.ToString(), (int)Math.Ceiling(item.Health), picture);
    }

    private static string? Encode(byte[] pixels)
    {
        try
        {
            using var image = new Bitmap(PlayerStateGallery.Width, PlayerStateGallery.Height, PixelFormat.Format32bppRgb);
            var frame = image.LockBits(new Rectangle(0, 0, image.Width, image.Height),
                ImageLockMode.WriteOnly, PixelFormat.Format32bppRgb);
            try
            {
                Marshal.Copy(pixels, 0, frame.Scan0, pixels.Length);
            }
            finally
            {
                image.UnlockBits(frame);
            }
            using var encoded = new MemoryStream();
            image.Save(encoded, ImageFormat.Jpeg);
            return "data:image/jpeg;base64," + Convert.ToBase64String(encoded.GetBuffer(), 0, (int)encoded.Length);
        }
        catch (ExternalException)
        {
            // A GDI+ encoder failure should leave a usable slot with a missing preview.
            return null;
        }
    }
}
