using NAudio.Wave;
using System.ComponentModel;
using System.Windows;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

namespace VoiceQR;

internal sealed partial class Studio : INotifyPropertyChanged, IDisposable
{
    readonly Player player = new();
    readonly Dispatcher ui = Dispatcher.CurrentDispatcher;
    readonly DispatcherTimer timer = new() { Interval = TimeSpan.FromMilliseconds(70) };
    readonly SemaphoreSlim processor = new(1, 1);
    CancellationTokenSource? rebuild;
    Settings settings = new Settings();
    Capture? input;
    Note? current;
    ulong seriesId;
    double position, liveSeconds, cm = 12;
    bool closed, paused, processing, playing, saving;
    int compare, selected;
    string message = "";
    public event PropertyChangedEventHandler? PropertyChanged;
    public Action<Exception>? OnError;
    public short[] Raw { get; private set; } = [];
    public Preview? Preview { get; private set; }
    public Symbol[] Symbols { get; private set; } = [];
    public double[] Levels { get; private set; } = [];
    public string[] Devices { get; private set; } = [];
    public int Device { get; set; }
    public int Selected => selected;
    public bool Locked { get; private set; }
    public bool Busy => processing || Locked;
    public bool Recording => input != null;
    public bool Editing => input == null;
    public bool HasAudio => Raw.Length > 0;
    public bool Ready => Preview != null;
    public bool Generated => Symbols.Length > 0;
    public bool CanSheet => Symbols.Length is > 1 and <= 16 && Preview?.Plan.Version <= 32;
    public bool CanCreate => Preview?.Plan.Fits == true && !Busy;
    public bool CanRecord => Devices.Length > 0;
    public bool Many => Symbols.Length > 1;
    public bool Dirty { get; private set; }
    public string Page => $"{selected + 1} / {Symbols.Length}";
    public BitmapSource? Code => Generated ? Symbols[selected].Image : null;
    public string FileTitle => Title.Trim().Length > 0 ? Title.Trim() : "VoiceQR";
    public string FileStem => string.Concat(FileTitle.Select(c => Path.GetInvalidFileNameChars().Contains(c) ? '_' : c)).TrimEnd('.', ' ');
    public string Title { get => settings.Title; set => Edit(settings with { Title = value.Replace("\0", "") }); }
    public int Profile
    {
        get => settings.Profile;
        set
        {
            if (value is < 0 or > 3 || value == Profile) return;
            var s = settings with { Profile = value };
            Edit(value switch
            {
                0 => s with { Colors = 4, Version = 0, Ecc = 5 },
                1 => s with { Colors = 8, Version = 0, Ecc = 3 },
                2 => s with { Colors = 8, Version = 32, Ecc = 1 },
                _ => s
            });
        }
    }

