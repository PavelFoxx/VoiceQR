#include "codec2.h"
#include "opus_audio.h"
#include "voiceqr.h"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <vector>
#include <interf_dec.h>
#include <interf_enc.h>
extern "C" {
#include "jabcode.h"
#include "capture.h"
int jabByteCapacity(int, int, int);
int decodeMaster(jab_bitmap *, jab_decoded_symbol *);
jab_data *decodeData(jab_data *);
}
jab_data *paperCode(jab_bitmap *);
using byte = uint8_t;
using Bytes = std::vector<byte>;
static std::mutex guard;
template <class T> using Owned = std::unique_ptr<T, decltype(&free)>;
template <class T> static Owned<T> alloc(int bytes) {
  return Owned<T>((T *)calloc(1, sizeof(T) + bytes), free);
}
extern "C" int vq_capacity(int c, int v, int e) {
  if ((c != 4 && c != 8 && c != 16 && c != 32 && c != 64 &&
       c != 128 && c != 256) || v < 1 || v > JAB_MAX_VERSION ||
      e < 1 || e > 10)
    return 0;
  return jabByteCapacity(c, v, e);
}
extern "C" int vq_symbol(const byte *src, int n, int c, int v, int e, int scale,
                         byte *out, int size) {
  if (!src || !out || n < 1 || n > vq_capacity(c, v, e) || scale < 1 ||
      scale > 16)
    return -1;
  std::lock_guard<std::mutex> lock(guard);
  int w = (VERSION2SIZE(v) + 8) * scale;
  if (size < w * w * 4)
    return -1;
  auto d = alloc<jab_data>(n);
  std::unique_ptr<jab_encode, decltype(&destroyEncode)> enc(createEncode(c, 1),
                                                            destroyEncode);
  if (!d || !enc)
    return -2;
  d->length = n;
  memcpy(d->data, src, n);
  enc->symbol_versions[0] = {v, v};
  enc->symbol_ecc_levels[0] = e;
  enc->module_size = scale;
  if (generateJABCode(enc.get(), d.get()) != 0 || !enc->bitmap)
    return -2;
  int side = w - 8 * scale;
  if (enc->bitmap->width != side || enc->bitmap->height != side)
    return -2;
  memset(out, 255, w * w * 4);
  for (int y = 0; y < side; y++)
    memcpy(out + ((y + scale * 4) * w + scale * 4) * 4,
           enc->bitmap->pixel + y * side * 4, side * 4);
  return w;
}
// Exact exported PNGs need no finder localization. Infer pitch from quiet
// zone and verify that pixels actually form a grid before calling libjabcode.
static int grid(const byte *rgba, int w, int stride, byte *out, int size) {
  for (int version = 1; version <= JAB_MAX_VERSION; version++) {
    int n = VERSION2SIZE(version);
    if (w % (n + 8))
      continue;
    int pitch = w / (n + 8);
    if (pitch < 2 || pitch > 16)
      continue;
    auto at = [&](int x, int y) { return rgba + stride * y + x * 4; };
    int y = 4 * pitch + pitch / 2;
    bool valid = true;
    for (int x = 0; x < w; x++) {
      auto p = at(x, y);
      if (x < 4 * pitch && (p[0] != 255 || p[1] != 255 || p[2] != 255)) {
        valid = false;
        break;
      }
      if (x % pitch && memcmp(p - 4, p, 3)) {
        valid = false;
        break;
      }
    }
    if (!valid)
      continue;
    auto m = alloc<jab_bitmap>(n * n * 4);
    if (!m)
      return 0;
    m->width = m->height = n;
    m->channel_count = 4;
    m->bits_per_channel = 8;
    m->bits_per_pixel = 32;
    bool colored = false;
    for (int j = 0; j < n; j++)
      for (int i = 0; i < n; i++) {
        auto p = at(y + i * pitch, y + j * pitch);
        if (p[0] != p[1] || p[1] != p[2])
          colored = true;
        memcpy(m->pixel + 4 * (j * n + i), p, 4);
      }
    if (!colored)
      continue;
    jab_decoded_symbol sym{};
    sym.side_size = {n, n};
    bool success = decodeMaster(m.get(), &sym) == JAB_SUCCESS;
    Owned<jab_data> d(success && sym.data ? decodeData(sym.data) : nullptr,
                      free);
    free(sym.data);
    free(sym.palette);
    if (d && d->length > 0 && d->length <= size) {
      memcpy(out, d->data, d->length);
      return d->length;
    }
  }
  return 0;
}
static int scanPixels(const byte *rgba, int w, int h, int stride, byte *out,
                       int size) {
  if (!rgba || !out || w < 60 || h < 60 || w > 4096 || h > 4096 ||
      w * h > 8000000 || stride < w * 4 || stride > 32768)
    return -3;
  if (!jabInFrame() && w == h) {
    int found = grid(rgba, w, stride, out, size);
    if (found > 0)
      return found;
  }
  auto bm = alloc<jab_bitmap>(w * h * 4);
  if (!bm)
    return -2;
  bm->width = w;
  bm->height = h;
  bm->channel_count = 4;
  bm->bits_per_channel = 8;
  bm->bits_per_pixel = 32;
  for (int y = 0; y < h; y++)
    memcpy(bm->pixel + y * w * 4, rgba + y * stride, w * 4);
  int status = 0;
  jab_decoded_symbol symbol{};
  Owned<jab_data> d(paperCode(bm.get()), free);
  // A registered dense frame already has a valid header. Prefer
  // new camera evidence over a second pass on the same exposure.
  if (!d && (!jabAccumulated() || jabAccumulated() == 5))
    d.reset(decodeJABCodeEx(bm.get(), NORMAL_DECODE, &status, &symbol, 1));
  if (!d || d->length <= 0 || d->length > size)
    return status == 1 ? -4 : -5;
  memcpy(out, d->data, d->length);
  return d->length;
}

