#include "Spot.h"

#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QSaveFile>
#include <QtEndian>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cmath>
#include <random>

#include "../managers/LogManager.h"

namespace photon::spot {

namespace {

const std::vector<float>& linearLut() {
  static const std::vector<float> lut = [] {
    std::vector<float> t(65536);
    for (int i = 0; i < 65536; ++i) {
      const float v = i / 65535.0f;
      t[i] = v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    }
    return t;
  }();
  return lut;
}

quint16 encode(float linear) {
  const float v = std::clamp(linear, 0.0f, 1.0f);
  const float s = v <= 0.0031308f ? v * 12.92f
                                  : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
  return quint16(std::lround(std::clamp(s, 0.0f, 1.0f) * 65535.0f));
}

QString modeName(Spot::Mode m) {
  switch (m) {
    case Spot::Clone: return QStringLiteral("clone");
    case Spot::Fill: return QStringLiteral("fill");
    case Spot::Heal: break;
  }
  return QStringLiteral("heal");
}

// Membrane (Laplace) interpolation on a masked grid: kind 0 = outside,
// 1 = unknown, 2 = fixed. Unknown cells get the harmonic interpolation of the
// fixed ones (coarse-to-fine Gauss-Seidel), in place in `value`.
void solveMembrane(int w, int h, const std::vector<uint8_t>& kind,
                   std::vector<float>& value) {
  if (w <= 0 || h <= 0) return;
  // Coarse level first (it carries the low frequencies the fine relaxation
  // would take thousands of sweeps to spread).
  if (w > 16 && h > 16) {
    const int cw = (w + 1) / 2, ch = (h + 1) / 2;
    std::vector<uint8_t> ck(size_t(cw) * ch, 0);
    std::vector<float> cv(size_t(cw) * ch, 0.0f);
    for (int y = 0; y < ch; ++y)
      for (int x = 0; x < cw; ++x) {
        float sum = 0.0f;
        int fixed = 0;
        bool unknown = false;
        for (int dy = 0; dy < 2; ++dy)
          for (int dx = 0; dx < 2; ++dx) {
            const int fx = 2 * x + dx, fy = 2 * y + dy;
            if (fx >= w || fy >= h) continue;
            const size_t i = size_t(fy) * w + fx;
            if (kind[i] == 2) {
              sum += value[i];
              ++fixed;
            } else if (kind[i] == 1) {
              unknown = true;
            }
          }
        const size_t c = size_t(y) * cw + x;
        if (fixed > 0) {
          ck[c] = 2;
          cv[c] = sum / float(fixed);
        } else if (unknown) {
          ck[c] = 1;
        }
      }
    solveMembrane(cw, ch, ck, cv);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t i = size_t(y) * w + x;
        if (kind[i] == 1) value[i] = cv[size_t(y / 2) * cw + x / 2];
      }
  } else {
    // Coarsest: start from the mean of the fixed cells.
    double sum = 0.0;
    int n = 0;
    for (size_t i = 0; i < kind.size(); ++i)
      if (kind[i] == 2) {
        sum += value[i];
        ++n;
      }
    const float mean = n > 0 ? float(sum / n) : 0.0f;
    for (size_t i = 0; i < kind.size(); ++i)
      if (kind[i] == 1) value[i] = mean;
  }
  // Fine levels only correct the detail the coarse one could not carry.
  const int sweeps = !(w > 16 && h > 16) ? 400 : (qint64(w) * h > 65536 ? 10 : 40);
  for (int it = 0; it < sweeps; ++it) {
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t i = size_t(y) * w + x;
        if (kind[i] != 1) continue;
        float sum = 0.0f;
        int n = 0;
        if (x > 0 && kind[i - 1]) { sum += value[i - 1]; ++n; }
        if (x + 1 < w && kind[i + 1]) { sum += value[i + 1]; ++n; }
        if (y > 0 && kind[i - w]) { sum += value[i - w]; ++n; }
        if (y + 1 < h && kind[i + w]) { sum += value[i + w]; ++n; }
        if (n > 0) value[i] = sum / float(n);
      }
  }
}

}  // namespace

// --- JSON ---------------------------------------------------------------------

Spot spotFromJson(const QJsonObject& o) {
  Spot s;
  s.id = o.value(QStringLiteral("id")).toString();
  const QString mode = o.value(QStringLiteral("mode")).toString();
  s.mode = mode == QLatin1String("clone")  ? Spot::Clone
           : mode == QLatin1String("fill") ? Spot::Fill
                                           : Spot::Heal;
  s.radius = std::max(1e-4f, float(o.value(QStringLiteral("r")).toDouble(0.01)));
  s.feather = std::clamp(float(o.value(QStringLiteral("feather")).toDouble(0.5)), 0.0f, 1.0f);
  s.opacity = std::clamp(float(o.value(QStringLiteral("opacity")).toDouble(1.0)), 0.0f, 1.0f);
  const QJsonArray pts = o.value(QStringLiteral("pts")).toArray();
  for (qsizetype i = 0; i + 1 < pts.size(); i += 2)
    s.points.emplace_back(pts[i].toDouble(), pts[i + 1].toDouble());
  s.offset = QPointF(o.value(QStringLiteral("dx")).toDouble(),
                     o.value(QStringLiteral("dy")).toDouble());
  s.hasSource = o.contains(QStringLiteral("dx"));
  s.autoSource = o.value(QStringLiteral("auto")).toBool(true);
  return s;
}

