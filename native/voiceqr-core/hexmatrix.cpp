#include "hexmatrix.h"

namespace hexmatrix {
uint32_t crc(const Bytes &b) {
  uint32_t c = ~0u;
  for (size_t i = 0; i < b.size(); ++i)
    if (i < 12 || i >= 16) {
      c ^= b[i];
      for (int j = 0; j < 8; ++j)
        c = (c >> 1) ^ ((0u - (c & 1)) & 0xedb88320u);
    }
  return ~c;
}
void put32(Byte *p, uint32_t x) {
  for (int i = 0; i < 4; ++i)
    p[i] = x >> (8 * i);
}
uint32_t get32(const Byte *p) {
  return p[0] | (p[1] << 8) | (p[2] << 16) | (uint32_t(p[3]) << 24);
}
int mask(int i, int k) {
  return k ? (uint32_t(i + 1) * 0x9e3779b1u) >> (32 - k) : 0;
}
using Pixel = std::array<Byte, 4>;
struct Color {
  Pixel bg{255, 255, 255, 255};
  Byte ink = 0;
};
Color color(int index, int k) {
  Color c;
  if (!k)
    return c;
  double light = 0;
  constexpr double weights[] = {0.2126, 0.7152, 0.0722};
  for (int j = 2; j >= 0; --j) {
    int bits = channels[k][j], levels = (1 << bits) - 1;
    c.bg[j] = levels ? ((index & levels) * 255 + levels / 2) / levels : 0;
    index >>= bits;
    double t = c.bg[j] / 255.;
    light += weights[j] *
             (t <= .04045 ? t / 12.92 : std::pow((t + .055) / 1.055, 2.4));
  }
  c.ink = light > .179 ? 0 : 255;
  return c;
}
int indexOf(const Byte *rgb, int k) {
  int index = 0;
  for (int j = 0; j < 3; ++j) {
    int bits = channels[k][j];
    index = (index << bits) + (rgb[j] * ((1 << bits) - 1) + 127) / 255;
  }
  return index;
}
int bitsAt(const Bytes &b, int pos, int width) {
  int x = 0;
  for (int i = pos; i < pos + width; ++i)
    x = x * 2 + (i < 0 ? 0 : (b[i / 8] >> (7 - i % 8)) & 1);
  return x;
}
struct Image {
  const Byte *pixels;
  int side, stride, rotation;
  const Byte *at(int x, int y) const {
    for (int i = 0; i < rotation; ++i) {
      int tmp = x;
      x = side - 1 - y;
      y = tmp;
    }
    return pixels + y * stride + x * 4;
  }
  const Byte *cell(Point p, int u, int v) const {
    return at((p.x + 4) * 16 + u, (p.y + 4) * 16 + v);
  }
};

// Decode the 1–F alphabet without a platform-specific big integer library.
// Eight digits fit in a 32-bit limb. Accumulate in little-endian order.
bool base15(const Bytes &digits, Bytes &bits, int width) {
  std::vector<uint32_t> limbs;
  for (size_t i = 0; i < digits.size();) {
    uint32_t factor = 1;
    uint64_t carry = 0;
    for (int j = 0; j < 8 && i < digits.size(); ++j, ++i) {
      factor *= 15;
      carry = carry * 15 + digits[i];
    }
    for (auto &limb : limbs) {
      carry += uint64_t(limb) * factor;
      limb = uint32_t(carry);
      carry >>= 32;
    }
    if (carry)
      limbs.push_back(uint32_t(carry));
  }
  for (int i = int(limbs.size()) * 32 - 1; i >= 0; --i) {
    bool bit = (limbs[i / 32] >> (i % 32)) & 1;
    if (i >= width && bit)
      return false;
    if (i < width)
      bits[bits.size() - 1 - i] = bit;
  }
  return true;
}
int unpack(const Layout &grid, const Bytes &glyphs, const Bytes &background,
           int base, int depth, Byte *out, int cap, bool camera) {
  int count = grid.data.size();
  int width = int(count * std::log2(base));
  Bytes bits(width + count * depth), digits(count);
  for (int i = 0; i < count; ++i) {
    auto p = grid.data[i];
    int d = glyphs[i] - (16 - base);
    if (d < 0)
      return 0;
    digits[i] = (p.x + p.y) % 2 ? d : base - 1 - d;
    if (base == 16)
      for (int j = 0; j < 4; ++j)
        bits[count * depth + i * 4 + j] = (digits[i] >> (3 - j)) & 1;
    int bg = indexOf(background.data() + 3 * i, depth) ^ mask(i, depth);
    for (int j = 0; j < depth; ++j)
      bits[i * depth + j] = (bg >> (depth - 1 - j)) & 1;
  }
  if (base == 15 && !base15(digits, bits, width))
    return 0;
  Bytes b(bits.size() / 8);
  int pad = bits.size() % 8;
  for (int i = 0; i < pad; ++i)
    if (bits[i])
      return 0;
  for (size_t i = 0; i < b.size() * 8; ++i)
    b[i / 8] |= bits[pad + i] << (7 - i % 8);
  return extract(b, "HMX1", out, cap, camera);
}
int extract(Bytes &b, const char *magic, Byte *out, int cap,
            bool clearPadding) {
  if (b.size() < 16 || memcmp(b.data(), magic, 4))
    return 0;
  unsigned size = get32(b.data() + 8);
  if (size > b.size() - 16 || !b[4])
    return 0;
  // HMX1 specifies zero padding. Do not lose a camera read to a noisy
  // unused cell. Still require the CRC over the entire canonical buffer.
  if (clearPadding)
    std::fill(b.begin() + 16 + size, b.end(), 0);
  if (crc(b) != get32(b.data() + 12))
    return 0;
  for (int i = 4; i < 8; ++i) {
    Byte c = b[i];
    if (c &&
        (!(b[i - 1]) || !((c >= '0' && c <= '9') || (c >= 'a' && c <= 'z'))))
      return 0;
  }
  if (cap < int(size) + 8)
    return VQ_SIZE;
  memcpy(out, b.data(), 8);
  memcpy(out + 8, b.data() + 16, size);
  return int(size) + 8;
}
} // namespace hexmatrix

