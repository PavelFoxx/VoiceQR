import AVFoundation
import AppKit

@main struct StudioChecks {
  static func main() throws {
    _ = NSApplication.shared
    let root = URL(fileURLWithPath: FileManager.default.currentDirectoryPath)
    let temp = root.appendingPathComponent(".work/mac-test-\(UUID().uuidString)")
    defer { try? FileManager.default.removeItem(at: temp) }
    let lib = Library(temp)
    for file in [
      "tests/fixtures/hello.wav", ".work/sample.m4a", ".work/sample.mp3",
      "tests/fixtures/story.wav",
    ] {
      let raw = try readAudio(root.appendingPathComponent(file), en: false)
      var cfg = Settings()
      cfg.stamp = 1_797_970_000
      cfg.title = "Голос на бумаге"
      cfg.mode = file.contains("story") ? 700 : 1300
      let sound = Sound(raw, cfg)
      let plan = Plan(cfg, sound.pcm.count)
      let compressed = try Compressed(cfg, plan, sound.pcm, false)
      let codes = try makeSymbols(compressed, cfg, plan, false)
      let player = try AVAudioPlayer(data: wav(compressed.decoded, rate: 8000))
      precondition(abs(player.duration - Double(sound.pcm.count) / 8000) < 0.001)
      let id = UUID()
      let entry = Entry(
        id: id, settings: cfg, seconds: player.duration, rate: plan.rate, version: plan.version,
        parts: 1, cm: 12)
      try lib.save(entry, raw, compressed, codes)
      try lib.save(entry, raw, compressed, codes)
      precondition(lib.list().contains { $0.id == id })
      let old = try Compressed(
        cfg, plan, sound.pcm, false, cached: lib.folder(id).appendingPathComponent("audio.vqr"))
      let loaded = try savedSymbols(lib.folder(id), plan, old)
      precondition(loaded.first?.png == codes.first?.png)
      let saved = try readAudio(lib.folder(id).appendingPathComponent("original.wav"), en: false)
      precondition(raw == saved)
      print(file, raw.count, sound.pcm.count, player.duration, codes[0].png.count)
      if file.contains("story") {
        precondition(sound.pcm.count == 240000)
        try codes[0].png.write(to: root.appendingPathComponent("tests/fixtures/studio.png"))
        try Data(compressed.blob).write(
          to: root.appendingPathComponent("tests/fixtures/studio.vqr"))
        try codes[0].svg.write(to: root.appendingPathComponent(".work/test.svg"))
        try printData(codes, cm: 12, caption: cfg.title).write(
          to: root.appendingPathComponent(".work/test.pdf"))
        cfg.multiple = true
        cfg.mode = 3200
        cfg.normalized = true
        cfg.start = 0.1
        cfg.end = 0.9
        let trimmed = Sound(raw, cfg)
        let split = Plan(cfg, trimmed.pcm.count)
        precondition(trimmed.pcm.count == 192000 && split.parts == 3)
        let packet = try Compressed(cfg, split, trimmed.pcm, false)
        let series = try makeSymbols(packet, cfg, split, false)
        try contactSheet(series, original: packet.blob).write(
          to: root.appendingPathComponent("tests/fixtures/sheet.png"))
        var long = cfg
        long.mode = 700
        long.preset(2)
        let extended = Array(repeating: sound.pcm, count: 4).flatMap { $0 }
        let longPlan = Plan(long, extended.count)
        let twoMinutes = try Compressed(long, longPlan, extended, false)
        let tiles = try makeSymbols(twoMinutes, long, longPlan, false)
        try contactSheet(tiles, original: twoMinutes.blob).write(
          to: root.appendingPathComponent("tests/fixtures/two-minutes.png"))
        for (i, symbol) in series.enumerated() {
          try symbol.png.write(to: root.appendingPathComponent("tests/fixtures/part-\(i+1).png"))
        }
      }
    }
    print("Studio OK")
  }
}