QJsonObject spotToJson(const Spot& s) {
  auto r5 = [](double v) { return std::round(v * 1e5) / 1e5; };
  QJsonObject o;
  o[QStringLiteral("id")] = s.id;
  if (s.mode != Spot::Heal) o[QStringLiteral("mode")] = modeName(s.mode);
  o[QStringLiteral("r")] = r5(s.radius);
  o[QStringLiteral("feather")] = r5(s.feather);
  if (s.opacity < 1.0f) o[QStringLiteral("opacity")] = r5(s.opacity);
  QJsonArray pts;
  for (const QPointF& p : s.points) {
    pts.append(r5(p.x()));
    pts.append(r5(p.y()));
  }
  o[QStringLiteral("pts")] = pts;
  if (s.hasSource) {
    o[QStringLiteral("dx")] = r5(s.offset.x());
    o[QStringLiteral("dy")] = r5(s.offset.y());
  }
  if (!s.autoSource) o[QStringLiteral("auto")] = false;
  return o;
}

std::vector<Spot> parseSpots(const QJsonArray& spots) {
  std::vector<Spot> out;
  for (const QJsonValue& v : spots) {
    Spot s = spotFromJson(v.toObject());
    if (!s.points.empty()) out.push_back(std::move(s));
  }
  return out;
}

// --- Target -------------------------------------------------------------------

Target target(const Spot& spot, const QSize& size) {
  Target t;
  if (spot.points.empty() || size.isEmpty()) return t;
  const double longEdge = std::max(size.width(), size.height());
  const double r = spot.radius * longEdge;
  double minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30;
  for (const QPointF& p : spot.points) {
    minX = std::min(minX, p.x() * size.width());
    maxX = std::max(maxX, p.x() * size.width());
    minY = std::min(minY, p.y() * size.height());
    maxY = std::max(maxY, p.y() * size.height());
  }
  t.rect = QRect(QPoint(int(std::floor(minX - r - 1)), int(std::floor(minY - r - 1))),
                 QPoint(int(std::ceil(maxX + r + 1)), int(std::ceil(maxY + r + 1)))) &
           QRect(QPoint(0, 0), size);
  if (t.rect.isEmpty()) return t;
  photon::mask::Mask m;
  photon::mask::Stroke st;
  st.radius = spot.radius;
  st.feather = spot.feather;
  st.flow = 1.0f;
  st.points = spot.points;
  m.strokes = {st};
  const photon::mask::Grid grid{
      QRectF(double(t.rect.x()) / size.width(), double(t.rect.y()) / size.height(),
             double(t.rect.width()) / size.width(), double(t.rect.height()) / size.height()),
      t.rect.width(), t.rect.height()};
  t.alpha = photon::mask::rasterize(
                m, photon::mask::frameMap(size, QJsonObject(), false), grid)
                .values;
  return t;
}

// --- Heal ---------------------------------------------------------------------

void apply(QImage& image, const std::vector<Spot>& spots, const FillLookup& fill) {
  if (spots.empty() || image.isNull()) return;
  if (image.format() != QImage::Format_RGBX64 && image.format() != QImage::Format_RGBA64)
    image = image.convertToFormat(QImage::Format_RGBX64);
  const int W = image.width(), H = image.height();
  const std::vector<float>& lut = linearLut();
  auto px = [&](int x, int y) {
    return reinterpret_cast<quint16*>(image.scanLine(std::clamp(y, 0, H - 1))) +
           size_t(std::clamp(x, 0, W - 1)) * 4;
  };

  for (const Spot& spot : spots) {
    const Target t = target(spot, image.size());
    if (t.rect.isEmpty()) continue;
    // One pixel more around the target: the membrane's boundary.
    const QRect roi = t.rect.adjusted(-1, -1, 1, 1) & image.rect();
    const int rw = roi.width(), rh = roi.height();
    const int ox = int(std::lround(spot.offset.x() * W));
    const int oy = int(std::lround(spot.offset.y() * H));
    const FillPatch* patch =
        spot.mode == Spot::Fill && fill ? fill(spot) : nullptr;
    if (!patch && !spot.hasSource) continue;

    std::vector<float> alpha(size_t(rw) * rh, 0.0f);
    for (int y = 0; y < rh; ++y)
      for (int x = 0; x < rw; ++x) {
        const int ix = roi.x() + x - t.rect.x(), iy = roi.y() + y - t.rect.y();
        if (ix >= 0 && iy >= 0 && ix < t.rect.width() && iy < t.rect.height())
          alpha[size_t(y) * rw + x] = t.alpha[size_t(iy) * t.rect.width() + ix];
      }
    // Target and source pixels, linear (read before writing: they can overlap).
    std::vector<float> I(size_t(rw) * rh * 3), S(size_t(rw) * rh * 3);
    for (int y = 0; y < rh; ++y)
      for (int x = 0; x < rw; ++x) {
        const quint16* ti = px(roi.x() + x, roi.y() + y);
        const size_t i = (size_t(y) * rw + x) * 3;
        const int gx = roi.x() + x, gy = roi.y() + y;
        const quint16* si = nullptr;
        quint16 fromPatch[3];
        if (patch && patch->rect.contains(gx, gy)) {
          const size_t pi = (size_t(gy - patch->rect.y()) * patch->rect.width() +
                             (gx - patch->rect.x())) * 3;
          fromPatch[0] = patch->pixels[pi];
          fromPatch[1] = patch->pixels[pi + 1];
          fromPatch[2] = patch->pixels[pi + 2];
          si = fromPatch;
        } else if (patch) {
          si = ti;  // outside the patch: the photo itself
        } else {
          si = px(gx + ox, gy + oy);
        }
        for (int c = 0; c < 3; ++c) {
          I[i + c] = lut[ti[c]];
          S[i + c] = lut[si[c]];
        }
      }

    std::vector<float> Hc(S);  // the healed patch (Clone: the source as is)
    if (spot.mode != Spot::Clone) {
      // Membrane in log space: a smooth multiplicative correction that makes
      // the source meet the target's pixels on the boundary.
      std::vector<uint8_t> kind(size_t(rw) * rh, 0);
      for (int y = 0; y < rh; ++y)
        for (int x = 0; x < rw; ++x) {
          const size_t i = size_t(y) * rw + x;
          if (alpha[i] > 0.0f) {
            kind[i] = 1;
            continue;
          }
          const bool nearTarget =
              (x > 0 && alpha[i - 1] > 0.0f) || (x + 1 < rw && alpha[i + 1] > 0.0f) ||
              (y > 0 && alpha[i - rw] > 0.0f) || (y + 1 < rh && alpha[i + rw] > 0.0f);
          if (nearTarget) kind[i] = 2;
        }
      constexpr float kEps = 1e-5f;
      for (int c = 0; c < 3; ++c) {
        std::vector<float> m(size_t(rw) * rh, 0.0f);
        for (size_t i = 0; i < m.size(); ++i)
          if (kind[i] == 2)
            m[i] = std::log(I[i * 3 + c] + kEps) - std::log(S[i * 3 + c] + kEps);
        solveMembrane(rw, rh, kind, m);
        for (size_t i = 0; i < m.size(); ++i)
          if (kind[i] == 1)
            Hc[i * 3 + c] = (S[i * 3 + c] + kEps) * std::exp(m[i]) - kEps;
      }
    }
    for (int y = 0; y < rh; ++y)
      for (int x = 0; x < rw; ++x) {
        const size_t i = size_t(y) * rw + x;
        const float k = alpha[i] * spot.opacity;
        if (k <= 0.0f) continue;
        quint16* o = px(roi.x() + x, roi.y() + y);
        for (int c = 0; c < 3; ++c)
          o[c] = encode(I[i * 3 + c] + (Hc[i * 3 + c] - I[i * 3 + c]) * k);
      }
  }
}

