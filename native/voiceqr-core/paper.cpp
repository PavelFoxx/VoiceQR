// A second geometry estimate for a dense symbol on a plain sheet. Locate
// the four outer edges using saturated pixels. Keep RGB for actual decoding.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <vector>
extern "C" {
#include "jabcode.h"

#include "detector.h"
int decodeMaster(jab_bitmap *, jab_decoded_symbol *);
jab_data *decodeData(jab_data *);
int voiceqrOuterSide(jab_bitmap *, jab_point *);
}
namespace {
struct Pt {
  double x, y;
  Pt operator+(Pt b) const { return {x + b.x, y + b.y}; }
  Pt operator-(Pt b) const { return {x - b.x, y - b.y}; }
  Pt operator*(double s) const { return {x * s, y * s}; }
  double dot(Pt b) const { return x * b.x + y * b.y; }
  double norm() const { return std::hypot(x, y); }
  Pt normal() const { return {-y, x}; }
};
struct Edge {
  Pt p, d;
};
bool fit(const std::vector<Pt> &cloud, Pt a, Pt b, Edge &edge) {
  double length = (b - a).norm();
  if (length < 60)
    return false;
  Pt d = (b - a) * (1 / length);
  // Take the outermost colored pixel in each strip along the side, then
  // iteratively discard gaps in the perimeter (white and black modules).
  for (int pass = 0; pass < 4; pass++) {
    Pt normal = d.normal();
    std::array<double, 128> edgeY;
    edgeY.fill(1e8);
    for (auto p : cloud) {
      double t = (p - a).dot(d) / length;
      if (t < .025 || t > .975)
        continue;
      double y = (p - a).dot(normal);
      if (y < -length * .07)
        continue;
      int k = int(128 * t);
      edgeY[k] = std::min(edgeY[k], y);
    }
    auto sorted = edgeY;
    std::sort(sorted.begin(), sorted.end());
    if (sorted[52] > length * .065)
      return false;
    double cut = sorted[38] + (pass == 0 ? length * .012 : 1.55);
    double sx = 0, sy = 0, sxx = 0, sxy = 0, num = 0;
    for (int i = 0; i < 128; i++)
      if (edgeY[i] <= cut) {
        double x = (i + .5) * length / 128;
        double y = edgeY[i];
        sx += x;
        sy += y;
        sxx += x * x;
        sxy += x * y;
        num++;
      }
    if (num < 26)
      return false;
    double slope = (num * sxy - sx * sy) / (num * sxx - sx * sx);
    a = a + normal * ((sy - slope * sx) / num);
    d = d + normal * slope;
    d = d * (1 / d.norm());
  }
  edge = {a - d.normal() * .45, d};
  return true;
}
bool corners(jab_bitmap *im, jab_point *q) {
  const int w = im->width, h = im->height;
  std::vector<Pt> cloud;
  std::vector<int> top(w, h), bottom(w, -1);
  int population = 0;
  for (int y = 0; y < h; y++) {
    int left = w, right = -1;
    for (int x = 0; x < w; x++) {
      const auto *p = im->pixel + 4 * (y * w + x);
      int spread = std::max({p[0], p[1], p[2]}) - std::min({p[0], p[1], p[2]});
      if (spread < 88)
        continue;
      left = std::min(left, x);
      right = x;
      top[x] = std::min(top[x], y);
      bottom[x] = y;
      population++;
    }
    if (right >= 0) {
      cloud.push_back({left + .5, y + .5});
      cloud.push_back({right + .5, y + .5});
    }
  }
  if (population < w * h / 50)
    return false;
  for (int x = 0; x < w; x++)
    if (bottom[x] >= 0) {
      cloud.push_back({x + .5, top[x] + .5});
      cloud.push_back({x + .5, bottom[x] + .5});
    }
  // Estimate orientation independent of camera rotation.
  Pt axis = {1, 0};
  double area = 1e15;
  for (int i = -15; i < 15; i++) {
    double t = i * 3.141592653589793 / 60;
    Pt u{cos(t), sin(t)}, v = u.normal();
    double x0 = 1e8, y0 = 1e8, x1 = -1e8, y1 = -1e8;
    for (auto p : cloud) {
      x0 = std::min(x0, u.dot(p));
      x1 = std::max(x1, u.dot(p));
      y0 = std::min(y0, v.dot(p));
      y1 = std::max(y1, v.dot(p));
    }
    if ((x1 - x0) * (y1 - y0) < area) {
      area = (x1 - x0) * (y1 - y0);
      axis = u;
    }
  }
  if (population < area * .18)
    return false;
  Pt approximate[4];
  Edge edges[4];
  for (int k = 0; k < 4; k++) {
    Pt u = axis + axis.normal();
    approximate[k] =
        *std::min_element(cloud.begin(), cloud.end(),
                          [&](Pt a, Pt b) { return a.dot(u) < b.dot(u); });
    axis = axis.normal();
  }
  for (int k = 0; k < 4; k++)
    if (!fit(cloud, approximate[k], approximate[(k + 1) % 4], edges[k]))
      return false;
  for (int k = 0; k < 4; k++) {
    Edge a = edges[k], b = edges[(k + 3) % 4];
    double denom = a.d.dot(b.d.normal());
    if (std::abs(denom) < .65)
      return false;
    Pt p = a.p + a.d * ((b.p - a.p).dot(b.d.normal()) / denom);
    if (!(p.x >= 0 && p.x < w && p.y >= 0 && p.y < h))
      return false;
    q[k] = {(float)p.x, (float)p.y};
  }
  return true;
}
} // namespace
jab_data *paperCode(jab_bitmap *im) {
  jab_point q[4];
  if (!corners(im, q))
    return nullptr;
  int side = voiceqrOuterSide(im, q);
  if (!side)
    return nullptr;
  float n = side;
  auto *pt =
      perspectiveTransform(0, 0, n, 0, n, n, 0, n, q[0].x, q[0].y, q[1].x,
                           q[1].y, q[2].x, q[2].y, q[3].x, q[3].y);
  if (!pt)
    return nullptr;
  // FP0 and FP1 have a black center. FP2 is yellow and FP3 cyan.
  jab_point centers[] = {
      {3.5f, 3.5f}, {n - 3.5f, 3.5f}, {n - 3.5f, n - 3.5f}, {3.5f, n - 3.5f}};
  warpPoints(pt, centers, 4);
  int best = 0, turn = 0;
  for (int t = 0; t < 4; t++) {
    int score = 0;
    for (int i = 0; i < 4; i++) {
      auto c = centers[(i + t) % 4];
      if (!(c.x >= 0 && c.x < im->width && c.y >= 0 && c.y < im->height)) {
        free(pt);
        return nullptr;
      }
      auto p = im->pixel + 4 * ((int)c.y * im->width + (int)c.x);
      int rgb = i == 2 ? 6 : i == 3 ? 3 : 0;
      for (int j = 0; j < 3; j++)
        score += (rgb & (4 >> j)) ? p[j] : 255 - p[j];
    }
    if (score > best) {
      best = score;
      turn = t;
    }
  }
  free(pt);
  if (best < 2160)
    return nullptr;
  std::rotate(q, q + turn, q + 4);
  pt = perspectiveTransform(0, 0, n, 0, n, n, 0, n, q[0].x, q[0].y, q[1].x,
                            q[1].y, q[2].x, q[2].y, q[3].x, q[3].y);
  if (!pt)
    return nullptr;
  auto *m = samplePrimary(im, pt, {side, side});
  free(pt);
  if (!m)
    return nullptr;
  // The multilevel palettes need the measured RGB samples. Retry with
  // saturated channels only for older, low-color printed symbols.
  auto decode = [&](bool &legacy) -> jab_data * {
    jab_decoded_symbol sym{};
    sym.side_size = {side, side};
    bool ok = decodeMaster(m, &sym) == JAB_SUCCESS;
    legacy = sym.metadata.Nc <= 2;
    auto *result = ok && sym.data ? decodeData(sym.data) : nullptr;
    free(sym.palette);
    free(sym.data);
    return result;
  };
  bool legacy = false;
  jab_data *data = decode(legacy);
  if (!data && legacy) {
    for (int i = 0; i < side * side * 4; i++)
      m->pixel[i] = m->pixel[i] >= 128 ? 255 : 0;
    data = decode(legacy);
  }
  free(m);
  return data;
}
