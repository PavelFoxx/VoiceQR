#include "opus_audio.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <memory>
#include <opusfile.h>
#include <string>
#include <vector>

namespace voiceopus {
namespace {
using Bytes = std::vector<uint8_t>;
constexpr int lookahead = 312, perPage = 50;
constexpr int pageHeader = 27;

// Low rates use two 40 ms SILK frames per packet. At 80 ms even a
// 500 bit/s step is an exact five bytes. Older modes keep 20 ms packets.
struct PacketLayout {
  int samples, bytes, application;
  int storedBytes() const { return bytes + 1; } // one Ogg lacing byte
};
PacketLayout layout(int bitrate) {
  if (bitrate <= 6000)
    return {3840, bitrate / 100, OPUS_APPLICATION_RESTRICTED_SILK};
  return {960, bitrate / 400, OPUS_APPLICATION_AUDIO};
}

void append32(Bytes &dst, uint32_t v) {
  for (int i = 0; i < 4; ++i)
    dst.push_back(v >> (8 * i));
}
void appendText(Bytes &dst, const std::string &text) {
  append32(dst, text.size());
  dst.insert(dst.end(), text.begin(), text.end());
}
Bytes tags(const char *title, uint32_t timestamp, int bitrate) {
  Bytes b{'O', 'p', 'u', 's', 'T', 'a', 'g', 's'};
  appendText(b, "VoiceQR");
  bool named = title && *title;
  append32(b, 1 + int(named) + int(timestamp != 0));
  // Keep the nominal bit rate distinct from the Ogg stream rate. Fixed
  // width lets Studio budget metadata before it picks an automatic rate.
  auto digits = std::to_string(bitrate);
  appendText(b, "BPS=" + std::string(5 - digits.size(), '0') + digits);
  if (named)
    appendText(b, std::string("TITLE=") + title);
  if (timestamp)
    appendText(b, "VOICEQR_TIME=" + std::to_string(timestamp));
  return b;
}
struct Stream {
  ogg_stream_state os{};
  ~Stream() { ogg_stream_clear(&os); }
};
} // namespace

bool valid(int bitrate) {
  return (bitrate >= 4000 && bitrate <= 6000 && bitrate % 500 == 0) ||
         bitrate == 8000 || bitrate == 12000 || bitrate == 16000 ||
         bitrate == 24000 || bitrate == 32000;
}

// Each audio page has up to 50 packets, including the final partial page.
int audioBytes(int bitrate, int count) {
  if (!valid(bitrate) || count < 1 || count > maxSamples)
    return VQ_SIZE;
  auto packet = layout(bitrate);
  int packets = (count + lookahead + packet.samples - 1) / packet.samples;
  return packets * packet.storedBytes() +
         (packets + perPage - 1) / perPage * pageHeader;
}
int maxCount(int bitrate, int budget) {
  if (!valid(bitrate) || budget <= 0)
    return 0;
  auto packet = layout(bitrate);
  int full = perPage * packet.storedBytes() + pageHeader;
  int64_t packets = int64_t(budget / full) * perPage +
                    std::max(0, budget % full - pageHeader) / packet.storedBytes();
  return int(std::clamp<int64_t>(packets * packet.samples - lookahead, 0, maxSamples));
}

int encode(const int16_t *pcm, int count, int bitrate, const char *title,
           uint32_t timestamp, uint8_t *out, int capacity) {
  int audio = audioBytes(bitrate, count),
      header = vq_opus_header(title, timestamp);
  if (!pcm || !out || audio < 1 || header < 1 || capacity < audio + header)
    return VQ_SIZE;
  const auto cfg = layout(bitrate);
  int err = 0, delay = 0;
  std::unique_ptr<OpusEncoder, decltype(&opus_encoder_destroy)> encoder(
      opus_encoder_create(rate, 1, cfg.application, &err),
      opus_encoder_destroy);
  if (!encoder || err ||
      opus_encoder_ctl(encoder.get(), OPUS_SET_BITRATE(bitrate)) ||
      opus_encoder_ctl(encoder.get(), OPUS_SET_VBR(0)) ||
      opus_encoder_ctl(encoder.get(), OPUS_SET_SIGNAL(OPUS_SIGNAL_VOICE)) ||
      (cfg.application == OPUS_APPLICATION_RESTRICTED_SILK &&
       opus_encoder_ctl(encoder.get(), OPUS_SET_MAX_BANDWIDTH(OPUS_BANDWIDTH_NARROWBAND))) ||
      opus_encoder_ctl(encoder.get(), OPUS_GET_LOOKAHEAD(&delay)) ||
      delay != lookahead)
    return VQ_CODEC;

  Stream stream;
  if (ogg_stream_init(&stream.os, 0x56515231))
    return VQ_INTERNAL;
  int written = 0, sequence = 0;
  auto packet = [&](Bytes &b, int granule, bool last, bool flush) {
    ogg_packet p{};
    p.packet = b.data();
    p.bytes = b.size();
    p.b_o_s = sequence == 0;
    p.e_o_s = last;
    p.granulepos = granule;
    p.packetno = sequence++;
    if (ogg_stream_packetin(&stream.os, &p))
      return false;
    ogg_page page;
    while (flush && ogg_stream_flush_fill(&stream.os, &page, 65025)) {
      if (page.header_len + page.body_len > capacity - written)
        return false;
      memcpy(out + written, page.header, page.header_len);
      written += page.header_len;
      memcpy(out + written, page.body, page.body_len);
      written += page.body_len;
    }
    return true;
  };
  Bytes head{'O',
             'p',
             'u',
             's',
             'H',
             'e',
             'a',
             'd',
             1,
             1,
             uint8_t(delay),
             uint8_t(delay >> 8)};
  append32(head, rate);
  head.resize(19);
  auto meta = tags(title, timestamp, bitrate);
  if (!packet(head, 0, false, true) || !packet(meta, 0, false, true))
    return VQ_INTERNAL;
  Bytes payload(cfg.bytes);
  const int frame = cfg.samples;
  std::vector<int16_t> tail(frame);
  for (int offset = 0; offset < count + delay; offset += frame) {
    const int16_t *samples;
    if (offset + frame <= count) {
      samples = pcm + offset;
    } else {
      std::fill(tail.begin(), tail.end(), 0);
      if (offset < count)
        std::copy_n(pcm + offset, count - offset, tail.begin());
      samples = tail.data();
    }
    int size = opus_encode(encoder.get(), samples, frame, payload.data(), cfg.bytes);
    if (size != int(payload.size()))
      return VQ_CODEC;
    bool last = offset + frame >= count + delay;
    if (!packet(payload, std::min(count + delay, offset + frame), last,
                last || (offset / frame + 1) % perPage == 0))
      return VQ_INTERNAL;
  }
  return written == header + audio ? written : VQ_INTERNAL;
}

int read(const uint8_t *data, int n, VQInfo *info, int16_t *pcm, int capacity) {
  if (!data || n < 1 || n > VQ_OPUS_LIMIT)
    return VQ_SIZE;
  std::unique_ptr<OggOpusFile, decltype(&op_free)> file(
      op_open_memory(data, n, nullptr), op_free);
  if (!file || op_link_count(file.get()) != 1)
    return VQ_CODEC;
  auto *f = file.get();
  int channels = op_channel_count(f, 0);
  auto total = op_pcm_total(f, 0);
  if (channels < 1 || channels > 2 || total < 1 || total > maxSamples)
    return VQ_SIZE;
  if (info) {
    *info = {};
    info->samples = int(total);
    info->bytes = n;
    info->mode = std::max(1, op_bitrate(f, 0));
    const auto *meta = op_tags(f, 0);
    if (const char *bps = opus_tags_query(meta, "BPS", 0)) {
      int nominal = 0;
      while (*bps >= '0' && *bps <= '9' && nominal < 100000)
        nominal = nominal * 10 + (*bps++ - '0');
      if (!*bps && valid(nominal))
        info->mode = nominal;
    }
    if (const char *title = opus_tags_query(meta, "TITLE", 0)) {
      if (vq_header(title, 0) > 0)
        memcpy(info->title, title, strlen(title));
    }
    if (const char *t = opus_tags_query(meta, "VOICEQR_TIME", 0)) {
      uint64_t value = 0;
      while (*t >= '0' && *t <= '9' && value <= UINT32_MAX)
        value = value * 10 + (*t++ - '0');
      if (!*t && value <= UINT32_MAX)
        info->timestamp = uint32_t(value);
    }
  }
  if (!pcm)
    return n;
  if (capacity < total)
    return VQ_SIZE;
  std::array<int16_t, 5760 * 2> buf;
  int offset = 0;
  while (offset < total) {
    int got = op_read(f, buf.data(), buf.size(), nullptr);
    if (got <= 0 || got > total - offset)
      return VQ_CORRUPT;
    for (int i = 0; i < got; ++i)
      pcm[offset++] =
          channels == 1 ? buf[i] : (int(buf[2 * i]) + buf[2 * i + 1]) / 2;
  }
  return offset;
}
} // namespace voiceopus

extern "C" int vq_opus_header(const char *title, uint32_t timestamp) {
  if (vq_header(title, timestamp) < 0)
    return VQ_SIZE;
  return 2 * (27 + 1) + 19 + int(voiceopus::tags(title, timestamp, 0).size());
}
