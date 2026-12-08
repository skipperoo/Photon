#include <QImage>
#include <QJsonObject>
#include <QPainter>
#include <QtTest>
#include <cmath>
#include <random>

#include "engine/Mask.h"
#include "engine/PhotoId.h"
#include "engine/MaskRenderer.h"
#include "engine/Spot.h"

using namespace photon::mask;

namespace {

Mask dotMask(QPointF centre, float radius, float feather, float flow = 1.0f) {
  Mask m;
  m.id = QStringLiteral("m1");
  Stroke s;
  s.radius = radius;
  s.feather = feather;
  s.flow = flow;
  s.points = {centre};
  m.strokes.push_back(s);
  m.adjust.exposure = 1.0f;
  return m;
}

float at(const Coverage& c, const Grid& g, int x, int y) {
  return c.values[size_t(y) * g.width + x];
}

// The geometry the bake applies (RawEngine::applyGeometryTransforms), on an
// image with one bright pixel; returns where that pixel lands.
QPointF bakedMarker(const QSize& size, QPoint marker, const QJsonObject& g) {
  QImage img(size, QImage::Format_RGB32);
  img.fill(Qt::black);
  img.setPixel(marker, qRgb(255, 255, 255));
  int steps = ((g.value("orientationSteps").toInt() % 4) + 4) % 4;
  if (steps) {
    QTransform r;
    r.rotate(steps * 90.0);
    img = img.transformed(r, Qt::SmoothTransformation);
  }
  const bool fh = g.value("flipHorizontal").toBool();
  const bool fv = g.value("flipVertical").toBool();
  if (fh || fv)
    img = img.transformed(QTransform().scale(fh ? -1 : 1, fv ? -1 : 1),
                          Qt::SmoothTransformation);
  const double a = g.value("straightenAngle").toDouble();
  if (std::abs(a) > 0.01) {
    QTransform r;
    r.rotate(a);
    img = img.transformed(r, Qt::SmoothTransformation);
  }
  const QJsonObject c = g.value("cropRect").toObject();
  if (!c.isEmpty()) {
    const int w = img.width(), h = img.height();
    const int l = int(std::floor(c["x"].toDouble() * w));
    const int t = int(std::floor(c["y"].toDouble() * h));
    const int r = int(std::ceil((c["x"].toDouble() + c["w"].toDouble()) * w));
    const int b = int(std::ceil((c["y"].toDouble() + c["h"].toDouble()) * h));
    img = img.copy(l, t, r - l, b - t);
  }
  // Brightness-weighted centre of the (resampled) marker.
  double sx = 0, sy = 0, sw = 0;
  for (int y = 0; y < img.height(); ++y)
    for (int x = 0; x < img.width(); ++x) {
      const double v = qGray(img.pixel(x, y));
      if (v < 8) continue;
      sx += (x + 0.5) * v;
      sy += (y + 0.5) * v;
      sw += v;
    }
  if (sw <= 0) return QPointF(-1, -1);
  return QPointF(sx / sw / img.width(), sy / sw / img.height());
}

}  // namespace

class TestMask : public QObject {
  Q_OBJECT

 private slots:
  // Virtual copy ids: "<file>.vc<N>" reads <file>; anything else is a file.
  void photoIds() {
    using namespace photon::photo;
    const QString f = QStringLiteral("/p/DSC1234.ARW");
    QCOMPARE(filePath(f), f);
    QCOMPARE(copyIndex(f), 0);
    QCOMPARE(copyId(f, 0), f);
    QCOMPARE(copyId(f, 3), f + ".vc3");
    QCOMPARE(filePath(f + ".vc3"), f);
    QCOMPARE(copyIndex(f + ".vc12"), 12);
    QCOMPARE(copyIndex(f + ".vc0"), 0);                // no copy 0
    QCOMPARE(copyIndex(QStringLiteral("/p/A.vc1")), 0);  // the file itself has no extension
    QCOMPARE(filePath(QStringLiteral("/p.d/A.vc1")), QStringLiteral("/p.d/A.vc1"));
    QCOMPARE(displayName(f + ".vc2"), QStringLiteral("DSC1234.ARW (copy 2)"));
    QCOMPARE(exportBaseName(f + ".vc2"), QStringLiteral("DSC1234-copy2"));
    QCOMPARE(filePaths({f, f + ".vc1", QStringLiteral("/p/B.ARW")}),
             QStringList({f, QStringLiteral("/p/B.ARW")}));
  }

