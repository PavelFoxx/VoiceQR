namespace VoiceQR;

internal sealed partial class Studio
{
    public bool English { get; private set; }
    public bool Dark { get; private set; }
    public string Language => English ? "RU" : "EN";
    public string ThemeGlyph => Dark ? "\uE706" : "\uE708";
    static string Prefs => Path.Combine(Library.Root, "preferences.txt");
    void LoadPreferences()
    {
        try
        {
            if (!File.Exists(Prefs)) return;
            var lines = File.ReadAllLines(Prefs);
            var flags = lines.FirstOrDefault()?.Split(' ') ?? [];
            English = flags.Contains("en");
            Dark = flags.Contains("dark");
            printMode = flags.Contains("rgb") ? 1 : 0;
            profilePath = lines.ElementAtOrDefault(1);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException) { }
    }
    public void Switch(bool language)
    {
        if (language)
        {
            English = !English;
            matrices = null;
            message = "";
        }
        else Dark = !Dark;
        Change();
        SavePreferences();
    }

    void SavePreferences()
    {
        try
        {
            Directory.CreateDirectory(Library.Root);
            var flags = (English ? "en" : "ru") + (Dark ? " dark" : " light") + (Cmyk ? " cmyk" : " rgb");
            File.WriteAllLines(Prefs, [flags, profilePath ?? ""]);
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            OnError?.Invoke(ex);
        }
    }

    // Printing is a device preference. Changing inks must not invalidate
    // generated symbols or require re-encoding a saved voice note.
    int printMode;
    string? profilePath;
    public int PrintMode
    {
        get => printMode;
        set
        {
            if (value is not (0 or 1) || value == printMode) return;
            printMode = value;
            Change(nameof(PrintMode), nameof(Cmyk), nameof(ProfileLabel), nameof(CanResetProfile), nameof(PrintAdvice));
            SavePreferences();
        }
    }
    public bool Cmyk => printMode == 0;
    public bool CanResetProfile => Cmyk && !string.IsNullOrEmpty(profilePath);
    public string ProfileLabel => !Cmyk ? this["ScreenColors"] : CanResetProfile
        ? "ICC · " + Path.GetFileName(profilePath) : this["ProcessColors"];
    public string PrintAdvice => settings.Colors > 8 ? this["DensePaper"] : this["PaperHint"];
    public void SetProfile(string? path)
    {
        if (path != null) _ = LoadInks(path);
        profilePath = path;
        Change(nameof(ProfileLabel), nameof(CanResetProfile));
        SavePreferences();
    }

    PrintColors LoadInks(string? path)
    {
        try { return new PrintColors(path); }
        catch (Exception ex) when (ex is not OutOfMemoryException)
        {
            throw new InvalidOperationException(this["IccError"] + "\n" + ex.Message);
        }
    }

    public PrintColors? Inks() => Cmyk ? LoadInks(profilePath) : null;

    public string this[string key] => Text.TryGetValue(key, out var item) ? (English ? item.En : item.Ru) : key;

