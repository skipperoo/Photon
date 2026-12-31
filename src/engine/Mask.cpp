#include "CropFit.h"
#include "Mask.h"

#include "ColorSpace.h"

#include <QImage>
#include <QPolygonF>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cmath>
#include <limits>
#include <list>
#include <mutex>
#include <numeric>

namespace photon::mask {

namespace {

// Rows of work below this many cells run on the calling thread.
constexpr qint64 kParallelCells = 1 << 16;

template <typename F>
void forRows(int y0, int y1, qint64 cellsPerRow, F&& body) {
  if (y1 <= y0) return;
  if (qint64(y1 - y0) * cellsPerRow < kParallelCells) {
    for (int y = y0; y < y1; ++y) body(y);
    return;
  }
  std::vector<int> rows(y1 - y0);
  std::iota(rows.begin(), rows.end(), y0);
  QtConcurrent::blockingMap(rows, [&](int y) { body(y); });
}

float smoothstep(float e0, float e1, float x) {
  const float t = std::clamp((x - e0) / (e1 - e0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

// One geometry step as QImage::transformed applies it: the matrix moved so
// the transformed image starts at the origin (QImage::trueMatrix), and the
// size of the result (the aligned bounding box).
void appendStep(QTransform& total, QSizeF& size, const QTransform& step) {
  const int w = int(std::lround(size.width()));
  const int h = int(std::lround(size.height()));
  const QTransform t = QImage::trueMatrix(step, w, h);
  total = total * t;
  size = QSizeF(t.mapRect(QRectF(0, 0, w, h)).toAlignedRect().size());
}

double pointSegmentDistance(double px, double py, double ax, double ay,
                            double bx, double by) {
  const double dx = bx - ax;
  const double dy = by - ay;
  const double len2 = dx * dx + dy * dy;
  double t = len2 > 0.0 ? ((px - ax) * dx + (py - ay) * dy) / len2 : 0.0;
  t = std::clamp(t, 0.0, 1.0);
  const double ex = ax + t * dx - px;
  const double ey = ay + t * dy - py;
  return std::sqrt(ex * ex + ey * ey);
}

void simplifyRange(const std::vector<QPointF>& pts, int first, int last,
                   double tolerance, std::vector<bool>& keep) {
  if (last <= first + 1) return;
  double worst = -1.0;
  int index = -1;
  for (int i = first + 1; i < last; ++i) {
    const double d =
        pointSegmentDistance(pts[i].x(), pts[i].y(), pts[first].x(),
                             pts[first].y(), pts[last].x(), pts[last].y());
    if (d > worst) {
      worst = d;
      index = i;
    }
  }
  if (worst <= tolerance || index < 0) return;
  keep[index] = true;
  simplifyRange(pts, first, index, tolerance, keep);
  simplifyRange(pts, index, last, tolerance, keep);
}

}  // namespace

const std::vector<std::pair<QString, float Adjust::*>>& Adjust::keys() {
  static const std::vector<std::pair<QString, float Adjust::*>> k = {
      {QStringLiteral("temperature"), &Adjust::temperature},
      {QStringLiteral("tint"), &Adjust::tint},
      {QStringLiteral("exposure"), &Adjust::exposure},
      {QStringLiteral("contrast"), &Adjust::contrast},
      {QStringLiteral("highlights"), &Adjust::highlights},
      {QStringLiteral("shadows"), &Adjust::shadows},
      {QStringLiteral("whites"), &Adjust::whites},
      {QStringLiteral("blacks"), &Adjust::blacks},
      {QStringLiteral("clarity"), &Adjust::clarity},
      {QStringLiteral("dehaze"), &Adjust::dehaze},
      {QStringLiteral("saturation"), &Adjust::saturation},
      {QStringLiteral("sharpness"), &Adjust::sharpness}};
  return k;
}

bool Adjust::isZero() const {
  for (const auto& [key, field] : keys())
    if (this->*field != 0.0f) return false;
  return true;
}

// --- JSON -------------------------------------------------------------------

Stroke strokeFromJson(const QJsonObject& obj) {
  Stroke s;
  s.erase = obj.value(QStringLiteral("erase")).toBool(false);
  s.radius = float(obj.value(QStringLiteral("r")).toDouble(0.02));
  s.feather =
      std::clamp(float(obj.value(QStringLiteral("feather")).toDouble(0.5)),
                 0.0f, 1.0f);
  s.flow = std::clamp(float(obj.value(QStringLiteral("flow")).toDouble(1.0)),
                      0.0f, 1.0f);
  const QJsonArray pts = obj.value(QStringLiteral("pts")).toArray();
  s.points.reserve(pts.size() / 2);
  for (qsizetype i = 0; i + 1 < pts.size(); i += 2)
    s.points.emplace_back(pts[i].toDouble(), pts[i + 1].toDouble());
  const QJsonArray pressure = obj.value(QStringLiteral("p")).toArray();
  if (pressure.size() == qsizetype(s.points.size())) {
    s.pressure.reserve(pressure.size());
    for (const QJsonValue& v : pressure)
      s.pressure.push_back(std::clamp(float(v.toDouble(1.0)), 0.0f, 1.0f));
  }
  return s;
}

QJsonObject strokeToJson(const Stroke& stroke) {
  // 5 decimals: 1/100000 of the frame is far below a pixel at 100 MP.
  auto round5 = [](double v) { return std::round(v * 1e5) / 1e5; };
  QJsonArray pts;
  for (const QPointF& p : stroke.points) {
    pts.append(round5(p.x()));
    pts.append(round5(p.y()));
  }
  QJsonObject obj;
  if (stroke.erase) obj[QStringLiteral("erase")] = true;
  obj[QStringLiteral("r")] = round5(stroke.radius);
  obj[QStringLiteral("feather")] = std::round(stroke.feather * 1000.0) / 1000.0;
  obj[QStringLiteral("flow")] = std::round(stroke.flow * 1000.0) / 1000.0;
  obj[QStringLiteral("pts")] = pts;
  if (stroke.pressure.size() == stroke.points.size() && !stroke.pressure.empty()) {
    QJsonArray pressure;
    for (float p : stroke.pressure) pressure.append(std::round(p * 1000.0) / 1000.0);
    obj[QStringLiteral("p")] = pressure;
  }
  return obj;
}

Adjust adjustFromJson(const QJsonObject& obj) {
  Adjust a;
  for (const auto& [key, field] : Adjust::keys())
    a.*field = float(obj.value(key).toDouble());
  return a;
}

QJsonObject adjustToJson(const Adjust& a) {
  QJsonObject obj;
  for (const auto& [key, field] : Adjust::keys()) obj[key] = a.*field;
  return obj;
}

std::vector<Mask> parseMasks(const QJsonArray& masks) {
  std::vector<Mask> out;
  out.reserve(masks.size());
  for (const QJsonValue& v : masks) {
    const QJsonObject obj = v.toObject();
    Mask m;
    m.id = obj.value(QStringLiteral("id")).toString();
    m.name = obj.value(QStringLiteral("name")).toString();
    m.visible = obj.value(QStringLiteral("visible")).toBool(true);
    m.invert = obj.value(QStringLiteral("invert")).toBool(false);
    m.adjust = adjustFromJson(obj.value(QStringLiteral("adjust")).toObject());
    m.edgeAware = obj.value(QStringLiteral("edgeAware")).toBool(false);
    for (const QJsonValue& s : obj.value(QStringLiteral("strokes")).toArray()) {
      if (s.isObject()) m.strokes.push_back(strokeFromJson(s.toObject()));
    }
    for (const QJsonValue& c : obj.value(QStringLiteral("components")).toArray())
      m.components.push_back(componentFromJson(c.toObject()));
    out.push_back(std::move(m));
  }
  return out;
}

std::vector<size_t> simplifyIndices(const std::vector<QPointF>& points,
                                    double tolerance) {
  std::vector<size_t> out;
  if (points.size() <= 2) {
    for (size_t i = 0; i < points.size(); ++i) out.push_back(i);
    return out;
  }
  std::vector<bool> keep(points.size(), false);
  keep.front() = true;
  keep.back() = true;
  simplifyRange(points, 0, int(points.size()) - 1, tolerance, keep);
  for (size_t i = 0; i < points.size(); ++i)
    if (keep[i]) out.push_back(i);
  return out;
}

std::vector<QPointF> simplify(const std::vector<QPointF>& points,
                              double tolerance) {
  std::vector<QPointF> out;
  for (size_t i : simplifyIndices(points, tolerance)) out.push_back(points[i]);
  return out;
}

// --- Frame mapping ------------------------------------------------------------

QPointF FrameMap::toFrame(const QPointF& n) const {
  const QPointF p = sourceToFrame.map(
      QPointF(n.x() * sourceSize.width(), n.y() * sourceSize.height()));
  return QPointF(p.x() / std::max(frameSize.width(), 1.0),
                 p.y() / std::max(frameSize.height(), 1.0));
}

QPointF FrameMap::toSource(const QPointF& n) const {
  const QPointF p = sourceToFrame.inverted().map(
      QPointF(n.x() * frameSize.width(), n.y() * frameSize.height()));
  return QPointF(p.x() / std::max(sourceSize.width(), 1.0),
                 p.y() / std::max(sourceSize.height(), 1.0));
}

double FrameMap::radiusPixels(float radius) const {
  // Rotations and flips keep lengths; the crop does not scale.
  return double(radius) * std::max(sourceSize.width(), sourceSize.height());
}

FrameMap frameMap(const QSize& sourceSize, const QJsonObject& g,
                  bool applyGeometry) {
  FrameMap map;
  map.sourceSize = QSizeF(sourceSize);
  map.frameSize = QSizeF(sourceSize);
  if (!applyGeometry || sourceSize.isEmpty()) return map;

  QTransform total;
  QSizeF size(sourceSize);
  int steps = g.value(QStringLiteral("orientationSteps")).toInt(0);
  steps = ((steps % 4) + 4) % 4;
  if (steps > 0) {
    QTransform rot;
    rot.rotate(steps * 90.0);
    appendStep(total, size, rot);
  }
  const bool flipH = g.value(QStringLiteral("flipHorizontal")).toBool(false);
  const bool flipV = g.value(QStringLiteral("flipVertical")).toBool(false);
  if (flipH || flipV)
    appendStep(total, size,
               QTransform().scale(flipH ? -1.0 : 1.0, flipV ? -1.0 : 1.0));
  const double straighten =
      g.value(QStringLiteral("straightenAngle")).toDouble(0.0);
  const QSizeF straightSize = size;
  if (std::abs(straighten) > 0.01) {
    QTransform rot;
    rot.rotate(straighten);
    appendStep(total, size, rot);
  }

  // Crop, with the bake's pixel rounding.
  const QJsonObject crop = g.value(QStringLiteral("cropRect")).toObject();
  const QRectF fitted = photon::geometry::fitCropToImage(
      QRectF(crop.value(QStringLiteral("x")).toDouble(0.0),
             crop.value(QStringLiteral("y")).toDouble(0.0),
             crop.value(QStringLiteral("w")).toDouble(1.0),
             crop.value(QStringLiteral("h")).toDouble(1.0)),
      straightSize.width(), straightSize.height(), straighten);
  const double cx = fitted.x(), cy = fitted.y();
  const double cw = fitted.width(), ch = fitted.height();
  const int preW = int(std::lround(size.width()));
  const int preH = int(std::lround(size.height()));
  if (cx > 0.001 || cy > 0.001 || cw < 0.999 || ch < 0.999) {
    const double x0 = std::clamp(cx, 0.0, 1.0);
    const double y0 = std::clamp(cy, 0.0, 1.0);
    const double x1 = std::clamp(cx + cw, 0.0, 1.0);
    const double y1 = std::clamp(cy + ch, 0.0, 1.0);
    if (x1 > x0 && y1 > y0) {
      int left = int(std::floor(x0 * preW));
      int top = int(std::floor(y0 * preH));
      int right = int(std::ceil(x1 * preW));
      int bottom = int(std::ceil(y1 * preH));
      left = std::clamp(left, 0, std::max(0, preW - 1));
      top = std::clamp(top, 0, std::max(0, preH - 1));
      right = std::clamp(right, left + 1, preW);
      bottom = std::clamp(bottom, top + 1, preH);
      total = total * QTransform::fromTranslate(-left, -top);
      size = QSizeF(right - left, bottom - top);
    }
  }
  map.sourceToFrame = total;
  map.frameSize = size;
  return map;
}

// --- Rasterizing --------------------------------------------------------------

float strokeCoverage(float d, float r, float feather, float flow) {
  if (d >= r) return 0.0f;
  const float inner = std::min(r * (1.0f - feather), r - 1.0f);
  if (d <= inner) return flow;
  return flow * (1.0f - smoothstep(inner, r, d));
}

namespace {
Coverage rasterizeStrokes(const Mask& mask, const FrameMap& map,
                          const Grid& grid) {
  Coverage out;
  if (grid.isEmpty()) return out;
  const int gw = grid.width;
  const int gh = grid.height;
  out.values.assign(size_t(gw) * size_t(gh), 0.0f);

  // Frame pixels -> grid cells.
  const double sx = gw / (grid.roi.width() * map.frameSize.width());
  const double sy = gh / (grid.roi.height() * map.frameSize.height());
  const double scale = 0.5 * (sx + sy);
  auto toGrid = [&](const QPointF& sourceNorm) {
    const QPointF f = map.toFrame(sourceNorm);
    return QPointF((f.x() - grid.roi.x()) / grid.roi.width() * gw,
                   (f.y() - grid.roi.y()) / grid.roi.height() * gh);
  };

  std::vector<float> strokeA;
  for (const Stroke& stroke : mask.strokes) {
    if (stroke.points.empty() || stroke.flow <= 0.0f) continue;
    const float r = float(map.radiusPixels(stroke.radius) * scale);
    if (r <= 0.0f) continue;
    std::vector<QPointF> pts;
    pts.reserve(stroke.points.size());
    double minX = std::numeric_limits<double>::max(), minY = minX;
    double maxX = std::numeric_limits<double>::lowest(), maxY = maxX;
    for (const QPointF& p : stroke.points) {
      const QPointF g = toGrid(p);
      pts.push_back(g);
      minX = std::min(minX, g.x());
      maxX = std::max(maxX, g.x());
      minY = std::min(minY, g.y());
      maxY = std::max(maxY, g.y());
    }
    const int x0 = std::max(0, int(std::floor(minX - r)));
    const int x1 = std::min(gw, int(std::ceil(maxX + r)) + 1);
    const int y0 = std::max(0, int(std::floor(minY - r)));
    const int y1 = std::min(gh, int(std::ceil(maxY + r)) + 1);
    if (x1 <= x0 || y1 <= y0) continue;
    const int bw = x1 - x0;

    // The stroke's coverage from its minimum distance (overlapping
    // segments of one stroke never build up), row-parallel.
    strokeA.assign(size_t(bw) * size_t(y1 - y0), 0.0f);
    // With pressure, each segment's flow follows it along the segment, each
    // point adds a disc at its own pressure (as StrokeRaster paints them),
    // and a cell keeps the largest coverage (without pressure that is the
    // coverage at the minimum distance, computed faster below).
    if (!stroke.pressure.empty()) {
      strokeA.assign(size_t(bw) * size_t(y1 - y0), 0.0f);
      forRows(y0, y1, bw * qint64(pts.size()), [&](int y) {
        float* row = strokeA.data() + size_t(y - y0) * bw;
        const float py = float(y) + 0.5f;
        // Parts 0..n-2: segments i -> i+1; parts n-1..2n-2: discs.
        const size_t n = pts.size();
        for (size_t part = 0; part + 1 < 2 * n; ++part) {
          const size_t i = part + 1 < n ? part : part - (n - 1);
          const size_t j = part + 1 < n ? i + 1 : i;
          const QPointF& a = pts[i];
          const QPointF& b = pts[j];
          if (py < std::min(a.y(), b.y()) - r || py > std::max(a.y(), b.y()) + r)
            continue;
          const float pa = stroke.pressureAt(i), pb = stroke.pressureAt(j);
          const float ax = float(a.x()), ay = float(a.y());
          const float dx = float(b.x()) - ax, dy = float(b.y()) - ay;
          const float len2 = dx * dx + dy * dy;
          const float inv = len2 > 0.0f ? 1.0f / len2 : 0.0f;
          const float ry = py - ay;
          const int sx0 = std::max(x0, int(std::floor(std::min(a.x(), b.x()) - r)));
          const int sx1 = std::min(x1, int(std::ceil(std::max(a.x(), b.x()) + r)) + 1);
          for (int x = sx0; x < sx1; ++x) {
            const float rx = float(x) + 0.5f - ax;
            const float t = std::clamp((rx * dx + ry * dy) * inv, 0.0f, 1.0f);
            const float ex = rx - t * dx, ey = ry - t * dy;
            const float d2 = ex * ex + ey * ey;
            if (d2 >= r * r) continue;
            const float v = strokeCoverage(std::sqrt(d2), r, stroke.feather,
                                           stroke.flow * (pa + (pb - pa) * t));
            float& slot = row[x - x0];
            slot = std::max(slot, v);
          }
        }
      });
    } else
    // Squared distances in float (one sqrt per cell): this loop is the
    // export's cost at full resolution.
    forRows(y0, y1, bw * qint64(pts.size()), [&](int y) {
      float* row = strokeA.data() + size_t(y - y0) * bw;
      const float py = float(y) + 0.5f;
      const float r2 = r * r;
      for (int x = x0; x < x1; ++x) row[x - x0] = r2;
      for (size_t i = 0; i < pts.size(); ++i) {
        const QPointF& a = pts[i];
        const QPointF& b = pts[i + 1 < pts.size() ? i + 1 : i];
        if (py < std::min(a.y(), b.y()) - r || py > std::max(a.y(), b.y()) + r)
          continue;
        const float ax = float(a.x()), ay = float(a.y());
        const float dx = float(b.x()) - ax, dy = float(b.y()) - ay;
        const float len2 = dx * dx + dy * dy;
        const float inv = len2 > 0.0f ? 1.0f / len2 : 0.0f;
        const float ry = py - ay;
        const int sx0 = std::max(x0, int(std::floor(std::min(a.x(), b.x()) - r)));
        const int sx1 = std::min(x1, int(std::ceil(std::max(a.x(), b.x()) + r)) + 1);
        float* slot = row - x0;
        for (int x = sx0; x < sx1; ++x) {
          const float rx = float(x) + 0.5f - ax;
          const float t = std::clamp((rx * dx + ry * dy) * inv, 0.0f, 1.0f);
          const float ex = rx - t * dx;
          const float ey = ry - t * dy;
          slot[x] = std::min(slot[x], ex * ex + ey * ey);
        }
      }
      for (int x = x0; x < x1; ++x)
        row[x - x0] = strokeCoverage(std::sqrt(row[x - x0]), r, stroke.feather,
                                     stroke.flow);
    });

    // Combine in order: paint m += (1 - m) a, erase m *= (1 - a).
    forRows(y0, y1, bw, [&](int y) {
      const float* a = strokeA.data() + size_t(y - y0) * bw;
      float* m = out.values.data() + size_t(y) * gw;
      for (int x = x0; x < x1; ++x) {
        const float v = a[x - x0];
        if (v <= 0.0f) continue;
        m[x] = stroke.erase ? m[x] * (1.0f - v) : m[x] + (1.0f - m[x]) * v;
      }
    });
    if (!stroke.erase) out.box |= QRect(x0, y0, bw, y1 - y0);
  }
  return out;
}

QString typeName(Component::Type t) {
  switch (t) {
    case Component::Linear: return QStringLiteral("linear");
    case Component::Radial: return QStringLiteral("radial");
    case Component::ColorRange: return QStringLiteral("color");
    case Component::LumaRange: return QStringLiteral("luma");
    case Component::Subject: return QStringLiteral("subject");
    case Component::Object: return QStringLiteral("object");
  }
  return QStringLiteral("linear");
}

QString opName(Component::Op o) {
  switch (o) {
    case Component::Add: return QStringLiteral("add");
    case Component::Subtract: return QStringLiteral("subtract");
    case Component::Intersect: return QStringLiteral("intersect");
  }
  return QStringLiteral("add");
}

// One component's coverage at every cell of `grid` (0 where it does not
// apply), combined into `m` with its op.
void applyComponent(const Component& c, const FrameMap& map, const Grid& grid,
                    const Guide* guide, std::vector<float>& m) {
  const bool needsGuide =
      c.type == Component::ColorRange || c.type == Component::LumaRange;
  if (needsGuide && (!guide || guide->isEmpty())) return;
  const int gw = grid.width, gh = grid.height;
  const double fw = map.frameSize.width(), fh = map.frameSize.height();
  // Frame pixels of the gradients.
  const QPointF a0(map.toFrame(c.p0).x() * fw, map.toFrame(c.p0).y() * fh);
  const QPointF a1(map.toFrame(c.p1).x() * fw, map.toFrame(c.p1).y() * fh);
  const double ldx = a1.x() - a0.x(), ldy = a1.y() - a0.y();
  const double llen2 = std::max(ldx * ldx + ldy * ldy, 1e-9);
  // The ellipse's axes, source pixels through the geometry's linear part.
  const double longEdge =
      std::max(map.sourceSize.width(), map.sourceSize.height());
  const double th = c.angle * M_PI / 180.0;
  const QTransform& t = map.sourceToFrame;
  auto linear = [&](double x, double y) {
    return QPointF(t.m11() * x + t.m21() * y, t.m12() * x + t.m22() * y);
  };
  const QPointF ex = linear(std::cos(th) * c.radiusX * longEdge,
                            std::sin(th) * c.radiusX * longEdge);
  const QPointF ey = linear(-std::sin(th) * c.radiusY * longEdge,
                            std::cos(th) * c.radiusY * longEdge);
  const double det = ex.x() * ey.y() - ey.x() * ex.y();
  const QPointF cc(map.toFrame(c.center).x() * fw,
                   map.toFrame(c.center).y() * fh);
  const float feather = std::clamp(c.feather, 0.0f, 1.0f);
  const float soft = feather * 2.0f;  // luminance softness, stops
  // AI components: their raster, read through the frame -> source mapping.
  std::shared_ptr<const AiRaster> raster;
  if (isAiComponent(c)) {
    raster = aiRaster(c.aiKey);
    if (!raster || raster->isEmpty()) return;
  }
  const QTransform frameToSource = map.sourceToFrame.inverted();
  const double sw = std::max(map.sourceSize.width(), 1.0);
  const double sh = std::max(map.sourceSize.height(), 1.0);
  // Colour range unit; the floor keeps a grey target from matching only itself.
  const float targetChroma = std::max(std::hypot(c.a, c.b), 0.02f);

  forRows(0, gh, gw, [&](int y) {
    float* row = m.data() + size_t(y) * gw;
    const double v = grid.roi.y() + (y + 0.5) / gh * grid.roi.height();
    for (int x = 0; x < gw; ++x) {
      const double u = grid.roi.x() + (x + 0.5) / gw * grid.roi.width();
      const double px = u * fw, py = v * fh;
      float k = 0.0f;
      switch (c.type) {
        case Component::Linear: {
          const double tt =
              ((px - a0.x()) * ldx + (py - a0.y()) * ldy) / llen2;
          k = 1.0f - smoothstep(0.0f, 1.0f, float(tt));
          break;
        }
        case Component::Radial: {
          if (std::abs(det) < 1e-9) break;
          const double qx = px - cc.x(), qy = py - cc.y();
          const double s1 = (qx * ey.y() - ey.x() * qy) / det;
          const double s2 = (ex.x() * qy - qx * ex.y()) / det;
          const float d = float(std::sqrt(s1 * s1 + s2 * s2));
          k = feather > 0.0f ? 1.0f - smoothstep(1.0f - feather, 1.0f, d)
                             : (d <= 1.0f ? 1.0f : 0.0f);
          if (!c.inside) k = 1.0f - k;
          break;
        }
        case Component::LumaRange: {
          float g[3];
          guide->sample(u, v, g);
          const float lo = soft > 0.0f ? smoothstep(c.lo - soft, c.lo, g[0])
                                       : (g[0] >= c.lo ? 1.0f : 0.0f);
          const float hi = soft > 0.0f
                               ? 1.0f - smoothstep(c.hi, c.hi + soft, g[0])
                               : (g[0] <= c.hi ? 1.0f : 0.0f);
          k = lo * hi;
          break;
        }
        case Component::ColorRange: {
          float g[3];
          guide->sample(u, v, g);
          // Relative to the target's chroma: the same Range picks a muted
          // sky in a dull photo and a saturated one in a vivid photo.
          const float d = std::hypot(g[1] - c.a, g[2] - c.b) / targetChroma;
          const float r = std::max(c.range, 1e-3f);
          k = 1.0f - smoothstep(r, r * (1.0f + feather) + 1e-4f, d);
          break;
        }
        case Component::Subject:
        case Component::Object: {
          const QPointF s = frameToSource.map(QPointF(px, py));
          k = raster->sample(s.x() / sw, s.y() / sh);
          break;
        }
      }
      float& mm = row[x];
      switch (c.op) {
        case Component::Add: mm = mm + (1.0f - mm) * k; break;
        case Component::Subtract: mm = mm * (1.0f - k); break;
        case Component::Intersect: mm = mm * k; break;
      }
    }
  });
}

// Strokes and components, unrefined.
Coverage rasterizeParts(const Mask& mask, const FrameMap& map, const Grid& grid,
                        const Guide* guide) {
  Coverage out = rasterizeStrokes(mask, map, grid);
  if (mask.components.empty() || grid.isEmpty()) return out;
  for (const Component& c : mask.components) {
    applyComponent(c, map, grid, guide, out.values);
    // Gradients and ranges reach anywhere: the box is the whole grid.
    if (c.op == Component::Add) out.box = QRect(0, 0, grid.width, grid.height);
  }
  return out;
}

// Box mean of `in` (w x h) with radius r, via an integral image.
std::vector<float> boxMean(const std::vector<float>& in, int w, int h, int r) {
  std::vector<double> sum(size_t(w + 1) * size_t(h + 1), 0.0);
  for (int y = 0; y < h; ++y) {
    double row = 0.0;
    for (int x = 0; x < w; ++x) {
      row += in[size_t(y) * w + x];
      sum[size_t(y + 1) * (w + 1) + x + 1] = sum[size_t(y) * (w + 1) + x + 1] + row;
    }
  }
  std::vector<float> out(in.size());
  forRows(0, h, w, [&](int y) {
    const int y0 = std::max(0, y - r), y1 = std::min(h, y + r + 1);
    for (int x = 0; x < w; ++x) {
      const int x0 = std::max(0, x - r), x1 = std::min(w, x + r + 1);
      const double s = sum[size_t(y1) * (w + 1) + x1] - sum[size_t(y0) * (w + 1) + x1] -
                       sum[size_t(y1) * (w + 1) + x0] + sum[size_t(y0) * (w + 1) + x0];
      out[size_t(y) * w + x] = float(s / double((x1 - x0) * (y1 - y0)));
    }
  });
  return out;
}

// Edge-aware refinement: each pixel of the brush footprint joins the side
// (painted or not) whose local colour it is closer to. The painted and
// unpainted means of the guide (log luminance and scaled OKLab a/b) are
// box means weighted by the plain coverage on a fixed whole-frame grid (long
// edge kCoefficientEdge), then compared per pixel with the guide on `grid`.
// Where the two sides look alike (no edge nearby) the plain coverage stays.
constexpr int kCoefficientEdge = 2048;
constexpr float kChromaScale = 20.0f;  // OKLab a/b to about log2-luminance units
constexpr float kSeparation = 0.05f;  // squared feature distance of half confidence
constexpr float kRadiusFactor = 0.5f;  // window radius / brush radius

void refineEdges(const Mask& mask, const FrameMap& map, const Grid& grid,
                 const Guide& guide, Coverage& cov) {
  const double fw = map.frameSize.width(), fh = map.frameSize.height();
  if (fw <= 0.0 || fh <= 0.0) return;
  const double scale = std::min(1.0, kCoefficientEdge / std::max(fw, fh));
  const Grid cg{QRectF(0, 0, 1, 1), std::max(1, int(std::lround(fw * scale))),
                std::max(1, int(std::lround(fh * scale)))};
  const int w = cg.width, h = cg.height;
  const size_t n = size_t(w) * h;
  const Coverage p = rasterizeParts(mask, map, cg, &guide);
  auto features = [&](double u, double v, float* f) {
    guide.sample(u, v, f);
    f[1] *= kChromaScale;
    f[2] *= kChromaScale;
  };
  std::vector<float> I[3];
  for (auto& c : I) c.resize(n);
  forRows(0, h, w, [&](int y) {
    for (int x = 0; x < w; ++x) {
      float f[3];
      features((x + 0.5) / w, (y + 0.5) / h, f);
      for (int c = 0; c < 3; ++c) I[c][size_t(y) * w + x] = f[c];
    }
  });
  // Window radius: half the largest brush radius (1 % of the frame without
  // strokes), in coefficient-grid cells.
  float radiusPx = 0.01f * float(std::max(w, h));
  for (const Stroke& s : mask.strokes)
    radiusPx = std::max(radiusPx, float(map.radiusPixels(s.radius) * scale) * kRadiusFactor);
  const int r = std::max(1, int(std::lround(radiusPx)));
  std::vector<float> q(n);
  for (size_t i = 0; i < n; ++i) q[i] = 1.0f - p.values[i];
  const std::vector<float> mP = boxMean(p.values, w, h, r);
  const std::vector<float> mQ = boxMean(q, w, h, r);
  // Per channel: painted mean, unpainted mean.
  std::vector<float> in[3], out[3];
  for (int c = 0; c < 3; ++c) {
    std::vector<float> ip(n), iq(n);
    for (size_t i = 0; i < n; ++i) {
      ip[i] = I[c][i] * p.values[i];
      iq[i] = I[c][i] * q[i];
    }
    in[c] = boxMean(ip, w, h, r);
    out[c] = boxMean(iq, w, h, r);
    for (size_t i = 0; i < n; ++i) {
      in[c][i] /= std::max(mP[i], 1e-4f);
      out[c][i] /= std::max(mQ[i], 1e-4f);
    }
  }
  // Confidence: how far apart the two sides are (0 where one is missing).
  std::vector<float> conf(n);
  for (size_t i = 0; i < n; ++i) {
    float sep = 0.0f;
    for (int c = 0; c < 3; ++c) sep += (in[c][i] - out[c][i]) * (in[c][i] - out[c][i]);
    const float both = std::min(mP[i], mQ[i]) > 0.02f ? 1.0f : 0.0f;
    conf[i] = both * sep / (sep + kSeparation);
  }
  auto bilinear = [&](const std::vector<float>& f, double u, double v) {
    const double gx = std::clamp(u * w - 0.5, 0.0, double(w - 1));
    const double gy = std::clamp(v * h - 0.5, 0.0, double(h - 1));
    const int x0 = int(gx), y0 = int(gy);
    const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    const float tx = float(gx - x0), ty = float(gy - y0);
    const float top = f[size_t(y0) * w + x0] * (1 - tx) + f[size_t(y0) * w + x1] * tx;
    const float bot = f[size_t(y1) * w + x0] * (1 - tx) + f[size_t(y1) * w + x1] * tx;
    return top * (1 - ty) + bot * ty;
  };
  const int gw = grid.width, gh = grid.height;
  if (cov.values.size() != size_t(gw) * gh) cov.values.assign(size_t(gw) * gh, 0.0f);
  forRows(0, gh, gw, [&](int y) {
    const double v = grid.roi.y() + (y + 0.5) / gh * grid.roi.height();
    for (int x = 0; x < gw; ++x) {
      float& m = cov.values[size_t(y) * gw + x];
      if (m <= 0.0f) continue;  // stays inside the brush footprint
      const double u = grid.roi.x() + (x + 0.5) / gw * grid.roi.width();
      const float k = bilinear(conf, u, v);
      if (k <= 1e-3f) continue;
      float f[3];
      features(u, v, f);
      float dIn = 0.0f, dOut = 0.0f;
      for (int c = 0; c < 3; ++c) {
        const float a = f[c] - bilinear(in[c], u, v);
        const float b = f[c] - bilinear(out[c], u, v);
        dIn += a * a;
        dOut += b * b;
      }
      const float side = smoothstep(0.25f, 0.75f, dOut / (dIn + dOut + 1e-6f));
      // The footprint's outer rim still fades out (no hard ring).
      const float classified = side * std::min(1.0f, 4.0f * m);
      m = m + (classified - m) * k;
    }
  });
  cov.box = QRect(0, 0, gw, gh);
}
}  // namespace

Coverage rasterize(const Mask& mask, const FrameMap& map, const Grid& grid,
                   const Guide* guide) {
  Coverage out = rasterizeParts(mask, map, grid, guide);
  if (mask.edgeAware && guide && !guide->isEmpty() && !grid.isEmpty())
    refineEdges(mask, map, grid, *guide, out);
  return out;
}

// --- Guide --------------------------------------------------------------------

void Guide::sample(double u, double v, float* out) const {
  out[0] = out[1] = out[2] = 0.0f;
  if (isEmpty()) return;
  const double gx = std::clamp(u * width - 0.5, 0.0, double(width - 1));
  const double gy = std::clamp(v * height - 0.5, 0.0, double(height - 1));
  const int x0 = int(gx), y0 = int(gy);
  const int x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
  const float tx = float(gx - x0), ty = float(gy - y0);
  const size_t i00 = size_t(y0) * width + x0, i01 = size_t(y0) * width + x1;
  const size_t i10 = size_t(y1) * width + x0, i11 = size_t(y1) * width + x1;
  const std::vector<float>* ch[3] = {&logLuma, &okA, &okB};
  for (int c = 0; c < 3; ++c) {
    const std::vector<float>& f = *ch[c];
    const float top = f[i00] + (f[i01] - f[i00]) * tx;
    const float bot = f[i10] + (f[i11] - f[i10]) * tx;
    out[c] = top + (bot - top) * ty;
  }
}

Guide makeGuide(const quint16* rgb, int width, int height, int channels,
                int maxLongEdge) {
  static std::atomic<quint64> nextId{1};
  Guide g;
  if (!rgb || width <= 0 || height <= 0 || channels < 3) return g;
  const double scale =
      std::min(1.0, double(maxLongEdge) / std::max(width, height));
  g.width = std::max(1, int(std::lround(width * scale)));
  g.height = std::max(1, int(std::lround(height * scale)));
  g.id = nextId++;
  const size_t n = size_t(g.width) * g.height;
  g.logLuma.resize(n);
  g.okA.resize(n);
  g.okB.resize(n);
  static const std::vector<float> lut = [] {
    std::vector<float> t(65536);
    for (int i = 0; i < 65536; ++i) {
      const float v = i / 65535.0f;
      t[i] = v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
    }
    return t;
  }();
  forRows(0, g.height, g.width * 4, [&](int y) {
    const int sy0 = int(qint64(y) * height / g.height);
    const int sy1 = std::max(sy0 + 1, int(qint64(y + 1) * height / g.height));
    for (int x = 0; x < g.width; ++x) {
      const int sx0 = int(qint64(x) * width / g.width);
      const int sx1 = std::max(sx0 + 1, int(qint64(x + 1) * width / g.width));
      double r = 0, gg = 0, b = 0;
      for (int sy = sy0; sy < sy1; ++sy) {
        const quint16* row = rgb + size_t(sy) * width * channels;
        for (int sx = sx0; sx < sx1; ++sx) {
          const quint16* px = row + size_t(sx) * channels;
          r += lut[px[0]];
          gg += lut[px[1]];
          b += lut[px[2]];
        }
      }
      const double inv = 1.0 / double((sy1 - sy0) * (sx1 - sx0));
      const float lr = float(r * inv), lg = float(gg * inv), lb = float(b * inv);
      const size_t i = size_t(y) * g.width + x;
      g.logLuma[i] =
          std::log2(std::max(photon::colorspace::luma(lr, lg, lb), 1e-6f));
      float L, A, B;
      photon::colorspace::rec2020ToOklab(std::max(lr, 0.0f), std::max(lg, 0.0f),
                                         std::max(lb, 0.0f), L, A, B);
      g.okA[i] = A;
      g.okB[i] = B;
    }
  });
  return g;
}

bool needsGuide(const Mask& mask) {
  if (mask.edgeAware) return true;
  for (const Component& c : mask.components)
    if (c.type == Component::ColorRange || c.type == Component::LumaRange)
      return true;
  return false;
}

bool needsGuide(const std::vector<Mask>& masks) {
  for (const Mask& m : masks)
    if (m.visible && needsGuide(m)) return true;
  return false;
}

QJsonObject componentToJson(const Component& c) {
  auto r5 = [](double v) { return std::round(v * 1e5) / 1e5; };
  QJsonObject o;
  o[QStringLiteral("type")] = typeName(c.type);
  if (c.op != Component::Add) o[QStringLiteral("op")] = opName(c.op);
  switch (c.type) {
    case Component::Linear:
      o[QStringLiteral("x0")] = r5(c.p0.x());
      o[QStringLiteral("y0")] = r5(c.p0.y());
      o[QStringLiteral("x1")] = r5(c.p1.x());
      o[QStringLiteral("y1")] = r5(c.p1.y());
      break;
    case Component::Radial:
      o[QStringLiteral("cx")] = r5(c.center.x());
      o[QStringLiteral("cy")] = r5(c.center.y());
      o[QStringLiteral("rx")] = r5(c.radiusX);
      o[QStringLiteral("ry")] = r5(c.radiusY);
      o[QStringLiteral("angle")] = r5(c.angle);
      o[QStringLiteral("feather")] = r5(c.feather);
      if (!c.inside) o[QStringLiteral("inside")] = false;
      break;
    case Component::ColorRange:
      o[QStringLiteral("a")] = r5(c.a);
      o[QStringLiteral("b")] = r5(c.b);
      o[QStringLiteral("range")] = r5(c.range);
      o[QStringLiteral("feather")] = r5(c.feather);
      break;
    case Component::LumaRange:
      o[QStringLiteral("lo")] = r5(c.lo);
      o[QStringLiteral("hi")] = r5(c.hi);
      o[QStringLiteral("feather")] = r5(c.feather);
      break;
    case Component::Subject:
      break;
    case Component::Object: {
      QJsonArray pts;
      for (size_t i = 0; i < c.points.size(); ++i)
        pts.append(QJsonArray{r5(c.points[i].x()), r5(c.points[i].y()),
                              i < c.labels.size() ? c.labels[i] : 1});
      o[QStringLiteral("points")] = pts;
      break;
    }
  }
  // Transient (resolved masks only, never in the sidecar's own masks).
  if (!c.aiKey.isEmpty()) o[QStringLiteral("aiKey")] = c.aiKey;
  return o;
}

Component componentFromJson(const QJsonObject& o) {
  Component c;
  const QString type = o.value(QStringLiteral("type")).toString();
  c.type = type == QLatin1String("radial")  ? Component::Radial
           : type == QLatin1String("color") ? Component::ColorRange
           : type == QLatin1String("luma")    ? Component::LumaRange
           : type == QLatin1String("subject") ? Component::Subject
           : type == QLatin1String("object")  ? Component::Object
                                              : Component::Linear;
  const QString op = o.value(QStringLiteral("op")).toString();
  c.op = op == QLatin1String("subtract")    ? Component::Subtract
         : op == QLatin1String("intersect") ? Component::Intersect
                                            : Component::Add;
  auto num = [&](const char* key, double def) {
    return o.value(QLatin1String(key)).toDouble(def);
  };
  c.p0 = QPointF(num("x0", c.p0.x()), num("y0", c.p0.y()));
  c.p1 = QPointF(num("x1", c.p1.x()), num("y1", c.p1.y()));
  c.center = QPointF(num("cx", c.center.x()), num("cy", c.center.y()));
  c.radiusX = float(num("rx", c.radiusX));
  c.radiusY = float(num("ry", c.radiusY));
  c.angle = float(num("angle", c.angle));
  c.feather = std::clamp(float(num("feather", c.feather)), 0.0f, 1.0f);
  c.inside = o.value(QStringLiteral("inside")).toBool(true);
  c.a = float(num("a", c.a));
  c.b = float(num("b", c.b));
  c.range = float(num("range", c.range));
  c.lo = float(num("lo", c.lo));
  c.hi = float(num("hi", c.hi));
  for (const QJsonValue& v : o.value(QStringLiteral("points")).toArray()) {
    const QJsonArray p = v.toArray();
    if (p.size() < 2) continue;
    c.points.emplace_back(std::clamp(p.at(0).toDouble(), 0.0, 1.0),
                          std::clamp(p.at(1).toDouble(), 0.0, 1.0));
    c.labels.push_back(p.size() > 2 && p.at(2).toInt(1) == 0 ? 0 : 1);
  }
  c.aiKey = o.value(QStringLiteral("aiKey")).toString();
  return c;
}

bool isAiComponent(const Component& c) {
  return c.type == Component::Subject || c.type == Component::Object;
}

float AiRaster::sample(double u, double v) const {
  if (isEmpty() || u < 0.0 || v < 0.0 || u > 1.0 || v > 1.0) return 0.0f;
  const double gx = std::clamp(u * width - 0.5, 0.0, double(width - 1));
  const double gy = std::clamp(v * height - 0.5, 0.0, double(height - 1));
  const int x0 = int(gx), y0 = int(gy);
  const int x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
  const float tx = float(gx - x0), ty = float(gy - y0);
  auto at = [&](int x, int y) { return float(values[size_t(y) * width + x]); };
  const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
  const float bot = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
  return (top + (bot - top) * ty) / 255.0f;
}

namespace {
struct AiRegistry {
  std::mutex mutex;
  std::list<std::pair<QString, std::shared_ptr<const AiRaster>>> items;  // newest first
};
AiRegistry& aiRegistry() {
  static AiRegistry r;
  return r;
}
constexpr size_t kAiRegistrySize = 32;
}  // namespace

void registerAiRaster(const QString& key, std::shared_ptr<const AiRaster> raster) {
  if (key.isEmpty() || !raster) return;
  AiRegistry& r = aiRegistry();
  std::lock_guard<std::mutex> lock(r.mutex);
  r.items.remove_if([&](const auto& it) { return it.first == key; });
  r.items.emplace_front(key, std::move(raster));
  while (r.items.size() > kAiRegistrySize) r.items.pop_back();
}

std::shared_ptr<const AiRaster> aiRaster(const QString& key) {
  if (key.isEmpty()) return nullptr;
  AiRegistry& r = aiRegistry();
  std::lock_guard<std::mutex> lock(r.mutex);
  for (auto it = r.items.begin(); it != r.items.end(); ++it)
    if (it->first == key) {
      r.items.splice(r.items.begin(), r.items, it);
      return r.items.front().second;
    }
  return nullptr;
}

// --- Compositing --------------------------------------------------------------

std::array<float, 3> whiteBalanceLogGains(float temperature, float tint) {
  const float t = temperature / 100.0f;
  const float n = tint / 100.0f;
  // The relative multipliers of the global sliders (ImageDeveloper, shader).
  const float r = (1.0f + t * 0.2f) * (1.0f + n * 0.25f);
  const float g = (1.0f + t * 0.05f) * (1.0f - n * 0.25f);
  const float b = (1.0f - t * 0.2f) * (1.0f + n * 0.25f);
  return {std::log(std::max(r, 1e-4f)), std::log(std::max(g, 1e-4f)),
          std::log(std::max(b, 1e-4f))};
}

float channelValue(const Adjust& a, Channel channel) {
  switch (channel) {
    case Exposure:
      return a.exposure;
    case Contrast:
      return a.contrast / 200.0f;  // engine units (1 + v / 200)
    case Saturation:
      return a.saturation;
    case WbR:
    case WbG:
    case WbB:
      if (a.temperature == 0.0f && a.tint == 0.0f) return 0.0f;
      return whiteBalanceLogGains(a.temperature, a.tint)[channel - WbR];
    case Highlights:
      return a.highlights;
    case Shadows:
      return a.shadows;
    case Whites:
      return a.whites;
    case Blacks:
      return a.blacks;
    case Clarity:
      return a.clarity;
    case Dehaze:
      return a.dehaze;
    case Sharpness:
      return a.sharpness;
    default:
      return 0.0f;
  }
}

std::vector<int> activeChannels(const std::vector<Mask>& masks) {
  std::vector<int> out;
  for (int c = 0; c < Overlay; ++c) {
    for (const Mask& m : masks) {
      if (m.visible && channelValue(m.adjust, Channel(c)) != 0.0f) {
        out.push_back(c);
        break;
      }
    }
  }
  return out;
}

int Field::slot(Channel channel) const {
  for (size_t i = 0; i < channels.size(); ++i)
    if (channels[i] == channel) return int(i);
  return -1;
}

void Field::valuesAt(int x, int y, float* out) const {
  std::fill(out, out + kChannelCount, 0.0f);
  if (isEmpty() || x < 0 || y < 0 || x >= grid.width || y >= grid.height)
    return;
  const size_t n = channels.size();
  const float* p = data.data() + (size_t(y) * grid.width + x) * n;
  for (size_t i = 0; i < n; ++i) out[channels[i]] = p[i];
}

void Field::sample(float u, float v, float* out) const {
  std::fill(out, out + kChannelCount, 0.0f);
  if (isEmpty()) return;
  const double gx = (u - grid.roi.x()) / grid.roi.width() * grid.width - 0.5;
  const double gy = (v - grid.roi.y()) / grid.roi.height() * grid.height - 0.5;
  if (gx < -0.5 || gy < -0.5 || gx > grid.width - 0.5 || gy > grid.height - 0.5)
    return;
  const double cx = std::clamp(gx, 0.0, double(grid.width - 1));
  const double cy = std::clamp(gy, 0.0, double(grid.height - 1));
  const int x0 = int(cx);
  const int y0 = int(cy);
  const int x1 = std::min(x0 + 1, grid.width - 1);
  const int y1 = std::min(y0 + 1, grid.height - 1);
  const float tx = float(cx - x0);
  const float ty = float(cy - y0);
  const size_t n = channels.size();
  auto at = [&](int x, int y) {
    return data.data() + (size_t(y) * grid.width + x) * n;
  };
  const float* a = at(x0, y0);
  const float* b = at(x1, y0);
  const float* c = at(x0, y1);
  const float* d = at(x1, y1);
  for (size_t i = 0; i < n; ++i) {
    const float top = a[i] + (b[i] - a[i]) * tx;
    const float bottom = c[i] + (d[i] - c[i]) * tx;
    out[channels[i]] = top + (bottom - top) * ty;
  }
}

namespace {
std::vector<const Coverage*> pointers(const std::vector<Coverage>& coverages) {
  std::vector<const Coverage*> out;
  out.reserve(coverages.size());
  for (const Coverage& c : coverages) out.push_back(&c);
  return out;
}
const Coverage kNoCoverage;
}  // namespace

void compositeRect(const std::vector<Mask>& masks,
                   const std::vector<Coverage>& coverages, int overlayMask,
                   const QRect& rect, Field& field) {
  compositeRect(masks, pointers(coverages), overlayMask, rect, field);
}

Field compositeCoverages(const std::vector<Mask>& masks,
                         const std::vector<Coverage>& coverages,
                         const Grid& grid, int overlayMask) {
  return compositeCoverages(masks, pointers(coverages), grid, overlayMask);
}

void compositeRect(const std::vector<Mask>& masks,
                   const std::vector<const Coverage*>& coverages,
                   int overlayMask, const QRect& rect, Field& field) {
  if (field.isEmpty()) return;
  const int gw = field.grid.width;
  const int gh = field.grid.height;
  const QRect area = rect & QRect(0, 0, gw, gh);
  if (area.isEmpty()) return;
  const size_t n = field.channels.size();
  const size_t cells = size_t(gw) * size_t(gh);

  forRows(area.top(), area.bottom() + 1, area.width() * qint64(n), [&](int y) {
    float* f = field.data.data() + (size_t(y) * gw + area.left()) * n;
    std::fill(f, f + size_t(area.width()) * n, 0.0f);
  });

  for (size_t mi = 0; mi < masks.size() && mi < coverages.size(); ++mi) {
    const Mask& m = masks[mi];
    const Coverage& cov = coverages[mi] ? *coverages[mi] : kNoCoverage;
    if (!m.visible || cov.values.size() != cells) continue;
    float values[kChannelCount] = {};
    bool any = false;
    for (size_t i = 0; i < n; ++i) {
      if (field.channels[i] == Overlay) continue;
      values[i] = channelValue(m.adjust, Channel(field.channels[i]));
      any = any || values[i] != 0.0f;
    }
    if (!any) continue;
    // An inverted mask covers everything outside its strokes too.
    const QRect box = (m.invert ? QRect(0, 0, gw, gh) : cov.box) & area;
    if (box.isEmpty()) continue;
    forRows(box.top(), box.bottom() + 1, box.width() * qint64(n), [&](int y) {
      const float* c = cov.values.data() + size_t(y) * gw;
      float* f = field.data.data() + size_t(y) * gw * n;
      for (int x = box.left(); x <= box.right(); ++x) {
        const float k = m.invert ? 1.0f - c[x] : c[x];
        if (k <= 0.0f) continue;
        float* p = f + size_t(x) * n;
        for (size_t i = 0; i < n; ++i) p[i] += k * values[i];
      }
    });
  }

  const int slot = field.slot(Overlay);
  if (slot >= 0 && overlayMask >= 0 && overlayMask < int(masks.size()) &&
      overlayMask < int(coverages.size())) {
    const Mask& m = masks[overlayMask];
    const Coverage& cov =
        coverages[overlayMask] ? *coverages[overlayMask] : kNoCoverage;
    const bool haveCoverage = cov.values.size() == cells;
    forRows(area.top(), area.bottom() + 1, area.width(), [&](int y) {
      float* f = field.data.data() + size_t(y) * gw * n;
      for (int x = area.left(); x <= area.right(); ++x) {
        const float c = haveCoverage ? cov.values[size_t(y) * gw + x] : 0.0f;
        f[size_t(x) * n + size_t(slot)] = m.invert ? 1.0f - c : c;
      }
    });
  }
}

Field compositeCoverages(const std::vector<Mask>& masks,
                         const std::vector<const Coverage*>& coverages,
                         const Grid& grid, int overlayMask) {
  Field field;
  field.grid = grid;
  field.channels = activeChannels(masks);
  if (overlayMask >= 0 && overlayMask < int(masks.size()))
    field.channels.push_back(Overlay);
  if (field.isEmpty()) return field;
  field.data.assign(
      size_t(grid.width) * size_t(grid.height) * field.channels.size(), 0.0f);
  compositeRect(masks, coverages, overlayMask,
                QRect(0, 0, grid.width, grid.height), field);
  return field;
}

void StrokeRaster::begin(const Grid& grid, const FrameMap& map,
                         const Stroke& params, const Coverage& before) {
  m_grid = grid;
  m_map = map;
  m_params = params;
  m_params.points.clear();
  m_before = before;
  const size_t cells = size_t(grid.width) * size_t(grid.height);
  if (m_before.values.size() != cells) m_before = Coverage{{}, QRect()};
  if (m_before.values.empty()) m_before.values.assign(cells, 0.0f);
  m_best.assign(cells, 0.0f);
  const double sx = grid.width / (grid.roi.width() * map.frameSize.width());
  const double sy = grid.height / (grid.roi.height() * map.frameSize.height());
  m_radius = float(map.radiusPixels(params.radius) * 0.5 * (sx + sy));
  m_hasLast = false;
}

QRect StrokeRaster::add(const QPointF& sourcePoint, Coverage& coverage,
                        float pressure) {
  pressure = std::clamp(pressure, 0.0f, 1.0f);
  if (m_grid.isEmpty() || m_radius <= 0.0f) return QRect();
  const int gw = m_grid.width;
  const int gh = m_grid.height;
  const size_t cells = size_t(gw) * size_t(gh);
  if (coverage.values.size() != cells) {
    coverage.values = m_before.values;
    coverage.box = m_before.box;
  }
  const QPointF f = m_map.toFrame(sourcePoint);
  const QPointF p((f.x() - m_grid.roi.x()) / m_grid.roi.width() * gw,
                  (f.y() - m_grid.roi.y()) / m_grid.roi.height() * gh);
  const QPointF a = m_hasLast ? m_last : p;
  const float pa = m_hasLast ? m_lastPressure : pressure;
  m_last = p;
  m_lastPressure = pressure;
  m_hasLast = true;
  const float r = m_radius;
  const int x0 = std::max(0, int(std::floor(std::min(a.x(), p.x()) - r)));
  const int x1 = std::min(gw, int(std::ceil(std::max(a.x(), p.x()) + r)) + 1);
  const int y0 = std::max(0, int(std::floor(std::min(a.y(), p.y()) - r)));
  const int y1 = std::min(gh, int(std::ceil(std::max(a.y(), p.y()) + r)) + 1);
  if (x1 <= x0 || y1 <= y0) return QRect();

  const bool erase = m_params.erase;
  forRows(y0, y1, x1 - x0, [&](int y) {
    const double py = y + 0.5;
    const double dx = p.x() - a.x(), dy = p.y() - a.y();
    const double len2 = dx * dx + dy * dy;
    for (int x = x0; x < x1; ++x) {
      const size_t i = size_t(y) * gw + x;
      const float d = float(
          pointSegmentDistance(x + 0.5, py, a.x(), a.y(), p.x(), p.y()));
      if (d >= r) continue;
      // The largest coverage over the segment (pressure interpolated) and
      // the new point's disc (rasterize() counts both the same way).
      const double t = len2 > 0.0
          ? std::clamp(((x + 0.5 - a.x()) * dx + (py - a.y()) * dy) / len2, 0.0, 1.0)
          : 0.0;
      const float dp = float(std::hypot(x + 0.5 - p.x(), py - p.y()));
      const float v = std::max(
          strokeCoverage(d, r, m_params.feather,
                         m_params.flow * float(pa + (pressure - pa) * t)),
          strokeCoverage(dp, r, m_params.feather, m_params.flow * pressure));
      if (v <= m_best[i]) continue;
      m_best[i] = v;
      const float m = m_before.values[i];
      coverage.values[i] = erase ? m * (1.0f - v) : m + (1.0f - m) * v;
    }
  });
  const QRect changed(x0, y0, x1 - x0, y1 - y0);
  if (!erase) coverage.box |= changed;
  return changed;
}

Field composite(const std::vector<Mask>& masks, const FrameMap& map,
                const Grid& grid, int overlayMask,
                std::vector<Coverage>* coverages, const Guide* guide) {
  std::vector<Coverage> local;
  std::vector<Coverage>& covs = coverages ? *coverages : local;
  covs.clear();
  covs.reserve(masks.size());
  for (size_t i = 0; i < masks.size(); ++i) {
    // Hidden or slider-less masks need no coverage unless shown as overlay.
    const bool needed = int(i) == overlayMask ||
                        (masks[i].visible && !masks[i].adjust.isZero());
    covs.push_back(needed ? rasterize(masks[i], map, grid, guide) : Coverage{});
  }
  return compositeCoverages(masks, covs, grid, overlayMask);
}

}  // namespace photon::mask