  void testCoverageAnalytic();
  void testEraseRemovesCoverage();
  void testStrokeDoesNotBuildUp();
  void testMaskFollowsGeometry_data();
  void testMaskFollowsGeometry();
  void testCompositeChannelsAndInvert();
  void testFieldSample();
  void testSimplify();
  void testJsonRoundTrip();
  void testStrokeRasterMatchesRasterize();
  void testRendererSignalsOutsideLock();
  void testRendererCoalescesJobs();
  void testGradientComponents();
  void testRangeComponents();
  void testEdgeAwareSnapsToEdge();
  void testEdgeAwareTexturedEdge();
  void testPressureScalesFlow();
  void testComponentJsonAndInternStrokes();
  void testHealSeamless();
  void testCloneCopiesSource();
  void testSpotOrder();
  void testFindSourcesMatchesTexture();
  void testFillDeterministic();
  void testFillDiskCache();
};

void TestMask::testCoverageAnalytic() {
  // A 100 x 100 source, a dot of radius 10 px (0.1 of the long edge) with
  // feather 0.5: full inside 5 px, zero from 10 px.
  const FrameMap map = frameMap(QSize(100, 100), QJsonObject(), false);
  const Grid grid{QRectF(0, 0, 1, 1), 100, 100};
  const Coverage c = rasterize(dotMask(QPointF(0.505, 0.505), 0.1f, 0.5f), map, grid);
  QCOMPARE(at(c, grid, 50, 50), 1.0f);
  QCOMPARE(at(c, grid, 53, 50), 1.0f);  // 3 px from the centre
  QCOMPARE(at(c, grid, 61, 50), 0.0f);  // 11 px
  const float mid = at(c, grid, 57, 50);  // 7.0 px: inside the fall
  QVERIFY(mid > 0.0f && mid < 1.0f);
  QCOMPARE(mid, strokeCoverage(7.0f, 10.0f, 0.5f, 1.0f));
  QVERIFY(!c.box.isEmpty());
  QVERIFY(c.box.contains(50, 50));

  // Flow caps the coverage.
  const Coverage half =
      rasterize(dotMask(QPointF(0.505, 0.505), 0.1f, 0.5f, 0.5f), map, grid);
  QCOMPARE(at(half, grid, 50, 50), 0.5f);
}

void TestMask::testEraseRemovesCoverage() {
  const FrameMap map = frameMap(QSize(100, 100), QJsonObject(), false);
  const Grid grid{QRectF(0, 0, 1, 1), 100, 100};
  Mask m = dotMask(QPointF(0.5, 0.5), 0.2f, 0.3f);
  Stroke erase = m.strokes.front();
  erase.erase = true;
  erase.radius = 0.3f;  // covers the paint stroke with full flow
  m.strokes.push_back(erase);
  const Coverage c = rasterize(m, map, grid);
  for (float v : c.values) QCOMPARE(v, 0.0f);
}

void TestMask::testStrokeDoesNotBuildUp() {
  // A stroke that doubles back over itself, flow 0.5: still 0.5.
  const FrameMap map = frameMap(QSize(200, 100), QJsonObject(), false);
  const Grid grid{QRectF(0, 0, 1, 1), 200, 100};
  Mask m = dotMask(QPointF(0.2, 0.5), 0.05f, 0.2f, 0.5f);
  m.strokes.front().points = {QPointF(0.2, 0.5), QPointF(0.8, 0.5),
                              QPointF(0.2, 0.5), QPointF(0.8, 0.5)};
  const Coverage c = rasterize(m, map, grid);
  QCOMPARE(at(c, grid, 100, 50), 0.5f);
  QCOMPARE(at(c, grid, 60, 50), 0.5f);
}

void TestMask::testMaskFollowsGeometry_data() {
  QTest::addColumn<QJsonObject>("geometry");
  auto crop = [](double x, double y, double w, double h) {
    return QJsonObject{{"x", x}, {"y", y}, {"w", w}, {"h", h}};
  };
  QTest::newRow("none") << QJsonObject();
  QTest::newRow("rotate 90") << QJsonObject{{"orientationSteps", 1}};
  QTest::newRow("rotate 270 + flip") << QJsonObject{
      {"orientationSteps", 3}, {"flipHorizontal", true}};
  QTest::newRow("flip both") << QJsonObject{{"flipHorizontal", true},
                                            {"flipVertical", true}};
  QTest::newRow("straighten 5 + crop")
      << QJsonObject{{"straightenAngle", 5.0},
                     {"cropRect", crop(0.1, 0.12, 0.7, 0.66)}};
  QTest::newRow("all") << QJsonObject{{"orientationSteps", 1},
                                      {"flipVertical", true},
                                      {"straightenAngle", -3.5},
                                      {"cropRect", crop(0.2, 0.05, 0.6, 0.8)}};
}