// --- Source search ------------------------------------------------------------

std::vector<QPointF> findSources(const photon::mask::Guide& guide,
                                 const QSize& sourceSize, const Spot& spot,
                                 const std::vector<Spot>& others, int count) {
  std::vector<QPointF> out;
  if (guide.isEmpty() || spot.points.empty() || sourceSize.isEmpty()) return out;
  const int gw = guide.width, gh = guide.height;
  const double scale = double(gw) / sourceSize.width();
  const double longEdge = std::max(sourceSize.width(), sourceSize.height());
  const double r = std::max(1.0, spot.radius * longEdge * scale);
  const double ringW = std::max({0.5 * r, 6.0 * scale, 1.5});

  // Interior and ring cells, relative to the spot's bounding box origin.
  std::vector<QPointF> pts;
  double minX = 1e30, minY = 1e30, maxX = -1e30, maxY = -1e30;
  for (const QPointF& p : spot.points) {
    pts.emplace_back(p.x() * gw, p.y() * gh);
    minX = std::min(minX, pts.back().x());
    maxX = std::max(maxX, pts.back().x());
    minY = std::min(minY, pts.back().y());
    maxY = std::max(maxY, pts.back().y());
  }
  const int bx0 = int(std::floor(minX - r - ringW)), by0 = int(std::floor(minY - r - ringW));
  const int bx1 = int(std::ceil(maxX + r + ringW)), by1 = int(std::ceil(maxY + r + ringW));
  struct Cell { int x, y; };
  std::vector<Cell> ring, inner;
  for (int y = by0; y <= by1; ++y)
    for (int x = bx0; x <= bx1; ++x) {
      double d = 1e30;
      for (size_t i = 0; i < pts.size(); ++i) {
        const QPointF& a = pts[i];
        const QPointF& b = pts[i + 1 < pts.size() ? i + 1 : i];
        const double dx = b.x() - a.x(), dy = b.y() - a.y();
        const double l2 = dx * dx + dy * dy;
        double t = l2 > 0 ? ((x + 0.5 - a.x()) * dx + (y + 0.5 - a.y()) * dy) / l2 : 0.0;
        t = std::clamp(t, 0.0, 1.0);
        d = std::min(d, std::hypot(x + 0.5 - a.x() - t * dx, y + 0.5 - a.y() - t * dy));
      }
      if (d <= r) inner.push_back({x, y});
      else if (d <= r + ringW) ring.push_back({x, y});
    }
  if (ring.empty()) return out;
  // Large spots: score on an even subset of cells (the search stays ~ms).
  auto thin = [](std::vector<Cell>& v, size_t cap) {
    if (v.size() <= cap) return;
    std::vector<Cell> kept;
    const double stride = double(v.size()) / cap;
    for (size_t k = 0; k < cap; ++k) kept.push_back(v[size_t(k * stride)]);
    v.swap(kept);
  };
  thin(ring, 1500);
  thin(inner, 1500);
  auto inside = [&](int x, int y) { return x >= 0 && y >= 0 && x < gw && y < gh; };
  // The target's ring must be on the photo (cells off it are skipped).
  auto at = [&](const std::vector<float>& f, int x, int y) {
    return f[size_t(std::clamp(y, 0, gh - 1)) * gw + std::clamp(x, 0, gw - 1)];
  };
  auto gradient = [&](int x, int y) {
    return std::abs(at(guide.logLuma, x + 1, y) - at(guide.logLuma, x, y)) +
           std::abs(at(guide.logLuma, x, y + 1) - at(guide.logLuma, x, y));
  };
  double targetTexture = 0.0;
  for (const Cell& c : ring) targetTexture += gradient(c.x, c.y);
  targetTexture /= ring.size();

  // Other spots' targets (guide pixels, with their radius): never sources.
  struct Box { double x0, y0, x1, y1; };
  std::vector<Box> forbidden;
  for (const Spot& o : others) {
    const double orr = o.radius * longEdge * scale;
    Box b{1e30, 1e30, -1e30, -1e30};
    for (const QPointF& p : o.points) {
      b.x0 = std::min(b.x0, p.x() * gw - orr);
      b.x1 = std::max(b.x1, p.x() * gw + orr);
      b.y0 = std::min(b.y0, p.y() * gh - orr);
      b.y1 = std::max(b.y1, p.y() * gh + orr);
    }
    forbidden.push_back(b);
  }
  const double sx0 = minX - r, sy0 = minY - r, sx1 = maxX + r, sy1 = maxY + r;
  auto valid = [&](int ox, int oy) {
    // The source (with its ring) on the photo, off the dilated target and
    // off other spots.
    if (!inside(bx0 + ox, by0 + oy) || !inside(bx1 + ox, by1 + oy)) return false;
    const double cx0 = sx0 + ox, cy0 = sy0 + oy, cx1 = sx1 + ox, cy1 = sy1 + oy;
    if (cx1 > sx0 - ringW && cx0 < sx1 + ringW && cy1 > sy0 - ringW && cy0 < sy1 + ringW)
      return false;
    for (const Box& b : forbidden)
      if (cx1 > b.x0 && cx0 < b.x1 && cy1 > b.y0 && cy0 < b.y1) return false;
    return true;
  };
  auto score = [&](int ox, int oy) {
    double ctx = 0.0;
    for (const Cell& c : ring) {
      const int tx = c.x, ty = c.y, cx = c.x + ox, cy = c.y + oy;
      const double dl = at(guide.logLuma, tx, ty) - at(guide.logLuma, cx, cy);
      const double da = at(guide.okA, tx, ty) - at(guide.okA, cx, cy);
      const double db = at(guide.okB, tx, ty) - at(guide.okB, cx, cy);
      ctx += dl * dl + 400.0 * (da * da + db * db);
    }
    ctx /= ring.size();
    double tex = 0.0;
    const std::vector<Cell>& area = inner.empty() ? ring : inner;
    for (const Cell& c : area) tex += gradient(c.x + ox, c.y + oy);
    tex /= area.size();
    const double dt = tex - targetTexture;
    // Context first, then texture energy, and a slight preference for near.
    return ctx + 2.0 * dt * dt + 1e-4 * (double(ox) * ox + double(oy) * oy) / (r * r);
  };

  const double reach = std::max(8.0 * r, 64.0 * scale);
  const int step = std::max(1, int(std::lround(r / 4.0)));
  struct Candidate { int ox, oy; double score; };
  std::vector<Candidate> cands;
  for (int oy = -int(reach); oy <= int(reach); oy += step)
    for (int ox = -int(reach); ox <= int(reach); ox += step) {
      if (double(ox) * ox + double(oy) * oy > reach * reach) continue;
      if (!valid(ox, oy)) continue;
      cands.push_back({ox, oy, score(ox, oy)});
    }
  if (cands.empty()) return out;
  std::stable_sort(cands.begin(), cands.end(),
                   [](const Candidate& a, const Candidate& b) { return a.score < b.score; });
  // Refine the best ones on single guide pixels, then keep the distinct
  // minima (at least r apart).
  std::vector<Candidate> picked;
  for (const Candidate& c0 : cands) {
    if (int(picked.size()) >= count) break;
    bool near = false;
    for (const Candidate& p : picked)
      near = near || std::hypot(c0.ox - p.ox, c0.oy - p.oy) < r;
    if (near) continue;
    Candidate best = c0;
    for (int dy = -step; dy <= step; ++dy)
      for (int dx = -step; dx <= step; ++dx) {
        const int ox = c0.ox + dx, oy = c0.oy + dy;
        if ((dx || dy) && valid(ox, oy)) {
          const double s = score(ox, oy);
          if (s < best.score) best = {ox, oy, s};
        }
      }
    picked.push_back(best);
  }
  for (const Candidate& c : picked) out.emplace_back(double(c.ox) / gw, double(c.oy) / gh);
  return out;
}

