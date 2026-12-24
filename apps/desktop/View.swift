import Combine
import SwiftUI

private let blue = Color(red: 0.29, green: 0.35, blue: 0.91)
private let mint = Color(red: 0.05, green: 0.66, blue: 0.51)
private let coral = Color(red: 0.92, green: 0.24, blue: 0.28)
private struct Panel: ViewModifier {
  @Environment(\.colorScheme) var theme
  func body(content: Content) -> some View {
    content.padding(20).frame(maxWidth: .infinity, alignment: .leading)
      .background(
        theme == .dark ? Color(white: 0.14) : Color.white, in: RoundedRectangle(cornerRadius: 20)
      )
      .overlay(RoundedRectangle(cornerRadius: 20).stroke(.primary.opacity(0.06)))
  }
}
private struct Action: ButtonStyle {
  let color: Color
  @Environment(\.isEnabled) var enabled
  func makeBody(configuration: Configuration) -> some View {
    configuration.label.font(.system(size: 14, weight: .semibold)).padding(.horizontal, 16).frame(
      height: 38
    )
    .foregroundStyle(.white).background(color, in: RoundedRectangle(cornerRadius: 11))
    .opacity(enabled ? (configuration.isPressed ? 0.7 : 1) : 0.4)
  }
}
struct StudioView: View {
  @ObservedObject var m: Studio
  @State private var advanced = false
  @State private var search = ""
  @Environment(\.colorScheme) var theme
  @Environment(\.displayScale) var displayScale
  let pulse = Timer.publish(every: 0.07, on: .main, in: .common).autoconnect()
  func t(_ ru: String, _ en: String) -> String { m.t(ru, en) }
  func bind<T>(_ key: WritableKeyPath<Settings, T>) -> Binding<T> {
    Binding(
      get: { m.cfg[keyPath: key] },
      set: {
        m.cfg[keyPath: key] = $0
        m.update()
      })
  }
  var body: some View {
    VStack(spacing: 16) {
      top
      HStack(alignment: .top, spacing: 18) {
        VStack(spacing: 14) {
          source.modifier(Panel())
          controls.modifier(Panel()).disabled(m.recording)
          Spacer(minLength: 0)
        }
        VStack(spacing: 14) {
          preview.modifier(Panel())
          export.modifier(Panel())
          Spacer(minLength: 0)
        }.frame(width: 422).disabled(m.recording)
      }
    }
    .padding(.horizontal, 24).padding(.bottom, 12).padding(.top, 16)
    .frame(minWidth: 1010, minHeight: 715)
    .background(theme == .dark ? Color(white: 0.09) : Color(red: 0.95, green: 0.96, blue: 0.985))
    .tint(blue)
    .disabled(m.loading)
    .overlay {
      if m.loading {
        ProgressView().padding(20).background(
          .regularMaterial, in: RoundedRectangle(cornerRadius: 14))
      }
    }
    .onReceive(pulse) { _ in m.tick() }
    .sheet(isPresented: $m.showLibrary) { library }
    .alert(
      t("VoiceQR Studio", "VoiceQR Studio"),
      isPresented: Binding(get: { !m.alert.isEmpty }, set: { if !$0 { m.alert = "" } })
    ) {
      Button("OK") { m.alert = "" }
    } message: {
      Text(m.alert)
    }
    .preferredColorScheme(m.theme == 0 ? nil : m.theme == 1 ? .light : .dark)
  }
  var top: some View {
    HStack(spacing: 14) {
      Image(nsImage: NSApp.applicationIconImage).resizable().frame(width: 44, height: 44)
      Text("VoiceQR").font(.system(size: 24, weight: .bold, design: .rounded))
      Text("STUDIO").font(.system(size: 11, weight: .bold)).tracking(1).foregroundStyle(.secondary)
      Spacer()
      Button {
        m.reset()
      } label: {
        Label(t("Новая", "New"), systemImage: "plus")
      }
      Button {
        search = ""
        m.entries = m.library.list()
        m.showLibrary = true
      } label: {
        Label(t("Библиотека", "Library"), systemImage: "books.vertical")
      }
      Divider().frame(height: 22)
      Button(m.en ? "RU" : "EN") { m.en.toggle() }.fontWeight(.semibold)
      Menu {
        Button(t("Системная", "System")) { m.theme = 0 }
        Button(t("Светлая", "Light")) { m.theme = 1 }
        Button(t("Тёмная", "Dark")) { m.theme = 2 }
      } label: {
        Image(systemName: "circle.lefthalf.filled")
      }.menuStyle(.borderlessButton).frame(width: 34)
    }.buttonStyle(.plain).disabled(m.recording)
  }
  var source: some View {
    VStack(alignment: .leading, spacing: 14) {
      HStack {
        TextField(
          t("Название заметки", "Note title"),
          text: Binding(
            get: { m.cfg.title },
            set: {
              m.cfg.title = String($0.prefix(24))
              m.update()
            })
        )
        .textFieldStyle(.plain).font(.system(size: 22, weight: .semibold)).disabled(m.recording)
        if m.recording { Circle().fill(coral).frame(width: 9) }
        Text(clockText(m.recording ? m.liveTime : m.playbackDuration)).font(
          .title3.monospacedDigit()
        ).foregroundStyle(.secondary)
      }
      waveform
      HStack(spacing: 12) {
        if m.recording {
          Button(m.paused ? t("Продолжить", "Resume") : t("Пауза", "Pause")) {
            m.paused.toggle()
            m.recorder.pause(m.paused)
          }.buttonStyle(Action(color: blue))
          Button {
            m.recorder.stop()
          } label: {
            Label(t("Остановить", "Stop"), systemImage: "stop.fill")
          }.buttonStyle(Action(color: coral))
        } else {
          Button {
            m.togglePlayback()
          } label: {
            Image(systemName: m.playing ? "pause.fill" : "play.fill").frame(width: 34, height: 34)
              .background(blue, in: Circle()).foregroundStyle(.white)
          }.buttonStyle(.plain).disabled(m.sound == nil || m.busy)
          Text(clockText(m.progress * m.playbackDuration)).font(.body.monospacedDigit())
          Spacer()
          Picker("", selection: $m.compare) {
            Text(t("Оригинал", "Original")).tag(0)
            Text("Codec2 · \(m.plan.rate)").tag(1)
          }.labelsHidden().pickerStyle(.segmented).frame(maxWidth: 240).disabled(
            m.compressed == nil
          ).onChange(of: m.compare) { m.stop() }
        }
      }
      if !m.recording && m.sound != nil {
        HStack(spacing: 8) {
          Image(systemName: "scissors").foregroundStyle(.secondary)
          Text(clockText(m.cfg.start * m.rawDuration)).monospacedDigit()
          Slider(
            value: Binding(
              get: { m.cfg.start },
              set: {
                m.cfg.start = min($0, m.cfg.end - 0.001)
                m.update()
              }), in: 0...1
          ).help(t("Начало", "Start"))
          Slider(
            value: Binding(
              get: { m.cfg.end },
              set: {
                m.cfg.end = max($0, m.cfg.start + 0.001)
                m.update()
              }), in: 0...1
          ).help(t("Конец", "End"))
          Text(clockText(m.cfg.end * m.rawDuration)).monospacedDigit()
          Button {
            m.cfg.start = 0
            m.cfg.end = 1
            m.update()
          } label: {
            Image(systemName: "arrow.counterclockwise")
          }.buttonStyle(.plain)
        }.font(.caption)
      }
      Divider()
      HStack(spacing: 12) {
        Button {
          m.record()
        } label: {
          Label(t("Запись", "Record"), systemImage: "mic.fill")
        }.buttonStyle(Action(color: coral))
        Picker("", selection: $m.mic) {
          if m.devices.isEmpty { Text(t("Нет микрофона", "No microphone")).tag("") }
          ForEach(m.devices, id: \.uniqueID) { Text($0.localizedName).tag($0.uniqueID) }
        }.labelsHidden().frame(maxWidth: .infinity)
        Button {
          m.choose()
        } label: {
          Label(t("Импорт", "Import"), systemImage: "arrow.down.doc")
        }.controlSize(.large)
      }.disabled(m.recording)
    }
  }
  var waveform: some View {
    let bars = m.recording ? m.live : (m.sound?.levels ?? [])
    return GeometryReader { geo in
      Canvas { ctx, size in
        let n = max(1, bars.count)
        let step = size.width / CGFloat(n)
        for (i, p) in bars.enumerated() {
          let h = max(2, p * (size.height - 8))
          let r = CGRect(
            x: step * CGFloat(i), y: (size.height - h) / 2, width: max(1, step * 0.68), height: h)
          ctx.fill(
            Path(roundedRect: r, cornerRadius: 1.6),
            with: .color(m.recording ? coral : Double(i) / Double(n) < m.progress ? mint : blue))
        }
        if !m.recording && !bars.isEmpty {
          let x = m.progress * size.width
          ctx.fill(
            Path(CGRect(x: x, y: 0, width: 1.5, height: size.height)),
            with: .color(.primary.opacity(0.72)))
        }
      }.contentShape(Rectangle()).gesture(
        DragGesture(minimumDistance: 0).onChanged { g in
          if !m.recording { m.seek(min(1, max(0, g.location.x / geo.size.width))) }
        })
      if bars.isEmpty && !m.recording {
        Button(t("Открыть пример", "Load example")) { m.demo() }.frame(
          maxWidth: .infinity, maxHeight: .infinity)
      }
    }.frame(height: 86).padding(.horizontal, 12).padding(.vertical, 8).background(
      blue.opacity(0.065), in: RoundedRectangle(cornerRadius: 12))
  }
  var controls: some View {
    VStack(alignment: .leading, spacing: 13) {
      HStack {
        Text(t("Сжатие и код", "Audio & code")).font(.title3.bold())
        Spacer()
        Button {
          advanced = true
        } label: {
          Label(t("Настройки", "Settings"), systemImage: "slider.horizontal.3")
        }
        .buttonStyle(.plain).foregroundStyle(blue).popover(isPresented: $advanced) { options }
      }
      Grid(alignment: .leading, horizontalSpacing: 16, verticalSpacing: 10) {
        GridRow {
          Text(t("Профиль", "Profile"))
          Picker(
            "",
            selection: Binding(
              get: { m.cfg.profile },
              set: {
                m.cfg.preset($0)
                m.update()
              })
          ) {
            Text(t("Совместимость · 4 цвета", "Maximum Compatibility · 4 colors")).tag(0)
            Text(t("Баланс · 8 цветов", "Balanced · 8 colors")).tag(1)
            Text(t("Вместимость · 8 цветов", "Maximum Capacity · 8 colors")).tag(2)
            Text(t("Свой профиль", "Custom")).tag(3)
          }.labelsHidden()
        }
        GridRow {
          Text(t("Качество", "Quality"))
          Picker("", selection: bind(\.mode)) {
            Text(t("Авто", "Auto")).tag(0)
            ForEach([700, 1300, 1600, 2400, 3200], id: \.self) { rate in
              Text(rate == 700 ? "700C" : String(rate)).tag(rate)
            }
          }.labelsHidden().pickerStyle(.segmented)
        }
      }
      HStack(spacing: 16) {
        Toggle(t("Нормализация", "Normalize"), isOn: bind(\.normalized))
        Toggle(t("Убрать тишину", "Remove silence"), isOn: bind(\.silence))
        Spacer()
        if m.busy { ProgressView().controlSize(.small) }
      }
      Divider()
      HStack {
        let p = m.plan
        Text(
          m.duration == 0
            ? t("Запишите или откройте аудио", "Record or import audio")
            : !p.fits
              ? t("Сократите запись или включите серию", "Trim audio or enable a series")
              : p.parts > 1
                ? t("Изображений в серии · ", "Images in series · ") + "\(p.parts)"
                : "\(clockText(m.duration))  ·  \(p.rate) " + t("бит/с", "bit/s")
        )
        .font(.callout).foregroundStyle(p.fits ? Color.secondary : .orange)
        Spacer()
        Button {
          m.commit()
        } label: {
          Label(
            m.generated ? t("Сохранить", "Save") : t("Создать код", "Create code"),
            systemImage: m.generated ? "tray.and.arrow.down" : "qrcode")
        }
        .buttonStyle(Action(color: blue)).disabled(!p.fits || m.busy || m.compressed == nil)
      }
    }
  }
  var options: some View {
    VStack(alignment: .leading, spacing: 15) {
      Text(t("Параметры кода", "Code settings")).font(.headline)
      Toggle(t("Название и дата внутри кода", "Embed title and date"), isOn: bind(\.metadata))
      Toggle(
        t("Разделить длинную запись на серию", "Split long audio into a series"),
        isOn: bind(\.multiple))
      Divider()
      Picker(t("Цвета", "Colors"), selection: custom(\.colors)) {
        ForEach([4, 8, 16, 32, 64, 128, 256], id: \.self) { i in Text(String(i)).tag(i) }
      }.pickerStyle(.menu)
      Picker(t("Матрица", "Matrix"), selection: custom(\.version)) {
        Text(t("Минимальная", "Smallest fit")).tag(0)
        ForEach(1...123, id: \.self) { i in Text("V\(i)  ·  \(i*4+17) × \(i*4+17)").tag(i) }
        Text("V124  ·  512 × 512").tag(124)
      }
      Picker(t("Коррекция", "Error correction"), selection: custom(\.ecc)) {
        ForEach(1...10, id: \.self) { i in Text("ECC \(i)").tag(i) }
      }
      Text(t("Чем выше ECC, тем меньше места для звука.", "Higher ECC leaves less room for audio."))
        .foregroundStyle(.secondary).font(.caption)
      Button(t("Готово", "Done")) { advanced = false }
    }.frame(width: 310).padding(20)
  }
  func custom(_ key: WritableKeyPath<Settings, Int>) -> Binding<Int> {
    Binding(
      get: { m.cfg[keyPath: key] },
      set: {
        m.cfg.profile = 3
        m.cfg[keyPath: key] = $0
        m.update()
      })
  }
  var preview: some View {
    let p = m.plan
    return VStack(spacing: 11) {
      HStack {
        Text(t("Цветной код", "Color code")).font(.title3.bold())
        Spacer()
        if m.generated && !m.recording {
          Label(t("Проверен", "Verified"), systemImage: "checkmark.seal.fill").foregroundStyle(mint)
        } else {
          Text("JAB · ECC \(m.cfg.ecc)").foregroundStyle(.secondary)
        }
      }
      ZStack {
        RoundedRectangle(cornerRadius: 13).fill(Color.white)
        if let image = m.active, !m.recording {
          let displayed =
            CGFloat(image.modules * max(1, Int(262 * displayScale) / image.modules)) / displayScale
          Image(decorative: image.cg, scale: 1).resizable().interpolation(.none).frame(
            width: displayed, height: displayed)
        } else {
          VStack(spacing: 10) {
            Image(systemName: "square.dashed").font(.system(size: 42))
            Text(
              m.recording
                ? t("Идёт запись", "Recording")
                : t("Здесь появится код", "Your code will appear here"))
            if m.recording {
              Text(
                p.fits
                  ? "\(p.rate) " + t("бит/с", "bit/s") : t("Понадобится серия", "Series required"))
            }
          }.foregroundStyle(Color.gray)
        }
        if m.codes.count > 1 && !m.recording {
          HStack {
            Button {
              m.part -= 1
            } label: {
              Image(systemName: "chevron.left")
            }.disabled(m.part == 0)
            Spacer()
            Button {
              m.part += 1
            } label: {
              Image(systemName: "chevron.right")
            }.disabled(m.part + 1 == m.codes.count)
          }.padding(6)
        }
      }.frame(height: 262)
      HStack {
        Text(
          m.codes.count > 1 && !m.recording
            ? "\(m.part+1) / \(m.codes.count)" : "\(p.side) × \(p.side)   ·   ECC \(m.cfg.ecc)"
        ).font(.callout.weight(.medium))
        Spacer()
        Text(String(format: "%.0f%%", p.fill * 100)).monospacedDigit().foregroundStyle(
          p.fits ? mint : .orange)
      }
      ProgressView(value: min(1, p.fill)).tint(p.fits ? mint : .orange)
      Grid(alignment: .leading, horizontalSpacing: 12, verticalSpacing: 6) {
        stat(
          t("Нагрузка / ёмкость", "Payload / capacity"),
          "\(p.total + (p.parts>1 ? 28*p.parts : 0)) / \(p.capacity*max(1,p.parts)) " + t("Б", "B"))
        stat(t("Звук + заголовок", "Audio + header"), "\(p.audio) + \(p.header) " + t("Б", "B"))
        stat(
          t("Исходный WAV · сжатие PCM", "Original WAV · PCM ratio"),
          "\(Int((m.recording ? m.liveTime : m.rawDuration)*96000)+44) " + t("Б", "B") + " · "
            + String(format: "%.1f×", Double(p.samples * 2) / Double(max(1, p.audio))))
        stat(t("Лимит одного кода", "Single code limit"), clockText(p.limit))
        stat(
          t("Рекомендуемая печать", "Suggested print size"),
          String(format: "≥ %.1f ", p.cm) + t("см", "cm"))
      }.font(.callout)
    }
  }
  func stat(_ key: String, _ value: String) -> some View {
    GridRow {
      Text(key).foregroundStyle(.secondary)
      Text(value).monospacedDigit().frame(maxWidth: .infinity, alignment: .trailing)
    }
  }
  var export: some View {
    VStack(spacing: 11) {
      HStack {
        Label("A4", systemImage: "printer")
        Slider(value: $m.cm, in: 3...20, step: 0.5)
        Text(String(format: "%.1f ", m.cm) + t("см", "cm")).monospacedDigit().foregroundStyle(
          m.cm < m.plan.cm ? Color.orange : .primary)
        Button(t("Печать", "Print")) { m.export("print") }.disabled(!m.generated)
      }
      HStack {
        Button("PNG") { m.export("png") }.disabled(!m.generated)
        Button("SVG") { m.export("svg") }.disabled(!m.generated)
        Button("PDF") { m.export("pdf") }.disabled(!m.generated)
        Button {
          m.copyImage()
        } label: {
          Image(systemName: "doc.on.doc")
        }.disabled(!m.generated).help(t("Копировать", "Copy image"))
        Spacer()
        Menu(t("Ещё", "More")) {
          Button(t("Исходный WAV", "Original WAV")) { m.export("wav") }.disabled(m.sound == nil)
          if (2...16).contains(m.codes.count) && m.cfg.version <= 32 {
            Button(t("Единый лист PNG · эксперимент", "PNG contact sheet · experimental")) {
              m.sheet()
            }
          }
          Button(t("Все PNG", "All PNGs")) { m.export("all") }.disabled(!m.generated)
          Button(t("Сохранить копию", "Save a copy")) { m.commit(copy: true) }.disabled(
            m.compressed == nil || !m.plan.fits)
        }.frame(width: 82)
      }.controlSize(.large)
      Text(m.banner.isEmpty ? " " : m.banner).foregroundStyle(mint).font(.caption)
    }
  }
  var library: some View {
    VStack(spacing: 16) {
      HStack {
        Text(t("Библиотека", "Library")).font(.title2.bold())
        Spacer()
        Button(t("Закрыть", "Close")) { m.showLibrary = false }.keyboardShortcut(.cancelAction)
      }
      TextField(t("Найти запись", "Search notes"), text: $search).textFieldStyle(.roundedBorder)
      List(
        m.entries.filter {
          search.isEmpty || $0.settings.title.localizedCaseInsensitiveContains(search)
        }
      ) { entry in
        HStack {
          VStack(alignment: .leading) {
            Text(entry.settings.name.isEmpty ? "VoiceQR" : entry.settings.name).font(.headline)
            Text(
              "\(shortDate(entry.settings.stamp))  ·  \(clockText(entry.seconds))  ·  \(entry.rate) bit/s  ·  \(entry.parts) PNG"
            ).foregroundStyle(.secondary)
          }
          Spacer()
          Button(t("Открыть", "Open")) { m.open(entry) }
          Button {
            NSWorkspace.shared.open(m.library.folder(entry.id))
          } label: {
            Image(systemName: "folder")
          }
          Button {
            m.remove(entry)
          } label: {
            Image(systemName: "trash")
          }.help(t("В корзину", "Move to Trash"))
        }.padding(.vertical, 5)
      }.overlay {
        if m.entries.isEmpty {
          Text(t("Сохранённые записи появятся здесь", "Your saved notes will appear here"))
            .foregroundStyle(.secondary)
        }
      }
    }.frame(width: 540, height: 390).padding(24)
  }
}
@main
struct VoiceQRApp: App {
  @StateObject private var model = Studio()
  var body: some Scene {
    Window("VoiceQR Studio", id: "studio") {
      StudioView(m: model).onAppear { if model.sound == nil { model.demo() } }
    }.defaultSize(width: 1080, height: 755).windowResizability(.contentMinSize)
      .commands {
        CommandGroup(replacing: .newItem) {
          Button(model.t("Открыть аудио", "Open Audio")) { model.choose() }.keyboardShortcut("o")
            .disabled(model.recording || model.loading)
        }
      }
  }
}