    public bool Opus => settings.Opus;
    public bool Amr => settings.Codec == AudioCodec.AmrNb;
    public bool Codec2 => settings.Codec == AudioCodec.Codec2;
    public int CodecIndex
    {
        get => (int)settings.Codec;
        set
        {
            if (value is < 0 or > 2 || value == CodecIndex) return;
            var codec = (AudioCodec)value;
            Edit(settings with { Codec = codec, Mode = codec == AudioCodec.AmrNb ? 5900 : 0 });
        }
    }
    public int ModeIndex
    {
        get => Array.IndexOf(settings.Rates, settings.Mode);
        set { if (value >= 0 && value < settings.Rates.Length) Edit(settings with { Mode = settings.Rates[value] }); }
    }
    string[]? matrices;
    public string[] Matrices => matrices ??= new[] { this["Smallest"] }.Concat(Enumerable.Range(1, Plan.MaxVersion).Select(v => $"V{v} · {Plan.CellsAt(v)}×{Plan.CellsAt(v)}")).ToArray();
    public string[] EccLevels { get; } = Enumerable.Range(1, 10).Select(e => $"ECC {e}").ToArray();
    public int[] Palettes => Settings.Palettes;
    public string PaletteHint
    {
        get
        {
            int v = settings.Version == 0 ? 32 : settings.Version;
            int capacity = Core.vq_capacity(settings.Colors, v, settings.Ecc);
            int baseline = Core.vq_capacity(8, v, settings.Ecc);
            var delta = settings.Colors == 8 ? "" :
                $"  ·  {(capacity - baseline) * 100d / baseline:+0.#;-0.#;0}% {this["VsEight"]}";
            string hint = v > 32 ? "\n" + this["LargeHint"] : settings.Colors > 8 ? "\n" + this["DenseHint"] : "";
            return $"V{v}  ·  {capacity:N0} {this["B"]}{delta}{hint}";
        }
    }
    public int ColorIndex
    {
        get => Array.IndexOf(Palettes, settings.Colors);
        set { if (value >= 0 && value < Palettes.Length && value != ColorIndex) Edit(settings with { Colors = Palettes[value], Profile = 3 }); }
    }
    public int Version
    {
        get => settings.Version;
        set { if (value is >= 0 and <= Plan.MaxVersion && value != Version) Edit(settings with { Version = value, Profile = 3 }); }
    }
    public int EccIndex
    {
        get => settings.Ecc - 1;
        set { if (value is >= 0 and < 10 && value != EccIndex) Edit(settings with { Ecc = value + 1, Profile = 3 }); }
    }
    public bool Normalize { get => settings.Normalize; set => Edit(settings with { Normalize = value }); }
    public bool Silence { get => settings.Silence; set => Edit(settings with { Silence = value }); }
    public bool Metadata { get => settings.Metadata; set => Edit(settings with { Metadata = value }); }
    public bool Series { get => settings.Series; set => Edit(settings with { Series = value }); }
    public double Start { get => settings.Start; set => Edit(settings with { Start = Math.Clamp(value, 0, Math.Max(0, End - 0.001)) }); }
    public double End { get => settings.End; set => Edit(settings with { End = Math.Clamp(value, Math.Min(1, Start + 0.001), 1) }); }
    public double Cm
    {
        get => cm;
        set { cm = value; Change(nameof(CmLabel), nameof(CmWarning)); }
    }
    public string CmLabel => $"{Cm:0.0} {this["cm"]}";
    public bool CmWarning => Preview != null && Cm < Preview.Plan.Cm;
    public int Compare
    {
        get => compare;
        set
        {
            if (value is not (0 or 1) || compare == value) return;
            var fraction = position;
            bool resume = playing;
            Stop();
            position = fraction;
            compare = value;
            UpdateWave();
            Change(nameof(Compare), nameof(Duration), nameof(Levels), nameof(CurrentTime), nameof(Position));
            if (resume) TryPlay();
        }
    }

    public static string Clock(double seconds) =>
        $"{(int)seconds / 60:00}:{(int)seconds % 60:00}.{(int)(seconds * 10 + 0.0001) % 10}";
    public string From => Clock(Start * Raw.Length / Audio.Rate);
    public string To => Clock(End * Raw.Length / Audio.Rate);
    double DurationSeconds => Recording ? liveSeconds : compare == 1 && Preview != null ?
        Preview.Plan.Seconds : Raw.Length * (End - Start) / Audio.Rate;
    public string Duration => Clock(DurationSeconds);
    public double Position => position;
    public string CurrentTime => Clock(position * DurationSeconds);
    public string PlayGlyph => playing ? "\uE769" : "\uE768";
    public string PauseLabel => this[paused ? "Resume" : "Pause"];
    public string RecordLabel => this[Recording ? "Stop" : "Record"];
    public string RecordGlyph => Recording ? "\uE71A" : "\uE720";
    public string GenerateLabel => this[Generated ? "Save" : "Create"];
    public string CodecLabel => settings.CodecName + (Preview == null ? "" : $"  ·  {Preview.Plan.Mode}");
    public string Status => saving ? this["Saving"] : Busy ? this["Wait"] : message;
    public bool Over => Preview?.Plan.Fits == false;
    public string Hint
    {
        get
        {
            if (Preview?.Plan is not { Fits: false } p) return Generated ? this["Verified"] : this["Empty"];
            string advice = p.Parts > Plan.MaxParts ? "SeriesTooLong" : settings.Series ? "SmallCode" : "TooLong";
            return string.Format(this[advice], p.Total - p.PayloadCapacity, Plan.MaxParts);
        }
    }
    public double Fill => Preview?.Plan.Fill ?? 0;
    public string FillLabel => !Ready ? "—" : Over ? ">100%" : $"{Fill:0.#}%";

    public KeyValuePair<string, string>[] Statistics
    {
        get
        {
            if (Preview is not { } x) return [];
            var p = x.Plan;
            string bytes = this["B"];
            return new Dictionary<string, string>
            {
                [this["Matrix"]] = $"{p.Cells} × {p.Cells}  ·  {settings.Colors} {this["colors"]}  ·  ECC {settings.Ecc}",
                [this["Duration"]] = $"{p.Seconds:0.00} {this["s"]}   /   {p.Limit:0.00} {this["s"]}",
                [this["Original"]] = $"{x.Original.Length * 2:N0} {bytes}   ·   {x.Original.Length * 2d / p.Audio:0.#}×",
                [this["Packed"]] = $"{p.Audio:N0} + {p.Header} {bytes}",
                [this["Size"]] = $"{p.Total:N0} / {p.Capacity:N0} {bytes}" +
                    (p.Parts > 1 ? $" × {Math.Min(p.Parts, Plan.MaxParts)}" : ""),
                [this["Recommended"]] = $"{p.Cm:0.0} {this["cm"]}"
            }.ToArray();
        }
    }