using namespace hexmatrix;

extern "C" int vq_hex_capacity(int version, int depth) {
  return vq_hex_capacity_ecc(version, depth, 0);
}
extern "C" int vq_hex_capacity_ecc(int version, int depth, int level) {
  if (version < 1 || version > 40 || depth < 0 || depth == 1 || depth > 8 ||
      level < 0 || level > 2)
    return 0;
  int count = Layout(version).data.size();
  return level ? protectedCapacity(count, {depth, level})
               : count * (depth + 4) / 8 - 16;
}

extern "C" int vq_hex_symbol(const Byte *src, int length, int version,
                             int depth, Byte *out, int cap) {
  return vq_hex_symbol_ecc(src, length, version, depth, 0, out, cap);
}
extern "C" int vq_hex_symbol_ecc(const Byte *src, int length, int version,
                                 int depth, int level, Byte *out, int cap) {
  int budget = vq_hex_capacity_ecc(version, depth, level);
  if (!src || !out || length < 4 || length > budget)
    return VQ_SIZE;
  int side = (25 + 4 * version) * 16;
  if (cap < side * side * 4)
    return VQ_SIZE;
  const char *ext = !memcmp(src, "OggS", 4)  ? "opus"
                    : !memcmp(src, "VQS", 3) ? "vqs"
                                             : "vqr";
  Bytes b(budget + 16);
  memcpy(b.data(), level ? "HMX2" : "HMX1", 4);
  memcpy(b.data() + 4, ext, strlen(ext));
  put32(b.data() + 8, length);
  memcpy(b.data() + 16, src, length);
  put32(b.data() + 12, crc(b));
  Layout grid(version);
  int count = grid.data.size(), pad = count * (depth + 4) % 8;
  std::vector<Mark> marks;
  if (level)
    marks = protect(grid, {depth, level}, b);
  memset(out, 255, side * side * 4);
  auto at = [&](int x, int y) {
    return out + 4 * 16 * ((y + 4) * side + x + 4);
  };
  for (int y = 0; y < grid.n; ++y)
    for (int x = 0; x < grid.n; ++x)
      if (grid.cells[y * grid.n + x] == 1) {
        auto *p = at(x, y);
        for (int j = 0; j < 16; ++j, p += side * 4)
          for (int u = 0; u < 16; ++u)
            memset(p + u * 4, 0, 3);
      }
  std::vector<Color> palette;
  for (int i = 0; i < (1 << depth); ++i)
    palette.push_back(color(i, depth));
  for (int i = 0; i < count; ++i) {
    auto [x, y] = grid.data[i];
    int d, fill;
    if (level) {
      d = marks[i].digit;
      fill = marks[i].fill;
    } else {
      d = bitsAt(b, depth * count + 4 * i - pad, 4);
      if (!((x + y) & 1))
        d = 15 - d;
      fill = bitsAt(b, i * depth - pad, depth) ^ mask(i, depth);
    }
    Color c;
    if (d < 0)
      c.bg = {Byte(fill), Byte(fill), Byte(fill), 255};
    else
      c = palette[fill];
    Pixel ink{c.ink, c.ink, c.ink, 255};
    // In HMX2/256 the glyph is redundant. Keep the underlying hue visible
    // when an optical or display filter averages ink with the fill.
    if (level && depth == 8)
      for (int j = 0; j < 3; ++j)
        ink[j] = (c.bg[j] + c.ink + 1) / 2;
    auto *p = at(x, y);
    for (int j = 0; j < 16; ++j, p += side * 4) {
      for (int u = 0; u < 16; ++u)
        memcpy(p + 4 * u, c.bg.data(), 4);
      if (d >= 0 && j > 0 && j < 15)
        for (int u = 0; u < 5; ++u)
          if (font[d][(j - 1) / 2] & (16 >> u)) {
            memcpy(p + 4 * (3 + 2 * u), ink.data(), 4);
            memcpy(p + 4 * (4 + 2 * u), ink.data(), 4);
          }
    }
  }
  return side;
}

