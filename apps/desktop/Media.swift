import AVFoundation
import Accelerate
import Foundation

struct Problem: LocalizedError {
  let errorDescription: String?
  init(_ value: String) { errorDescription = value }
}
let rawRate = 48000
let maxRaw = rawRate * 600
let audioSettings: [String: Any] = [
  AVFormatIDKey: kAudioFormatLinearPCM, AVSampleRateKey: rawRate,
  AVNumberOfChannelsKey: 1, AVLinearPCMBitDepthKey: 16,
  AVLinearPCMIsFloatKey: false, AVLinearPCMIsBigEndianKey: false,
  AVLinearPCMIsNonInterleaved: false,
]
func wav(_ samples: [Int16], rate: Int) -> Data {
  var d = Data()
  func tag(_ s: String) { d.append(contentsOf: s.utf8) }
  func num(_ i: Int, _ count: Int = 4) {
    for j in 0..<count { d.append(UInt8(truncatingIfNeeded: i >> (j * 8))) }
  }
  tag("RIFF")
  num(samples.count * 2 + 36)
  tag("WAVEfmt ")
  num(16)
  num(1, 2)
  num(1, 2)
  num(rate)
  num(rate * 2)
  num(2, 2)
  num(16, 2)
  tag("data")
  num(samples.count * 2)
  samples.withUnsafeBytes { d.append(contentsOf: $0) }
  return d
}
func extract(_ buffer: CMSampleBuffer) -> [Int16] {
  guard let fmt = CMSampleBufferGetFormatDescription(buffer),
    let desc = CMAudioFormatDescriptionGetStreamBasicDescription(fmt)?.pointee,
    desc.mSampleRate == Double(rawRate), desc.mBytesPerFrame == 2, desc.mChannelsPerFrame == 1,
    let block = CMSampleBufferGetDataBuffer(buffer)
  else { return [] }
  let length = CMBlockBufferGetDataLength(block)
  var samples = [Int16](repeating: 0, count: length / 2)
  guard length > 0, length % 2 == 0 else { return [] }
  let res = samples.withUnsafeMutableBytes {
    CMBlockBufferCopyDataBytes(block, atOffset: 0, dataLength: length, destination: $0.baseAddress!)
  }
  return res == noErr ? samples : []
}
func readAudio(_ url: URL, en: Bool) throws -> [Int16] {
  let asset = AVURLAsset(url: url)
  let err = Problem(en ? "No readable audio track." : "Не удалось прочитать звуковую дорожку.")
  guard let track = asset.tracks(withMediaType: .audio).first else { throw err }
  let reader = try AVAssetReader(asset: asset)
  let output = AVAssetReaderTrackOutput(track: track, outputSettings: audioSettings)
  guard reader.canAdd(output) else { throw err }
  reader.add(output)
  guard reader.startReading() else { throw reader.error ?? err }
  var samples = [Int16]()
  while let b = output.copyNextSampleBuffer() {
    let part = extract(b)
    if part.isEmpty { throw err }
    samples += part
    if samples.count > maxRaw {
      reader.cancelReading()
      throw Problem(en ? "Import up to 10 minutes." : "Импортируйте запись до 10 минут.")
    }
  }
  guard !samples.isEmpty, reader.status == .completed else { throw reader.error ?? err }
  // AVAssetReader can leave a short converter tail off an upsampled track.
  // Match its time range within 25 ms only, never trusting long declared sizes.
  let seconds = track.timeRange.duration.seconds
  if seconds.isFinite, seconds > 0, seconds <= 600 {
    let expected = Int((seconds * Double(rawRate)).rounded())
    if expected > 0 && abs(samples.count - expected) < 1200 {
      if samples.count > expected {
        samples.removeLast(samples.count - expected)
      } else {
        samples += [Int16](repeating: 0, count: expected - samples.count)
      }
    }
  }
  return samples
}
// 97-tap windowed sinc low pass before 6:1 decimation.
private let taps: [Float] = {
  let t = (-48...48).map { k -> Double in
    let x = Double(k) * Double.pi
    return k == 0 ? 0.15 : sin(x * 0.15) / x * (0.54 + 0.46 * cos(x / 48))
  }
  let sum = t.reduce(0, +)
  return t.map { Float($0 / sum) }
}()
func prepareAudio(_ source: [Int16], normalize: Bool, silence: Bool) -> [Int16] {
  guard !source.isEmpty else { return [] }
  let zero = [Float](repeating: 0, count: 48)
  let input = zero + source.map { Float($0) } + zero
  var mono = [Float](repeating: 0, count: (source.count + 5) / 6)
  vDSP_desamp(input, 6, taps, &mono, vDSP_Length(mono.count), vDSP_Length(taps.count))
  if silence {
    var kept = [Float]()
    var start = 0
    for offset in stride(from: 0, to: mono.count, by: 160) {
      let end = min(offset + 160, mono.count)
      if mono[offset..<end].contains(where: { abs($0) > 350 }) {
        if offset - start > 2800 {
          kept += mono[start..<(start + 640)]
          start = offset - 640
        }
        kept += mono[start..<end]
        start = end
      }
    }
    kept += mono[start..<min(start + 640, mono.count)]
    mono = kept
  }
  let peak = mono.reduce(Float(1)) { max($0, abs($1)) }
  let gain: Float = normalize ? min(16, 29200 / peak) : 1
  return mono.map { Int16(clamping: Int(($0 * gain).rounded())) }
}
func peaks(_ samples: [Int16], bins: Int = 154) -> [CGFloat] {
  guard !samples.isEmpty else { return [] }
  let n = min(bins, samples.count)
  return (0..<n).map { i in
    let a = i * samples.count / n
    let b = (i + 1) * samples.count / n
    let peak = samples[a..<b].reduce(0) { max($0, abs(Int($1))) }
    return CGFloat(pow(Double(peak) / 32768, 0.65))
  }
}
final class Recorder: NSObject, AVCaptureAudioDataOutputSampleBufferDelegate {
  private let queue = DispatchQueue(label: "voiceqr.capture")
  private var session: AVCaptureSession?
  private var paused = false, samples = [Int16](), next = 0
  var onMeter: ((Int, [CGFloat]) -> Void)?
  var onEnd: (([Int16]) -> Void)?
  var onError: ((String) -> Void)?
  func start(_ device: AVCaptureDevice, en: Bool) {
    AVCaptureDevice.requestAccess(for: .audio) { ok in
      self.queue.async {
        do {
          guard ok else {
            throw Problem(
              en
                ? "Allow microphone access in System Settings → Privacy & Security."
                : "Разрешите микрофон в Настройках системы → Конфиденциальность и безопасность.")
          }
          let s = AVCaptureSession()
          let output = AVCaptureAudioDataOutput()
          let input = try AVCaptureDeviceInput(device: device)
          guard s.canAddInput(input) else { throw Problem(device.localizedName) }
          s.addInput(input)
          guard s.canAddOutput(output) else { throw Problem(device.localizedName) }
          s.addOutput(output)
          output.audioSettings = audioSettings
          output.setSampleBufferDelegate(self, queue: self.queue)
          self.samples = []
          self.next = 0
          self.session = s
          self.paused = false
          s.startRunning()
          guard s.isRunning else {
            self.session = nil
            throw Problem(device.localizedName)
          }
        } catch { DispatchQueue.main.async { self.onError?(error.localizedDescription) } }
      }
    }
  }
  func pause(_ value: Bool) { queue.async { self.paused = value } }
  func stop() { queue.async { self.finish() } }
  private func finish() {
    guard let s = session else { return }
    session = nil
    s.stopRunning()
    let captured = samples
    samples = []
    DispatchQueue.main.async { self.onEnd?(captured) }
  }
  func captureOutput(
    _ output: AVCaptureOutput, didOutput b: CMSampleBuffer, from connection: AVCaptureConnection
  ) {
    guard session != nil, !paused else { return }
    let part = extract(b)
    if part.isEmpty {
      finish()
      return
    }
    samples += part.prefix(maxRaw - samples.count)
    let n = samples.count
    if n > next {
      next = n + 4800
      let meter = peaks(Array(samples.suffix(3 * rawRate)))
      DispatchQueue.main.async { self.onMeter?(n, meter) }
    }
    if n >= maxRaw { finish() }
  }
}