extern "C" int vq_scan(const byte *rgba, int w, int h, int stride, byte *out, int size) {
  std::lock_guard<std::mutex> lock(guard);
  return scanPixels(rgba,w,h,stride,out,size);
}

extern "C" int vq_scan_frame(const byte *rgba, int w, int h, int stride,
                             byte *out, int size, long long stream) {
  std::lock_guard<std::mutex> lock(guard);
  using namespace std::chrono;
  jabStartFrame(stream, duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
  int result = scanPixels(rgba,w,h,stride,out,size);
  if (result < 0 && jabAccumulated()) result = VQ_ACCUMULATING;
  jabFinishFrame(result > 0);
  return result;
}

namespace {
enum VqrCodec : byte { Codec2 = 1, AmrNb = 2 };
struct Frame {
  int mode, bits, samples;
  VqrCodec codec = Codec2;
  int delay = 0;

  int rate() const { return bits * 8000 / samples; }
  int packedBits(int count) const {
    return ((count + delay + samples - 1) / samples) * bits;
  }
  int limit() const { return codec == AmrNb ? VQ_AMR_LIMIT : VQ_LIMIT; }
};
using C2 = std::unique_ptr<CODEC2, decltype(&codec2_destroy)>;
const std::vector<Frame> &formats() {
  static const auto frames = [] {
    const int ids[] = {CODEC2_MODE_700C, CODEC2_MODE_1300, CODEC2_MODE_1600,
                       CODEC2_MODE_2400, CODEC2_MODE_3200};
    // AMR-NB speech bits in RFC 4867 order. The 5 ms encoder lookahead
    // is flushed at end of stream and skipped on playback.
    std::vector<Frame> result = {
        {MR475, 95, 160, AmrNb, 40}, {MR515, 103, 160, AmrNb, 40},
        {MR59, 118, 160, AmrNb, 40}, {MR67, 134, 160, AmrNb, 40},
        {MR74, 148, 160, AmrNb, 40}};
    for (int id : ids) {
      C2 c(codec2_create(id), codec2_destroy);
      if (c)
        result.push_back({id, codec2_bits_per_frame(c.get()),
                          codec2_samples_per_frame(c.get())});
    }
    return result;
  }();
  return frames;
}
Frame frame(int bitrate) {
  for (auto f : formats())
    if (f.rate() == bitrate)
      return f;
  return {-1, 0, 0};
}
uint32_t read32(const byte *p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24);
}
void put32(byte *p, uint32_t x) {
  for (int i = 0; i < 4; i++)
    p[i] = x >> (8 * i);
}
uint32_t checksum(const byte *data, int n, int skip) {
  uint32_t x = ~0u;
  for (int i = 0; i < n; i++) {
    if (i >= skip && i < skip + 4)
      continue;
    x ^= data[i];
    for (int j = 0; j < 8; j++)
      x = (x >> 1) ^ ((0u - (x & 1)) & 0xedb88320u);
  }
  return ~x;
}
bool textOK(const byte *p, int n) {
  for (int i = 0; i < n;) {
    unsigned x = p[i++];
    if (x < 32 || x == 127)
      return false;
    if (x < 128)
      continue;
    if (x < 194 || x > 244)
      return false;
    int k = x < 224 ? 1 : x < 240 ? 2 : 3;
    if (i + k > n)
      return false;
    if ((x == 224 && p[i] < 160) || (x == 237 && p[i] >= 160) ||
        (x == 240 && p[i] < 144) || (x == 244 && p[i] >= 144))
      return false;
    while (k--)
      if ((p[i++] & 192) != 128)
        return false;
  }
  return true;
}
void copyBits(byte *dest, int offset, const byte *src, int start, int bits) {
  for (int i = 0; i < bits; i++) {
    if (src[(start + i) / 8] & (128 >> ((start + i) % 8)))
      dest[(offset + i) / 8] |= 128 >> ((offset + i) % 8);
  }
}
} // namespace
extern "C" int vq_header(const char *title, uint32_t timestamp) {
  int len = title ? strnlen(title, 97) : 0;
  if (len > 96 || !textOK((const byte *)title, len))
    return VQ_SIZE;
  return 19 + ((len || timestamp) ? 1 : 0) + (timestamp ? 6 : 0) +
         (len ? len + 2 : 0);
}
extern "C" int vq_audio_bytes(int rate, int count) {
  if (voiceopus::valid(rate))
    return voiceopus::audioBytes(rate, count);
  auto f = frame(rate);
  if (f.mode < 0 || count <= 0 || count > VQ_SAMPLES)
    return VQ_SIZE;
  return (f.packedBits(count) + 7) / 8;
}
extern "C" int vq_max_samples(int rate, int budget) {
  if (voiceopus::valid(rate))
    return voiceopus::maxCount(rate, budget);
  auto f = frame(rate);
  if (f.mode < 0 || budget <= 0)
    return 0;
  return (int)std::clamp<int64_t>(
      (int64_t)budget * 8 / f.bits * f.samples - f.delay, 0, VQ_SAMPLES);
}
extern "C" int vq_encode(const int16_t *pcm, int count, int rate,
                         const char *title, uint32_t timestamp, byte *out,
                         int cap) {
  if (voiceopus::valid(rate))
    return voiceopus::encode(pcm, count, rate, title, timestamp, out, cap);
  int h = vq_header(title, timestamp), a = vq_audio_bytes(rate, count);
  auto f = frame(rate);
  if (!pcm || !out || a < 0 || h < 0 || a + h > cap || a + h > f.limit())
    return VQ_SIZE;
  std::lock_guard<std::mutex> lock(guard);
  C2 c(f.codec == Codec2 ? codec2_create(f.mode) : nullptr, codec2_destroy);
  std::unique_ptr<void, decltype(&Encoder_Interface_exit)> amr(
      f.codec == AmrNb ? Encoder_Interface_init(0) : nullptr,
      Encoder_Interface_exit);
  if (!c && !amr)
    return VQ_CODEC;
  memset(out, 0, h + a);
  memcpy(out, "VQR", 3);
  out[3] = 1;
  out[4] = f.codec;
  out[5] = f.mode;
  out[6] = h > 19;
  put32(out + 7, count);
  put32(out + 11, a);
  if (h > 19) {
    out[19] = h - 20;
    byte *p = out + 20;
    if (timestamp) {
      *p++ = 1;
      *p++ = 4;
      put32(p, timestamp);
      p += 4;
    }
    if (title && *title) {
      int len = strlen(title);
      *p++ = 2;
      *p++ = len;
      memcpy(p, title, len);
    }
  }
  std::vector<int16_t> buf(f.samples);
  std::array<byte, 32> bits{};
  for (int i = 0, b = 0; i < count + f.delay; i += f.samples, b += f.bits) {
    std::fill(buf.begin(), buf.end(), 0);
    if (i < count)
      std::copy_n(pcm + i, std::min(f.samples, count - i), buf.data());
    if (amr) {
      // DTX off. All frames have the same type and quality flag, so the
      // file header replaces the per-frame ToC byte and padding.
      int n = Encoder_Interface_Encode(amr.get(), static_cast<Mode>(f.mode),
                                       buf.data(), bits.data(), 0);
      if (n != 1 + (f.bits + 7) / 8 || bits[0] != (f.mode << 3 | 4))
        return VQ_CODEC;
      copyBits(out + h, b, bits.data(), 8, f.bits);
    } else {
      codec2_encode(c.get(), bits.data(), buf.data());
      copyBits(out + h, b, bits.data(), 0, f.bits);
    }
  }
  put32(out + 15, checksum(out, h + a, 15));
  return h + a;
}
extern "C" int vq_sample_rate(const byte *p, int n) {
  return p && n >= 4 && !memcmp(p, "OggS", 4) ? voiceopus::rate : 8000;
}
extern "C" int vq_sample_count(const byte *p, int n) {
  VQInfo info{};
  int r = vq_inspect(p, n, &info);
  return r < 0 ? r : info.samples;
}
extern "C" int vq_inspect(const byte *p, int n, VQInfo *info) {
  if (vq_sample_rate(p, n) == voiceopus::rate)
    return voiceopus::read(p, n, info);
  if (!p || n < 4 || memcmp(p, "VQR", 3))
    return VQ_FORMAT;
  if (p[3] != 1)
    return VQ_VERSION;
  if (n < 19 || n > VQ_AMR_LIMIT)
    return VQ_CORRUPT;
  if (p[6] > 1)
    return VQ_VERSION;
  VQInfo x{};
  const auto &all = formats();
  auto entry = std::find_if(all.begin(), all.end(), [p](const Frame &f) {
    return f.codec == p[4] && f.mode == p[5];
  });
  if (entry == all.end())
    return VQ_CODEC;
  auto f = *entry;
  if (n > f.limit())
    return VQ_CORRUPT;
  x.mode = f.rate();
  uint32_t count = read32(p + 7), a = read32(p + 11);
  if (count == 0 || count > VQ_SAMPLES || a != vq_audio_bytes(x.mode, count))
    return VQ_CORRUPT;
  int h = 19;
  if (p[6]) {
    if (n < 20 || (h = 20 + p[19]) > n)
      return VQ_CORRUPT;
    for (int i = 20; i < h;) {
      if (i + 2 > h)
        return VQ_CORRUPT;
      int type = p[i++], len = p[i++];
      if (i + len > h)
        return VQ_CORRUPT;
      if (type == 1) {
        if (len != 4 || x.timestamp || !read32(p + i))
          return VQ_CORRUPT;
        x.timestamp = read32(p + i);
      } else if (type == 2) {
        if (!len || len > 96 || x.title[0] || !textOK(p + i, len))
          return VQ_CORRUPT;
        memcpy(x.title, p + i, len);
      }
      i += len;
    }
  }
  if (n != h + a || checksum(p, n, 15) != read32(p + 15))
    return VQ_CORRUPT;
  int pad = a * 8 - f.packedBits(count);
  if (p[n - 1] & ((1 << pad) - 1))
    return VQ_CORRUPT;
  x.samples = count;
  x.bytes = n;
  x.header = h;
  if (info)
    *info = x;
  return n;
}
extern "C" int vq_decode(const byte *p, int n, int16_t *pcm, int cap) {
  if (vq_sample_rate(p, n) == voiceopus::rate)
    return pcm ? voiceopus::read(p, n, nullptr, pcm, cap) : VQ_SIZE;
  VQInfo info{};
  int r = vq_inspect(p, n, &info);
  if (r < 0)
    return r;
  if (!pcm || cap < info.samples)
    return VQ_SIZE;
  auto f = frame(info.mode);
  std::lock_guard<std::mutex> lock(guard);
  C2 c(f.codec == Codec2 ? codec2_create(f.mode) : nullptr, codec2_destroy);
  std::unique_ptr<void, decltype(&Decoder_Interface_exit)> amr(
      f.codec == AmrNb ? Decoder_Interface_init() : nullptr,
      Decoder_Interface_exit);
  if (!c && !amr)
    return VQ_CODEC;
  std::vector<int16_t> buf(f.samples);
  for (int i = -f.delay, b = 0; i < info.samples; i += f.samples, b += f.bits) {
    std::array<byte, 32> bits{};
    copyBits(bits.data(), amr ? 8 : 0, p + info.header, b, f.bits);
    if (amr) {
      bits[0] = (f.mode << 3) | 4;
      Decoder_Interface_Decode(amr.get(), bits.data(), buf.data(), 0);
    } else {
      codec2_decode(c.get(), buf.data(), bits.data());
    }
    int start = std::max(i, 0), end = std::min(i + f.samples, info.samples);
    std::copy_n(buf.data() + (start - i), end - start, pcm + start);
  }
  return info.samples;
}