void TestMask::testMaskFollowsGeometry() {
  QFETCH(QJsonObject, geometry);
  const QSize size(300, 200);
  const QPoint marker(201, 63);
  const QPointF expected = bakedMarker(size, marker, geometry);
  QVERIFY(expected.x() >= 0.0);
  const FrameMap map = frameMap(size, geometry);
  const QPointF got = map.toFrame(QPointF((marker.x() + 0.5) / size.width(),
                                          (marker.y() + 0.5) / size.height()));
  const double dx = (got.x() - expected.x()) * map.frameSize.width();
  const double dy = (got.y() - expected.y()) * map.frameSize.height();
  QVERIFY2(std::hypot(dx, dy) < 1.0,
           qPrintable(QStringLiteral("off by %1, %2 px").arg(dx).arg(dy)));
  // And back.
  const QPointF back = map.toSource(got);
  QVERIFY(std::abs(back.x() * size.width() - (marker.x() + 0.5)) < 1e-6);
  QVERIFY(std::abs(back.y() * size.height() - (marker.y() + 0.5)) < 1e-6);
}

void TestMask::testCompositeChannelsAndInvert() {
  const FrameMap map = frameMap(QSize(100, 100), QJsonObject(), false);
  const Grid grid{QRectF(0, 0, 1, 1), 100, 100};
  Mask a = dotMask(QPointF(0.25, 0.25), 0.1f, 0.0f);
  a.adjust = Adjust{};
  a.adjust.exposure = 1.5f;
  Mask b = dotMask(QPointF(0.75, 0.75), 0.1f, 0.0f);
  b.adjust = Adjust{};
  b.adjust.contrast = 50.0f;
  b.invert = true;
  Mask hidden = dotMask(QPointF(0.5, 0.5), 0.4f, 0.0f);
  hidden.adjust.saturation = 80.0f;
  hidden.visible = false;

  const Field f = composite({a, b, hidden}, map, grid);
  QCOMPARE(f.channels, (std::vector<int>{Exposure, Contrast}));
  float v[kChannelCount];
  f.valuesAt(25, 25, v);
  QCOMPARE(v[Exposure], 1.5f);
  QCOMPARE(v[Contrast], 0.25f);  // inverted b covers this pixel: 50 / 200
  QCOMPARE(v[Saturation], 0.0f);
  f.valuesAt(75, 75, v);
  QCOMPARE(v[Exposure], 0.0f);
  QCOMPARE(v[Contrast], 0.0f);  // inside b's stroke: inverted -> nothing

  // Overlay shows one mask's coverage.
  const Field o = composite({a, b}, map, grid, 0);
  QVERIFY(o.slot(Overlay) >= 0);
  o.valuesAt(25, 25, v);
  QCOMPARE(v[Overlay], 1.0f);
  o.valuesAt(75, 75, v);
  QCOMPARE(v[Overlay], 0.0f);

  // Local white balance: log gains of the global relative multipliers.
  Mask warm = dotMask(QPointF(0.5, 0.5), 0.6f, 0.0f);
  warm.adjust = Adjust{};
  warm.adjust.temperature = 50.0f;
  const Field w = composite({warm}, map, grid);
  w.valuesAt(50, 50, v);
  QVERIFY(std::abs(v[WbR] - std::log(1.1f)) < 1e-5f);
  QVERIFY(std::abs(v[WbB] - std::log(0.9f)) < 1e-5f);
}

void TestMask::testFieldSample() {
  Field f;
  f.grid = Grid{QRectF(0.5, 0.0, 0.5, 1.0), 2, 1};
  f.channels = {Exposure};
  f.data = {0.0f, 2.0f};
  float v[kChannelCount];
  f.sample(0.625f, 0.5f, v);  // centre of cell 0
  QCOMPARE(v[Exposure], 0.0f);
  f.sample(0.75f, 0.5f, v);  // between the cells
  QCOMPARE(v[Exposure], 1.0f);
  f.sample(0.25f, 0.5f, v);  // outside the roi
  QCOMPARE(v[Exposure], 0.0f);
}

void TestMask::testSimplify() {
  std::vector<QPointF> line;
  for (int i = 0; i <= 100; ++i) line.emplace_back(i / 100.0, 0.5 + 1e-4 * std::sin(i));
  const auto s = simplify(line, 0.001);
  QCOMPARE(s.size(), size_t(2));
  std::vector<QPointF> corner = {QPointF(0, 0), QPointF(0.5, 0.001),
                                 QPointF(1, 0), QPointF(1, 1)};
  QCOMPARE(simplify(corner, 0.01).size(), size_t(3));
}

void TestMask::testJsonRoundTrip() {
  Stroke s;
  s.erase = true;
  s.radius = 0.0312345f;
  s.feather = 0.25f;
  s.flow = 0.75f;
  s.points = {QPointF(0.123456, 0.654321), QPointF(0.2, 0.3)};
  const Stroke back = strokeFromJson(strokeToJson(s));
  QCOMPARE(back.erase, true);
  QVERIFY(std::abs(back.radius - 0.03123f) < 1e-6f);
  QCOMPARE(back.feather, 0.25f);
  QCOMPARE(back.flow, 0.75f);
  QCOMPARE(back.points.size(), size_t(2));
  QVERIFY(std::abs(back.points[0].x() - 0.12346) < 1e-9);
}

