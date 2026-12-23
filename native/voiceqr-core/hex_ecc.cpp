// HexMatrix 2: shortened systematic Reed-Solomon blocks, column interleaving,
// and a separately repeated format code. Polynomial coefficients are stored
// highest power first on the wire, lowest power first in the locator.
#include "hexmatrix.h"
#include <numeric>

namespace hexmatrix {
namespace {
struct Field {
  Byte exp[510]{}, log[256]{};
  Field() {
    int a = 1;
    for (int i = 0; i < 255; ++i) {
      exp[i] = exp[i + 255] = Byte(a);
      log[a] = Byte(i);
      a <<= 1;
      if (a & 256)
        a ^= 0x11d;
    }
  }
  Byte mul(int a, int b) const { return a && b ? exp[log[a] + log[b]] : 0; }
  Byte inv(int a) const { return exp[255 - log[a]]; }
};
const Field gf;

Bytes generator(int parity) {
  Bytes g{1};
  for (int i = 0; i < parity; ++i) {
    g.push_back(0);
    for (int j = i + 1; j > 0; --j)
      g[j] ^= gf.mul(g[j - 1], gf.exp[i]);
  }
  return g;
}

Bytes encode(const Byte *src, int length, int parity) {
  int data = length - parity;
  auto g = generator(parity);
  Bytes word(length);
  std::copy_n(src, data, word.begin());
  for (int i = 0; i < data; ++i) {
    Byte lead = word[i];
    for (int j = 1; j <= parity; ++j)
      word[i + j] ^= gf.mul(lead, g[j]);
  }
  std::copy_n(src, data, word.begin());
  return word;
}
Bytes syndromes(const Bytes &word, int parity) {
  Bytes s(parity);
  for (int i = 0; i < parity; ++i)
    for (Byte b : word)
      s[i] = gf.mul(s[i], gf.exp[i]) ^ b;
  return s;
}
bool clean(const Bytes &s) {
  return std::all_of(s.begin(), s.end(), [](Byte b) { return b == 0; });
}

Byte eval(const Bytes &coeff, Byte x) {
  Byte value = 0;
  for (auto it = coeff.rbegin(); it != coeff.rend(); ++it)
    value = gf.mul(value, x) ^ *it;
  return value;
}
// Berlekamp-Massey on the syndrome sequence with the known erasures removed.
bool locateErrors(const Bytes &s, Bytes &locator) {
  int degree = 0, shift = 1;
  Byte last = 1;
  Bytes prev(s.size() + 1);
  locator.assign(s.size() + 1, 0);
  prev[0] = locator[0] = 1;
  for (int i = 0; i < int(s.size()); ++i) {
    Byte delta = s[i];
    for (int j = 1; j <= degree; ++j)
      delta ^= gf.mul(locator[j], s[i - j]);
    if (!delta) {
      ++shift;
      continue;
    }
    Bytes old = locator;
    Byte scale = gf.mul(delta, gf.inv(last));
    for (int j = shift; j < int(locator.size()); ++j)
      locator[j] ^= gf.mul(scale, prev[j - shift]);
    if (2 * degree <= i) {
      degree = i + 1 - degree;
      prev.swap(old);
      last = delta;
      shift = 1;
    } else
      ++shift;
  }
  locator.resize(degree + 1);
  return 2 * degree <= int(s.size());
}

bool repair(Bytes &word, const Bytes &s, const std::vector<int> &weak,
            int erased) {
  const int n = word.size();
  Bytes reduced = s, locator;
  for (int j = 0; j < erased; ++j) {
    Byte x = gf.exp[n - 1 - weak[j]];
    for (size_t i = 0; i + 1 < reduced.size(); ++i)
      reduced[i] = reduced[i + 1] ^ gf.mul(reduced[i], x);
    reduced.pop_back();
  }
  if (!locateErrors(reduced, locator))
    return false;
  for (int j = 0; j < erased; ++j) {
    Byte x = gf.exp[n - 1 - weak[j]];
    locator.push_back(0);
    for (int i = int(locator.size()) - 1; i > 0; --i)
      locator[i] ^= gf.mul(x, locator[i - 1]);
  }
  std::vector<int> positions;
  for (int i = 0; i < n; ++i)
    if (!eval(locator, gf.inv(gf.exp[n - 1 - i])))
      positions.push_back(i);
  if (positions.empty() || positions.size() + 1 != locator.size())
    return false;
  // Omega = S * locator, truncated below the locator degree. At each
  // inverse position all terms except that symbol's contribution vanish.
  Bytes omega(positions.size());
  for (size_t i = 0; i < omega.size(); ++i)
    for (size_t j = 0; j <= i; ++j)
      omega[i] ^= gf.mul(locator[j], s[i - j]);
  Bytes fixed = word;
  for (int i : positions) {
    Byte root = gf.inv(gf.exp[n - 1 - i]), denominator = 1;
    for (int j : positions)
      if (i != j)
        denominator = gf.mul(denominator, 1 ^ gf.mul(root, gf.exp[n - 1 - j]));
    if (!denominator)
      return false;
    fixed[i] ^= gf.mul(eval(omega, root), gf.inv(denominator));
  }
  if (!clean(syndromes(fixed, s.size())))
    return false;
  word.swap(fixed);
  return true;
}

bool correct(Bytes &word, int parity, const Bytes &certainty) {
  auto s = syndromes(word, parity);
  if (clean(s))
    return true;
  std::vector<int> weak;
  if (repair(word, s, weak, 0))
    return true;
  if (certainty.empty())
    return false;
  weak.resize(word.size());
  std::iota(weak.begin(), weak.end(), 0);
  std::sort(weak.begin(), weak.end(),
            [&](int a, int b) { return certainty[a] < certainty[b]; });
  for (int k : {parity / 4, parity / 2, 3 * parity / 4}) {
    if (k > 0 && certainty[weak[k - 1]] < 255 && repair(word, s, weak, k))
      return true;
  }
  return false;
}

constexpr int markers = 64;
constexpr int depths[] = {0, 2, 3, 4, 5, 6, 7, 8};
bool dark(int pos, Profile p) {
  int id = 16 + (p.level - 1) * 8 + (p.depth ? p.depth - 1 : 0);
  int x = (pos & 31) & id;
  x ^= x >> 4;
  x ^= x >> 2;
  x ^= x >> 1;
  return (x ^ (0x9e3779b1u >> (pos % 32)) ^ (pos >> 5)) & 1;
}
struct Plan {
  int calibration, bits, bytes, blocks, divisor;
  Plan(int count, Profile p) {
    int available = count - markers;
    calibration = p.depth == 8 ? 256 * std::min(4, available / 4096) : 0;
    bits = 4 + p.depth / 2;
    bytes = (available - calibration) * bits / 8;
    blocks = (bytes + 254) / 255;
    divisor = p.level == 2 ? 5 : 8;
  }
  int length(int b) const { return bytes / blocks + (b < bytes % blocks); }
  int parity(int b) const { return 2 * (length(b) / divisor); }
  int size() const {
    int size = bytes;
    for (int i = 0; i < blocks; ++i)
      size -= parity(i);
    return size;
  }
};
// Every 64th of the traversal contains one format bit. Distribute complete
// sets of known colors across larger 256-color grids for camera calibration.
struct Slots {
  std::vector<int> pilots, data, colors;
  Slots(int count, const Plan &plan) {
    int j = 0;
    for (int i = 0; i < count; ++i) {
      if (int(pilots.size()) < markers &&
          i == int(pilots.size()) * count / markers) {
        pilots.push_back(i);
        continue;
      }
      if (int(colors.size()) < plan.calibration &&
          j == int(colors.size()) * (count - markers) / plan.calibration)
        colors.push_back(i);
      else
        data.push_back(i);
      ++j;
    }
  }
};
int knownColor(int i) { return (149 * i + 37) & 255; }
int checkBits(int color, int depth) {
  int b = channels[depth][2], g = channels[depth][1];
  int blue = color & ((1 << b) - 1), green = (color >> b) & ((1 << g) - 1),
      red = color >> (b + g);
  return (red & 1) | ((green & 1) << 1) | ((blue & 1) << 2) |
         (((red ^ green ^ blue) & 2) << 2);
}
int printed(const Layout &grid, int i, int digit) {
  auto p = grid.data[i];
  return (p.x + p.y) % 2 ? digit : 15 - digit;
}
Mark makeMark(const Layout &grid, int i, int color, int high, Profile p,
              int bits) {
  int digit = high | ((checkBits(color, p.depth) << (bits - p.depth)) & 15);
  return {color, printed(grid, i, digit)};
}
} // namespace

Profile detectProfile(const Bytes &background) {
  int count = int(background.size()) / 3;
  Profile best{};
  int minErrors = 14;
  for (int depth : depths)
    for (int level : {1, 2}) {
      Profile p{depth, level};
      int errors = 0;
      for (int i = 0; i < markers; ++i) {
        auto *c = background.data() + 3 * (i * count / markers);
        bool black = 77 * c[0] + 150 * c[1] + 29 * c[2] < 128 * 256;
        if (black != dark(i, p))
          ++errors;
      }
      if (errors < minErrors) {
        minErrors = errors;
        best = p;
      }
    }
  return best;
}
int protectedCapacity(int count, Profile p) {
  return Plan(count, p).size() - 16;
}
std::vector<Mark> protect(const Layout &grid, Profile p, const Bytes &payload) {
  int n = grid.data.size();
  Plan plan(n, p);
  Slots slots(n, plan);
  Bytes wire(plan.bytes);
  int pos = 0;
  for (int b = 0; b < plan.blocks; ++b) {
    int len = plan.length(b), r = plan.parity(b);
    auto word = encode(payload.data() + pos, len, r);
    for (int i = 0; i < len; ++i)
      wire[i * plan.blocks + b] = word[i];
    pos += len - r;
  }
  std::vector<Mark> result(n);
  for (int i = 0; i < markers; ++i)
    result[slots.pilots[i]] = {dark(i, p) ? 0 : 255, -1};
  for (int i = 0; i < plan.calibration; ++i) {
    int cell = slots.colors[i];
    result[cell] = makeMark(grid, cell, knownColor(i), 0, p, plan.bits);
  }
  int bit = 0;
  for (int i : slots.data) {
    int value = 0;
    for (int j = 0; j < plan.bits; ++j, ++bit)
      value = (value << 1) |
              (bit < 8 * plan.bytes ? (wire[bit / 8] >> (7 - bit % 8)) & 1 : 0);
    int color = (value & ((1 << p.depth) - 1)) ^ mask(i, p.depth);
    result[i] = makeMark(grid, i, color, value >> p.depth, p, plan.bits);
  }
  return result;
}

namespace {
// In the 256-color profile the whole byte is in the fill. The glyph is a
// second observation of the low channel bits. A poorly resolved glyph gets
// little weight, so a good color sample is still useful at small pitches.
struct Palette {
  float reference[256][3]{};
  Palette(const Slots &slots, const Bytes &background, bool calibrated) {
    for (int c = 0; c < 256; ++c) {
      reference[c][0] = (c >> 5) * 255.f / 7;
      reference[c][1] = ((c >> 2) & 7) * 255.f / 7;
      reference[c][2] = (c & 3) * 85.f;
    }
    if (!calibrated || slots.colors.empty())
      return;
    float sum[256][3]{};
    for (size_t i = 0; i < slots.colors.size(); ++i)
      for (int j = 0; j < 3; ++j)
        sum[knownColor(i)][j] += background[3 * slots.colors[i] + j];
    const int copies = slots.colors.size() / 256;
    for (int c = 0; c < 256; ++c)
      for (int j = 0; j < 3; ++j)
        reference[c][j] = (sum[c][j] + .4f * reference[c][j]) / (copies + .4f);
  }
  int nearest(const Byte *rgb, const GlyphScores &score, bool flip,
              Byte &reliability) const {
    float peak = *std::max_element(score.begin(), score.end());
    float weight = std::clamp((peak - .79f) * 65.f, 0.f, 12.f);
    float penalty[16];
    for (int i = 0; i < 16; ++i)
      penalty[i] = weight * (peak - score[flip ? 15 - i : i]);
    int best = 0;
    float first = 1e8f, second = first;
    for (int c = 0; c < 256; ++c) {
      float dr = (reference[c][0] - rgb[0]) / 36.43f;
      float dg = (reference[c][1] - rgb[1]) / 36.43f;
      float db = (reference[c][2] - rgb[2]) / 70.f;
      float cost = dr * dr + dg * dg + db * db + penalty[checkBits(c, 8)];
      if (cost < first) {
        second = first;
        first = cost;
        best = c;
      } else if (cost < second)
        second = cost;
    }
    reliability = Byte(std::min(255.f, 220.f * (second - first) / (1 + first)));
    return best;
  }
};
} // namespace

int recover(const Layout &grid, Profile p, const Bytes &glyphs,
            const Bytes &background, const std::vector<GlyphScores> *scores,
            Byte *out, int cap, std::vector<Bytes> *recovered) {
  int n = grid.data.size();
  Plan plan(n, p);
  Slots slots(n, plan);
  Bytes wire(plan.bytes), confidence(plan.bytes, 255);
  Palette palette(slots, background, scores != nullptr);
  int bit = 0;
  for (int i : slots.data) {
    auto *rgb = background.data() + 3 * i;
    int color = indexOf(rgb, p.depth);
    Byte certainty = 255;
    if (p.depth == 8 && scores)
      color = palette.nearest(rgb, (*scores)[i], printed(grid, i, 0) != 0,
                              certainty);
    int highBits = plan.bits - p.depth;
    int digit = printed(grid, i, glyphs[i] & 15);
    int high = digit & ((1 << highBits) - 1);
    if (p.depth != 8) {
      if (glyphs[i] > 15 ||
          (digit >> highBits) != (checkBits(color, p.depth) & (15 >> highBits)))
        certainty = 0;
      else if (scores) {
        const auto &s = (*scores)[i];
        float margin = 1;
        for (int j = 0; j < 16; ++j)
          if (j != glyphs[i])
            margin = std::min(margin, s[glyphs[i]] - s[j]);
        certainty = Byte(std::clamp(1700.f * margin, 0.f, 255.f));
      }
    }
    int value = (high << p.depth) | (color ^ mask(i, p.depth));
    for (int j = plan.bits - 1; j >= 0 && bit < plan.bytes * 8; --j, ++bit) {
      wire[bit / 8] |= ((value >> j) & 1) << (7 - bit % 8);
      confidence[bit / 8] = std::min(confidence[bit / 8], certainty);
    }
  }
  // During a single exposure different color estimates may recover
  // different blocks. Reuse only blocks that already passed all syndromes.
  std::vector<Bytes> local;
  auto &blocks = recovered ? *recovered : local;
  blocks.resize(plan.blocks);
  bool complete = true;
  for (int b = 0; b < plan.blocks; ++b) {
    if (!blocks[b].empty())
      continue;
    int len = plan.length(b), r = plan.parity(b);
    Bytes word(len), weights(len);
    for (int i = 0; i < len; ++i) {
      word[i] = wire[i * plan.blocks + b];
      weights[i] = confidence[i * plan.blocks + b];
    }
    if (!correct(word, r, weights)) {
      if (!recovered)
        return 0;
      complete = false;
      continue;
    }
    blocks[b].assign(word.begin(), word.end() - r);
  }
  if (!complete)
    return 0;
  Bytes payload;
  payload.reserve(plan.size());
  for (auto &block : blocks)
    payload.insert(payload.end(), block.begin(), block.end());
  int result = extract(payload, "HMX2", out, cap, false);
  if (!result)
    blocks.clear();
  return result;
}
} // namespace hexmatrix