std::vector<int> resolveSources(const QImage& image, std::vector<Spot>& spots,
                                photon::mask::Guide* guideOut) {
  std::vector<int> resolved;
  bool needed = false;
  for (const Spot& s : spots) needed = needed || (!s.hasSource && s.mode != Spot::Fill);
  if (!needed && !guideOut) return resolved;
  const QImage img = image.format() == QImage::Format_RGBA64 ||
                             image.format() == QImage::Format_RGBX64
                         ? image
                         : image.convertToFormat(QImage::Format_RGBX64);
  // makeGuide reads packed rows: RGBX64 rows are packed (8 bytes per pixel).
  photon::mask::Guide guide = photon::mask::makeGuide(
      reinterpret_cast<const quint16*>(img.constBits()), img.width(), img.height(), 4);
  for (size_t i = 0; i < spots.size(); ++i) {
    Spot& s = spots[i];
    if (s.hasSource || s.mode == Spot::Fill) continue;
    std::vector<Spot> others;
    for (size_t j = 0; j < spots.size(); ++j)
      if (j != i) others.push_back(spots[j]);
    const std::vector<QPointF> found = findSources(guide, img.size(), s, others, 1);
    // No room anywhere: copy from just beside the spot (the heal still blends).
    s.offset = found.empty() ? QPointF(3.0 * s.radius * std::max(img.width(), img.height()) /
                                           img.width(), 0.0)
                             : found.front();
    s.hasSource = true;
    resolved.push_back(int(i));
  }
  if (guideOut) *guideOut = std::move(guide);
  return resolved;
}

