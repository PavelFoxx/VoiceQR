using Microsoft.Win32;
using System.ComponentModel;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;

namespace VoiceQR;

public partial class MainWindow : Window
{
    readonly Studio model = new();
    Note[] entries = [];
    string? importing;

    public MainWindow()
    {
        InitializeComponent();
        Height = Math.Min(Height, SystemParameters.WorkArea.Height - 8);
        Width = Math.Min(Width, SystemParameters.WorkArea.Width - 8);
        model.OnError = Report;
        DataContext = model;
        MoreButton.ContextMenu!.DataContext = model;
        model.PropertyChanged += (_, e) =>
        {
            if (string.IsNullOrEmpty(e.PropertyName) || e.PropertyName == nameof(Studio.Title)) Refresh();
        };
        NameBox.TextChanged += (_, _) => Refresh();
        Theme();
        Refresh();
        PreviewKeyDown += (_, e) =>
        {
            if (e.Key == Key.Escape && !model.Locked) CloseLibrary();
        };
    }

    void Refresh()
    {
        Placeholder.Visibility = NameBox.Text.Length == 0 ? Visibility.Visible : Visibility.Collapsed;
        DemoButton.Visibility = model.HasAudio || model.Recording ? Visibility.Collapsed : Visibility.Visible;
        EmptyCard.Visibility = model.Generated ? Visibility.Collapsed : Visibility.Visible;
        Editor.IsEnabled = !model.Locked && !Shade.IsVisible;
        Shade.IsEnabled = !model.Locked;
    }

    void Theme()
    {
        var app = Application.Current;
#pragma warning disable WPF0001
        app.ThemeMode = model.Dark ? ThemeMode.Dark : ThemeMode.Light;
#pragma warning restore WPF0001
        string[] names = ["Back", "Panel", "Edge", "Ink", "Sub", "Accent", "Green", "Soft"];
        string[] colors = model.Dark
            ? ["#111521", "#1D2332", "#2B344A", "#F2F4FF", "#B6C2DB", "#939EFF", "#4EE0BC", "#292F4B"]
            : ["#F1F4FA", "#FFFFFF", "#E3E7F1", "#182039", "#606C85", "#4A59E7", "#08795F", "#F0F2FF"];
        for (int i = 0; i < names.Length; ++i)
            app.Resources[names[i]] = new SolidColorBrush((Color)ColorConverter.ConvertFromString(colors[i]));
        Wave.InvalidateVisual();
    }

    async void Start(object sender, RoutedEventArgs e)
    {
        Loaded -= Start;
        string? path = Environment.GetCommandLineArgs().Skip(1).FirstOrDefault();
        if (path != null && File.Exists(path) && SupportedFile(path)) await Import(path);
        else await model.Import(null);
    }

    void Report(Exception ex)
    {
        var error = ex.GetBaseException();
        string hint = error is DllNotFoundException or BadImageFormatException ? model["Missing"] :
            importing != null ? model["PcmHint"] : model["Error"];
        MessageBox.Show(this, hint + "\n\n" + error.Message, Title, MessageBoxButton.OK, MessageBoxImage.Warning);
    }

    bool Confirm(string key) => MessageBox.Show(this, model[key], Title, MessageBoxButton.YesNo,
        MessageBoxImage.Question, MessageBoxResult.No) == MessageBoxResult.Yes;
    bool CanReplace() => !model.Dirty || Confirm("Discard");
    void Leaving(object? sender, CancelEventArgs e)
    {
        if (model.Locked || (model.Recording ? !Confirm("Leave") : !CanReplace())) { e.Cancel = true; return; }
        model.Dispose();
    }

    static bool SupportedFile(string path) => Path.GetExtension(path).ToLowerInvariant() is
        ".wav" or ".mp3" or ".m4a" or ".opus" or ".ogg" or ".vqr";

    async Task Import(string path)
    {
        if (!CanReplace()) return;
        importing = path;
        try { await model.Import(path); }
        finally { importing = null; }
    }


