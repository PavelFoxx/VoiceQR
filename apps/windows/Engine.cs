global using System;
global using System.Collections.Generic;
global using System.IO;
global using System.Linq;
global using System.Threading;
global using System.Threading.Tasks;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Windows.Media;
using System.Windows.Media.Imaging;

namespace VoiceQR;

internal sealed record Settings
{
    public string Title { get; init; } = "";
    public uint Created { get; init; } = (uint)DateTimeOffset.UtcNow.ToUnixTimeSeconds();
    public bool Metadata { get; init; } = true;
    public int Mode { get; init; }
    public int Profile { get; init; } = 1;
    public int Colors { get; init; } = 8;
    public int Version { get; init; }
    public int Ecc { get; init; } = 3;
    public double Start { get; init; }
    public double End { get; init; } = 1;
    public bool Normalize { get; init; }
    public bool Silence { get; init; }
    public bool Series { get; init; }
    [System.Text.Json.Serialization.JsonIgnore] public string Label => Metadata ? Title.Trim() : "";
    [System.Text.Json.Serialization.JsonIgnore] public uint Stamp => Metadata ? Created : 0;
}

internal sealed record Plan(int Mode, int Version, int Capacity, int Audio, int Header, int Samples, int Parts)
{
    public int Total => Audio + Header;
    public int Cells => 17 + 4 * Version;
    public double Cm => Math.Ceiling((Cells + 8) * 0.85) / 10;
    public double Fill => (Total + (Parts > 1 ? Parts * 28 : 0)) * 100.0 / Math.Max(1, Capacity * Parts);
    public double Seconds => Samples / 8000d;
    public double Limit => Core.vq_max_samples(Mode, Capacity - Header) / 8000d;
    public bool Fits => Total <= Capacity || Parts is >= 2 and <= 128;

    public static Plan Choose(Settings s, int samples)
    {
        int CapacityAt(int v) => Core.vq_capacity(s.Colors, v, s.Ecc);
        int version = s.Version == 0 ? 32 : s.Version;
        int max = CapacityAt(version);
        int header = Core.vq_header(s.Label, s.Stamp);
        if (header < 0 || samples is < 1 or > 4800000) throw new InvalidDataException("VQR • PCM / UTF-8");
        int mode = s.Mode != 0 ? s.Mode : new[] { 3200, 2400, 1600, 1300, 700 }
            .FirstOrDefault(m => Core.vq_audio_bytes(m, samples) + header <= max, 700);
        int audio = Core.vq_audio_bytes(mode, samples);
        if (audio < 1) throw new InvalidDataException("Codec2");
        if (s.Version == 0)
            version = Enumerable.Range(1, 32).FirstOrDefault(v => CapacityAt(v) >= header + audio, 32);
        int count = s.Series && header + audio > max && max > 28
            ? (header + audio + max - 29) / (max - 28) : 1;
        return new(mode, version, CapacityAt(version), audio, header, samples, count);
    }
}

internal sealed record Preview(Settings Options, Plan Plan, short[] Original, short[] Restored, byte[] Data);
internal sealed record Symbol(byte[] Payload, byte[] Png, BitmapSource Image);

internal static class Core
{
    const string Lib = "voiceqr.dll";
    static Core()
    {
        // Resolve alongside the portable EXE, including in single-file builds.
        var module = NativeLibrary.Load(Path.Combine(AppContext.BaseDirectory, Lib));
        NativeLibrary.SetDllImportResolver(typeof(Core).Assembly, (name, _, _) => name == Lib ? module : IntPtr.Zero);
    }

    [DllImport(Lib)] internal static extern int vq_capacity(int c, int v, int e);
    [DllImport(Lib)] internal static extern int vq_header([MarshalAs(UnmanagedType.LPUTF8Str)] string title, uint stamp);
    [DllImport(Lib)] internal static extern int vq_audio_bytes(int mode, int samples);
    [DllImport(Lib)] internal static extern int vq_max_samples(int mode, int available);
    [DllImport(Lib)] static extern int vq_encode(short[] pcm, int count, int mode,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string title, uint stamp, [Out] byte[] output, int size);
    [DllImport(Lib)] static extern int vq_decode(byte[] data, int length, [Out] short[] pcm, int count);
    [DllImport(Lib)] static extern int vq_split(byte[] data, int length, ulong id, int index, int partSize,
        [Out] byte[] output, int size);
    [DllImport(Lib)] static extern int vq_symbol(byte[] data, int length, int c, int v, int e, int scale,
        [Out] byte[] output, int size);
    [DllImport(Lib)] static extern int vq_scan_document(byte[] rgba, int w, int h, int stride, [Out] byte[] output, int size);
    [DllImport(Lib)] static extern int vq_sheet_layout(int count, out int columns, out int pitch);