// --- Content-aware fill (PatchMatch) ------------------------------------------

namespace {
constexpr int kPatch = 7;       // patch size
constexpr int kHalf = kPatch / 2;
// shortcut: Fill synthesizes at most kFillCells pixels of working area and
// upsamples beyond (large fills lose some fine grain). Upgrade: a final
// full-resolution PatchMatch level.
constexpr qint64 kFillCells = 1500000;
// Bump when synthesize() changes its output (invalidates the disk cache).
constexpr int kFillVersion = 1;
constexpr qint64 kFillCacheBytes = 512ll << 20;  // per folder

// Fill's working area: the hole and room around it to copy from.
QRect fillArea(const QRect& hole, const QRect& bounds) {
  const int margin = std::max({64, hole.width(), hole.height()});
  return hole.adjusted(-margin, -margin, margin, margin) & bounds;
}

struct Plane {
  int w = 0, h = 0;
  std::vector<float> rgb;    // linear, 3 per pixel
  std::vector<uint8_t> hole; // 1 = to synthesize
  float* at(int x, int y) { return rgb.data() + (size_t(y) * w + x) * 3; }
  const float* at(int x, int y) const { return rgb.data() + (size_t(y) * w + x) * 3; }
};

Plane downsample(const Plane& p) {
  Plane q;
  q.w = std::max(1, p.w / 2);
  q.h = std::max(1, p.h / 2);
  q.rgb.assign(size_t(q.w) * q.h * 3, 0.0f);
  q.hole.assign(size_t(q.w) * q.h, 0);
  for (int y = 0; y < q.h; ++y)
    for (int x = 0; x < q.w; ++x) {
      float sum[3] = {0, 0, 0};
      int known = 0;
      bool hole = false;
      for (int dy = 0; dy < 2; ++dy)
        for (int dx = 0; dx < 2; ++dx) {
          const int fx = std::min(2 * x + dx, p.w - 1), fy = std::min(2 * y + dy, p.h - 1);
          if (p.hole[size_t(fy) * p.w + fx]) {
            hole = true;
            continue;
          }
          const float* c = p.at(fx, fy);
          for (int k = 0; k < 3; ++k) sum[k] += c[k];
          ++known;
        }
      q.hole[size_t(y) * q.w + x] = hole ? 1 : 0;
      if (known)
        for (int k = 0; k < 3; ++k) q.at(x, y)[k] = sum[k] / known;
    }
  return q;
}

// Patch distance between centres (ax, ay) in `p` and (bx, by), the source
// patch fully known; target cells still unknown at the first pass count
// only where filled.
float patchDistance(const Plane& p, int ax, int ay, int bx, int by, float cutoff) {
  float d = 0.0f;
  for (int dy = -kHalf; dy <= kHalf; ++dy) {
    const int ty = std::clamp(ay + dy, 0, p.h - 1), sy = by + dy;
    for (int dx = -kHalf; dx <= kHalf; ++dx) {
      const int tx = std::clamp(ax + dx, 0, p.w - 1), sx = bx + dx;
      const float* a = p.at(tx, ty);
      const float* b = p.at(sx, sy);
      for (int k = 0; k < 3; ++k) {
        // Perceptual-ish: compare square roots of linear values.
        const float e = std::sqrt(std::max(a[k], 0.0f)) - std::sqrt(std::max(b[k], 0.0f));
        d += e * e;
      }
    }
    if (d >= cutoff) return d;
  }
  return d;
}

// Valid source centres: the whole patch known and inside.
bool sourceOk(const Plane& p, const std::vector<uint8_t>& patchKnown, int x, int y) {
  return x >= kHalf && y >= kHalf && x < p.w - kHalf && y < p.h - kHalf &&
         patchKnown[size_t(y) * p.w + x];
}

std::vector<uint8_t> knownPatches(const Plane& p) {
  // A patch is known when no cell of it is in the (dilated) hole.
  std::vector<uint8_t> out(size_t(p.w) * p.h, 0);
  for (int y = kHalf; y < p.h - kHalf; ++y)
    for (int x = kHalf; x < p.w - kHalf; ++x) {
      bool ok = true;
      for (int dy = -kHalf; dy <= kHalf && ok; ++dy)
        for (int dx = -kHalf; dx <= kHalf && ok; ++dx)
          ok = !p.hole[size_t(y + dy) * p.w + x + dx];
      out[size_t(y) * p.w + x] = ok;
    }
  return out;
}

// One level of Wexler-style completion: PatchMatch the hole's patches to
// known patches, then vote. `nnf` (2 ints per cell) carries over levels.
void completeLevel(Plane& p, std::vector<int>& nnf, std::mt19937& rng, int iterations,
                   bool sharpFinish) {
  const std::vector<uint8_t> known = knownPatches(p);
  std::vector<int> sources;
  for (int y = 0; y < p.h; ++y)
    for (int x = 0; x < p.w; ++x)
      if (known[size_t(y) * p.w + x]) sources.push_back(y * p.w + x);
  if (sources.empty()) return;
  // Patches touching the hole are the ones to match.
  std::vector<int> targets;
  for (int y = 0; y < p.h; ++y)
    for (int x = 0; x < p.w; ++x) {
      bool touches = false;
      for (int dy = -kHalf; dy <= kHalf && !touches; ++dy)
        for (int dx = -kHalf; dx <= kHalf && !touches; ++dx) {
          const int xx = x + dx, yy = y + dy;
          touches = xx >= 0 && yy >= 0 && xx < p.w && yy < p.h && p.hole[size_t(yy) * p.w + xx];
        }
      if (touches) targets.push_back(y * p.w + x);
    }
  if (nnf.size() != size_t(p.w) * p.h * 2) nnf.assign(size_t(p.w) * p.h * 2, -1);
  std::vector<float> cost(size_t(p.w) * p.h, std::numeric_limits<float>::max());
  std::uniform_int_distribution<size_t> pick(0, sources.size() - 1);
  for (int t : targets) {
    const int x = t % p.w, y = t / p.w;
    int sx = nnf[size_t(t) * 2], sy = nnf[size_t(t) * 2 + 1];
    if (!(sx >= 0 && sourceOk(p, known, sx, sy))) {
      const int s = sources[pick(rng)];
      sx = s % p.w;
      sy = s / p.w;
    }
    nnf[size_t(t) * 2] = sx;
    nnf[size_t(t) * 2 + 1] = sy;
    cost[t] = patchDistance(p, x, y, sx, sy, std::numeric_limits<float>::max());
  }
  auto tryMatch = [&](int t, int sx, int sy) {
    if (!sourceOk(p, known, sx, sy)) return;
    const int x = t % p.w, y = t / p.w;
    const float d = patchDistance(p, x, y, sx, sy, cost[t]);
    if (d < cost[t]) {
      cost[t] = d;
      nnf[size_t(t) * 2] = sx;
      nnf[size_t(t) * 2 + 1] = sy;
    }
  };
  std::vector<uint8_t> isTarget(size_t(p.w) * p.h, 0);
  for (int t : targets) isTarget[t] = 1;
  for (int it = 0; it < iterations; ++it) {
    // PatchMatch: propagation (alternating scan order) and random search.
    const bool forward = (it % 2) == 0;
    const int dir = forward ? -1 : 1;
    for (size_t k = 0; k < targets.size(); ++k) {
      const int t = targets[forward ? k : targets.size() - 1 - k];
      const int x = t % p.w, y = t / p.w;
      const int nx = x + dir, ny = y + dir;
      if (nx >= 0 && nx < p.w && isTarget[size_t(y) * p.w + nx]) {
        const int n = y * p.w + nx;
        tryMatch(t, nnf[size_t(n) * 2] - dir, nnf[size_t(n) * 2 + 1]);
      }
      if (ny >= 0 && ny < p.h && isTarget[size_t(ny) * p.w + x]) {
        const int n = ny * p.w + x;
        tryMatch(t, nnf[size_t(n) * 2], nnf[size_t(n) * 2 + 1] - dir);
      }
      for (int radius = std::max(p.w, p.h); radius >= 1; radius /= 2) {
        std::uniform_int_distribution<int> off(-radius, radius);
        tryMatch(t, nnf[size_t(t) * 2] + off(rng), nnf[size_t(t) * 2 + 1] + off(rng));
      }
    }
    // Vote: each hole cell is the mean of the matched patches over it.
    std::vector<float> acc(size_t(p.w) * p.h * 3, 0.0f), wsum(size_t(p.w) * p.h, 0.0f);
    for (int t : targets) {
      const int x = t % p.w, y = t / p.w;
      const int sx = nnf[size_t(t) * 2], sy = nnf[size_t(t) * 2 + 1];
      for (int dy = -kHalf; dy <= kHalf; ++dy)
        for (int dx = -kHalf; dx <= kHalf; ++dx) {
          const int xx = x + dx, yy = y + dy;
          if (xx < 0 || yy < 0 || xx >= p.w || yy >= p.h) continue;
          const size_t c = size_t(yy) * p.w + xx;
          if (!p.hole[c]) continue;
          const float* s = p.at(sx + dx, sy + dy);
          for (int k = 0; k < 3; ++k) acc[c * 3 + k] += s[k];
          wsum[c] += 1.0f;
        }
    }
    for (size_t c = 0; c < wsum.size(); ++c)
      if (wsum[c] > 0.0f)
        for (int k = 0; k < 3; ++k) p.rgb[c * 3 + k] = acc[c * 3 + k] / wsum[c];
  }
  // Mean voting blurs the texture; the finest level ends with each hole
  // pixel taken from the best match of the patch centred on it.
  if (sharpFinish) {
    std::vector<float> out(p.rgb);
    for (int t : targets) {
      if (!p.hole[size_t(t)]) continue;
      const int sx = nnf[size_t(t) * 2], sy = nnf[size_t(t) * 2 + 1];
      const float* src = p.at(sx, sy);
      for (int k = 0; k < 3; ++k) out[size_t(t) * 3 + k] = src[k];
    }
    p.rgb.swap(out);
  }
}

// Fills the hole of `p` coarse to fine (the coarsest level starts from a
// membrane of the hole's border).
void completeImage(Plane& p, std::mt19937& rng, bool finest = true) {
  int holeCells = 0;
  for (uint8_t h : p.hole) holeCells += h;
  if (holeCells == 0) return;
  if (p.w > 48 && p.h > 48 && holeCells > 64) {
    Plane coarse = downsample(p);
    completeImage(coarse, rng, false);
    for (int y = 0; y < p.h; ++y)
      for (int x = 0; x < p.w; ++x)
        if (p.hole[size_t(y) * p.w + x]) {
          const float* c = coarse.at(std::min(x / 2, coarse.w - 1), std::min(y / 2, coarse.h - 1));
          for (int k = 0; k < 3; ++k) p.at(x, y)[k] = c[k];
        }
  } else {
    std::vector<uint8_t> kind(p.hole.size());
    for (size_t i = 0; i < kind.size(); ++i) kind[i] = p.hole[i] ? 1 : 2;
    for (int k = 0; k < 3; ++k) {
      std::vector<float> v(p.hole.size());
      for (size_t i = 0; i < v.size(); ++i) v[i] = p.rgb[i * 3 + k];
      solveMembrane(p.w, p.h, kind, v);
      for (size_t i = 0; i < v.size(); ++i) p.rgb[i * 3 + k] = v[i];
    }
  }
  std::vector<int> nnf;
  completeLevel(p, nnf, rng, finest ? 8 : 6, finest);
}
}  // namespace