    async void DropFile(object sender, DragEventArgs e)
    {
        if (model.Locked || model.Recording || Shade.IsVisible) return;
        if (e.Data.GetData(DataFormats.FileDrop) is string[] files && files.Length == 1 && SupportedFile(files[0]))
            await Import(files[0]);
    }

    void Seek(object sender, MouseButtonEventArgs e) => model.Seek(e.GetPosition(Wave).X / Math.Max(1, Wave.ActualWidth));

    void Enlarge(object sender, MouseButtonEventArgs e)
    {
        if (model.Code == null) return;
        // Fit a whole number of screen pixels per cell, including the quiet zone.
        double scale = VisualTreeHelper.GetDpi(this).DpiScaleX;
        double available = Math.Min(SystemParameters.WorkArea.Height, SystemParameters.WorkArea.Width) - 65;
        int modules = model.Preview!.Plan.Cells + 8;
        double side = modules * Math.Max(1, Math.Floor(available * scale / modules)) / scale;
        var big = new Image { Source = model.Code, Width = side, Height = side,
                              SnapsToDevicePixels = true, Stretch = Stretch.Uniform };
        RenderOptions.SetBitmapScalingMode(big, BitmapScalingMode.NearestNeighbor);
        var popup = new Window
        {
            Owner = this, Title = model.FileTitle, SizeToContent = SizeToContent.WidthAndHeight,
            ResizeMode = ResizeMode.NoResize, UseLayoutRounding = true,
            WindowStartupLocation = WindowStartupLocation.CenterOwner, Content = big, Background = Brushes.White
        };
        popup.KeyDown += (_, key) => { if (key.Key == Key.Escape) popup.Close(); };
        big.MouseDown += (_, _) => popup.Close();
        popup.ShowDialog();
    }

    void Find(object sender, TextChangedEventArgs e) => Filter();
    void Filter()
    {
        if (Notes == null) return;
        Notes.ItemsSource = entries.Where(note => note.Title.Contains(Search.Text.Trim(), StringComparison.CurrentCultureIgnoreCase)).ToList();
        if (Notes.Items.Count > 0) Notes.SelectedIndex = 0;
        NoNotes.Visibility = Notes.Items.Count > 0 ? Visibility.Collapsed : Visibility.Visible;
    }
    void CloseLibrary()
    {
        Shade.Visibility = Visibility.Collapsed;
        Editor.IsEnabled = true;
    }
    async void OpenSelected(object sender, MouseButtonEventArgs e) => await Command("Open");
    async void ActionClick(object sender, RoutedEventArgs e)
    {
        if (e.OriginalSource is Button { Tag: string action }) { e.Handled = true; await Command(action); }
    }
    async void MenuClick(object sender, RoutedEventArgs e)
    {
        if (sender is MenuItem { Tag: string action }) await Command(action);
    }

