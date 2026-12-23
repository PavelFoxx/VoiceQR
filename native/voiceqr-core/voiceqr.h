#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
enum {
  VQ_LIMIT = 262144,
  VQ_AMR_LIMIT = 560000, // 10 minutes at 7400 bit/s plus lookahead and metadata
  VQ_OPUS_LIMIT = 2500000,
  VQ_HEX_LIMIT = 44456,
  VQ_SAMPLES = 4800000,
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
  VQ_HEX_SMALL = -15,
  VQ_HEX_BLUR = -16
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
int vq_hex_capacity(int version, int depth);
int vq_hex_capacity_ecc(int version, int depth, int level);
int vq_hex_symbol_ecc(const uint8_t *src, int n, int version, int depth,
                      int level, uint8_t *rgba, int capacity);
int vq_hex_symbol(const uint8_t *src, int n, int version, int depth,
                  uint8_t *rgba, int capacity);
// Returns "HMX1"/"HMX2" + 4-byte extension + file bytes, or zero for other images.
int vq_hex_scan(const uint8_t *rgba, int side, int stride, uint8_t *out, int capacity);
#ifdef __ANDROID__
int vq_hex_camera(const uint8_t *rgba, int w, int h, int stride, uint8_t *out,
                  int capacity, int live);
#endif
int vq_symbol(const uint8_t *src, int n, int colors, int version, int ecc,
              int scale, uint8_t *rgba, int capacity);
int vq_scan(const uint8_t *rgba, int w, int h, int stride, uint8_t *out,
            int capacity);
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
