using NAudio.Wave;
using NAudio.Wave.SampleProviders;
using System.Reflection;

namespace VoiceQR;

internal static class Audio
{
    internal const int Rate = 48000, Max = Rate * 600;

    public static short[] Load(string? path)
    {
        if (path == null)
        {
            using var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("demo.wav")!;
            using var demo = new WaveFileReader(stream);
            return Read(demo);
        }
        if (Path.GetExtension(path).Equals(".wav", StringComparison.OrdinalIgnoreCase))
        {
            try
            {
                using var wav = new WaveFileReader(path);
                return Read(wav);
            }
            catch (Exception e) when (e is NotSupportedException or ArgumentException or InvalidOperationException) { }
        }
        using var decoded = new MediaFoundationReader(path);
        return Read(decoded);
    }

    public static short[] Upsample(short[] pcm)
    {
        using var source = new RawSourceWaveStream(new MemoryStream(Bytes(pcm), false), new WaveFormat(8000, 16, 1));
        return Read(source);
    }

    static short[] Read(WaveStream input)
    {
        if (input.WaveFormat.SampleRate == Rate && input.WaveFormat is
            { Channels: 1, BitsPerSample: 16, Encoding: WaveFormatEncoding.Pcm })
        {
            if (input.Length <= 0 || input.Length > Max * 2 || input.Length % 2 != 0)
                throw new InvalidDataException("WAV • 0–10 min");
            byte[] bytes = new byte[input.Length];
            input.ReadExactly(bytes);
            short[] mono = new short[bytes.Length / 2];
            Buffer.BlockCopy(bytes, 0, mono, 0, bytes.Length);
            return mono;
        }
        ISampleProvider provider = input.ToSampleProvider();
        if (provider.WaveFormat.Channels == 2) provider = new StereoToMonoSampleProvider(provider);
        if (provider.WaveFormat.Channels != 1) throw new InvalidDataException("Mono / Stereo");
        if (provider.WaveFormat.SampleRate != Rate) provider = new WdlResamplingSampleProvider(provider, Rate);
        var frames = new float[8192];
        var pcm = new List<short>();
        int count;
        while ((count = provider.Read(frames, 0, frames.Length)) > 0)
        {
            if (pcm.Count + count > Max) throw new InvalidDataException("Max. 10 min");
            for (int i = 0; i < count; ++i) pcm.Add(Clip(frames[i] * 32768));
        }
        if (pcm.Count == 0) throw new InvalidDataException("PCM • 0");
        return pcm.ToArray();
    }

    static short Clip(double sample) => (short)Math.Clamp(Math.Round(sample), short.MinValue, short.MaxValue);

    static double[] Filter()
    {
        var taps = Enumerable.Range(-48, 97).Select(i => i == 0 ? 0.15 :
            Math.Sin(Math.PI * i * 0.15) / (Math.PI * i) * (0.54 + 0.46 * Math.Cos(Math.PI * i / 48))).ToArray();
        double sum = taps.Sum();
        return taps.Select(t => t / sum).ToArray();
    }
    static readonly double[] Taps = Filter();

    public static short[] Process(short[] input, Settings settings, CancellationToken token)
    {
        var result = settings.Opus ? (short[])input.Clone() : new short[(input.Length + 5) / 6];
        for (int n = 0; !settings.Opus && n < result.Length; n++)
        {
            if ((n & 8191) == 0) token.ThrowIfCancellationRequested();
            double acc = 0;
            int k = n * 6 - 48;
            int end = Math.Min(97, input.Length - k);
            for (int j = Math.Max(0, -k); j < end; j++) acc += input[k + j] * Taps[j];
            result[n] = Clip(acc);
        }
        if (settings.Silence)
        {
            int from = 0, write = 0;
            void Append(int stop)
            {
                Array.Copy(result, from, result, write, stop - from);
                write += stop - from;
                from = stop;
            }
            int step = settings.Opus ? 960 : 160;
            for (int off = 0; off < result.Length; off += step)
            {
                int end = Math.Min(result.Length, off + step);
                bool speech = false;
                for (int i = off; i < end; i++)
                    if (Math.Abs((int)result[i]) > 350) { speech = true; break; }
                if (!speech) continue;
                if (off - from > step * 35 / 2)
                {
                    Append(from + 4 * step);
                    from = off - 4 * step;
                }
                Append(end);
            }
            Append(Math.Min(result.Length, from + 4 * step));
            Array.Resize(ref result, write);
        }
        if (settings.Normalize)
        {
            int peak = 1;
            foreach (var sample in result) peak = Math.Max(peak, Math.Abs((int)sample));
            double gain = Math.Min(16, 29200d / peak);
            for (int n = 0; n < result.Length; ++n) result[n] = Clip(result[n] * gain);
        }
        return result;
    }