// A sequence wraps a validated VQR or Ogg Opus file, preserving frame boundaries
// and predictor state. The outer CRC protects both order and segment bytes.
static uint32_t fileChecksum(const byte *p, int n) {
  return vq_sample_rate(p, n) == voiceopus::rate ? checksum(p, n, n) : read32(p + 15);
}
extern "C" int vq_split(const byte *data, int n, uint64_t id, int index,
                        int size, byte *out, int cap) {
  if (!out || !id || size <= 28 || size > VQ_SYMBOL_LIMIT || size > cap ||
      vq_inspect(data, n, nullptr) < 0)
    return VQ_SIZE;
  int chunk = size - 28, count = (n + chunk - 1) / chunk;
  if (count < 2 || count > VQ_MAX_PARTS || index < 0 || index >= count)
    return VQ_SIZE;
  int len = std::min(chunk, n - index * chunk);
  memcpy(out, "VQS", 3);
  // VQS2 borrows the unused most significant byte of the file
  // length for the high bits of the piece length. All parts use one version.
  out[3] = chunk > 65535 ? 2 : 1;
  put32(out + 4, id);
  put32(out + 8, id >> 32);
  out[12] = index;
  out[13] = count;
  out[14] = len;
  out[15] = len >> 8;
  put32(out + 16, n);
  if (out[3] == 2) out[19] = len >> 16;
  put32(out + 20, fileChecksum(data, n));
  memcpy(out + 28, data + index * chunk, len);
  put32(out + 24, checksum(out, 28 + len, 24));
  return len + 28;
}
static int partLength(const byte *p) {
  return p[14] + 256*p[15] + (p[3] == 2 ? 65536*p[19] : 0);
}
static uint32_t fileLength(const byte *p) {
  return read32(p + 16) & (p[3] == 2 ? 0x00ffffffu : 0xffffffffu);
}
extern "C" int vq_piece(const byte *p, int n, VQPiece *piece) {
  if (!p || n < 4 || memcmp(p, "VQS", 3))
    return VQ_FORMAT;
  if (p[3] != 1 && p[3] != 2)
    return VQ_VERSION;
  if (n <= 28 || n > VQ_SYMBOL_LIMIT || p[12] >= p[13] || p[13] < 2 ||
      p[13] > VQ_MAX_PARTS || fileLength(p) > VQ_OPUS_LIMIT ||
      fileLength(p) < 19 || n != 28 + partLength(p) ||
      read32(p + 24) != checksum(p, n, 24))
    return VQ_CORRUPT;
  uint64_t id = read32(p + 4) | (uint64_t(read32(p + 8)) << 32);
  if (!id)
    return VQ_CORRUPT;
  if (piece)
    *piece = {id, p[12], p[13], n};
  return n;
}
extern "C" int vq_join(const byte *parts, int n, byte *out, int cap) {
  if (!parts || !out || n < 29 || n > VQ_OPUS_LIMIT + 28 * VQ_MAX_PARTS)
    return VQ_SIZE;
  int at = 0, used = 0;
  for (int i = 0; i < parts[13]; i++) {
    const byte *p = parts + at;
    if (n - at < 29)
      return VQ_CORRUPT;
    int len = partLength(p);
    if (len + 28 > n - at || used + len > cap ||
        vq_piece(p, len + 28, nullptr) < 0 || p[12] != i ||
        p[13] != parts[13] || memcmp(p + 4, parts + 4, 8) ||
        p[3] != parts[3] || fileLength(p) != fileLength(parts) ||
        memcmp(p + 20, parts + 20, 4))
      return VQ_CORRUPT;
    memcpy(out + used, p + 28, len);
    used += len;
    at += len + 28;
  }
  if (at != n || used != fileLength(parts) || used < 19 ||
      read32(parts + 20) != fileChecksum(out, used))
    return VQ_CORRUPT;
  return vq_inspect(out, used, nullptr);
}