    public Studio()
    {
        LoadPreferences();
        RefreshDevices();
        timer.Tick += (_, _) =>
        {
            if (!playing) return;
            try
            {
                if (!player.Playing) Stop();
                else { position = player.Fraction; Change(nameof(Position), nameof(CurrentTime)); }
            }
            catch (Exception ex) { Stop(); OnError?.Invoke(ex); }
        };
        timer.Start();
    }
    void Change(params string[] properties)
    {
        if (properties.Length == 0) PropertyChanged?.Invoke(this, new(""));
        else foreach (string name in properties) PropertyChanged?.Invoke(this, new(name));
    }
    public void RefreshDevices()
    {
        try
        {
            Devices = Enumerable.Range(0, WaveInEvent.DeviceCount)
                .Select(i => WaveInEvent.GetCapabilities(i).ProductName).ToArray();
        }
        catch { Devices = []; }
        int index = Math.Clamp(Device, 0, Math.Max(0, Devices.Length - 1));
        Change(nameof(Devices), nameof(CanRecord));
        Device = index;
        Change(nameof(Device));
    }

    public async Task Run(Func<Task> action)
    {
        if (Locked) return;
        Locked = true;
        Change();
        try { await action(); }
        catch (Exception ex) { OnError?.Invoke(ex); }
        finally { Locked = false; saving = false; Change(); }
    }

    void Invalidate()
    {
        rebuild?.Cancel();
        Stop();
        Preview = null; Symbols = []; selected = 0;
        processing = false; message = "";
    }

    void Edit(Settings next)
    {
        if (next == settings || Locked || Recording) return;
        settings = next;
        Dirty = HasAudio;
        Invalidate();
        Change();
        if (HasAudio) _ = BuildAsync(false);
    }

    async Task BuildAsync(bool demo)
    {
        var stamp = rebuild = new CancellationTokenSource();
        var token = stamp.Token;
        processing = true;
        Change();
        try
        {
            if (!demo) await Task.Delay(235, token);
            var (raw, options) = (Raw, settings);
            await processor.WaitAsync(token);
            try
            {
                var preview = await Task.Run(() => Core.Prepare(raw, options, token), token);
                token.ThrowIfCancellationRequested();
                if (demo)
                {
                    seriesId = Core.SeriesId();
                    var codes = await Task.Run(() => Core.Create(preview, seriesId), token);
                    token.ThrowIfCancellationRequested();
                    Symbols = codes;
                    message = this["DemoInfo"];
                }
                Preview = preview;
                UpdateWave();
            }
            finally { processor.Release(); }
        }
        catch (OperationCanceledException) { }
        catch (Exception ex) { if (!token.IsCancellationRequested) OnError?.Invoke(ex); }
        finally
        {
            if (stamp == rebuild) { rebuild = null; processing = false; Change(); }
            stamp.Dispose();
        }
    }

    public void Reset()
    {
        Invalidate();
        settings = new Settings(); Raw = []; Levels = []; current = null;
        Dirty = false; cm = 12; compare = 0;
        Change();
    }

    Settings FreshRecording() => settings with
    {
        Title = "", Created = (uint)DateTimeOffset.UtcNow.ToUnixTimeSeconds(),
        Start = 0, End = 1
    };

    public Task Import(string? file) => Run(async () =>
    {
        byte[]? embedded = null;
        if (file != null && Path.GetExtension(file).ToLowerInvariant() is ".opus" or ".ogg" or ".vqr")
        {
            if (new FileInfo(file).Length > Core.MaxFile) throw new InvalidDataException("Opus / VQR");
            embedded = await File.ReadAllBytesAsync(file);
        }
        var raw = await Task.Run(() => embedded == null ? Audio.Load(file) : Core.UnpackAudio(embedded));
        var next = file == null ? new Settings() : FreshRecording();
        if (embedded != null)
        {
            var format = Core.AudioFormat(embedded);
            next = next with { Codec = format.Codec, Mode = format.Mode };
        }
        Reset();
        Raw = raw;
        settings = next with { Title = file == null ? this["DemoTitle"] : Shorten(Path.GetFileNameWithoutExtension(file)) };
        Dirty = file != null;
        await BuildAsync(file == null);
    });

