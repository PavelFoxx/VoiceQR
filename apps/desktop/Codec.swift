import AppKit
import Foundation
import PDFKit

struct Settings: Codable, Equatable {
  var title = ""
  var stamp = UInt32(Date().timeIntervalSince1970)
  var mode = 0, profile = 1, colors = 8, version = 0, ecc = 3
  var normalized = false, silence = false, metadata = true, multiple = false
  var start = 0.0, end = 1.0
  var name: String {
    var result = ""
    for letter in title.trimmingCharacters(in: .whitespacesAndNewlines).prefix(24) {
      if letter.unicodeScalars.contains(where: { $0.value < 32 || $0.value == 127 }) { continue }
      if result.utf8.count + letter.utf8.count > 96 { break }
      result.append(letter)
    }
    return result
  }
  var embedded: String { metadata ? name : "" }
  var date: UInt32 { metadata ? stamp : 0 }
  mutating func preset(_ i: Int) {
    profile = i
    switch i {
    case 0:
      colors = 4
      ecc = 5
      version = 0
    case 1:
      colors = 8
      ecc = 3
      version = 0
    case 2:
      colors = 8
      ecc = 1
      version = 32
    default: break
    }
  }
}
struct Plan {
  var rate: Int, version: Int, capacity: Int, header: Int, audio: Int, parts: Int, samples: Int
  var total: Int { audio + header }
  var fits: Bool { total <= capacity || (parts > 1 && parts <= 128) }
  var side: Int { version == 124 ? 512 : version * 4 + 17 }
  var pitch: Int { version > 32 ? 4 : 8 }
  var cm: Double { ceil(Double(side + 8) * 0.85) / 10 }
  var limit: Double { Double(vq_max_samples(Int32(rate), Int32(capacity - header))) / 8000 }
  var fill: Double {
    Double(total + (parts > 1 ? parts * 28 : 0)) / Double(capacity * max(1, parts))
  }
  init(_ cfg: Settings, _ count: Int) {
    let v = cfg.version > 0 ? cfg.version : 32
    func cap(_ index: Int) -> Int {
      Int(vq_capacity(Int32(cfg.colors), Int32(index), Int32(cfg.ecc)))
    }
    let h = Int(vq_header(cfg.embedded, cfg.date))
    let maxBytes = cap(v)
    let r =
      cfg.mode != 0
      ? cfg.mode
      : [3200, 2400, 1600, 1300, 700].first {
        Int(vq_audio_bytes(Int32($0), Int32(count))) + h <= maxBytes
      } ?? 700
    let a = count == 0 ? 0 : Int(vq_audio_bytes(Int32(r), Int32(count)))
    let chosen = cfg.version > 0 || count == 0 ? v : (1...32).first { cap($0) >= h + a } ?? 32
    rate = r
    version = chosen
    capacity = cap(chosen)
    audio = a
    header = h
    samples = count
    parts =
      cfg.multiple && h + a > maxBytes && maxBytes > 28
      ? (h + a + maxBytes - 29) / (maxBytes - 28) : 1
  }
}
struct Sound {
  let source: [Int16], pcm: [Int16], levels: [CGFloat]
  init(_ samples: [Int16], _ cfg: Settings) {
    let a = min(Int(cfg.start * Double(samples.count)), max(0, samples.count - 1))
    let b = min(samples.count, max(a + 1, Int(cfg.end * Double(samples.count))))
    source = Array(samples[a..<b])
    pcm = prepareAudio(source, normalize: cfg.normalized, silence: cfg.silence)
    levels = peaks(source)
  }
}
struct Compressed {
  let blob: [UInt8], decoded: [Int16]
  init(_ cfg: Settings, _ plan: Plan, _ pcm: [Int16], _ en: Bool, cached: URL? = nil) throws {
    if let file = cached {
      let bytes = [UInt8](try Data(contentsOf: file))
      var info = VQInfo()
      guard bytes.count == plan.total, vq_inspect(bytes, Int32(bytes.count), &info) > 0,
        info.samples == pcm.count, info.mode == plan.rate
      else { throw Problem("VQR · CRC") }
      var restored = [Int16](repeating: 0, count: pcm.count)
      guard vq_decode(bytes, Int32(bytes.count), &restored, Int32(pcm.count)) == pcm.count else {
        throw Problem("Codec2 · PCM")
      }
      blob = bytes
      decoded = restored
      return
    }
    var bytes = [UInt8](repeating: 0, count: max(1, plan.total))
    let n = vq_encode(
      pcm, Int32(pcm.count), Int32(plan.rate), cfg.embedded, cfg.date, &bytes, Int32(plan.total))
    guard n > 0 else {
      throw Problem(en ? "Check title length and audio." : "Проверьте длину названия и запись.")
    }
    var restored = [Int16](repeating: 0, count: pcm.count)
    guard vq_decode(bytes, n, &restored, Int32(pcm.count)) == pcm.count else {
      throw Problem("Codec2 · PCM")
    }
    blob = bytes
    decoded = restored
  }
}
struct Symbol {
  let cg: CGImage, png: Data, modules: Int, rgb: [UInt8], packet: [UInt8]
  init(_ payload: [UInt8], _ cfg: Settings, _ plan: Plan, _ en: Bool) throws {
    let width = (plan.side + 8) * plan.pitch
    var px = [UInt8](repeating: 0, count: width * width * 4)
    let w = vq_symbol(
      payload, Int32(payload.count), Int32(cfg.colors), Int32(plan.version), Int32(cfg.ecc), Int32(plan.pitch), &px,
      Int32(width * width * 4))
    let err = Problem(
      en
        ? "Image verification failed. Choose another size or profile."
        : "Код не прошёл обратную проверку. Смените размер или профиль.")
    guard w == width, let provider = CGDataProvider(data: Data(px) as CFData),
      let image = CGImage(
        width: width, height: width, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
        space: CGColorSpace(name: CGColorSpace.sRGB)!,
        bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
        provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent),
      let data = NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:]),
      data.count > 0
    else { throw err }
    try self.init(data, width: width, pitch: plan.pitch)
    if packet != payload { throw err }
  }
  init(_ data: Data, width: Int, pitch: Int) throws {
    let w = Int32(width)
    let err = Problem("PNG · VoiceQR")
    guard let stored = NSBitmapImageRep(data: data)?.cgImage, stored.width == width,
      stored.height == width
    else { throw err }
    var px = [UInt8](repeating: 0, count: width * width * 4)
    let verified = px.withUnsafeMutableBytes { raw -> Bool in
      guard
        let ctx = CGContext(
          data: raw.baseAddress, width: width, height: width, bitsPerComponent: 8,
          bytesPerRow: width * 4,
          space: CGColorSpace(name: CGColorSpace.sRGB)!,
          bitmapInfo: CGImageAlphaInfo.premultipliedLast.rawValue)
      else { return false }
      ctx.draw(stored, in: CGRect(x: 0, y: 0, width: width, height: width))
      return true
    }
    var result = [UInt8](repeating: 0, count: Int(VQ_SYMBOL_LIMIT))
    let n = vq_scan(px, w, w, w * 4, &result, Int32(VQ_SYMBOL_LIMIT))
    guard verified, n > 0 else { throw err }
    packet = Array(result.prefix(Int(n)))
    cg = stored
    png = data
    modules = width / pitch
    var matrix = [UInt8]()
    for y in stride(from: pitch / 2, to: width, by: pitch) {
      for x in stride(from: pitch / 2, to: width, by: pitch) {
        let i = (y * width + x) * 4
        matrix += px[i..<i + 3]
      }
    }
    rgb = matrix
  }
  func runs(_ draw: (Int, Int, Int, Int, Int, Int) -> Void) {
    for y in 0..<modules {
      var x = 0
      while x < modules {
        let i = (y * modules + x) * 3
        var n = 1
        while x + n < modules && rgb[i..<i + 3].elementsEqual(rgb[i + n * 3..<i + n * 3 + 3]) {
          n += 1
        }
        draw(x, y, n, Int(rgb[i]), Int(rgb[i + 1]), Int(rgb[i + 2]))
        x += n
      }
    }
  }
  var svg: Data {
    var str =
      "<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"\(modules*8)\" height=\"\(modules*8)\" viewBox=\"0 0 \(modules) \(modules)\" shape-rendering=\"crispEdges\">"
    runs { x, y, n, r, g, b in
      str +=
        "<rect x=\"\(x)\" y=\"\(y)\" width=\"\(n)\" height=\"1\" fill=\"rgb(\(r),\(g),\(b))\"/>"
    }
    return Data((str + "</svg>").utf8)
  }
}
func savedSymbols(_ folder: URL, _ plan: Plan, _ packet: Compressed) throws -> [Symbol] {
  guard plan.fits else { throw Problem("VQR") }
  let symbols = try (1...plan.parts).map { index in
    let png = try Data(
      contentsOf: folder.appendingPathComponent(String(format: "code-%03d.png", index)))
    return try Symbol(png, width: (plan.side + 8) * plan.pitch, pitch: plan.pitch)
  }
  let bytes = symbols.flatMap { $0.packet }
  if plan.parts == 1 {
    guard bytes == packet.blob else { throw Problem("VQR · CRC") }
  } else {
    var joined = [UInt8](repeating: 0, count: packet.blob.count)
    guard
      vq_join(bytes, Int32(bytes.count), &joined, Int32(packet.blob.count)) == packet.blob.count,
      joined == packet.blob
    else { throw Problem("VQS · CRC") }
  }
  return symbols
}
func makeSymbols(_ compressed: Compressed, _ cfg: Settings, _ plan: Plan, _ en: Bool) throws
  -> [Symbol]
{
  guard plan.fits else { throw Problem(en ? "Message too long" : "Запись не помещается") }
  let id = UInt64.random(in: 1...UInt64.max)
  return try (0..<plan.parts).map { index in
    var packet = compressed.blob
    if plan.parts > 1 {
      var part = [UInt8](repeating: 0, count: plan.capacity)
      let n = vq_split(
        packet, Int32(packet.count), id, Int32(index), Int32(plan.capacity), &part,
        Int32(plan.capacity))
      guard n > 0 else { throw Problem("VQS \(n)") }
      packet = Array(part.prefix(Int(n)))
    }
    return try Symbol(packet, cfg, plan, en)
  }
}
func printData(_ symbols: [Symbol], cm: Double, caption: String) throws -> Data {
  var page = CGRect(x: 0, y: 0, width: 21 * 72 / 2.54, height: 29.7 * 72 / 2.54)
  let data = NSMutableData()
  guard let consumer = CGDataConsumer(data: data),
    let pdf = CGContext(consumer: consumer, mediaBox: &page, nil)
  else { throw Problem("PDF") }
  for (index, symbol) in symbols.enumerated() {
    pdf.beginPDFPage(nil)
    let side = cm * 72 / 2.54
    let pitch = side / Double(symbol.modules)
    let left = (page.width - side) / 2
    let bottom = (page.height - side) / 2
    pdf.setShouldAntialias(false)
    pdf.setFillColor(gray: 1, alpha: 1)
    pdf.fill(page)
    symbol.runs { x, y, n, r, g, b in
      pdf.setFillColor(
        red: CGFloat(r) / 255, green: CGFloat(g) / 255, blue: CGFloat(b) / 255, alpha: 1)
      pdf.fill(
        CGRect(
          x: left + Double(x) * pitch, y: bottom + Double(symbol.modules - y - 1) * pitch,
          width: Double(n) * pitch, height: pitch))
    }
    pdf.setShouldAntialias(true)
    NSGraphicsContext.saveGraphicsState()
    NSGraphicsContext.current = NSGraphicsContext(cgContext: pdf, flipped: false)
    let text = caption + (symbols.count > 1 ? "   ·   \(index+1)/\(symbols.count)" : "")
    let style = NSMutableParagraphStyle()
    style.alignment = .center
    (text as NSString).draw(
      in: NSRect(x: 24, y: bottom - 56, width: page.width - 48, height: 40),
      withAttributes: [
        .font: NSFont.systemFont(ofSize: 13, weight: .medium), .foregroundColor: NSColor.black,
        .paragraphStyle: style,
      ])
    NSGraphicsContext.restoreGraphicsState()
    pdf.endPDFPage()
  }
  pdf.closePDF()
  return data as Data
}