    async Task Command(string action)
    {
        if (model.Locked) return;
        try
        {
            switch (action)
            {
                case "New":
                    if (CanReplace()) { model.Reset(); NameBox.Focus(); }
                    break;
                case "Demo": if (CanReplace()) await model.Import(null); break;
                case "Language": model.Switch(true); break;
                case "Theme": model.Switch(false); Theme(); break;
                case "Library":
                    entries = Library.List();
                    Search.Clear();
                    Filter();
                    Shade.Visibility = Visibility.Visible;
                    Editor.IsEnabled = false;
                    Search.Focus();
                    break;
                case "Close": CloseLibrary(); break;
                case "Delete":
                    if (Notes.SelectedItem is Note note && Confirm("DeleteAsk"))
                    {
                        model.Forget(note);
                        entries = Library.List();
                        Filter();
                    }
                    break;
                case "Open":
                    if (Notes.SelectedItem is Note n && CanReplace())
                    {
                        CloseLibrary();
                        await model.Open(n);
                    }
                    break;
                case "Import":
                    var pick = new OpenFileDialog { Filter = "Audio|*.wav;*.mp3;*.m4a;*.opus;*.ogg;*.vqr|Ogg Opus|*.opus;*.ogg", CheckFileExists = true };
                    if (pick.ShowDialog(this) == true) await Import(pick.FileName);
                    break;
                case "Devices": model.RefreshDevices(); break;
                case "Record": if (model.Recording || CanReplace()) model.Record(); break;
                case "Pause": model.PauseRecording(); break;
                case "Play": model.TryPlay(); break;
                case "Create": case "CopyNote": if (model.CanCreate) await model.Save(action == "CopyNote"); break;
                case "Previous": model.Next(-1); break;
                case "Next": model.Next(1); break;
                case "More":
                    var menu = MoreButton.ContextMenu!;
                    menu.PlacementTarget = MoreButton;
                    menu.Placement = PlacementMode.Bottom;
                    menu.IsOpen = true;
                    break;
                case "Copy": if (model.Code != null) Clipboard.SetImage(model.Code); break;
                case "ICC":
                    var profile = new OpenFileDialog
                    {
                        Title = model["ChooseICC"],
                        Filter = "CMYK ICC / ICM|*.icc;*.icm",
                        CheckFileExists = true
                    };
                    if (profile.ShowDialog(this) == true) model.SetProfile(profile.FileName);
                    break;
                case "ClearICC": model.SetProfile(null); break;
                case "Print": Export.Print(model.Symbols, model.Preview!, model.Cm, model.FileTitle, model.Inks()); break;
                default: await SaveFile(action); break;
            }
        }
        catch (Exception ex) { Report(ex); }
    }

    async Task SaveFile(string type)
    {
        var symbols = model.Symbols;
        var preview = model.Preview;
        var stem = model.FileStem;
        if (string.IsNullOrWhiteSpace(stem)) stem = "VoiceQR";
        if (type == "All")
        {
            var folder = new OpenFolderDialog();
            if (folder.ShowDialog(this) != true) return;
            var target = Path.Combine(folder.FolderName, stem + " - " + DateTime.Now.ToString("yyyyMMdd-HHmmss"));
            Directory.CreateDirectory(target);
            for (int i = 0; i < symbols.Length; ++i)
            {
                using var output = new FileStream(Path.Combine(target, $"VoiceQR-{i + 1:000}.png"), FileMode.CreateNew);
                output.Write(symbols[i].Png);
            }
            return;
        }
        if (type is not ("Sheet" or "PNG" or "SVG" or "TIFF" or "PDF" or "Wav" or "Opus")) return;
        string ext = type == "Sheet" ? "png" : type.ToLowerInvariant();
        if (model.Cmyk && type is ("TIFF" or "PDF")) stem += "-CMYK";
        if (model.Many && type is ("PNG" or "SVG" or "TIFF")) stem += $"-{model.Selected + 1:000}";
        if (type == "Sheet") stem += "-sheet";
        var dialog = new SaveFileDialog { FileName = stem + "." + ext, Filter = $"{ext.ToUpperInvariant()}|*.{ext}", DefaultExt = ext, AddExtension = true };
        if (dialog.ShowDialog(this) != true) return;
        string path = dialog.FileName;
        switch (type)
        {
            case "Wav": Audio.Save(path, model.Raw); break;
            case "Opus": if (preview?.Options.Opus == true) File.WriteAllBytes(path, preview.Data); break;
            case "PNG": File.WriteAllBytes(path, symbols[model.Selected].Png); break;
            case "SVG": File.WriteAllText(path, Export.Svg(symbols[model.Selected], model.Cm)); break;
            case "PDF":
            case "TIFF":
                var inks = model.Inks();
                var cm = model.Cm;
                var title = model.FileTitle;
                int index = model.Selected;
                await model.Run(() => Task.Run(() =>
                {
                    if (type == "PDF") Export.Pdf(path, symbols, preview!, cm, title, inks);
                    else if (inks != null) Export.Tiff(path, symbols[index], cm, inks);
                }));
                break;
            case "Sheet":
                await model.Run(async () => File.WriteAllBytes(path, await Task.Run(() => Core.Sheet(symbols, preview!))));
                break;
        }
    }
}