    public static Preview Prepare(short[] raw, Settings s, CancellationToken token, byte[]? saved = null)
    {
        int a = Math.Clamp((int)(s.Start * raw.Length), 0, raw.Length - 1);
        int b = Math.Clamp((int)(s.End * raw.Length), a + 1, raw.Length);
        short[] original = raw[a..b];
        var pcm = Audio.Process(original, s, token);
        var plan = Plan.Choose(s, pcm.Length);
        token.ThrowIfCancellationRequested();
        byte[] data = saved ?? new byte[plan.Total];
        if (data.Length != plan.Total || (saved == null &&
            vq_encode(pcm, pcm.Length, plan.Mode, s.Label, s.Stamp, data, data.Length) != data.Length))
            throw new InvalidDataException("Codec2 • VQR");
        token.ThrowIfCancellationRequested();
        if (vq_decode(data, data.Length, pcm, pcm.Length) != pcm.Length) throw new InvalidDataException("VQR • CRC");
        return new(s, plan, original, pcm, data);
    }

    static void SwapRedBlue(byte[] pixels)
    {
        for (int i = 0; i < pixels.Length; i += 4)
            (pixels[i], pixels[i + 2]) = (pixels[i + 2], pixels[i]);
    }

    static Symbol CheckedPng(byte[] bgra, int side, byte[] expected)
    {
        var bitmap = BitmapSource.Create(side, side, 96, 96, PixelFormats.Bgra32, null, bgra, side * 4);
        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using var buffer = new MemoryStream();
        encoder.Save(buffer);
        return ReadPng(buffer.ToArray(), side, expected);
    }

    static Symbol ReadPng(byte[] png, int side, byte[] expected)
    {
        using var buffer = new MemoryStream(png, false);
        var decoder = new PngBitmapDecoder(buffer, BitmapCreateOptions.IgnoreColorProfile, BitmapCacheOption.OnLoad);
        var frame = decoder.Frames[0];
        if (frame.PixelWidth != side || frame.PixelHeight != side) throw new InvalidDataException("PNG");
        var image = new FormatConvertedBitmap(frame, PixelFormats.Bgra32, null, 0);
        image.Freeze();
        var pixels = new byte[side * side * 4];
        image.CopyPixels(pixels, side * 4, 0);
        SwapRedBlue(pixels);
        byte[] result = new byte[expected.Length];
        if (vq_scan_document(pixels, side, side, side * 4, result, result.Length) != expected.Length ||
            !result.AsSpan().SequenceEqual(expected)) throw new InvalidDataException("PNG • JAB Code • CRC");
        return new(expected, png, image);
    }

    public static Symbol[] Create(Preview preview, ulong id, Func<int, byte[]>? saved = null)
    {
        var (s, p, _, _, data) = preview;
        if (!p.Fits) throw new InvalidDataException("JAB • Capacity");
        Symbol[] output = new Symbol[p.Parts];
        int side = (p.Cells + 8) * 8;
        for (int i = 0; i < p.Parts; ++i)
        {
            byte[] part = data;
            if (p.Parts > 1)
            {
                part = new byte[p.Capacity];
                int n = vq_split(data, data.Length, id, i, p.Capacity, part, part.Length);
                if (n <= 0) throw new InvalidDataException("VQS");
                Array.Resize(ref part, n);
            }
            if (saved != null) output[i] = ReadPng(saved(i), side, part);
            else
            {
                byte[] pixels = new byte[side * side * 4];
                if (vq_symbol(part, part.Length, s.Colors, p.Version, s.Ecc, 8, pixels, pixels.Length) != side)
                    throw new InvalidDataException("JAB Code");
                SwapRedBlue(pixels);
                output[i] = CheckedPng(pixels, side, part);
            }
        }
        return output;
    }

    public static byte[] Sheet(Symbol[] all, Preview preview)
    {
        var (s, p, _, _, data) = preview;
        if (vq_sheet_layout(all.Length, out int columns, out int scale) <= 0) throw new InvalidDataException("VQS");
        int tile = (p.Cells + 8) * scale, side = tile * columns;
        var pixels = new byte[side * side * 4];
        Array.Fill(pixels, (byte)255);
        var cell = new byte[tile * tile * 4];
        for (int i = 0; i < all.Length; ++i)
        {
            var bytes = all[i].Payload;
            if (vq_symbol(bytes, bytes.Length, s.Colors, p.Version, s.Ecc, scale, cell, cell.Length) != tile)
                throw new InvalidDataException("VQS • JAB");
            for (int y = 0; y < tile; ++y)
                Buffer.BlockCopy(cell, y * tile * 4, pixels, ((i / columns * tile + y) * side + i % columns * tile) * 4, tile * 4);
        }
        SwapRedBlue(pixels);
        return CheckedPng(pixels, side, data).Png;
    }

    public static ulong SeriesId() => BitConverter.ToUInt64(RandomNumberGenerator.GetBytes(8)) | 1UL;
}