void TestMask::testStrokeRasterMatchesRasterize() {
  // Painting point by point gives the coverage of rasterizing the stroke.
  const FrameMap map =
      frameMap(QSize(300, 200), QJsonObject{{"straightenAngle", 4.0}});
  const Grid grid{QRectF(0.1, 0.1, 0.8, 0.8), 180, 120};
  Mask m = dotMask(QPointF(0.3, 0.4), 0.04f, 0.6f, 0.8f);
  const Coverage before = rasterize(m, map, grid);
  Stroke s;
  s.radius = 0.03f;
  s.feather = 0.4f;
  s.flow = 0.9f;
  s.points = {QPointF(0.2, 0.3), QPointF(0.35, 0.45), QPointF(0.6, 0.42),
              QPointF(0.62, 0.7)};
  StrokeRaster live;
  live.begin(grid, map, s, before);
  Coverage painted = before;
  for (const QPointF& p : s.points) live.add(p, painted);
  m.strokes.push_back(s);
  const Coverage whole = rasterize(m, map, grid);
  for (size_t i = 0; i < whole.values.size(); ++i)
    QVERIFY(std::abs(whole.values[i] - painted.values[i]) < 1e-5f);
  QCOMPARE(painted.box.united(whole.box), painted.box);
}

// The texture items lock the renderer's mutex when fieldChanged arrives:
// the renderer must emit with the mutex released (a job finishing, a stroke).
void TestMask::testRendererSignalsOutsideLock() {
  MaskRenderer renderer;
  int signals_ = 0;
  QObject::connect(&renderer, &MaskRenderer::fieldChanged, [&](int level) {
    QVERIFY(renderer.mutex().tryLock());
    QVERIFY(renderer.snapshot(level, 0).field != nullptr);
    renderer.mutex().unlock();
    ++signals_;
  });
  renderer.setFrame(frameMap(QSize(400, 300), QJsonObject{}));
  Mask mask;
  mask.adjust.exposure = 1.0f;
  Stroke stroke;
  stroke.radius = 0.1f;
  stroke.points = {QPointF(0.5, 0.5)};
  mask.strokes.push_back(stroke);
  renderer.setMasks({mask});
  QTRY_VERIFY_WITH_TIMEOUT(signals_ > 0, 5000);

  const int before = signals_;
  Stroke params;
  params.radius = 0.05f;
  renderer.beginStroke(0, params);
  renderer.addStrokePoint(QPointF(0.2, 0.2));
  renderer.addStrokePoint(QPointF(0.3, 0.3));
  renderer.endStroke();
  QVERIFY(signals_ > before);
}

// A slider drag sends many changes: jobs run one at a time per level, so a
// burst finishes quickly and the field ends with the last value.
void TestMask::testRendererCoalescesJobs() {
  MaskRenderer renderer;
  renderer.setFrame(frameMap(QSize(4000, 3000), QJsonObject{}));
  renderer.setDetailGrid(Grid{QRectF(0, 0, 1, 1), 4000, 3000});
  Mask mask;
  Stroke stroke;
  stroke.radius = 0.2f;
  stroke.points = {QPointF(0.3, 0.3), QPointF(0.7, 0.7)};
  mask.strokes.push_back(stroke);
  QElapsedTimer timer;
  timer.start();
  for (int i = 1; i <= 300; ++i) {
    mask.adjust.exposure = i / 100.0f;
    renderer.setMasks({mask});
  }
  auto centre = [&renderer](int level) {
    QMutexLocker lock(&renderer.mutex());
    const Field* f = renderer.snapshot(level, 0).field;
    float v[kChannelCount] = {};
    if (f) f->sample(0.5f, 0.5f, v);
    return v[Exposure];
  };
  QTRY_COMPARE_WITH_TIMEOUT(centre(1), 3.0f, 10000);
  QTRY_COMPARE_WITH_TIMEOUT(centre(0), 3.0f, 10000);
  QVERIFY2(timer.elapsed() < 8000, qPrintable(QString::number(timer.elapsed())));
}

