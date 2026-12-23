#include "voiceqr.h"
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

// Experimental contact sheet for digital exchange. Each tile is a normal
// VQS symbol and may alternatively be captured on its own by the camera.
extern "C" int vq_sheet_layout(int count, int *columns, int *pitch) {
  if (count < 2 || count > 16 || !columns || !pitch)
    return VQ_SIZE;
  *columns = count <= 4 ? 2 : count <= 9 ? 3 : 4;
  *pitch = *columns == 2 ? 7 : *columns == 3 ? 5 : 4;
  return 1;
}
extern "C" int vq_scan_document(const uint8_t *src, int w, int h, int stride,
                                uint8_t *out, int cap) {
  if (w == h) {
    int n = vq_hex_scan(src, w, stride, out, cap);
    if (n != 0)
      return n;
  }
  if (!src || !out || w < 60 || h < 60 || w > 4096 || h > 4096 ||
      w * h > 8000000 || stride < 4 * w || stride > 32768)
    return VQ_SMALL;
  if (w == h && w <= 2448) {
    for (int maxParts : {4, 9, 16}) {
      int columns, pitch;
      vq_sheet_layout(maxParts, &columns, &pitch);
      const int width = w / columns, modules = width / pitch;
      if (width * columns != w || modules * pitch != width ||
          modules % 4 != 1 || modules < 29 || modules > 153)
        continue;
      // A single code of a different version can have the same size.
      // Verify that the central gap really is a white quiet zone.
      bool gap = true;
      for (int y = 0; y < h; y += 3) {
        const uint8_t *rgb = src + y * stride + width * 4;
        if (std::min({rgb[0], rgb[1], rgb[2]}) < 245) {
          gap = false;
          break;
        }
      }
      if (!gap)
        continue;
      std::vector<uint8_t> sequence;
      int total = maxParts;
      for (int i = 0; i < total; i++) {
        const auto *tile =
            src + (i / columns) * width * stride + (i % columns) * width * 4;
        uint8_t bytes[8207];
        int n = vq_scan(tile, width, width, stride, bytes, sizeof(bytes));
        VQPiece piece{};
        if (n <= 0 || vq_piece(bytes, n, &piece) < 0 || piece.index != i ||
            piece.count > maxParts) {
          if (i == 0)
            break;
          return VQ_CORRUPT;
        }
        total = piece.count;
        sequence.insert(sequence.end(), bytes, bytes + n);
      }
      if (!sequence.empty())
        return vq_join(sequence.data(), sequence.size(), out, cap);
    }
  }
  return vq_scan(src, w, h, stride, out, cap);
}
