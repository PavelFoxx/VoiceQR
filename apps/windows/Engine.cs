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

internal enum AudioCodec { Codec2, AmrNb, Opus }

internal sealed record Settings
{
    public string Title { get; init; } = "";
    public uint Created { get; init; } = (uint)DateTimeOffset.UtcNow.ToUnixTimeSeconds();
    public bool Metadata { get; init; } = true;
    public bool HexMatrix { get; init; }
    public AudioCodec Codec { get; init; }
    // Previous library entries only stored the Opus flag.
    public bool Opus
    {
        get => Codec == AudioCodec.Opus;
        init { if (value) Codec = AudioCodec.Opus; }
    }
    [System.Text.Json.Serialization.JsonIgnore]
    public string CodecName => Codec == AudioCodec.AmrNb ? "AMR-NB" : Codec.ToString();
    public int Depth { get; init; } = 8;
    public int HexVersion { get; init; }
    // Missing in 1.1 libraries. Leave those notes at level zero to reopen
    // their original symbols without changing capacity or splitting.
    public int HexEcc { get; init; }
    public static Settings Fresh() => new() { HexEcc = 2 };
    public static readonly int[] Codec2Rates = [0, 700, 1300, 1600, 2400, 3200];
    public static readonly int[] AmrRates = [0, 4750, 5150, 5900, 6700, 7400];
    public static readonly int[] OpusRates = [0, 4000, 4500, 5000, 5500, 6000, 8000, 12000, 16000, 24000, 32000];
    [System.Text.Json.Serialization.JsonIgnore]
    public int[] Rates => Codec switch
    {
        AudioCodec.Codec2 => Codec2Rates,
        AudioCodec.AmrNb => AmrRates,
        AudioCodec.Opus => OpusRates,
        _ => throw new InvalidDataException("Codec")
    };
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

internal sealed record Plan(int Mode, int Version, int Capacity, int Audio, int Header, int Samples, int Parts, int SampleRate)
{
    public int Total => Audio + Header;
    public int Cells => 17 + 4 * Version;
    public double Cm => Math.Ceiling((Cells + 8) * 0.85) / 10;
    public double Fill => (Total + (Parts > 1 ? Parts * 28 : 0)) * 100.0 / Math.Max(1, Capacity * Parts);
    public double Seconds => Samples / (double)SampleRate;
    public double Limit => Core.vq_max_samples(Mode, Capacity - Header) / (double)SampleRate;
    public bool Fits => Total <= Capacity || Parts is >= 2 and <= 128;