FillPatch synthesize(const QImage& image, const Spot& spot) {
  FillPatch patch;
  const QImage img = (image.format() == QImage::Format_RGBX64 ||
                      image.format() == QImage::Format_RGBA64)
                         ? image
                         : image.convertToFormat(QImage::Format_RGBX64);
  const Target t = target(spot, img.size());
  if (t.rect.isEmpty()) return patch;
  const QRect area = fillArea(t.rect, img.rect());
  const double cells = double(area.width()) * area.height();
  const double scale = std::min(1.0, std::sqrt(double(kFillCells) / cells));
  Plane p;
  p.w = std::max(8, int(std::lround(area.width() * scale)));
  p.h = std::max(8, int(std::lround(area.height() * scale)));
  p.rgb.assign(size_t(p.w) * p.h * 3, 0.0f);
  p.hole.assign(size_t(p.w) * p.h, 0);
  const std::vector<float>& lut = linearLut();
  for (int y = 0; y < p.h; ++y)
    for (int x = 0; x < p.w; ++x) {
      // Box average of the area's pixels under this cell.
      const int ax0 = area.x() + int(qint64(x) * area.width() / p.w);
      const int ax1 = std::max(ax0 + 1, area.x() + int(qint64(x + 1) * area.width() / p.w));
      const int ay0 = area.y() + int(qint64(y) * area.height() / p.h);
      const int ay1 = std::max(ay0 + 1, area.y() + int(qint64(y + 1) * area.height() / p.h));
      float sum[3] = {0, 0, 0};
      bool hole = false;
      for (int yy = ay0; yy < ay1; ++yy) {
        const quint16* row = reinterpret_cast<const quint16*>(img.constScanLine(yy));
        for (int xx = ax0; xx < ax1; ++xx) {
          for (int k = 0; k < 3; ++k) sum[k] += lut[row[size_t(xx) * 4 + k]];
          const int tx = xx - t.rect.x(), ty = yy - t.rect.y();
          if (tx >= 0 && ty >= 0 && tx < t.rect.width() && ty < t.rect.height() &&
              t.alpha[size_t(ty) * t.rect.width() + tx] > 0.0f)
            hole = true;
        }
      }
      const float n = float((ax1 - ax0) * (ay1 - ay0));
      for (int k = 0; k < 3; ++k) p.at(x, y)[k] = sum[k] / n;
      p.hole[size_t(y) * p.w + x] = hole;
    }
  // Dilate the hole by one cell: the border pixels of the spot are blended
  // by the heal, and stray dust edges are not copied around.
  std::vector<uint8_t> dilated = p.hole;
  for (int y = 0; y < p.h; ++y)
    for (int x = 0; x < p.w; ++x)
      if (p.hole[size_t(y) * p.w + x])
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            const int xx = x + dx, yy = y + dy;
            if (xx >= 0 && yy >= 0 && xx < p.w && yy < p.h) dilated[size_t(yy) * p.w + xx] = 1;
          }
  p.hole = dilated;
  // Fixed seed per spot: the same fill every time.
  const QByteArray seedHash = QCryptographicHash::hash(
      spot.id.toUtf8() + QByteArray::number(spot.radius) +
          QByteArray::number(spot.points.size()),
      QCryptographicHash::Md5);
  std::mt19937 rng(quint32(qFromLittleEndian<quint32>(seedHash.constData())));
  completeImage(p, rng);

  // Back to image pixels over the target rect (bilinear when scaled).
  patch.rect = t.rect;
  patch.pixels.resize(size_t(t.rect.width()) * t.rect.height() * 3);
  for (int y = 0; y < t.rect.height(); ++y)
    for (int x = 0; x < t.rect.width(); ++x) {
      const double u = (t.rect.x() + x - area.x() + 0.5) / area.width() * p.w - 0.5;
      const double v = (t.rect.y() + y - area.y() + 0.5) / area.height() * p.h - 0.5;
      const int x0 = std::clamp(int(std::floor(u)), 0, p.w - 1);
      const int y0 = std::clamp(int(std::floor(v)), 0, p.h - 1);
      const int x1 = std::min(x0 + 1, p.w - 1), y1 = std::min(y0 + 1, p.h - 1);
      const float fx = float(std::clamp(u - x0, 0.0, 1.0));
      const float fy = float(std::clamp(v - y0, 0.0, 1.0));
      for (int k = 0; k < 3; ++k) {
        const float top = p.at(x0, y0)[k] * (1 - fx) + p.at(x1, y0)[k] * fx;
        const float bot = p.at(x0, y1)[k] * (1 - fx) + p.at(x1, y1)[k] * fx;
        patch.pixels[(size_t(y) * t.rect.width() + x) * 3 + k] = encode(top * (1 - fy) + bot * fy);
      }
    }
  return patch;
}