// Gradients: a linear one falls from full at p0 to none at p1; a radial one
// is full inside, and the reverse with inside = false; ops combine in order.
void TestMask::testGradientComponents() {
  const FrameMap map = frameMap(QSize(200, 100), QJsonObject{});
  const Grid grid{QRectF(0, 0, 1, 1), 200, 100};
  Mask m;
  Component lin;
  lin.type = Component::Linear;
  lin.p0 = QPointF(0.2, 0.5);
  lin.p1 = QPointF(0.8, 0.5);
  m.components = {lin};
  Coverage c = rasterize(m, map, grid);
  auto at = [&](const Coverage& cv, int x, int y) { return cv.values[size_t(y) * 200 + x]; };
  QCOMPARE(at(c, 10, 50), 1.0f);
  QCOMPARE(at(c, 190, 50), 0.0f);
  QVERIFY(at(c, 80, 50) > at(c, 120, 50));
  QVERIFY(std::abs(at(c, 100, 50) - 0.5f) < 0.03f);

  Component rad;
  rad.type = Component::Radial;
  rad.center = QPointF(0.5, 0.5);
  rad.radiusX = 0.2f;  // 40 px (long edge 200)
  rad.radiusY = 0.1f;  // 20 px
  rad.feather = 0.0f;
  m.components = {rad};
  c = rasterize(m, map, grid);
  QCOMPARE(at(c, 100, 50), 1.0f);
  QCOMPARE(at(c, 135, 50), 1.0f);   // inside the x radius
  QCOMPARE(at(c, 145, 50), 0.0f);   // outside
  QCOMPARE(at(c, 100, 65), 1.0f);   // inside the y radius
  QCOMPARE(at(c, 100, 75), 0.0f);
  rad.inside = false;
  m.components = {rad};
  c = rasterize(m, map, grid);
  QCOMPARE(at(c, 100, 50), 0.0f);
  QCOMPARE(at(c, 5, 5), 1.0f);

  // Linear minus a radial hole.
  rad.inside = true;
  rad.op = Component::Subtract;
  m.components = {lin, rad};
  c = rasterize(m, map, grid);
  QCOMPARE(at(c, 100, 50), 0.0f);
  QCOMPARE(at(c, 10, 50), 1.0f);
}

// A guide of 4 quadrants: dark grey, bright grey, red, green.
static Guide quadrantGuide() {
  std::vector<quint16> rgb(64 * 64 * 3);
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) {
      quint16* p = &rgb[(size_t(y) * 64 + x) * 3];
      const bool right = x >= 32, bottom = y >= 32;
      if (!bottom && !right) p[0] = p[1] = p[2] = 6000;
      else if (!bottom && right) p[0] = p[1] = p[2] = 50000;
      else if (bottom && !right) { p[0] = 50000; p[1] = 8000; p[2] = 8000; }
      else { p[0] = 8000; p[1] = 45000; p[2] = 8000; }
    }
  return makeGuide(rgb.data(), 64, 64, 3);
}

// Ranges select by the guide: luminance windows and OKLab colour distance.
void TestMask::testRangeComponents() {
  const Guide guide = quadrantGuide();
  QVERIFY(!guide.isEmpty());
  const FrameMap map = frameMap(QSize(64, 64), QJsonObject{});
  const Grid grid{QRectF(0, 0, 1, 1), 64, 64};
  float dark[3], bright[3], red[3];
  guide.sample(0.25, 0.25, dark);
  guide.sample(0.75, 0.25, bright);
  guide.sample(0.25, 0.75, red);
  QVERIFY(bright[0] > dark[0] + 2.0f);

  Mask m;
  Component luma;
  luma.type = Component::LumaRange;
  luma.lo = bright[0] - 0.5f;
  luma.hi = bright[0] + 0.5f;
  luma.feather = 0.0f;
  m.components = {luma};
  Coverage c = rasterize(m, map, grid, &guide);
  auto at = [&](int x, int y) { return c.values[size_t(y) * 64 + x]; };
  QCOMPARE(at(48, 16), 1.0f);
  QCOMPARE(at(16, 16), 0.0f);
  // Without a guide a range part does nothing.
  QCOMPARE(rasterize(m, map, grid).values[size_t(16) * 64 + 48], 0.0f);

  Component color;
  color.type = Component::ColorRange;
  color.a = red[1];
  color.b = red[2];
  color.feather = 0.2f;
  m.components = {color};
  c = rasterize(m, map, grid, &guide);
  QCOMPARE(at(16, 48), 1.0f);  // red
  QCOMPARE(at(48, 48), 0.0f);  // green
  QCOMPARE(at(48, 16), 0.0f);  // grey

  // A muted blue sky next to grey rock (a dull photo): the default range
  // takes the sky and leaves the rock.
  std::vector<quint16> dull(64 * 64 * 3);
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 64; ++x) {
      quint16* p = &dull[(size_t(y) * 64 + x) * 3];
      if (x < 32) { p[0] = 27500; p[1] = 30800; p[2] = 36000; }
      else p[0] = p[1] = p[2] = 30000;
    }
  const Guide dullGuide = makeGuide(dull.data(), 64, 64, 3);
  float sky[3];
  dullGuide.sample(0.25, 0.5, sky);
  color = Component{};
  color.type = Component::ColorRange;
  color.a = sky[1];
  color.b = sky[2];
  m.components = {color};
  c = rasterize(m, map, grid, &dullGuide);
  QCOMPARE(at(16, 32), 1.0f);  // sky
  QCOMPARE(at(48, 32), 0.0f);  // rock
}