extern "C" int vq_hex_scan(const Byte *rgba, int side, int stride, Byte *out,
                           int cap) {
  if (!rgba || !out || side < 464 || side > 2960 || (side - 400) % 64 ||
      stride < side * 4 || stride > 32768)
    return 0;
  Layout grid((side - 400) / 64);
  Image img{rgba, side, stride, 0};
  int best = 17, rotation = 0;
  for (int r = 0; r < 4; ++r) {
    img.rotation = r;
    int errors = 0;
    for (int i = 0; i < grid.n * grid.n && errors < best; ++i)
      if (grid.cells[i] >= 0) {
        bool dark = img.cell({i % grid.n, i / grid.n}, 8, 8)[0] < 128;
        errors += dark != bool(grid.cells[i]);
      }
    if (errors < best) {
      best = errors;
      rotation = r;
    }
  }
  if (best > 16)
    return 0;
  img.rotation = rotation;
  int count = grid.data.size();
  Bytes glyphs(count), background(count * 3);
  for (int i = 0; i < count; ++i)
    memcpy(background.data() + 3 * i, img.cell(grid.data[i], 1, 2), 3);
  auto profile = detectProfile(background);
  if (profile.level && profile.depth == 8) {
    if (int result =
            recover(grid, profile, glyphs, background, nullptr, out, cap))
      return result;
  }
  bool invalid = false;
  for (int i = 0; i < count; ++i) {
    auto p = grid.data[i];
    const Byte *bg = background.data() + 3 * i;
    // Original PNGs have exact, flat 2x2 glyph pixels against a solid fill.
    Byte rows[7] = {};
    for (int y = 0; y < 7; ++y)
      for (int x = 0; x < 5; ++x)
        if (memcmp(img.cell(p, 4 + 2 * x, 2 + 2 * y), bg, 3))
          rows[y] |= 16 >> x;
    int digit = 0;
    while (digit < 16 && memcmp(rows, font[digit], 7))
      ++digit;
    invalid |= digit == 16;
    glyphs[i] = digit;
  }
  if (profile.level && profile.depth != 8)
    if (int result =
            recover(grid, profile, glyphs, background, nullptr, out, cap))
      return result;
  if (invalid)
    return VQ_CORRUPT;
  for (int base : {16, 15})
    for (int depth : {8, 7, 6, 5, 4, 3, 2, 0}) {
      int n = unpack(grid, glyphs, background, base, depth, out, cap);
      if (n)
        return n;
    }
  return VQ_CORRUPT;
}