// Experimental export only. A 2–4 wide contact sheet remains within the
// decoder's pixel budget, with integer pixels and a quiet zone per symbol.
func contactSheet(_ codes: [Symbol], original: [UInt8]) throws -> Data {
  var count: Int32 = 0
  var pitch: Int32 = 0
  guard vq_sheet_layout(Int32(codes.count), &count, &pitch) > 0 else { throw Problem("VQS · 2–16") }
  let cell = Int(pitch)
  let columns = Int(count)
  let tile = codes[0].modules * cell
  let width = columns * tile
  var buffer = [UInt8](repeating: 255, count: width * width * 4)
  for (index, code) in codes.enumerated() {
    guard code.modules * cell == tile else { throw Problem("VQS") }
    let ox = (index % columns) * tile
    let oy = (index / columns) * tile
    code.runs { x, y, n, r, g, b in
      for j in 0..<cell {
        var i = ((oy + y * cell + j) * width + ox + x * cell) * 4
        for _ in 0..<(n * cell) {
          buffer[i] = UInt8(r)
          buffer[i + 1] = UInt8(g)
          buffer[i + 2] = UInt8(b)
          i += 4
        }
      }
    }
  }
  var out = [UInt8](repeating: 0, count: 262144)
  let w = Int32(width)
  guard vq_scan_document(buffer, w, w, w * 4, &out, 262144) == original.count,
    out.prefix(original.count).elementsEqual(original),
    let provider = CGDataProvider(data: Data(buffer) as CFData),
    let image = CGImage(
      width: width, height: width, bitsPerComponent: 8, bitsPerPixel: 32, bytesPerRow: width * 4,
      space: CGColorSpace(name: CGColorSpace.sRGB)!,
      bitmapInfo: CGBitmapInfo(rawValue: CGImageAlphaInfo.noneSkipLast.rawValue),
      provider: provider, decode: nil, shouldInterpolate: false, intent: .defaultIntent),
    let data = NSBitmapImageRep(cgImage: image).representation(using: .png, properties: [:])
  else { throw Problem("VQS · PNG") }
  return data
}