QByteArray fillKey(const QImage& image, const Spot& spot) {
  const QImage img = (image.format() == QImage::Format_RGBX64 ||
                      image.format() == QImage::Format_RGBA64)
                         ? image
                         : image.convertToFormat(QImage::Format_RGBX64);
  QCryptographicHash hash(QCryptographicHash::Md5);
  hash.addData(QByteArray::number(kFillVersion));
  hash.addData(QJsonDocument(spotToJson(spot)).toJson(QJsonDocument::Compact));
  hash.addData(QByteArray::number(img.width()) + 'x' + QByteArray::number(img.height()));
  const QRect area = fillArea(target(spot, img.size()).rect, img.rect());
  for (int y = area.top(); y <= area.bottom(); ++y)
    hash.addData(QByteArrayView(
        reinterpret_cast<const char*>(img.constScanLine(y)) + qsizetype(area.x()) * 8,
        qsizetype(area.width()) * 8));
  return hash.result().toHex();
}

QString fillCacheDir(const QString& photoPath) {
  if (photoPath.isEmpty()) return {};
  return QFileInfo(photoPath).absolutePath() + QStringLiteral("/.PhotonData/cache/fills");
}

namespace {
constexpr quint32 kFillMagic = 0x4c464850;  // "PHFL"

bool readFill(const QString& file, FillPatch& patch) {
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly)) return false;
  quint32 head[6];
  if (f.read(reinterpret_cast<char*>(head), sizeof head) != qint64(sizeof head) ||
      head[0] != kFillMagic || head[1] != quint32(kFillVersion))
    return false;
  const QRect rect{int(head[2]), int(head[3]), int(head[4]), int(head[5])};
  if (rect.isEmpty() || qint64(rect.width()) * rect.height() > (1ll << 28)) return false;
  std::vector<quint16> pixels(size_t(rect.width()) * rect.height() * 3);
  const qint64 bytes = qint64(pixels.size() * sizeof(quint16));
  if (f.read(reinterpret_cast<char*>(pixels.data()), bytes) != bytes) return false;
  patch.rect = rect;
  patch.pixels = std::move(pixels);
  return true;
}