    public static Plan Choose(Settings s, int samples)
    {
        int CapacityAt(int v) => s.HexMatrix ? Core.vq_hex_capacity_ecc(v, s.Depth, s.HexEcc) : Core.vq_capacity(s.Colors, v, s.Ecc);
        int last = s.HexMatrix ? 40 : 32;
        int requested = s.HexMatrix ? s.HexVersion : s.Version;
        int version = requested == 0 ? last : requested;
        int max = CapacityAt(version);
        int header = s.Opus ? Core.vq_opus_header(s.Label, s.Stamp) : Core.vq_header(s.Label, s.Stamp);
        if (header < 0 || samples < 1 || samples > (s.Opus ? VoiceQR.Audio.Max : 4800000) || !s.Rates.Contains(s.Mode))
            throw new InvalidDataException("PCM / UTF-8");
        int mode = s.Mode != 0 ? s.Mode : s.Rates.Skip(1).Reverse()
            .FirstOrDefault(m => Core.vq_audio_bytes(m, samples) + header <= max, s.Rates[1]);
        int audio = Core.vq_audio_bytes(mode, samples);
        if (audio < 1) throw new InvalidDataException("Audio");
        if (requested == 0)
            version = Enumerable.Range(1, last).FirstOrDefault(v => CapacityAt(v) >= header + audio, last);
        int count = s.Series && header + audio > max && max > 28
            ? (header + audio + max - 29) / (max - 28) : 1;
        return new(mode, version, CapacityAt(version), audio, header, samples, count,
            s.Opus ? VoiceQR.Audio.Rate : 8000);
    }
}

internal sealed record Preview(Settings Options, Plan Plan, short[] Original, short[] Restored, byte[] Data);
internal sealed record Symbol(byte[] Payload, byte[] Png)
{
    // Keep only compressed pages for a long series of 2960 × 2960 images.
    WeakReference<BitmapSource>? cached;
    public BitmapSource Image
    {
        get
        {
            if (cached != null && cached.TryGetTarget(out var existing)) return existing;
            using var stream = new MemoryStream(Png, false);
            var frame = BitmapFrame.Create(stream, BitmapCreateOptions.IgnoreColorProfile, BitmapCacheOption.OnLoad);
            var image = new FormatConvertedBitmap(frame, PixelFormats.Bgra32, null, 0);
            image.Freeze();
            cached = new(image);
            return image;
        }
    }
}

internal static class Core
{
    const string Lib = "voiceqr.dll";
    public const int MaxFile = 2500000;
    static Core()
    {
        // Resolve alongside the portable EXE, including in single-file builds.
        var module = NativeLibrary.Load(Path.Combine(AppContext.BaseDirectory, Lib));
        NativeLibrary.SetDllImportResolver(typeof(Core).Assembly, (name, _, _) => name == Lib ? module : IntPtr.Zero);
    }

    [DllImport(Lib)] internal static extern int vq_capacity(int c, int v, int e);
    [DllImport(Lib)] internal static extern int vq_hex_capacity_ecc(int version, int depth, int level);
    [DllImport(Lib)] static extern int vq_hex_symbol_ecc(byte[] data, int length, int version, int depth, int level, [Out] byte[] output, int size);
    [DllImport(Lib)] static extern int vq_hex_scan(byte[] rgba, int side, int stride, [Out] byte[] output, int size);
    [DllImport(Lib)] internal static extern int vq_header([MarshalAs(UnmanagedType.LPUTF8Str)] string title, uint stamp);
    [DllImport(Lib)] internal static extern int vq_opus_header([MarshalAs(UnmanagedType.LPUTF8Str)] string title, uint stamp);
    [DllImport(Lib)] internal static extern int vq_audio_bytes(int mode, int samples);
    [DllImport(Lib)] internal static extern int vq_max_samples(int mode, int available);
    [DllImport(Lib)] static extern int vq_encode(short[] pcm, int count, int mode,
        [MarshalAs(UnmanagedType.LPUTF8Str)] string title, uint stamp, [Out] byte[] output, int size);
    [DllImport(Lib)] static extern int vq_decode(byte[] data, int length, [Out] short[] pcm, int count);
    [DllImport(Lib)] static extern int vq_sample_count(byte[] data, int length);
    [DllImport(Lib)] static extern int vq_sample_rate(byte[] data, int length);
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
            throw new InvalidDataException(s.Opus ? "Ogg Opus" : s.CodecName + " • VQR");
        token.ThrowIfCancellationRequested();
        if (vq_decode(data, data.Length, pcm, pcm.Length) != pcm.Length || AudioFormat(data).Codec != s.Codec)
            throw new InvalidDataException("VQR • CRC");
        return new(s, plan, original, pcm, data);
    }

    static void SwapRedBlue(byte[] pixels)
    {
        for (int i = 0; i < pixels.Length; i += 4)
            (pixels[i], pixels[i + 2]) = (pixels[i + 2], pixels[i]);
    }

    // Only called after native validation of the container and its mode.
    internal static (AudioCodec Codec, int Mode) AudioFormat(byte[] data)
    {
        if (data.AsSpan().StartsWith("OggS"u8)) return (AudioCodec.Opus, 0);
        if (data[4] == 2) return (AudioCodec.AmrNb, Settings.AmrRates[data[5] + 1]);
        return (AudioCodec.Codec2, 0);
    }

