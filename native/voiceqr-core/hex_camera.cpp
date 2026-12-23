// Camera path for HexMatrix 1 and 2. Find the QR function patterns, then sample
// the original camera pixels (one interpolation, even for an oblique view).
#include "hexmatrix.h"
#include <chrono>

namespace {
using namespace hexmatrix;
struct Vec {
  double x, y;
  Vec operator+(Vec v) const { return {x + v.x, y + v.y}; }
  Vec operator-(Vec v) const { return {x - v.x, y - v.y}; }
  Vec operator*(double k) const { return {x * k, y * k}; }
  double dot(Vec v) const { return x * v.x + y * v.y; }
  double cross(Vec v) const { return x * v.y - y * v.x; }
  double length() const { return std::sqrt(dot(*this)); }
  Vec unit() const { return *this * (1 / length()); }
};
using RGB = std::array<double, 3>;
double luma(const RGB &c) { return .299 * c[0] + .587 * c[1] + .114 * c[2]; }
struct Camera {
  const Byte *pixels;
  int w, h, stride;
  double threshold = 127, contrast = 255;

  const Byte *at(int x, int y) const { return pixels + y * stride + 4 * x; }
  int gray(int x, int y) const {
    const auto *p = at(x, y);
    return (77 * p[0] + 150 * p[1] + 29 * p[2]) >> 8;
  }
  bool contains(Vec p) const {
    return p.x >= 0 && p.y >= 0 && p.x < w - 1 && p.y < h - 1;
  }
  RGB sample(Vec p) const {
    if (!contains(p))
      return {255, 255, 255};
    int x = int(p.x), y = int(p.y);
    double dx = p.x - x, dy = p.y - y;
    auto *a = at(x, y);
    RGB c;
    for (int k = 0; k < 3; ++k)
      c[k] = ((1 - dx) * a[k] + dx * a[k + 4]) * (1 - dy) +
             ((1 - dx) * a[stride + k] + dx * a[stride + k + 4]) * dy;
    return c;
  }
  double light(Vec p) const { return luma(sample(p)); }
  bool calibrate() {
    int hist[256] = {}, n = 0;
    for (int y = 0; y < h; y += 7)
      for (int x = 0; x < w; x += 7) {
        ++hist[gray(x, y)];
        ++n;
      }
    int lo = 0, hi = 255;
    for (int s = 0; lo < 255 && (s += hist[lo]) < n / 40; ++lo) {
    }
    for (int s = 0; hi > 0 && (s += hist[hi]) < n / 40; --hi) {
    }
    contrast = hi - lo;
    threshold = (hi + lo) * .5;
    return contrast >= 55;
  }
};

struct Finder {
  Vec center;
  double pitch;
  int hits;
};
bool ring(const int *r) {
  int total = r[0] + r[1] + r[2] + r[3] + r[4];
  if (total < 23 || r[2] * 7 < total * 2 || r[2] * 7 > total * 4)
    return false;
  for (int j : {0, 1, 3, 4})
    if (r[j] * 14 < total || r[j] * 7 > total * 1.65)
      return false;
  return true;
}
// Cross-check the five runs on a perpendicular line through the central block.
bool crossCheck(const Camera &im, int x, int y, bool vertical, double pitch,
                double &center) {
  int pos = vertical ? y : x, end = vertical ? im.h : im.w;
  auto dark = [&](int i) {
    return (vertical ? im.gray(x, i) : im.gray(i, y)) < im.threshold;
  };
  if (!dark(pos))
    return false;
  int r[5] = {}, stepLimit = int(5 * pitch) + 2;
  for (int sign : {-1, 1}) {
    int i = pos;
    for (int phase = 0; phase < 3; ++phase) {
      while (i >= 0 && i < end && dark(i) == (phase != 1)) {
        if (++r[2 + phase * sign] > stepLimit)
          return false;
        i += sign;
      }
      if (i < 0 || i >= end)
        return false;
      if (phase == 0) {
        if (sign < 0)
          center = i + 1;
        else
          center = (center + i - 1) * .5;
      }
    }
  }
  --r[2];
  return ring(r) && std::abs(r[2] - 3 * pitch) < 1.6 * pitch;
}
std::vector<Finder> finders(const Camera &im) {
  std::vector<Finder> found;
  int step = std::max(1, std::min(im.w, im.h) / 700);
  for (int y = 0; y < im.h; y += step) {
    int runs[5] = {}, start = 0;
    bool black = im.gray(0, y) < im.threshold;
    for (int x = 1; x < im.w; ++x) {
      bool next = im.gray(x, y) < im.threshold;
      if (black == next)
        continue;
      for (int j = 0; j < 4; ++j)
        runs[j] = runs[j + 1];
      runs[4] = x - start;
      start = x;
      black = next;
      if (next || !ring(runs))
        continue;
      double pitch = (runs[0] + runs[1] + runs[2] + runs[3] + runs[4]) / 7.;
      double cx = x - runs[4] - runs[3] - (runs[2] + 1) * .5, cy;
      if (!crossCheck(im, int(cx + .5), y, true, pitch, cy) ||
          !crossCheck(im, int(cx + .5), int(cy + .5), false, pitch, cx))
        continue;
      Vec p{cx, cy};
      bool merged = false;
      for (auto &f : found)
        if ((p - f.center).length() < pitch) {
          ++f.hits;
          f.center = f.center + (p - f.center) * (1. / f.hits);
          f.pitch += (pitch - f.pitch) / f.hits;
          merged = true;
          break;
        }
      if (!merged && found.size() < 128)
        found.push_back({p, pitch, 1});
    }
  }
  found.erase(std::remove_if(found.begin(), found.end(),
                             [&](const Finder &f) {
                               return f.hits < 2 ||
                                      f.hits * step < .55 * f.pitch;
                             }),
              found.end());
  std::sort(found.begin(), found.end(),
            [](auto &a, auto &b) { return a.hits > b.hits; });
  if (found.size() > 10)
    found.resize(10);
  return found;
}

// Refine the three concentric square widths along each side direction.
// Taking the geometric mean of the pitches at the two ends of a projective
// line gives the average pitch, even when the phone is tilted.
double measure(const Camera &im, Vec &p, Vec axis, double estimate) {
  double widths[3] = {}, mid = 0;
  if (im.light(p) > im.threshold)
    return 0;
  for (int sign : {-1, 1}) {
    Vec dir = axis * sign;
    int edge = 0;
    double prev = im.light(p);
    for (double d = .6; d < estimate * 5 && edge < 3; d += .6) {
      double value = im.light(p + dir * d);
      if ((prev < im.threshold) != (value < im.threshold)) {
        double offset = d - .6 + .6 * (im.threshold - prev) / (value - prev);
        widths[edge] += offset;
        mid += sign * offset;
        ++edge;
      }
      prev = value;
    }
    if (edge != 3)
      return 0;
  }
  double pitch = (widths[0] * 3 + widths[1] * 5 + widths[2] * 7) / 83.;
  if (pitch < estimate * .48 || pitch > estimate * 1.6 ||
      std::abs(widths[0] - pitch * 3) > .55 * pitch ||
      std::abs(widths[1] - pitch * 5) > .55 * pitch)
    return 0;
  p = p + axis * (mid / 6);
  return pitch;
}
struct Projection {
  Vec a, b, c;
  double g, h, span;
  Vec map(double x, double y) const {
    double u = (x - 3) / span, v = (y - 3) / span;
    return a +
           (b * (u * (1 + g)) + c * (v * (1 + h))) * (1 / (1 + g * u + h * v));
  }
  bool fourth(Vec d, double q) {
    double det = b.cross(c);
    if (std::abs(det) < 1)
      return false;
    double rx = (d - a).cross(c) / det, ry = b.cross(d - a) / det;
    if (rx + ry < 1.15)
      return false;
    double t = (2 * q - 1) / ((rx + ry - 1) * q);
    g = rx * t - 1;
    h = ry * t - 1;
    return std::abs(g) < .4 && std::abs(h) < .4 && g + h > -.48;
  }
  bool visible(const Camera &im) const {
    for (double x : {-.45, span + 6.45})
      for (double y : {-.45, span + 6.45})
        if (!im.contains(map(x, y)))
          return false;
    return true;
  }
};
struct Candidate {
  Projection map;
  int version = 0;
  double quality = 0;
};

double match(const Camera &im, const Projection &p, const Layout &grid) {
  int errors = 0, total = 0;
  // Ignore the finders here: they look the same in every version.
  for (int y = 0; y < grid.n; ++y)
    for (int x = 0; x < grid.n; ++x) {
      int bit = grid.cells[y * grid.n + x];
      if (bit < 0 || (x < 8 && (y < 8 || y >= grid.n - 8)) ||
          (x >= grid.n - 8 && y < 8))
        continue;
      ++total;
      errors += (im.light(p.map(x, y)) < im.threshold) != bool(bit);
    }
  return 1. - double(errors) / total;
}
void alignCorner(const Camera &im, Projection &p);
Candidate locate(const Camera &im) {
  auto f = finders(im);
  Candidate result{};
  int attempts = 0;
  for (auto &first : f)
    for (auto &right : f)
      for (auto &down : f) {
        Vec a = first.center, b = right.center, c = down.center;
        Vec u = b - a, v = c - a;
        if (u.cross(v) <= 0)
          continue;
        double dx = u.length(), dy = v.length();
        if (dx < 12 * first.pitch * .65 || dy < 12 * first.pitch * .65 ||
            std::abs(u.dot(v)) > .38 * dx * dy || dx > 1.5 * dy ||
            dy > 1.5 * dx)
          continue;
        u = u.unit();
        v = v.unit();
        double ax = measure(im, a, u, first.pitch),
               ay = measure(im, a, v, first.pitch);
        double bx = measure(im, b, u, right.pitch),
               cy = measure(im, c, v, down.pitch);
        if (!ax || !ay || !bx || !cy || !measure(im, b, v, right.pitch) ||
            !measure(im, c, u, down.pitch))
          continue;
        double nx = (b - a).length() / std::sqrt(ax * bx);
        double ny = (c - a).length() / std::sqrt(ay * cy);
        if (std::abs(nx - ny) > std::max(3., .12 * nx) || nx < 11 || nx > 190)
          continue;
        double g = std::sqrt(ax / bx) - 1, h = std::sqrt(ay / cy) - 1;
        if (std::abs(g) > .35 || std::abs(h) > .35 || g + h < -.45)
          continue;
        int guess = int(std::round(((nx + ny) * .5 - 10) / 4));
        for (int version = std::max(1, guess - 2);
             version <= std::min(40, guess + 2); ++version) {
          Layout grid(version);
          Projection p{a, b - a, c - a, g, h, double(grid.n - 7)};
          double score = match(im, p, grid);
          if (score < .94 && score > .55) {
            auto corrected = p;
            alignCorner(im, corrected);
            double aligned = match(im, corrected, grid);
            if (aligned > score) {
              p = corrected;
              score = aligned;
            }
          }
          if (score > result.quality)
            result = {p, version, score};
        }
        if (result.quality > .91 || ++attempts >= 8)
          return result;
      }
  return result;
}

// Search for the fourth correspondence at the bottom-right alignment mark.
// Its 5x5 ring is present in every version except V1.
void alignCorner(const Camera &im, Projection &p) {
  if (p.span == 14)
    return;
  Vec origin = p.map(p.span, p.span);
  Vec dx = p.map(p.span + 1, p.span) - origin,
      dy = p.map(p.span, p.span + 1) - origin;
  double best = .63;
  Vec chosen = origin;
  int radius = int(std::ceil(4 * (.8 + .035 * p.span)));
  for (int j = -radius; j <= radius; ++j)
    for (int i = -radius; i <= radius; ++i) {
      Vec center = origin + dx * (i * .25) + dy * (j * .25);
      double black = 0, white = 0;
      for (int y = -2; y <= 2; ++y)
        for (int x = -2; x <= 2; ++x) {
          double light = im.light(center + dx * x + dy * y);
          if (std::max(std::abs(x), std::abs(y)) == 1)
            white += light;
          else
            black += light;
        }
      double score =
          (white / 8 - black / 17) / im.contrast - .008 * std::hypot(i, j);
      if (score > best) {
        best = score;
        chosen = center;
      }
    }
  Projection adjusted = p;
  if ((chosen - origin).length() > .001 &&
      adjusted.fourth(chosen, (p.span - 3) / p.span))
    p = adjusted;
}

// Fit the eight free coefficients of a homography using subpixel edge
// crossings between known dark and light modules. An edge constrains motion
// perpendicular to it only, so no corner pixel has to be identified exactly.
struct Fit {
  double matrix[8][9] = {};
  void add(double u, double v, bool vertical, double shift, double weight) {
    double z = vertical ? v : u;
    double row[9] = {0, 0, 0, 0, 0, 0, -u * z, -v * z, shift};
    int j = vertical ? 3 : 0;
    row[j] = 1;
    row[j + 1] = u;
    row[j + 2] = v;
    for (int a = 0; a < 8; ++a)
      for (int b = 0; b <= 8; ++b)
        matrix[a][b] += weight * row[a] * row[b];
  }
  bool solve() {
    for (int j = 0; j < 8; ++j) {
      int pivot = j;
      for (int k = j + 1; k < 8; ++k)
        if (std::abs(matrix[k][j]) > std::abs(matrix[pivot][j]))
          pivot = k;
      if (std::abs(matrix[pivot][j]) < 1e-6)
        return false;
      std::swap(matrix[j], matrix[pivot]);
      double d = matrix[j][j];
      for (int i = j; i <= 8; ++i)
        matrix[j][i] /= d;
      for (int k = 0; k < 8; ++k)
        if (k != j) {
          double f = matrix[k][j];
          for (int i = j; i <= 8; ++i)
            matrix[k][i] -= f * matrix[j][i];
        }
    }
    return true;
  }
  Vec displacement(double u, double v) const {
    double d = matrix[6][8] * u + matrix[7][8] * v;
    return {matrix[0][8] + matrix[1][8] * u + matrix[2][8] * v - d * u,
            matrix[3][8] + matrix[4][8] * u + matrix[5][8] * v - d * v};
  }
};
struct Residual {
  Vec position{}, offset{};
  int countX = 0, countY = 0;
};
struct Mesh {
  Projection projection;
  std::vector<Residual> local;
  Vec offset(double x, double y) const {
    double sx = 0, sy = 0, wx = 0, wy = 0;
    for (auto &r : local) {
      Vec d = Vec{x, y} - r.position;
      double w = 1 / (16 + d.dot(d));
      w *= w;
      if (r.countX >= 3) {
        wx += w;
        sx += w * r.offset.x / r.countX;
      }
      if (r.countY >= 3) {
        wy += w;
        sy += w * r.offset.y / r.countY;
      }
    }
    return {wx ? sx / wx : 0, wy ? sy / wy : 0};
  }
};
Mesh refine(const Camera &im, Projection p, const Layout &grid) {
  Projection aligned = p;
  alignCorner(im, aligned);
  if (match(im, aligned, grid) >= match(im, p, grid))
    p = aligned;
  int n = grid.n, blocks = (n + 8) / 9;
  for (int pass = 0; pass < 5; ++pass) {
    Fit fit;
    std::vector<Residual> residuals(blocks * blocks);
    for (int y = 0; y < n; ++y)
      for (int x = 0; x < n; ++x) {
        int bit = grid.cells[y * n + x];
        if (bit < 0)
          continue;
        for (int axis = 0; axis < 2; ++axis) {
          int xx = x + 1 - axis, yy = y + axis;
          if (xx >= n || yy >= n || grid.cells[yy * n + xx] != 1 - bit)
            continue;
          Vec from = p.map(x, y), dir = p.map(xx, yy) - from;
          double a = im.light(from), b = im.light(from + dir);
          if ((b - a) * (bit ? 1 : -1) < im.contrast * .52)
            continue;
          double half = (a + b) * .5, lo = 0, hi = 1;
          for (int step = 0; step < 7; ++step) {
            double t = (lo + hi) * .5;
            if ((im.light(from + dir * t) < half) == bool(bit))
              lo = t;
            else
              hi = t;
          }
          double shift = (lo + hi) * .5 - .5;
          double mx = (x + xx) * .5, my = (y + yy) * .5;
          double weight = 1 / (1 + std::pow(shift * (pass ? 8. : 3.), 2));
          fit.add((mx - 3) / p.span, (my - 3) / p.span, axis, shift, weight);
          if (pass == 4 && std::abs(shift) < .28) {
            auto &r = residuals[(y / 9) * blocks + x / 9];
            r.position = r.position + Vec{mx, my};
            if (axis) {
              r.offset.y += shift;
              ++r.countY;
            } else {
              r.offset.x += shift;
              ++r.countX;
            }
          }
        }
      }
    if (pass == 4) {
      Mesh mesh{p, {}};
      for (auto &r : residuals)
        if (r.countX >= 3 || r.countY >= 3) {
          r.position = r.position * (1. / (r.countX + r.countY));
          mesh.local.push_back(r);
        }
      return mesh;
    }
    if (!fit.solve())
      break;
    auto corner = [&](int u, int v) {
      Vec d = fit.displacement(u, v);
      return p.map(3 + u * p.span + d.x, 3 + v * p.span + d.y);
    };
    Vec a = corner(0, 0), b = corner(1, 0), c = corner(0, 1), d = corner(1, 1);
    Projection improved{a, b - a, c - a, 0, 0, p.span};
    if (!improved.fourth(d, 1))
      break;
    p = improved;
  }
  return {p, {}};
}

// Templates include a small optical blur on the 5x7 dot pattern. A normalized
// correlation estimates the ink strength independently for every cell.
using Pattern = std::array<float, 35>;
struct Templates {
  std::array<Pattern, 16> dots{};
  Templates(float blur) {
    for (int c = 0; c < 16; ++c) {
      auto on = [&](int x, int y) {
        return x >= 0 && x < 5 && y >= 0 && y < 7 && (font[c][y] & (16 >> x));
      };
      double norm = 0;
      for (int y = 0; y < 7; ++y)
        for (int x = 0; x < 5; ++x) {
          float a =
              (1 - 4 * blur) * on(x, y) + blur * (on(x - 1, y) + on(x + 1, y) +
                                                  on(x, y - 1) + on(x, y + 1));
          dots[c][y * 5 + x] = a;
          norm += a * a;
        }
      for (auto &value : dots[c])
        value /= std::sqrt(norm);
    }
  }
};
struct WhiteBalance {
  RGB black{}, white{};
  WhiteBalance(const Camera &im, const Projection &p, const Layout &grid) {
    int nb = 0, nw = 0;
    for (int i = 0; i < grid.n * grid.n; ++i) {
      int bit = grid.cells[i];
      if (bit < 0)
        continue;
      auto c = im.sample(p.map(i % grid.n, i / grid.n));
      if ((luma(c) < im.threshold) != bool(bit))
        continue;
      auto &target = bit ? black : white;
      for (int j = 0; j < 3; ++j)
        target[j] += c[j];
      ++(bit ? nb : nw);
    }
    for (int j = 0; j < 3; ++j) {
      black[j] /= std::max(1, nb);
      white[j] /= std::max(1, nw);
    }
  }
  double normalize(double v, int j) const {
    return std::clamp((v - black[j]) * 255 / std::max(35., white[j] - black[j]),
                      0., 255.);
  }
};
struct Reading {
  GlyphScores score{};
  RGB bg{};
  RGB interior{};
  int best() const {
    return int(std::max_element(score.begin(), score.end()) - score.begin());
  }
};
Reading readCell(const Camera &im, const Mesh &mesh,
                 const WhiteBalance &balance, const Templates &templates,
                 Point cell) {
  Vec offset = mesh.offset(cell.x, cell.y);
  double x = cell.x + offset.x, y = cell.y + offset.y;
  auto &p = mesh.projection;
  Vec center = p.map(x, y);
  Vec dx = (p.map(x + .5, y) - p.map(x - .5, y)) * (1. / 16);
  Vec dy = (p.map(x, y + .5) - p.map(x, y - .5)) * (1. / 16);
  auto sample = [&](double u, double v) {
    return im.sample(center + dx * u + dy * v);
  };
  RGB bg{};
  for (int row = -6; row <= 6; row += 2)
    for (double side : {-6.5, 6.5}) {
      auto c = sample(side, row);
      for (int j = 0; j < 3; ++j)
        bg[j] += c[j] / 14;
    }
  // Estimate the actual ink direction in RGB. A dark glyph on saturated
  // blue and a light glyph on dark red cannot share a luminance threshold.
  std::array<RGB, 35> dots;
  RGB ink{};
  for (int k = 0; k < 35; ++k) {
    auto c = sample(2 * (k % 5) - 4, 2 * (k / 5) - 6);
    for (int j = 0; j < 3; ++j) {
      dots[k][j] = c[j] - bg[j];
      ink[j] += dots[k][j];
    }
  }
  double length =
      std::sqrt(ink[0] * ink[0] + ink[1] * ink[1] + ink[2] * ink[2]);
  for (double &v : ink)
    v /= std::max(1., length);
  Pattern coverage{};
  double norm = 0;
  for (int k = 0; k < 35; ++k) {
    for (int j = 0; j < 3; ++j)
      coverage[k] += ink[j] * dots[k][j];
    norm += coverage[k] * coverage[k];
  }
  Reading r;
  for (int c = 0; c < 16; ++c) {
    double sum = 0;
    for (int k = 0; k < 35; ++k)
      sum += templates.dots[c][k] * coverage[k];
    r.score[c] = sum / std::max(50., std::sqrt(norm));
  }
  for (int j = 0; j < 3; ++j) {
    r.bg[j] = balance.normalize(bg[j], j);
    // At low pitch the margins overlap the neighboring cells. Use another
    // estimate from the center, calibrated with matching printed references.
    double sum = 0;
    for (int k = 5; k < 30; ++k)
      sum += dots[k][j];
    r.interior[j] = balance.normalize(bg[j] + sum / 25, j);
  }
  return r;
}

// The reversible background mask spreads levels across the palette. Learn
// their positions separately for R, G and B to compensate for display gamma.
// Always try the nominal sRGB palette first.
using ToneMap = std::array<Byte, 256>;
ToneMap learnLevels(const std::array<int, 256> &hist, int count, int bits) {
  int levels = 1 << bits;
  double center[8] = {};
  int value = 0, sum = hist[0];
  for (int i = 0; i < levels; ++i) {
    while (value < 255 && sum * 2 * levels < (2 * i + 1) * count)
      sum += hist[++value];
    center[i] = value;
  }
  ToneMap lookup{};
  for (int iteration = 0; iteration < 6; ++iteration) {
    double total[8] = {}, weight[8] = {};
    int k = 0;
    for (int v = 0; v <= 255; ++v) {
      while (k + 1 < levels && 2 * v > center[k] + center[k + 1])
        ++k;
      total[k] += v * hist[v];
      weight[k] += hist[v];
      lookup[v] = Byte((255 * k + (levels - 1) / 2) / (levels - 1));
    }
    for (int i = 0; i < levels; ++i)
      if (weight[i])
        center[i] = total[i] / weight[i];
  }
  return lookup;
}

int decode(const Layout &grid, const std::vector<Reading> &cells, Byte *out,
           int cap) {
  int n = int(cells.size());
  Bytes background(n * 3), glyphs(n);
  std::array<int, 256> hist[3] = {};
  bool zero = false;
  for (int i = 0; i < n; ++i) {
    glyphs[i] = cells[i].best();
    zero |= glyphs[i] == 0;
    for (int j = 0; j < 3; ++j) {
      background[3 * i + j] = Byte(cells[i].bg[j] + .5);
      ++hist[j][background[3 * i + j]];
    }
  }
  auto profile = detectProfile(background);
  std::vector<GlyphScores> scores;
  std::vector<Bytes> recovered;
  if (profile.level) {
    scores.reserve(n);
    for (auto &cell : cells)
      scores.push_back(cell.score);
    if (int result = recover(grid, profile, glyphs, background, &scores, out,
                             cap, &recovered))
      return result;
    if (profile.depth == 8) {
      Bytes inside(3 * n);
      for (int i = 0; i < n; ++i)
        for (int j = 0; j < 3; ++j)
          inside[3 * i + j] = Byte(cells[i].interior[j] + .5);
      if (int result = recover(grid, profile, glyphs, inside, &scores, out, cap,
                               &recovered))
        return result;
    }
  }
  // With a colored background the HMX1 magic is entirely in the first
  // 20 fills. Reject wrong palettes before attempting base-15 conversion.
  auto tryPalette = [&](const Bytes &rgb, int depth) {
    for (int base : {16, 15}) {
      if (base == 15 && zero)
        continue;
      if (depth) {
        int pad = (int(n * std::log2(base)) + depth * n) % 8;
        uint64_t prefix = 0;
        int bits = 0;
        for (int i = 0; bits < 32 + pad; ++i, bits += depth)
          prefix = (prefix << depth) |
                   (indexOf(&rgb[i * 3], depth) ^ mask(i, depth));
        if ((prefix >> (bits - 32 - pad)) != 0x484d5831u)
          continue;
      }
      int result = unpack(grid, glyphs, rgb, base, depth, out, cap, true);
      if (result)
        return result;
    }
    return 0;
  };
  if (!profile.level)
    for (int depth : {8, 7, 6, 5, 4, 3, 2, 0})
      if (int result = tryPalette(background, depth))
        return result;
  ToneMap maps[3][4] = {};
  for (int j = 0; j < 3; ++j)
    for (int bits = 1; bits <= 3; ++bits)
      maps[j][bits] = learnLevels(hist[j], n, bits);
  Bytes adjusted(background.size());
  for (int depth : {8, 7, 6, 5, 4, 3, 2}) {
    if (profile.level && depth != profile.depth)
      continue;
    for (int i = 0; i < n; ++i)
      for (int j = 0; j < 3; ++j)
        adjusted[3 * i + j] =
            maps[j][channels[depth][j]][background[3 * i + j]];
    if (int result = profile.level ? recover(grid, profile, glyphs, adjusted,
                                             nullptr, out, cap, &recovered)
                                   : tryPalette(adjusted, depth))
      return result;
  }
  return 0;
}

// Keep a short moving average of the aligned cell measurements, never of
// the raw image. Reset on a new code or a pause. HD photos are independent.
struct History {
  using Clock = std::chrono::steady_clock;
  Clock::time_point last{};
  std::vector<Reading> cells;
  int count = 0;
  bool merge(const std::vector<Reading> &current) {
    auto now = Clock::now();
    bool same =
        cells.size() == current.size() && now - last < std::chrono::seconds(3);
    last = now;
    if (same) {
      int diff = 0, samples = 0, changes = 0;
      for (size_t i = 0; i < cells.size();
           i += std::max<size_t>(1, cells.size() / 128)) {
        ++samples;
        changes += cells[i].best() != current[i].best();
        bool changed = false;
        for (int j = 0; j < 3; ++j)
          changed |= std::abs(cells[i].bg[j] - current[i].bg[j]) > 45;
        diff += changed;
      }
      // The 256-color profile can still be readable when individual
      // characters are below the optical resolution of a preview frame.
      same = diff * 5 < samples && changes * 5 < samples;
      if (!same && diff * 14 < samples) {
        Bytes rgb(3 * current.size());
        for (size_t i = 0; i < current.size(); ++i)
          for (int j = 0; j < 3; ++j)
            rgb[3 * i + j] = Byte(current[i].bg[j] + .5);
        same = detectProfile(rgb).depth == 8;
      }
    }
    if (!same) {
      count = 1;
      cells = current;
      return false;
    }
    count = std::min(count + 1, 5);
    for (size_t i = 0; i < cells.size(); ++i) {
      for (int j = 0; j < 3; ++j) {
        cells[i].bg[j] += (current[i].bg[j] - cells[i].bg[j]) / count;
        cells[i].interior[j] +=
            (current[i].interior[j] - cells[i].interior[j]) / count;
      }
      for (int j = 0; j < 16; ++j)
        cells[i].score[j] += (current[i].score[j] - cells[i].score[j]) / count;
    }
    return true;
  }
};
} // namespace

