using System.Text.Json;
using System.Text.Json.Serialization;
using Microsoft.VisualBasic.FileIO;

namespace VoiceQR;

internal sealed record Note(Guid Id, Settings Options, double Seconds, int Mode, int Parts, double Cm, ulong SeriesId, string Revision)
{
    [JsonIgnore] public string Title => Options.Title.Length > 0 ? Options.Title : "VoiceQR";
    [JsonIgnore] public string Detail => $"{DateTimeOffset.FromUnixTimeSeconds(Options.Created).LocalDateTime:g}  ·  {Studio.Clock(Seconds)}  ·  {Options.CodecName} {Mode}  ·  {Parts} PNG";
}

internal static class Library
{
    internal static readonly string Root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "VoiceQR");
    static readonly string Notes = Path.Combine(Root, "Notes");
    static string DirectoryOf(Guid id) => Path.Combine(Notes, id.ToString("N"));
    static string Index(Guid id) => Path.Combine(DirectoryOf(id), "note.json");
    static string Code(int i) => $"code-{i + 1:000}.png";
    static Note Read(Guid id)
    {
        var index = Index(id);
        if (new FileInfo(index).Length > 16384) throw new InvalidDataException();
        var note = JsonSerializer.Deserialize<Note>(File.ReadAllText(index))!;
        if (note.Id != id || !Guid.TryParseExact(note.Revision, "N", out _) ||
            note.Parts is < 1 or > 128 || note.Options.Title.Length > 24 ||
            note.Options is not { Profile: >= 0 and <= 3, Version: >= 0 and <= Plan.MaxVersion, Ecc: >= 1 and <= 10 } ||
            !Settings.Palettes.Contains(note.Options.Colors) ||
            !note.Options.Rates.Contains(note.Options.Mode) ||
            note.Cm is < 3 or > 20) throw new InvalidDataException();
        return note;
    }

    public static Note[] List()
    {
        Directory.CreateDirectory(Notes);
        var notes = new List<Note>();
        foreach (var dir in Directory.EnumerateDirectories(Notes))
        {
            if (!Guid.TryParseExact(Path.GetFileName(dir), "N", out var id)) continue;
            try { notes.Add(Read(id)); }
            catch (Exception ex) { System.Diagnostics.Debug.WriteLine(ex.Message); }
        }
        return notes.OrderByDescending(n => n.Options.Created).ToArray();
    }

    public static void Remove(Note note) =>
        FileSystem.DeleteDirectory(DirectoryOf(note.Id), UIOption.OnlyErrorDialogs, RecycleOption.SendToRecycleBin);

    public static (short[] Raw, Preview Preview, Symbol[] Symbols) Load(Note note)
    {
        var dir = Path.Combine(DirectoryOf(note.Id), note.Revision);
        byte[] Bytes(string name, int max)
        {
            var path = Path.Combine(dir, name);
            if (new FileInfo(path).Length > max) throw new InvalidDataException(name);
            return File.ReadAllBytes(path);
        }
        var original = Audio.Load(Path.Combine(dir, "original.wav"));
        // Only load symbols whose dimensions match Studio's JAB raster.
        // Other saved layouts can still be edited from the original audio.
        using (var png = File.OpenRead(Path.Combine(dir, Code(0))))
        {
            Span<byte> header = stackalloc byte[24];
            png.ReadExactly(header);
            int width = System.Buffers.Binary.BinaryPrimitives.ReadInt32BigEndian(header[16..]);
            int height = System.Buffers.Binary.BinaryPrimitives.ReadInt32BigEndian(header[20..]);
            int version = note.Options.Version;
            bool validSize = version == 0
                ? width is >= 232 and <= 1224 && (width - 200) % 32 == 0
                : width == (Plan.CellsAt(version) + 8) * Plan.PitchAt(version);
            if (width != height || !validSize)
                return (original, Core.Prepare(original, note.Options, CancellationToken.None), []);
        }
        // A saved series may use a higher rate than today's Auto would choose.
        // Reopen with its original rate and keep Auto for subsequent edits.
        var stored = note.Options.Mode == 0 ? note.Options with { Mode = note.Mode } : note.Options;
        var result = Core.Prepare(original, stored, CancellationToken.None,
            Bytes(stored.Opus ? "audio.opus" : "audio.vqr", Core.MaxFile)) with { Options = note.Options };
        if (result.Plan.Parts != note.Parts || result.Plan.Mode != note.Mode) throw new InvalidDataException("VQR");
        var symbols = Core.Create(result, note.SeriesId, i => Bytes(Code(i), 8000000));
        return (original, result, symbols);
    }

    public static Note Save(Note? current, short[] raw, Preview preview, Symbol[] codes, double cm, ulong seriesId)
    {
        Guid id = current?.Id ?? Guid.NewGuid();
        string folder = DirectoryOf(id);
        var note = new Note(id, preview.Options, preview.Plan.Seconds, preview.Plan.Mode, codes.Length, cm,
            seriesId, Guid.NewGuid().ToString("N"));
        string revision = Path.Combine(folder, note.Revision);
        Directory.CreateDirectory(revision);
        string temporary = revision + ".tmp";
        try
        {
            Audio.Save(Path.Combine(revision, "original.wav"), raw);
            File.WriteAllBytes(Path.Combine(revision, preview.Options.Opus ? "audio.opus" : "audio.vqr"), preview.Data);
            for (int i = 0; i < codes.Length; i++)
                File.WriteAllBytes(Path.Combine(revision, Code(i)), codes[i].Png);
            File.WriteAllText(temporary, JsonSerializer.Serialize(note));
            if (current != null && Read(id).Revision != current.Revision)
                throw new IOException("Сохраните копию • Save as a copy");
            File.Move(temporary, Index(id), true);
        }
        catch
        {
            File.Delete(temporary);
            Directory.Delete(revision, true);
            throw;
        }
        if (current != null)
        {
            try { Directory.Delete(Path.Combine(folder, current.Revision), true); }
            catch (Exception ex) { System.Diagnostics.Debug.WriteLine(ex.Message); }
        }
        return note;
    }
}
