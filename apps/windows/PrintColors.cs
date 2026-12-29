using System.Buffers.Binary;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace VoiceQR;

// A print job shares one separation across all pages. The original symbols
// and their digital RGB exports remain independent of the output profile.
internal sealed class PrintColors
{
    readonly ColorContext? destination;
    public byte[]? Profile { get; }

    public PrintColors(string? path)
    {
        if (string.IsNullOrEmpty(path)) return;
        using var file = File.OpenRead(path);
        if (file.Length is < 132 or > 32 * 1024 * 1024)
            throw new InvalidDataException("ICC");
        var data = new byte[(int)file.Length];
        file.ReadExactly(data);
        if (!data.AsSpan(36, 4).SequenceEqual("acsp"u8) ||
            !data.AsSpan(12, 4).SequenceEqual("prtr"u8) ||
            !data.AsSpan(16, 4).SequenceEqual("CMYK"u8) ||
            BinaryPrimitives.ReadUInt32BigEndian(data) != data.Length)
            throw new InvalidDataException("ICC / CMYK");
        destination = new ColorContext(new Uri(Path.GetFullPath(path)));
        Profile = data;
    }

    // Components in memory are C, M, Y, K (little-endian Windows x64).
    // Remove the common neutral component. Black uses only the K plate,
    // white leaves paper bare, and the eight cube vertices use solid inks.
    static uint ProcessColor(int rgb)
    {
        int r = rgb >> 16, g = (rgb >> 8) & 255, b = rgb & 255;
        int peak = Math.Max(r, Math.Max(g, b));
        if (peak == 0) return 0xFF000000;
        int Ink(int value) => (255 * (peak - value) + peak / 2) / peak;
        return (uint)(Ink(r) | Ink(g) << 8 | Ink(b) << 16 | (255 - peak) << 24);
    }

    Dictionary<int, uint> Separate(int[] modules)
    {
        int[] rgb = modules.Distinct().ToArray();
        if (destination == null)
            return rgb.ToDictionary(value => value, ProcessColor);

        // Convert only the distinct sRGB palette entries using Windows color
        // management. Every occurrence of a given color gets identical inks.
        var source = BitmapSource.Create(rgb.Length, 1, 96, 96, PixelFormats.Bgr32,
            null, rgb, rgb.Length * 4);
        var converted = new ColorConvertedBitmap(source, new ColorContext(PixelFormats.Bgr32),
            destination, PixelFormats.Cmyk32);
        var inks = new uint[rgb.Length];
        converted.CopyPixels(inks, rgb.Length * 4, 0);
        var result = new Dictionary<int, uint>(rgb.Length);
        for (int i = 0; i < rgb.Length; ++i)
            result.Add(rgb[i], rgb[i] switch
            {
                0 => 0xFF000000u,
                0xFFFFFF => 0u,
                _ => inks[i]
            });
        return result;
    }

    // For output files choose an integral number of pixels per cell and specify the
    // exact DPI for the requested physical size. Never resample cell edges.
    public (int Width, uint[] Pixels) Raster(Symbol symbol, double cm, int minDpi)
    {
        var (side, colors) = symbol.Modules();
        int pitch = Math.Max(symbol.Pitch, (int)Math.Ceiling(cm * minDpi / (2.54 * side)));
        int width = checked(pitch * side);
        var palette = Separate(colors);
        var pixels = new uint[checked(width * width)];
        for (int y = 0; y < side; ++y)
        {
            int start = y * pitch * width;
            for (int x = 0; x < side; ++x)
                Array.Fill(pixels, palette[colors[y * side + x]], start + x * pitch, pitch);
            for (int k = 1; k < pitch; ++k)
                Array.Copy(pixels, start, pixels, start + k * width, width);
        }
        return (width, pixels);
    }

    public BitmapFrame Frame(Symbol symbol, double cm, int minDpi)
    {
        var (width, pixels) = Raster(symbol, cm, minDpi);
        double dpi = 2.54 * width / cm;
        var source = BitmapSource.Create(width, width, dpi, dpi, PixelFormats.Cmyk32,
            null, pixels, width * 4);
        return BitmapFrame.Create(source, null, null,
            destination == null ? null : Array.AsReadOnly(new[] { destination }));
    }
}