void writeFill(const QString& dir, const QString& file, const FillPatch& patch) {
  if (!QDir().mkpath(dir)) return;
  QSaveFile f(file);
  if (!f.open(QIODevice::WriteOnly)) return;
  const quint32 head[6] = {kFillMagic, quint32(kFillVersion), quint32(patch.rect.x()),
                           quint32(patch.rect.y()), quint32(patch.rect.width()),
                           quint32(patch.rect.height())};
  f.write(reinterpret_cast<const char*>(head), sizeof head);
  f.write(reinterpret_cast<const char*>(patch.pixels.data()),
          qint64(patch.pixels.size() * sizeof(quint16)));
  if (!f.commit()) {
    LogManager::instance()->log(
        QString("[ Spot.cpp ] - could not write fill cache %1").arg(file), PHOTON_WARNING);
    return;
  }
  // Keep the folder's fills under the cap, the least recently used first.
  QFileInfoList files = QDir(dir).entryInfoList({QStringLiteral("*.fill")}, QDir::Files,
                                                QDir::Time | QDir::Reversed);
  qint64 total = 0;
  for (const QFileInfo& fi : files) total += fi.size();
  for (const QFileInfo& fi : files) {
    if (total <= kFillCacheBytes) break;
    total -= fi.size();
    QFile::remove(fi.absoluteFilePath());
  }
}
}  // namespace

FillPatch synthesizeCached(const QImage& image, const Spot& spot,
                           const QString& cacheDir, const QByteArray& key) {
  if (cacheDir.isEmpty()) return synthesize(image, spot);
  const QByteArray k = key.isEmpty() ? fillKey(image, spot) : key;
  const QString file = cacheDir + QLatin1Char('/') + QString::fromLatin1(k) +
                       QStringLiteral(".fill");
  FillPatch patch;
  if (readFill(file, patch)) {
    // Touch it: the cap removes the least recently used.
    QFile(file).setFileTime(QDateTime::currentDateTime(), QFileDevice::FileModificationTime);
    return patch;
  }
  patch = synthesize(image, spot);
  if (!patch.rect.isEmpty()) writeFill(cacheDir, file, patch);
  return patch;
}

}  // namespace photon::spot