extern "C" int vq_hex_camera(const uint8_t *rgba, int w, int h, int stride,
                             uint8_t *out, int cap, int live) {
  if (!rgba || !out || w < 120 || h < 120 || w > 4608 || h > 4608 ||
      stride < 4 * w || stride > 32768)
    return 0;
  Camera im{rgba, w, h, stride};
  if (!im.calibrate())
    return 0;
  auto candidate = locate(im);
  if (!candidate.version || candidate.quality < .67)
    return 0;
  Layout grid(candidate.version);
  auto mesh = refine(im, candidate.map, grid);
  auto &p = mesh.projection;
  if (!p.visible(im) || match(im, p, grid) < .89)
    return 0;
  double pitch = std::min(p.b.length(), p.c.length()) / p.span;
  if (pitch < 4.25)
    return VQ_HEX_SMALL;
  WhiteBalance balance(im, p, grid);
  Templates templates(std::clamp(float(1.5 / pitch - .03), .01f, .14f));
  std::vector<Reading> cells;
  cells.reserve(grid.data.size());
  for (auto cell : grid.data) {
    auto r = readCell(im, mesh, balance, templates, cell);
    cells.push_back(r);
  }
  int result = decode(grid, cells, out, cap);
  if (live) {
    static thread_local History history;
    if (!result && history.merge(cells))
      result = decode(grid, history.cells, out, cap);
    if (result)
      history = {};
  }
  if (result)
    return result;
  return pitch < 12 ? VQ_HEX_SMALL : VQ_HEX_BLUR;
}