// Edge-aware over texture: a 2-stop edge with noisy rock on the far side
// (a guided filter leaked ~20 % there); a flat noisy area keeps the feather.
void TestMask::testEdgeAwareTexturedEdge() {
  const int W = 512, H = 64;
  std::vector<quint16> rgb(size_t(W) * H * 3);
  quint32 seed = 1;
  auto noise = [&]() {
    seed = seed * 1664525u + 1013904223u;
    return int((seed >> 16) % 6000) - 3000;
  };
  auto fill = [&](bool edge) {
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const int n = noise();
        const bool sky = edge && x < 256;
        const int v = sky ? 48200 + n / 4 : 25600 + n;
        for (int k = 0; k < 3; ++k) rgb[(size_t(y) * W + x) * 3 + k] = quint16(v);
      }
    return makeGuide(rgb.data(), W, H, 3);
  };
  const FrameMap map = frameMap(QSize(W, H), QJsonObject{});
  const Grid grid{QRectF(0, 0, 1, 1), W, H};
  Mask m;
  Stroke s;
  s.radius = 0.12f;  // 61 px around x = 220: reaches x = 281
  s.feather = 0.5f;
  s.points = {QPointF(220.0 / W, 0.5)};
  m.strokes = {s};
  m.edgeAware = true;
  const Guide edge = fill(true);
  const Coverage c = rasterize(m, map, grid, &edge);
  double leak = 0, keep = 0;
  for (int y = 16; y < 48; ++y) {
    for (int x = 260; x < 280; ++x) leak += c.values[size_t(y) * W + x];
    for (int x = 200; x < 240; ++x) keep += c.values[size_t(y) * W + x];
  }
  QVERIFY(leak / (32 * 20) < 0.05);
  QVERIFY(keep / (32 * 40) > 0.95);

  const Guide flat = fill(false);
  const Coverage refined = rasterize(m, map, grid, &flat);
  m.edgeAware = false;
  const Coverage plain = rasterize(m, map, grid, &flat);
  float maxDiff = 0.0f;
  for (size_t i = 0; i < plain.values.size(); ++i)
    maxDiff = std::max(maxDiff, std::abs(plain.values[i] - refined.values[i]));
  QVERIFY(maxDiff < 0.05f);
}

// Edge-aware: a soft stroke over a hard edge of the guide ends at the edge.
void TestMask::testEdgeAwareSnapsToEdge() {
  std::vector<quint16> rgb(256 * 64 * 3);
  for (int y = 0; y < 64; ++y)
    for (int x = 0; x < 256; ++x)
      for (int k = 0; k < 3; ++k) rgb[(size_t(y) * 256 + x) * 3 + k] = x < 128 ? 50000 : 4000;
  const Guide guide = makeGuide(rgb.data(), 256, 64, 3);
  const FrameMap map = frameMap(QSize(256, 64), QJsonObject{});
  const Grid grid{QRectF(0, 0, 1, 1), 256, 64};
  Mask m;
  Stroke s;
  s.radius = 0.2f;  // 51 px: reaches well past the edge at x = 128
  s.feather = 1.0f;
  s.points = {QPointF(90.0 / 256, 0.5)};
  m.strokes = {s};
  const Coverage plain = rasterize(m, map, grid, &guide);
  m.edgeAware = true;
  const Coverage refined = rasterize(m, map, grid, &guide);
  auto at = [](const Coverage& c, int x) { return c.values[size_t(32) * 256 + x]; };
  QVERIFY(at(plain, 135) > 0.02f);         // the plain stroke leaks past the edge
  QVERIFY(at(refined, 135) < at(plain, 135) * 0.5f);
  QVERIFY(at(refined, 100) > 0.3f);        // and stays on the bright side
}

