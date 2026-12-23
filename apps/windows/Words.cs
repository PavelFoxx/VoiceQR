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
            var flags = File.ReadAllText(Prefs);
            English = flags.Contains("en");
            Dark = flags.Contains("dark");
        }
        catch (IOException) { }
    }
    public void Switch(bool language)
    {
        if (language)
        {
            English = !English;
            matrices = hexMatrices = null;
            message = "";
        }
        else Dark = !Dark;
        Change();
        Directory.CreateDirectory(Library.Root);
        File.WriteAllText(Prefs, (English ? "en" : "ru") + (Dark ? " dark" : " light"));
    }

    public string this[string key] => Text.TryGetValue(key, out var item) ? (English ? item.En : item.Ru) : key;

    static readonly Dictionary<string, (string Ru, string En)> Text = new()
    {
        ["New"] = ("Новая", "New"),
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
        ["Format"] = ("Тип кода", "Code type"),
        ["Codec"] = ("Аудиокодек", "Audio codec"),
        ["OpusHint"] = ("4000–6000 бит/с для коротких голосовых заметок. Начните с 6000 и снижайте битрейт, если места мало.", "4000–6000 bit/s for voice notes. Start at 6000 and lower the rate if space is tight."),
        ["AmrBalanced"] = ("5900 · Баланс", "5900 · Balanced"),
        ["AmrHint"] = ("Для речи. 5900 бит/с — около 7,4 КБ за 10 секунд. Нужен Player 1.4 или новее.", "For speech. At 5900 bit/s, 10 seconds take about 7.4 KB. Requires Player 1.4 or later."),
        ["Bitrate"] = ("Битрейт, бит/с", "Bitrate, bit/s"),
        ["Mono"] = ("Чёрно-белый", "Black and white"),
        ["HexCorrection"] = ("Коррекция ошибок", "Error correction"),
        ["HexOff"] = ("Без коррекции · HMX1", "Off · HMX1"),
        ["HexStandard"] = ("Стандартная · HMX2", "Standard · HMX2"),
        ["HexStrong"] = ("Усиленная для камеры · HMX2", "Strong for camera · HMX2"),
        ["LegacyHint"] = ("HMX1 совместим со старыми версиями. Для съёмки камерой включите усиленную коррекцию.", "HMX1 is compatible with older versions. For camera scanning, select strong correction."),
        ["LegacyAmrHint"] = ("Для AMR-NB нужен Player 1.4 или новее. Для съёмки камерой включите усиленную коррекцию.", "AMR-NB requires Player 1.4 or later. For camera scanning, select strong correction."),
        ["CameraAmrHint"] = ("Для AMR-NB нужен Player 1.4 или новее. Нажмите на код, чтобы увеличить его. Для плотных сеток используйте HexMatrix HD.", "AMR-NB requires Player 1.4 or later. Click the code to enlarge it. Use HexMatrix HD for dense grids."),
        ["CameraHint"] = ("Для чтения нужен Player 1.3 или новее. Нажмите на код, чтобы увеличить его для камеры. Для плотных сеток используйте HexMatrix HD.", "Requires Player 1.3 or later. Click the code to enlarge it for the camera. Use HexMatrix HD for dense grids."),
        ["Extract"] = ("Сохранить вложенный файл без изменений? Выберите «Нет», чтобы открыть звук в редакторе.", "Save the original file? Choose No to edit the audio instead."),
        ["HexError"] = ("Откройте оригинальный PNG HexMatrix с белой рамкой.", "Open the original HexMatrix PNG with its white border."),
        ["Profile"] = ("Профиль", "Profile"),
        ["Compatibility"] = ("Совместимость", "Maximum compatibility"),
        ["Balance"] = ("Баланс", "Balanced"),
        ["Capacity"] = ("Вместимость", "Maximum capacity"),
        ["Custom"] = ("Свой профиль", "Custom"),
        ["Auto"] = ("Авто", "Auto"),
        ["Normalize"] = ("Нормализация", "Normalize"),
        ["Silence"] = ("Сократить паузы", "Shorten silence"),
        ["Advanced"] = ("Параметры кода", "Code settings"),
        ["Meta"] = ("Название и дата внутри кода", "Embed title and date"),
        ["Series"] = ("Разделить длинную запись на серию", "Split long recordings into a series"),
        ["Colors"] = ("Цвета", "Colors"),
        ["Grid"] = ("Матрица", "Matrix"),
        ["Ecc"] = ("Коррекция", "Correction"),
        ["Smallest"] = ("Минимальная", "Smallest fit"),
        ["Create"] = ("Создать код", "Create code"),
        ["Save"] = ("Сохранить", "Save"),
        ["Saved"] = ("Сохранено в библиотеке", "Saved to library"),
        ["Saving"] = ("Проверка и сохранение…", "Verifying and saving…"),
        ["CopyNote"] = ("Сохранить копию", "Save a copy"),
        ["Wait"] = ("Обработка…", "Processing…"),
        ["Code"] = ("Цветной код", "Color code"),
        ["Verified"] = ("Код проверен", "Code verified"),
        ["Empty"] = ("Здесь появится код", "Code preview"),
        ["TooLong"] = ("Запись не помещается. Сократите её или включите серию в параметрах кода.", "The note is too long. Trim it or enable a series in Code settings."),
        ["Fill"] = ("Заполнение", "Capacity used"),
        ["Matrix"] = ("Матрица", "Matrix"),
        ["Duration"] = ("Длина / максимум в коде", "Length / single limit"),
        ["Original"] = ("Оригинал / сжатие", "Original / ratio"),
        ["Packed"] = ("Аудио + заголовок", "Audio + header"),
        ["Size"] = ("Данные / ёмкость", "Data / capacity"),
        ["Recommended"] = ("Печать от", "Print from"),
        ["colors"] = ("цв.", "colors"),
        ["B"] = ("Б", "B"),
        ["s"] = ("с", "s"),
        ["cm"] = ("см", "cm"),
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