    static readonly Dictionary<string, (string Ru, string En)> Text = new()
    {
        ["New"] = ("Новая", "New"),
        ["Recovered"] = ("Открыт исходный звук. Создайте новый JAB Code. Старая заметка сохранится.", "Opened the original audio. Create a new JAB Code. The old note will be kept."),
        ["Library"] = ("Библиотека", "Library"),
        ["Theme"] = ("Сменить тему", "Change theme"),
        ["Audio"] = ("Голосовая заметка", "Voice note"),
        ["Note"] = ("Запись", "Note"),
        ["DemoTitle"] = ("Голосовая открытка", "Voice postcard"),
        ["DemoInfo"] = ("Пример   ·   исходная запись на русском", "Sample   ·   Russian speech"),
        ["Example"] = ("Открыть пример", "Load sample"),
        ["Name"] = ("Название заметки", "Note title"),
        ["Record"] = ("Запись", "Record"),
        ["Stop"] = ("Стоп", "Stop"),
        ["Resume"] = ("Продолжить", "Resume"),
        ["Pause"] = ("Пауза", "Pause"),
        ["Play"] = ("Воспроизведение / пауза", "Play / pause"),
        ["Import"] = ("Импорт", "Import"),
        ["Source"] = ("Оригинал", "Original"),
        ["Devices"] = ("Обновить список микрофонов", "Refresh microphones"),
        ["Trim"] = ("Обрезка", "Trim"),
        ["Start"] = ("Начало", "Start"),
        ["End"] = ("Конец", "End"),
        ["Settings"] = ("Сжатие и код", "Audio & code"),
        ["Codec"] = ("Аудиокодек", "Audio codec"),
        ["OpusHint"] = ("4000–6000 бит/с для коротких голосовых заметок. Начните с 6000 и снижайте битрейт, если места мало.", "4000–6000 bit/s for voice notes. Start at 6000 and lower the rate if space is tight."),
        ["AmrBalanced"] = ("5900 · Баланс", "5900 · Balanced"),
        ["AmrHint"] = ("Для речи. 5900 бит/с — около 7,4 КБ за 10 секунд. Нужен Player 1.4 или новее.", "For speech. At 5900 bit/s, 10 seconds take about 7.4 KB. Requires Player 1.4 or later."),
        ["Bitrate"] = ("Битрейт, бит/с", "Bitrate, bit/s"),
        ["Profile"] = ("Профиль", "Profile"),
        ["Compatibility"] = ("Совместимость", "Maximum compatibility"),
        ["Balance"] = ("Баланс", "Balanced"),
        ["Capacity"] = ("Вместимость · 8 цветов", "Capacity · 8 colors"),
        ["Custom"] = ("Свой профиль", "Custom"),
        ["Auto"] = ("Авто", "Auto"),
        ["Normalize"] = ("Нормализация", "Normalize"),
        ["Silence"] = ("Сократить паузы", "Shorten silence"),
        ["Advanced"] = ("Параметры кода", "Code settings"),
        ["Meta"] = ("Название и дата внутри кода", "Embed title and date"),
        ["Series"] = ("Разделить длинную запись на серию", "Split long recordings into a series"),
        ["VsEight"] = ("к 8 цветам", "vs 8 colors"),
        ["DenseHint"] = ("Для 128–256 цветов обновите Player до 1.7 и держите код в фокусе несколько кадров.", "For 128–256 colors, update Player to 1.7 and hold the code in focus for a few frames."),
        ["LargeHint"] = ("Расширенная матрица VoiceQR. Нужен Player 1.7+. Передавайте исходный PNG. Для камеры лучше выбрать V32 или меньше.", "Extended VoiceQR grid. Requires Player 1.7+. Share the original PNG. For cameras prefer V32 or smaller."),
        ["Colors"] = ("Цвета", "Colors"),
        ["Grid"] = ("Матрица", "Matrix"),
        ["Ecc"] = ("Коррекция", "Correction"),
        ["Smallest"] = ("Авто до V32", "Auto to V32"),
        ["Create"] = ("Создать код", "Create code"),
        ["Save"] = ("Сохранить", "Save"),
        ["Saved"] = ("Сохранено в библиотеке", "Saved to library"),
        ["Saving"] = ("Проверка и сохранение…", "Verifying and saving…"),
        ["CopyNote"] = ("Сохранить копию", "Save a copy"),
        ["Wait"] = ("Обработка…", "Processing…"),
        ["Code"] = ("Цветной код", "Color code"),
        ["Verified"] = ("PNG проверен", "PNG verified"),
        ["Empty"] = ("Здесь появится код", "Code preview"),
        ["TooLong"] = ("Не хватает {0:N0} Б. Сократите запись, увеличьте матрицу или включите серию в параметрах кода.",
                       "Over capacity by {0:N0} B. Trim the recording, enlarge the matrix or enable a series in Code settings."),
        ["SmallCode"] = ("Не хватает {0:N0} Б. Увеличьте матрицу или сократите запись.",
                         "Over capacity by {0:N0} B. Enlarge the matrix or trim the recording."),
        ["SeriesTooLong"] = ("Даже для серии из {1} кодов не хватает {0:N0} Б. Увеличьте матрицу или сократите запись.",
                             "The recording exceeds the {1}-code limit by {0:N0} B. Enlarge the matrix or trim the recording."),
        ["Fill"] = ("Заполнение", "Capacity used"),
        ["Matrix"] = ("Матрица", "Matrix"),
        ["Duration"] = ("Длина / лимит кода", "Length / code limit"),
        ["Original"] = ("Оригинал / сжатие", "Original / ratio"),
        ["Packed"] = ("Аудио + заголовок", "Audio + header"),
        ["Size"] = ("Данные / ёмкость", "Data / capacity"),
        ["Recommended"] = ("Печать от", "Print from"),
        ["colors"] = ("цв.", "colors"),
        ["B"] = ("Б", "B"),
        ["s"] = ("с", "s"),
        ["cm"] = ("см", "cm"),
        ["ColorMode"] = ("Цвет для PDF и печати", "PDF and print colors"),
        ["ProcessColors"] = ("Без ICC · чёрный только K, белый без краски", "No ICC · K-only black, unprinted white"),
        ["ScreenColors"] = ("PDF и печать в RGB. Для TIFF выберите CMYK.", "RGB PDF and printing. Select CMYK for TIFF."),
        ["PaperHint"] = ("Печатайте в масштабе 100 %. PNG, SVG и копия остаются в RGB.", "Print at 100%. PNG, SVG and clipboard stay RGB."),
        ["DensePaper"] = ("Для бумаги надёжнее 4 или 8 цветов. Печатайте в масштабе 100 %.", "For paper, prefer 4 or 8 colors. Print at 100%."),
        ["ChooseICC"] = ("Выбрать профиль CMYK для принтера и бумаги", "Choose a CMYK profile for the printer and paper"),
        ["ClearICC"] = ("Убрать профиль", "Remove profile"),
        ["IccError"] = ("Не удалось использовать профиль. Выберите выходной CMYK-профиль ICC/ICM для вашей бумаги или уберите профиль.", "Cannot use this profile. Choose a CMYK output ICC/ICM profile for your paper or remove the profile."),
        ["PrintTiff"] = ("Текущий код в CMYK, без подписей, от 300 точек на дюйм", "Current code in CMYK, without captions, at least 300 dpi"),
        ["PrintPdf"] = ("PDF формата A4 в выбранном цветовом режиме. Включает всю серию.", "A4 PDF in the selected color mode. Includes all parts."),
        ["Print"] = ("Печать", "Print"),
        ["Copy"] = ("Копировать", "Copy image"),
        ["More"] = ("Ещё", "More"),
        ["Wav"] = ("Исходный WAV", "Original WAV"),
        ["Sheet"] = ("Единый лист PNG · эксперимент", "PNG sheet · experimental"),
        ["All"] = ("Все PNG", "All PNGs"),
        ["Close"] = ("Закрыть", "Close"),
        ["Open"] = ("Открыть", "Open"),
        ["Delete"] = ("Удалить", "Delete"),
        ["DeleteAsk"] = ("Переместить заметку в корзину?", "Move this note to the Recycle Bin?"),
        ["Find"] = ("Поиск по названию", "Search by title"),
        ["Discard"] = ("Есть несохранённая запись или изменения. Продолжить без сохранения?", "Discard the unsaved recording or changes?"),
        ["Leave"] = ("Остановить запись и закрыть Studio без сохранения?", "Stop recording and close Studio without saving?"),
        ["Error"] = ("Не удалось завершить действие.", "The operation could not be completed."),
        ["Missing"] = ("Распакуйте всю папку приложения. Рядом с EXE нужны codec2.dll и voiceqr.dll.", "Extract the full folder. Keep codec2.dll and voiceqr.dll beside the EXE."),
        ["EmptyLibrary"] = ("В библиотеке пока нет подходящих записей.", "No matching notes in the library."),
        ["First"] = ("Запишите голос или импортируйте аудиофайл.", "Record your voice or import an audio file."),
        ["OpenPreview"] = ("Открыть код крупнее", "Enlarge code"),
        ["Page"] = ("Часть", "Part"),
        ["PrintHint"] = ("Размер с белой рамкой. Оранжевый цвет означает, что код меньше рекомендованного.", "Includes white border. Orange indicates a size below the recommendation."),
        ["RecordHint"] = ("Выберите микрофон. При записи до 10 минут паузы можно пропускать.", "Choose a microphone. Record up to 10 minutes with pauses."),
        ["PcmHint"] = ("Откройте WAV, MP3, M4A или Ogg Opus до 10 минут. Для MP3 и M4A нужны декодеры Windows.", "Open WAV, MP3, M4A or Ogg Opus up to 10 minutes. MP3 and M4A require Windows decoders.")
    };
}