// Pressure scales the flow; a stroke at full pressure matches no pressure.
void TestMask::testPressureScalesFlow() {
  const FrameMap map = frameMap(QSize(200, 100), QJsonObject{});
  const Grid grid{QRectF(0, 0, 1, 1), 200, 100};
  Mask m;
  Stroke s;
  s.radius = 0.05f;
  s.feather = 0.0f;
  s.points = {QPointF(0.2, 0.5), QPointF(0.8, 0.5)};
  m.strokes = {s};
  const Coverage none = rasterize(m, map, grid);
  m.strokes[0].pressure = {1.0f, 1.0f};
  const Coverage full = rasterize(m, map, grid);
  for (size_t i = 0; i < none.values.size(); ++i)
    QVERIFY(std::abs(none.values[i] - full.values[i]) < 1e-5f);
  m.strokes[0].pressure = {0.2f, 1.0f};
  const Coverage ramp = rasterize(m, map, grid);
  const float left = ramp.values[size_t(50) * 200 + 45];
  const float right = ramp.values[size_t(50) * 200 + 155];
  QVERIFY(left < 0.4f);
  QVERIFY(right > 0.85f);
  // JSON keeps it; the incremental raster agrees.
  const Stroke back = strokeFromJson(strokeToJson(m.strokes[0]));
  QCOMPARE(back.pressure.size(), size_t(2));
  StrokeRaster live;
  Coverage before;
  live.begin(grid, map, m.strokes[0], before);
  Coverage cov;
  live.add(QPointF(0.2, 0.5), cov, 0.2f);
  live.add(QPointF(0.8, 0.5), cov, 1.0f);
  QVERIFY(std::abs(cov.values[size_t(50) * 200 + 45] - left) < 0.02f);
  QVERIFY(std::abs(cov.values[size_t(50) * 200 + 155] - right) < 0.02f);
}

void TestMask::testComponentJsonAndInternStrokes() {
  Component c;
  c.type = Component::Radial;
  c.op = Component::Intersect;
  c.center = QPointF(0.3, 0.4);
  c.radiusX = 0.1f;
  c.angle = 30.0f;
  c.inside = false;
  const Component back = componentFromJson(componentToJson(c));
  QCOMPARE(back.type, Component::Radial);
  QCOMPARE(back.op, Component::Intersect);
  QCOMPARE(back.center, c.center);
  QCOMPARE(back.angle, 30.0f);
  QCOMPARE(back.inside, false);
}

using photon::spot::Spot;

// A 16-bit RGBX64 image from a function of (x, y) -> grey 0..65535.
template <typename F>
static QImage greyImage(int w, int h, F f) {
  QImage img(w, h, QImage::Format_RGBX64);
  for (int y = 0; y < h; ++y) {
    quint16* row = reinterpret_cast<quint16*>(img.scanLine(y));
    for (int x = 0; x < w; ++x) {
      const quint16 v = quint16(std::clamp(f(x, y), 0, 65535));
      row[x * 4] = row[x * 4 + 1] = row[x * 4 + 2] = v;
      row[x * 4 + 3] = 65535;
    }
  }
  return img;
}
static int grey(const QImage& img, int x, int y) {
  return reinterpret_cast<const quint16*>(img.constScanLine(y))[x * 4];
}

// Heal: a dark blob on a vertical gradient, healed from a brighter row,
// meets the surroundings at its edge and loses the blob.
void TestMask::testHealSeamless() {
  QImage img = greyImage(200, 200, [](int, int y) {
    return 15000 + y * 150;
  });
  for (int y = 90; y < 110; ++y)
    for (int x = 90; x < 110; ++x)
      reinterpret_cast<quint16*>(img.scanLine(y))[x * 4] =
          reinterpret_cast<quint16*>(img.scanLine(y))[x * 4 + 1] =
              reinterpret_cast<quint16*>(img.scanLine(y))[x * 4 + 2] = 2000;
  Spot s;
  s.id = "a";
  s.radius = 0.08f;  // 16 px
  s.feather = 0.2f;
  s.points = {QPointF(0.5, 0.5)};
  s.offset = QPointF(0.0, 0.3);  // 60 px lower: brighter source
  s.hasSource = true;
  photon::spot::apply(img, {s});
  const int expected = 15000 + 100 * 150;
  QVERIFY2(std::abs(grey(img, 100, 100) - expected) < expected * 0.03,
           qPrintable(QString::number(grey(img, 100, 100))));
  // Just inside the edge the healed pixels follow the gradient.
  for (int y : {86, 114}) {
    const int want = 15000 + y * 150;
    QVERIFY2(std::abs(grey(img, 100, y) - want) < want * 0.01,
             qPrintable(QStringLiteral("y %1: %2 vs %3").arg(y).arg(grey(img, 100, y)).arg(want)));
  }
}

void TestMask::testCloneCopiesSource() {
  QImage img = greyImage(100, 100, [](int x, int) { return x < 50 ? 10000 : 40000; });
  Spot s;
  s.id = "c";
  s.mode = Spot::Clone;
  s.radius = 0.1f;
  s.feather = 0.0f;
  s.points = {QPointF(0.25, 0.5)};
  s.offset = QPointF(0.5, 0.0);
  s.hasSource = true;
  photon::spot::apply(img, {s});
  QVERIFY(std::abs(grey(img, 25, 50) - 40000) < 40);
}