    public static short[] UnpackAudio(byte[] data)
    {
        int samples = vq_sample_count(data, data.Length);
        if (samples is < 1 or > Audio.Max)
            throw new InvalidDataException("Opus / VQR");
        var pcm = new short[samples];
        if (vq_decode(data, data.Length, pcm, pcm.Length) != pcm.Length) throw new InvalidDataException("Audio");
        if (vq_sample_rate(data, data.Length) == Audio.Rate) return pcm;
        // Codec2 and AMR-NB notes have an 8 kHz source. Resample before editing.
        return Audio.Upsample(pcm);
    }

    public static (string Extension, byte[] Data) Extract(string path)
    {
        using var buffer = File.OpenRead(path);
        if (buffer.Length > 40000000) throw new InvalidDataException("PNG");
        var frame = new PngBitmapDecoder(buffer, BitmapCreateOptions.IgnoreColorProfile, BitmapCacheOption.OnDemand).Frames[0];
        int side = frame.PixelWidth;
        if (side != frame.PixelHeight || side is < 464 or > 2960 || (side - 400) % 64 != 0)
            throw new InvalidDataException("HexMatrix PNG");
        var image = new FormatConvertedBitmap(frame, PixelFormats.Bgra32, null, 0);
        var pixels = new byte[side * side * 4];
        image.CopyPixels(pixels, side * 4, 0);
        SwapRedBlue(pixels);
        var bytes = new byte[44456 + 8];
        int n = vq_hex_scan(pixels, side, side * 4, bytes, bytes.Length);
        if (n < 8) throw new InvalidDataException("HexMatrix • CRC");
        return (System.Text.Encoding.ASCII.GetString(bytes, 4, 4).TrimEnd('\0'), bytes[8..n]);
    }

    static Symbol CheckedPng(byte[] bgra, int side, byte[] expected, bool hex = false)
    {
        var bitmap = BitmapSource.Create(side, side, 96, 96, PixelFormats.Bgra32, null, bgra, side * 4);
        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(bitmap));
        using var buffer = new MemoryStream();
        encoder.Save(buffer);
        return ReadPng(buffer.ToArray(), side, expected, hex);
    }

    static Symbol ReadPng(byte[] png, int side, byte[] expected, bool hex)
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
        int prefix = hex ? 8 : 0;
        byte[] result = new byte[expected.Length + prefix];
        if (vq_scan_document(pixels, side, side, side * 4, result, result.Length) != result.Length ||
            (hex && !result.AsSpan().StartsWith("HMX1"u8) && !result.AsSpan().StartsWith("HMX2"u8)) ||
            !result.AsSpan(prefix).SequenceEqual(expected)) throw new InvalidDataException("PNG • CRC");
        return new(expected, png);
    }

    public static Symbol[] Create(Preview preview, ulong id, Func<int, byte[]>? saved = null)
    {
        var (s, p, _, _, data) = preview;
        if (!p.Fits) throw new InvalidDataException("Capacity");
        Symbol[] output = new Symbol[p.Parts];
        int side = (p.Cells + 8) * (s.HexMatrix ? 16 : 8);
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
            if (saved != null) output[i] = ReadPng(saved(i), side, part, s.HexMatrix);
            else
            {
                byte[] pixels = new byte[side * side * 4];
                int actual = s.HexMatrix ? vq_hex_symbol_ecc(part, part.Length, p.Version, s.Depth, s.HexEcc, pixels, pixels.Length)
                    : vq_symbol(part, part.Length, s.Colors, p.Version, s.Ecc, 8, pixels, pixels.Length);
                if (actual != side) throw new InvalidDataException(s.HexMatrix ? "HexMatrix" : "JAB Code");
                SwapRedBlue(pixels);
                output[i] = CheckedPng(pixels, side, part, s.HexMatrix);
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
