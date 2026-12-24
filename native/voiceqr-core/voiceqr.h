#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum {
  VQ_LIMIT = 262144,
  VQ_AMR_LIMIT = 560000, // 10 minutes at 7400 bit/s plus lookahead and metadata
  VQ_OPUS_LIMIT = 2500000,
  VQ_SAMPLES = 4800000,
  VQ_SYMBOL_LIMIT = 159651, // V124, 512 x 512, 256 colors, ECC 1, 20 Byte runs
  VQ_MAX_PARTS = 128,
  VQ_PART_HEADER = 28
};
enum {
  VQ_SIZE = -1,
  VQ_INTERNAL = -2,
  VQ_SMALL = -3,
  VQ_BLUR = -4,
  VQ_MISSING = -5,
  VQ_FORMAT = -6,
  VQ_VERSION = -7,
  VQ_CODEC = -8,
  VQ_CORRUPT = -9,
  VQ_PIECE = -10,
  VQ_ACCUMULATING = -15
};
typedef struct {
  int mode, samples, header, bytes;
  uint32_t timestamp;
  char title[97];
} VQInfo;
typedef struct {
  uint64_t id;
  int index, count, length;
} VQPiece;
// Sizes and positive returns in bytes, except PCM (samples), symbol (width in
// pixels).
int vq_capacity(int colors, int version, int ecc);
int vq_symbol(const uint8_t *src, int n, int colors, int version, int ecc,
              int scale, uint8_t *rgba, int capacity);
int vq_scan(const uint8_t *rgba, int w, int h, int stride, uint8_t *out,
            int capacity);
int vq_scan_frame(const uint8_t *rgba, int w, int h, int stride, uint8_t *out,
                  int capacity, long long stream);
int vq_sheet_layout(int count, int *columns, int *pitch);
int vq_scan_document(const uint8_t *rgba, int w, int h, int stride,
                     uint8_t *out, int capacity);
int vq_header(const char *title, uint32_t timestamp);
int vq_opus_header(const char *title, uint32_t timestamp);
int vq_sample_rate(const uint8_t *data, int n);
int vq_sample_count(const uint8_t *data, int n);
int vq_audio_bytes(int mode, int samples);
int vq_max_samples(int mode, int audio_bytes);
int vq_encode(const int16_t *pcm, int count, int mode, const char *title,
              uint32_t timestamp, uint8_t *out, int capacity);
int vq_inspect(const uint8_t *data, int n, VQInfo *info);
int vq_decode(const uint8_t *data, int n, int16_t *pcm, int capacity);
int vq_split(const uint8_t *data, int n, uint64_t id, int index, int part_size,
             uint8_t *out, int capacity);
int vq_piece(const uint8_t *data, int n, VQPiece *piece);
int vq_join(const uint8_t *parts, int n, uint8_t *out, int capacity);
#ifdef __cplusplus
}
#endif