    static string Shorten(string text)
    {
        if (text.Length <= 24) return text;
        return text[..(char.IsHighSurrogate(text[23]) ? 23 : 24)];
    }

    public Task Save(bool copy) => Run(async () =>
    {
        if (Preview is not { } preview) return;
        Stop();
        saving = true;
        Change(nameof(Status));
        ulong id = Generated ? seriesId : Core.SeriesId();
        Symbol[] codes = Generated ? Symbols : await Task.Run(() => Core.Create(preview, id));
        current = await Task.Run(() => Library.Save(copy ? null : current, Raw, preview, codes, cm, id));
        seriesId = id; Symbols = codes; Dirty = false;
        message = this["Saved"];
    });

    public Task Open(Note note) => Run(async () =>
    {
        var x = await Task.Run(() => Library.Load(note));
        Reset();
        cm = note.Cm; Raw = x.Raw; Preview = x.Preview;
        settings = note.Options; Symbols = x.Symbols;
        if (Generated) { current = note; seriesId = note.SeriesId; }
        else Dirty = true;
        UpdateWave();
        message = this[Generated ? "Verified" : "Recovered"];
    });

    public void Forget(Note note)
    {
        Library.Remove(note);
        if (note.Id == current?.Id) { current = null; Dirty = true; }
    }

    public void Next(int delta)
    {
        if (!Generated) return;
        selected = (selected + delta + Symbols.Length) % Symbols.Length;
        Change(nameof(Page), nameof(Code));
    }

    void UpdateWave() => Levels = Preview == null ? [] : Audio.Peaks(compare == 0 ? Preview.Original : Preview.Restored);

    public void Record()
    {
        if (input != null) { input.Stop(); return; }
        Stop();
        var capture = new Capture(Math.Max(0, Device));
        capture.Meter += (count, peak) => ui.InvokeAsync(() =>
        {
            if (closed || input != capture) return;
            liveSeconds = count / (double)Audio.Rate;
            var levels = new double[82];
            if (Levels.Length == 82) Array.Copy(Levels, 1, levels, 0, 81);
            levels[^1] = peak;
            Levels = levels;
            Change(nameof(Duration), nameof(Levels));
        });
        capture.Finished += (samples, ex) => ui.InvokeAsync(() =>
        {
            capture.Dispose();
            if (closed || capture != input) return;
            input = null;
            if (samples.Length > 0)
            {
                var title = HasAudio ? "" : Title;
                var next = FreshRecording();
                Reset();
                Raw = samples;
                settings = next with { Title = title.Length > 0 ? title : this["Note"] + " " + DateTime.Now.ToString("HH.mm") };
                Dirty = true;
                _ = BuildAsync(false);
            }
            else if (HasAudio && !Ready) _ = BuildAsync(false);
            else { UpdateWave(); Change(); }
            if (ex != null) OnError?.Invoke(ex);
        });
        try { capture.Start(); }
        catch { capture.Dispose(); throw; }
        rebuild?.Cancel();
        input = capture;
        paused = false; liveSeconds = 0;
        Levels = [];
        Change();
    }
    public void PauseRecording()
    {
        if (input == null) return;
        input.Paused = paused = !paused;
        Change(nameof(PauseLabel));
    }

    public void Seek(double fraction)
    {
        if (Recording || !Ready) return;
        bool resume = playing;
        Stop();
        position = Math.Clamp(fraction, 0, 1);
        Change(nameof(CurrentTime), nameof(Position));
        if (resume) TryPlay();
    }
    void Stop()
    {
        playing = false;
        position = 0;
        player.Dispose();
        Change(nameof(PlayGlyph), nameof(CurrentTime), nameof(Position));
    }

    public void TryPlay()
    {
        if (Preview is not { } audio) return;
        try
        {
            if (playing)
            {
                double prior = player.Fraction;
                Stop();
                position = prior;
            }
            else
            {
                if (position >= 1) position = 0;
                player.Play(compare == 0 ? audio.Original : audio.Restored, compare == 0 ? Audio.Rate : audio.Plan.SampleRate, position);
                playing = true;
            }
            Change(nameof(PlayGlyph), nameof(CurrentTime), nameof(Position));
        }
        catch (Exception ex) { Stop(); OnError?.Invoke(ex); }
    }

    public void Dispose()
    {
        closed = true;
        rebuild?.Cancel();
        timer.Stop();
        input?.Stop();
        player.Dispose();
    }
}