// Spots apply in order, each on the result of the earlier ones.
void TestMask::testSpotOrder() {
  auto base = [] {
    return greyImage(120, 120, [](int x, int y) { return 8000 + ((x * 37 + y * 91) % 200) * 100; });
  };
  Spot a, b;
  a.id = "a"; a.radius = 0.06f; a.points = {QPointF(0.4, 0.4)}; a.offset = QPointF(0.3, 0.0); a.hasSource = true;
  b.id = "b"; b.radius = 0.06f; b.points = {QPointF(0.45, 0.45)}; b.offset = QPointF(0.0, 0.3); b.hasSource = true;
  QImage together = base();
  photon::spot::apply(together, {a, b});
  QImage stepwise = base();
  photon::spot::apply(stepwise, {a});
  photon::spot::apply(stepwise, {b});
  QCOMPARE(together, stepwise);
  QVERIFY(together != base());
  // Without a source a heal spot does nothing (resolveSources first).
  QImage untouched = base();
  Spot c = a;
  c.hasSource = false;
  photon::spot::apply(untouched, {c});
  QCOMPARE(untouched, base());
  std::vector<Spot> list{c};
  QCOMPARE(photon::spot::resolveSources(untouched, list).size(), size_t(1));
  QVERIFY(list[0].hasSource);
}

// The search picks a source with the target's texture and context: a spot
// in the flat half is healed from the flat half, never from the noise.
void TestMask::testFindSourcesMatchesTexture() {
  std::mt19937 rng(7);
  std::uniform_int_distribution<int> noise(-12000, 12000);
  std::vector<quint16> rgb(256 * 256 * 3);
  for (int y = 0; y < 256; ++y)
    for (int x = 0; x < 256; ++x) {
      const int v = x < 128 ? 30000 + noise(rng) : 30000;
      for (int k = 0; k < 3; ++k) rgb[(size_t(y) * 256 + x) * 3 + k] = quint16(v);
    }
  const photon::mask::Guide guide = photon::mask::makeGuide(rgb.data(), 256, 256, 3);
  Spot s;
  s.radius = 0.03f;  // ~8 px
  s.points = {QPointF(0.75, 0.5)};
  const std::vector<QPointF> sources =
      photon::spot::findSources(guide, QSize(256, 256), s, {});
  QVERIFY(!sources.empty());
  const QPointF src = s.points[0] + sources[0];
  QVERIFY2(src.x() > 0.55, qPrintable(QString::number(src.x())));  // flat side
  QVERIFY(std::hypot(sources[0].x(), sources[0].y()) > 2 * s.radius);
  QCOMPARE(photon::spot::findSources(guide, QSize(256, 256), s, {}), sources);
}

void TestMask::testFillDeterministic() {
  QImage img = greyImage(160, 160, [](int x, int) { return (x / 8) % 2 ? 40000 : 12000; });
  Spot s;
  s.id = "fill";
  s.mode = Spot::Fill;
  s.radius = 0.05f;
  s.points = {QPointF(0.5, 0.5)};
  const photon::spot::FillPatch a = photon::spot::synthesize(img, s);
  const photon::spot::FillPatch b = photon::spot::synthesize(img, s);
  QVERIFY(!a.rect.isEmpty());
  QVERIFY(a.pixels == b.pixels);
  // Stripes continue through the filled area (both levels present).
  int dark = 0, bright = 0;
  for (size_t i = 0; i < a.pixels.size(); i += 3) {
    if (a.pixels[i] < 20000) ++dark;
    if (a.pixels[i] > 32000) ++bright;
  }
  QVERIFY(dark > 0 && bright > 0);
  QImage healed = img;
  photon::spot::apply(healed, {s}, [&](const Spot&) { return &a; });
  QVERIFY(!healed.isNull());
}

// The disk cache returns the same patch, and a change to the pixels the fill
// reads makes a new key.
void TestMask::testFillDiskCache() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QImage img = greyImage(160, 160, [](int x, int) { return (x / 8) % 2 ? 40000 : 12000; });
  Spot s;
  s.id = "fill";
  s.mode = Spot::Fill;
  s.radius = 0.05f;
  s.points = {QPointF(0.5, 0.5)};
  const QByteArray key = photon::spot::fillKey(img, s);
  const photon::spot::FillPatch fresh = photon::spot::synthesizeCached(img, s, dir.path());
  QVERIFY(QFile::exists(dir.path() + "/" + key + ".fill"));
  const photon::spot::FillPatch cached = photon::spot::synthesizeCached(img, s, dir.path());
  QCOMPARE(cached.rect, fresh.rect);
  QVERIFY(cached.pixels == fresh.pixels);
  reinterpret_cast<quint16*>(img.scanLine(70))[70 * 4] ^= 0x100;
  QVERIFY(photon::spot::fillKey(img, s) != key);
}

QTEST_MAIN(TestMask)
#include "tst_Mask.moc"
