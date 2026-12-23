#pragma once
// HexMatrix 1 and 2, compatible with HexMatrix/hexmatrix.js. QR geometry
// follows Project Nayuki (see docs/licenses/HexMatrix-Nayuki.txt).
#include "voiceqr.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <vector>

namespace hexmatrix {
using Byte = uint8_t;
using Bytes = std::vector<Byte>;
constexpr Byte font[16][7] = {
    {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},
    {14, 17, 1, 2, 4, 8, 31},     {30, 1, 1, 14, 1, 1, 30},
    {2, 6, 10, 18, 31, 2, 2},     {31, 16, 16, 30, 1, 1, 30},
    {6, 8, 16, 30, 17, 17, 14},   {31, 1, 2, 4, 8, 8, 8},
    {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 2, 12},
    {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30},
    {15, 16, 16, 16, 16, 16, 15}, {28, 18, 17, 17, 17, 18, 28},
    {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16}};
constexpr int channels[][3] = {{0, 0, 0}, {0, 0, 0}, {1, 1, 0},
                               {1, 1, 1}, {1, 2, 1}, {2, 2, 1},
                               {2, 2, 2}, {2, 3, 2}, {3, 3, 2}};
struct Point {
  int x, y;
};
struct Layout {
  int n;
  std::vector<int8_t> cells;
  std::vector<Point> data;
  explicit Layout(int v) : n(17 + 4 * v), cells(n * n, -1) {
    auto dot = [&](int x, int y, int b) {
      if (x >= 0 && x < n && y >= 0 && y < n)
        cells[y * n + x] = b;
    };
    for (int i = 0; i < n; ++i) {
      dot(6, i, !(i % 2));
      dot(i, 6, !(i % 2));
    }
    for (auto p : {Point{3, 3}, Point{n - 4, 3}, Point{3, n - 4}})
      for (int y = -4; y <= 4; ++y)
        for (int x = -4; x <= 4; ++x) {
          int d = std::max(std::abs(x), std::abs(y));
          dot(p.x + x, p.y + y, d != 4 && d != 2);
        }
    if (v > 1) {
      int k = v / 7 + 2,
          step = v == 32 ? 26 : 2 * ((4 * v + 2 * k + 1) / (2 * k - 2));
      auto center = [&](int i) {
        return i == 0 ? 6 : n - 7 - (k - i - 1) * step;
      };
      for (int j = 0; j < k; ++j)
        for (int i = 0; i < k; ++i) {
          if ((!i && (!j || j == k - 1)) || (!j && i == k - 1))
            continue;
          for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x)
              dot(center(i) + x, center(j) + y,
                  std::max(std::abs(x), std::abs(y)) != 1);
        }
    }
    for (int i = 0; i < 15; ++i) {
      int b = (0x77c4 >> i) & 1;
      if (i < 8) {
        dot(8, i + (i >= 6), b);
        dot(n - 1 - i, 8, b);
      } else {
        dot(i == 8 ? 7 : 14 - i, 8, b);
        dot(8, n - 15 + i, b);
      }
    }
    dot(8, n - 8, 1);
    if (v >= 7) {
      int rem = v;
      for (int i = 0; i < 12; ++i)
        rem = (rem << 1) ^ ((rem >> 11) * 0x1f25);
      int version = (v << 12) | rem;
      for (int i = 0; i < 18; ++i) {
        int x = n - 11 + i % 3, y = i / 3, b = (version >> i) & 1;
        dot(x, y, b);
        dot(y, x, b);
      }
    }
    bool up = true;
    for (int r = n - 1; r >= 1; r -= 2, up = !up) {
      if (r == 6)
        r = 5;
      for (int i = 0; i < n; ++i)
        for (int x : {r, r - 1}) {
          int y = up ? n - 1 - i : i;
          if (cells[y * n + x] < 0)
            data.push_back({x, y});
        }
    }
  }
};
int unpack(const Layout &grid, const Bytes &glyphs, const Bytes &background,
           int base, int depth, Byte *out, int cap, bool camera = false);
int indexOf(const Byte *rgb, int k);
int mask(int i, int k);
uint32_t crc(const Bytes &b);
void put32(Byte *p, uint32_t x);
int extract(Bytes &b, const char *magic, Byte *out, int cap, bool clearPadding);
struct Mark {
  int fill, digit; // negative digit denotes a solid black or white format cell
};
struct Profile {
  int depth = 0, level = 0;
};
using GlyphScores = std::array<float, 16>;
Profile detectProfile(const Bytes &background);
int protectedCapacity(int count, Profile profile);
std::vector<Mark> protect(const Layout &grid, Profile profile,
                          const Bytes &payload);
int recover(const Layout &grid, Profile profile, const Bytes &glyphs,
            const Bytes &background, const std::vector<GlyphScores> *scores,
            Byte *out, int cap, std::vector<Bytes> *recovered = nullptr);
} // namespace hexmatrix