    public static byte[] Bytes(short[] pcm)
    {
        var data = new byte[pcm.Length * 2];
        Buffer.BlockCopy(pcm, 0, data, 0, data.Length);
        return data;
    }

    public static void Save(string path, short[] raw)
    {
        using var wav = new WaveFileWriter(path, new WaveFormat(Rate, 16, 1));
        wav.Write(Bytes(raw), 0, raw.Length * 2);
    }

    public static double[] Peaks(short[] pcm, int count = 156)
    {
        double[] peaks = new double[Math.Min(count, pcm.Length)];
        for (int i = 0; i < peaks.Length; i++)
        {
            int a = (int)((long)i * pcm.Length / peaks.Length);
            int b = (int)((long)(i + 1) * pcm.Length / peaks.Length);
            int max = 0;
            for (int j = a; j < b; j++) max = Math.Max(max, Math.Abs((int)pcm[j]));
            peaks[i] = Math.Pow(max / 32768.0, 0.65);
        }
        return peaks;
    }
}

internal sealed class Capture : IDisposable
{
    readonly MemoryStream buffer = new();
    readonly WaveInEvent input;
    public volatile bool Paused;
    public event Action<int, double>? Meter;
    public event Action<short[], Exception?>? Finished;

    public Capture(int device)
    {
        input = new WaveInEvent
        {
            DeviceNumber = device, WaveFormat = new WaveFormat(Audio.Rate, 16, 1), BufferMilliseconds = 60
        };
        input.DataAvailable += (_, e) =>
        {
            if (Paused) return;
            int bytes = Math.Min(e.BytesRecorded, Audio.Max * 2 - (int)buffer.Length);
            if (bytes <= 0) return;
            buffer.Write(e.Buffer, 0, bytes);
            int peak = 0;
            for (int i = 0; i + 1 < bytes; i += 2)
                peak = Math.Max(peak, Math.Abs((int)BitConverter.ToInt16(e.Buffer, i)));
            Meter?.Invoke((int)buffer.Length / 2, Math.Pow(peak / 32768d, 0.65));
            if (buffer.Length == Audio.Max * 2) input.StopRecording();
        };
        input.RecordingStopped += (_, e) =>
        {
            var pcm = new short[buffer.Length / 2];
            Buffer.BlockCopy(buffer.GetBuffer(), 0, pcm, 0, pcm.Length * 2);
            Finished?.Invoke(pcm, e.Exception);
        };
    }
    public void Start() => input.StartRecording();
    public void Stop() => input.StopRecording();
    public void Dispose() => input.Dispose();
}

internal sealed class Player : IDisposable
{
    WaveOutEvent? output;
    RawSourceWaveStream? source;
    int start;
    public bool Playing => output?.PlaybackState == PlaybackState.Playing;
    public double Fraction => output == null || source == null ? 0 :
        Math.Clamp((start + output.GetPosition()) / (double)source.Length, 0, 1);

    public void Play(short[] pcm, int rate, double fraction)
    {
        Dispose();
        byte[] bytes = Audio.Bytes(pcm);
        source = new RawSourceWaveStream(new MemoryStream(bytes, false), new WaveFormat(rate, 16, 1));
        start = (int)(Math.Clamp(fraction, 0, 0.999999) * pcm.Length) * 2;
        source.Position = start;
        output = new WaveOutEvent { DesiredLatency = 120 };
        output.Init(source);
        output.Play();
    }

    public void Dispose()
    {
        output?.Stop();
        output?.Dispose();
        output = null;
        source?.Dispose();
        source = null;
    }
}
