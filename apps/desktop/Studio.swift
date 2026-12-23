import AVFoundation
import AppKit
import PDFKit
import SwiftUI
import UniformTypeIdentifiers

func clockText(_ value: Double) -> String {
  let ticks = Int(value * 10 + 0.001)
  return String(format: "%02d:%02d.%d", ticks / 600, (ticks / 10) % 60, ticks % 10)
}
func shortDate(_ stamp: UInt32) -> String {
  Date(timeIntervalSince1970: Double(stamp)).formatted(date: .abbreviated, time: .omitted)
}
struct Entry: Codable, Identifiable {
  var id: UUID, settings: Settings, seconds: Double, rate: Int, version: Int, parts: Int, cm: Double
}
struct Library {
  var root: URL
  init(_ url: URL? = nil) {
    root =
      url
      ?? FileManager.default.urls(for: .applicationSupportDirectory, in: .userDomainMask)[0]
      .appendingPathComponent("VoiceQR/Notes")
  }
  func folder(_ id: UUID) -> URL { root.appendingPathComponent(id.uuidString) }
  func list() -> [Entry] {
    let urls =
      (try? FileManager.default.contentsOfDirectory(
        at: root, includingPropertiesForKeys: nil, options: .skipsHiddenFiles)) ?? []
    return urls.compactMap { url -> Entry? in
      guard let data = try? Data(contentsOf: url.appendingPathComponent("note.json")),
        let note = try? JSONDecoder().decode(Entry.self, from: data),
        note.id.uuidString == url.lastPathComponent
      else { return nil }
      return note
    }.sorted { $0.settings.stamp > $1.settings.stamp }
  }
  func save(_ entry: Entry, _ original: [Int16], _ compressed: Compressed, _ images: [Symbol])
    throws
  {
    try FileManager.default.createDirectory(at: root, withIntermediateDirectories: true)
    let dir = FileWrapper(directoryWithFileWrappers: [:])
    _ = dir.addRegularFile(
      withContents: try JSONEncoder().encode(entry), preferredFilename: "note.json")
    _ = dir.addRegularFile(
      withContents: wav(original, rate: rawRate), preferredFilename: "original.wav")
    _ = dir.addRegularFile(withContents: Data(compressed.blob), preferredFilename: "audio.vqr")
    for (i, s) in images.enumerated() {
      _ = dir.addRegularFile(
        withContents: s.png, preferredFilename: String(format: "code-%03d.png", i + 1))
    }
    try dir.write(to: folder(entry.id), options: .atomic, originalContentsURL: nil)
  }
}
final class Studio: ObservableObject {
  @Published var en = UserDefaults.standard.bool(forKey: "en") {
    didSet { UserDefaults.standard.set(en, forKey: "en") }
  }
  @Published var theme = UserDefaults.standard.integer(forKey: "theme") {
    didSet { UserDefaults.standard.set(theme, forKey: "theme") }
  }
  @Published var cfg = Settings()
  @Published var sound: Sound?
  @Published var compressed: Compressed?
  @Published var codes = [Symbol]()
  @Published var part = 0
  @Published var cm = 12.0
  @Published var busy = false
  @Published var loading = false
  @Published var recording = false
  @Published var paused = false
  @Published var progress = 0.0
  @Published var playing = false
  @Published var live = [CGFloat]()
  @Published var liveTime = 0.0
  @Published var compare = 0
  @Published var alert = ""
  @Published var banner = ""
  @Published var mic = ""
  @Published var showLibrary = false
  @Published var entries = [Entry]()
  @Published var devices = [AVCaptureDevice]()
  private var original = [Int16](), player: AVAudioPlayer?
  private var ticket = UUID(), scheduled: DispatchWorkItem?, editID: UUID?
  private let worker = DispatchQueue(label: "voiceqr.studio", qos: .userInitiated)
  let recorder = Recorder(), library = Library()
  func t(_ ru: String, _ english: String) -> String { en ? english : ru }
  var plan: Plan {
    if recording {
      var upcoming = Settings()
      upcoming.title = t("Новая запись", "New recording")
      return Plan(upcoming, min(4_800_000, Int(liveTime * 8000)))
    }
    return Plan(cfg, sound?.pcm.count ?? 0)
  }
  var duration: Double { Double(sound?.pcm.count ?? 0) / 8000 }
  var rawDuration: Double { Double(original.count) / Double(rawRate) }
  var playbackDuration: Double {
    compare == 0 ? Double(sound?.source.count ?? 0) / Double(rawRate) : duration
  }
  var active: Symbol? { codes.indices.contains(part) ? codes[part] : nil }
  var generated: Bool { active != nil }
  var filename: String {
    let safe = cfg.name.replacingOccurrences(of: "/", with: "-").replacingOccurrences(
      of: ":", with: "-")
    return safe.isEmpty ? "VoiceQR" : safe
  }
  init() {
    recorder.onError = { [weak self] message in
      self?.recording = false
      self?.alert = message
    }
    recorder.onMeter = { [weak self] count, bars in
      self?.liveTime = Double(count) / Double(rawRate)
      self?.live = bars
    }
    recorder.onEnd = { [weak self] pcm in
      guard let self else { return }
      self.recording = false
      self.paused = false
      if pcm.isEmpty {
        self.alert = self.t("Нет сигнала микрофона.", "No microphone signal.")
        return
      }
      self.replace(pcm, title: self.t("Новая запись", "New recording"))
    }
    refreshDevices()
    entries = library.list()
  }
  func refreshDevices() {
    devices =
      AVCaptureDevice.DiscoverySession(
        deviceTypes: [.microphone, .external], mediaType: .audio, position: .unspecified
      ).devices
    if !devices.contains(where: { $0.uniqueID == mic }) {
      mic = AVCaptureDevice.default(for: .audio)?.uniqueID ?? devices.first?.uniqueID ?? ""
    }
  }
  func demo() {
    if let url = Bundle.main.url(forResource: "hello", withExtension: "wav") {
      load(url, title: t("Голосовая открытка", "Voice postcard"), demo: true)
    }
  }
  func stop() {
    player?.stop()
    player = nil
    playing = false
    progress = 0
  }
  func togglePlayback() {
    do {
      if playing {
        player?.pause()
        playing = false
        return
      }
      if player == nil {
        let samples = compare == 0 ? sound?.source : compressed?.decoded
        guard let samples else { return }
        player = try AVAudioPlayer(data: wav(samples, rate: compare == 0 ? rawRate : 8000))
        player?.prepareToPlay()
      }
      player?.currentTime = progress * playbackDuration
      playing = player?.play() ?? false
      if !playing { alert = t("Не удалось запустить звук.", "Unable to start playback.") }
    } catch { alert = error.localizedDescription }
  }
  func tick() {
    guard playing, let p = player else { return }
    if p.isPlaying { progress = p.currentTime / max(p.duration, 0.001) } else { stop() }
  }
  func seek(_ value: Double) {
    progress = value
    player?.currentTime = value * playbackDuration
  }
  func record() {
    refreshDevices()
    guard let device = devices.first(where: { $0.uniqueID == mic }) else {
      alert = t("Подключите микрофон.", "Connect a microphone.")
      return
    }
    stop()
    live = []
    liveTime = 0
    recording = true
    paused = false
    banner = ""
    recorder.start(device, en: en)
  }
  func reset() {
    stop()
    scheduled?.cancel()
    ticket = UUID()
    editID = nil
    cfg = Settings()
    original = []
    sound = nil
    compressed = nil
    codes = []
    part = 0
    banner = ""
    busy = false
    compare = 0
  }
  func choose() {
    let panel = NSOpenPanel()
    panel.allowedContentTypes = [.wav, .mp3, .mpeg4Audio, .aiff, .audio]
    guard panel.runModal() == .OK, let url = panel.url else { return }
    load(url, title: url.deletingPathExtension().lastPathComponent)
  }
  func load(_ url: URL, title: String, demo: Bool = false, entry: Entry? = nil) {
    stop()
    loading = true
    let english = en
    worker.async {
      do {
        let raw = try readAudio(url, en: english)
        DispatchQueue.main.async {
          self.loading = false
          self.replace(raw, title: title, entry: entry, demo: demo)
        }
      } catch {
        DispatchQueue.main.async {
          self.loading = false
          self.alert = error.localizedDescription
        }
      }
    }
  }
  func replace(_ pcm: [Int16], title: String, entry: Entry? = nil, demo: Bool = false) {
    reset()
    original = pcm
    if let entry {
      cfg = entry.settings
      editID = entry.id
      cm = entry.cm
    } else {
      cfg.title = String(title.prefix(24))
      if demo { cfg.mode = 1300 }
    }
    update(render: demo || entry != nil, folder: entry.map { library.folder($0.id) })
  }
  func update(render: Bool = false, folder: URL? = nil) {
    scheduled?.cancel()
    let id = UUID()
    ticket = id
    stop()
    codes = []
    part = 0
    banner = ""
    compressed = nil
    guard !original.isEmpty else {
      busy = false
      return
    }
    let samples = original
    let cfg = cfg
    let english = en
    busy = true
    let job = DispatchWorkItem { [weak self] in
      guard let self else { return }
      let s = Sound(samples, cfg)
      let plan = Plan(cfg, s.pcm.count)
      DispatchQueue.main.async { if self.ticket == id { self.sound = s } }
      do {
        let packet = try Compressed(
          cfg, plan, s.pcm, english, cached: folder?.appendingPathComponent("audio.vqr"))
        let images: [Symbol]
        if let folder {
          images = try savedSymbols(folder, plan, packet)
        } else {
          images = render && plan.fits ? try makeSymbols(packet, cfg, plan, english) : []
        }
        DispatchQueue.main.async {
          guard self.ticket == id else { return }
          self.compressed = packet
          self.codes = images
          self.busy = false
        }
      } catch {
        DispatchQueue.main.async {
          guard self.ticket == id else { return }
          self.busy = false
          self.alert = error.localizedDescription
        }
      }
    }
    scheduled = job
    worker.asyncAfter(deadline: .now() + 0.22, execute: job)
  }
  func commit(copy: Bool = false) {
    guard let data = compressed, plan.fits else { return }
    stop()
    loading = true
    let p = plan
    let config = cfg
    let english = en
    let source = original
    let existing = codes
    let entry = Entry(
      id: copy ? UUID() : editID ?? UUID(), settings: config, seconds: duration, rate: p.rate,
      version: p.version, parts: p.parts, cm: cm)
    worker.async {
      do {
        let images = try existing.isEmpty ? makeSymbols(data, config, p, english) : existing
        try self.library.save(entry, source, data, images)
        DispatchQueue.main.async {
          self.codes = images
          self.part = 0
          self.editID = entry.id
          self.entries = self.library.list()
          self.loading = false
          self.banner = self.t("Сохранено в библиотеке", "Saved to library")
        }
      } catch {
        DispatchQueue.main.async {
          self.loading = false
          self.alert = error.localizedDescription
        }
      }
    }
  }
  func open(_ item: Entry) {
    showLibrary = false
    load(
      library.folder(item.id).appendingPathComponent("original.wav"), title: item.settings.title,
      entry: item)
  }
  func remove(_ entry: Entry) {
    do {
      try FileManager.default.trashItem(at: library.folder(entry.id), resultingItemURL: nil)
      if editID == entry.id { editID = nil }
      entries = library.list()
    } catch { alert = error.localizedDescription }
  }
  func copyImage() {
    guard let s = active else { return }
    NSPasteboard.general.clearContents()
    NSPasteboard.general.setData(s.png, forType: .png)
    banner = t("Изображение скопировано", "Image copied")
  }
  func sheet() {
    guard let packet = compressed else { return }
    let panel = NSSavePanel()
    panel.nameFieldStringValue = filename + "-sheet.png"
    panel.allowedContentTypes = [.png]
    guard panel.runModal() == .OK, let url = panel.url else { return }
    let symbols = codes
    loading = true
    worker.async {
      do {
        let data = try contactSheet(symbols, original: packet.blob)
        try data.write(to: url, options: .atomic)
        DispatchQueue.main.async {
          self.loading = false
          self.banner = self.t("Лист сохранён", "Sheet saved")
        }
      } catch {
        DispatchQueue.main.async {
          self.loading = false
          self.alert = error.localizedDescription
        }
      }
    }
  }
  func export(_ ext: String) {
    do {
      let suffix = codes.count > 1 ? "-\(part+1)" : ""
      let data: Data
      switch ext {
      case "wav": data = wav(original, rate: rawRate)
      case "svg":
        guard let active else { return }
        data = active.svg
      case "png":
        guard let active else { return }
        data = active.png
      case "all":
        let dir = NSOpenPanel()
        dir.canChooseDirectories = true
        dir.canChooseFiles = false
        dir.canCreateDirectories = true
        guard dir.runModal() == .OK, let url = dir.url else { return }
        let dest = url.appendingPathComponent(filename + "-" + UUID().uuidString.prefix(6))
        try FileManager.default.createDirectory(at: dest, withIntermediateDirectories: false)
        for (i, s) in codes.enumerated() {
          try s.png.write(
            to: dest.appendingPathComponent(String(format: "part-%03d.png", i + 1)),
            options: .atomic)
        }
        NSWorkspace.shared.open(dest)
        return
      default:
        data = try printData(
          codes, cm: cm,
          caption: "\(cfg.name)   ·   \(shortDate(cfg.stamp))   ·   \(clockText(duration))")
        if ext == "print" {
          guard let pdf = PDFDocument(data: data),
            let op = pdf.printOperation(
              for: .shared, scalingMode: .pageScaleNone, autoRotate: false)
          else { throw Problem("PDF") }
          op.run()
          return
        }
      }
      let panel = NSSavePanel()
      panel.nameFieldStringValue =
        filename + ((ext == "png" || ext == "svg") ? suffix : "") + "." + ext
      panel.allowedContentTypes = [UTType(filenameExtension: ext) ?? .data]
      if panel.runModal() == .OK, let url = panel.url { try data.write(to: url, options: .atomic) }
    } catch { alert = error.localizedDescription }
  }
}
