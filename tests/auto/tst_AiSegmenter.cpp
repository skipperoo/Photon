#include <QElapsedTimer>
#include <QJsonDocument>
#include <QTemporaryDir>
#include <QtTest>
#include <cmath>
#include <random>

#include "engine/AiSegmenter.h"
#include "engine/ColorSpace.h"

using namespace photon;
namespace seg = photon::ai::segment;

namespace {
// A 16-bit develop source (sRGB curve, Rec.2020 primaries): textured grey
// background with a saturated disk in the middle.
std::vector<quint16> diskSource(int w, int h, double cx, double cy, double r) {
  std::vector<quint16> px(size_t(w) * h * 3);
  std::mt19937 rng(7);
  std::normal_distribution<float> noise(0.0f, 0.02f);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const bool in = std::hypot(x - cx * w, y - cy * h) < r * std::min(w, h);
      float rgb[3] = {0.45f, 0.47f, 0.5f};
      if (in) rgb[0] = 0.85f, rgb[1] = 0.25f, rgb[2] = 0.1f;
      for (int c = 0; c < 3; ++c)
        px[(size_t(y) * w + x) * 3 + c] = quint16(
            std::lround(std::clamp(rgb[c] + noise(rng), 0.0f, 1.0f) * 65535));
    }
  return px;
}

// Mean of a raster over the disk and over the frame's corners.
void insideOutside(const mask::AiRaster& r, double cx, double cy, double rad,
                   double& inside, double& outside) {
  double si = 0, so = 0;
  int ni = 0, no = 0;
  const int m = std::min(r.width, r.height);
  for (int y = 0; y < r.height; ++y)
    for (int x = 0; x < r.width; ++x) {
      const double d =
          std::hypot(x + 0.5 - cx * r.width, y + 0.5 - cy * r.height);
      const float v = r.values[size_t(y) * r.width + x] / 255.0f;
      if (d < 0.7 * rad * m)
        si += v, ++ni;
      else if (d > 1.6 * rad * m)
        so += v, ++no;
    }
  inside = si / std::max(ni, 1);
  outside = so / std::max(no, 1);
}

void dump(const QString& name, const mask::AiRaster& r) {
  const QString dir = qEnvironmentVariable("PHOTON_AISEG_DUMP");
  if (dir.isEmpty()) return;
  QImage img(r.width, r.height, QImage::Format_Grayscale8);
  for (int y = 0; y < r.height; ++y)
    memcpy(img.scanLine(y), r.values.data() + size_t(y) * r.width,
           size_t(r.width));
  img.save(dir + QLatin1Char('/') + name + QStringLiteral(".png"));
}
}  // namespace

class TestAiSegmenter : public QObject {
  Q_OBJECT

 private slots:
  void testComponentJson() {
    mask::Component c;
    c.type = mask::Component::Object;
    c.points = {QPointF(0.25, 0.5), QPointF(0.75, 0.1)};
    c.labels = {1, 0};
    const QJsonObject o = mask::componentToJson(c);
    QCOMPARE(o.value("type").toString(), QStringLiteral("object"));
    QVERIFY(!o.contains("aiKey"));
    const mask::Component back = mask::componentFromJson(o);
    QCOMPARE(back.type, mask::Component::Object);
    QCOMPARE(int(back.points.size()), 2);
    QCOMPARE(back.labels, (std::vector<int>{1, 0}));
    QVERIFY(mask::isAiComponent(back));
    mask::Component s;
    s.type = mask::Component::Subject;
    QCOMPARE(mask::componentFromJson(mask::componentToJson(s)).type,
             mask::Component::Subject);
    QVERIFY(seg::hasAiComponents(QJsonArray{
        QJsonObject{{"components", QJsonArray{mask::componentToJson(s)}}}}));
  }

  void testRasterSampleAndRegistry() {
    auto r = std::make_shared<mask::AiRaster>();
    r->width = 2;
    r->height = 1;
    r->values = {0, 255};
    QCOMPARE(r->sample(0.25, 0.5), 0.0f);
    QCOMPARE(r->sample(0.75, 0.5), 1.0f);
    QVERIFY(std::abs(r->sample(0.5, 0.5) - 0.5f) < 0.01f);
    QCOMPARE(r->sample(1.5, 0.5), 0.0f);
    mask::registerAiRaster("k0", r);
    QCOMPARE(mask::aiRaster("k0").get(), r.get());
    for (int i = 1; i <= 40; ++i)
      mask::registerAiRaster(QStringLiteral("x%1").arg(i),
                             std::make_shared<mask::AiRaster>(*r));
    QVERIFY(!mask::aiRaster("k0"));  // evicted (LRU)
    QVERIFY(mask::aiRaster("x40"));
  }

  // The rasterizer reads an AI component through the frame mapping.
  void testRasterizerSamplesRaster() {
    auto r = std::make_shared<mask::AiRaster>();
    r->width = 2;
    r->height = 2;
    r->values = {255, 0, 0, 0};  // top-left quadrant
    mask::registerAiRaster("quad", r);
    mask::Mask m;
    mask::Component c;
    c.type = mask::Component::Subject;
    c.aiKey = "quad";
    m.components.push_back(c);
    const mask::FrameMap map = mask::frameMap(QSize(200, 100), QJsonObject());
    mask::Grid grid;
    grid.width = 200;
    grid.height = 100;
    const std::vector<float> cov = mask::rasterize(m, map, grid).values;
    QVERIFY(cov[size_t(10) * 200 + 10] > 0.95f);
    QVERIFY(cov[size_t(90) * 200 + 190] < 0.05f);
    // Without its raster the component adds nothing.
    m.components[0].aiKey = "absent";
    const std::vector<float> none = mask::rasterize(m, map, grid).values;
    QVERIFY(none[size_t(10) * 200 + 10] < 0.01f);
  }

  void testSaveLoad() {
    QTemporaryDir dir;
    mask::AiRaster r;
    r.width = 3;
    r.height = 2;
    r.values = {1, 2, 3, 4, 5, 6};
    const QString f = dir.filePath("sub/a.mask");
    QVERIFY(seg::saveRaster(f, r));
    mask::AiRaster back;
    QVERIFY(seg::loadRaster(f, back));
    QCOMPARE(back.width, 3);
    QCOMPARE(back.values, r.values);
    QFile bad(dir.filePath("bad.mask"));
    QVERIFY(bad.open(QIODevice::WriteOnly));
    bad.write("nope");
    bad.close();
    QVERIFY(!seg::loadRaster(bad.fileName(), back));
  }

  void testPrepareInput() {
    std::vector<quint16> px(size_t(2048) * 1024 * 4, 0);
    for (size_t i = 0; i < px.size(); i += 4)
      px[i] = px[i + 1] = px[i + 2] = 32768;
    const QImage in = seg::prepareInput(px.data(), 2048, 1024, 4);
    QCOMPARE(in.size(), QSize(1024, 512));
    QCOMPARE(in.format(), QImage::Format_RGB888);
    // Neutral grey stays neutral at the same sRGB code value.
    const uchar* p = in.constScanLine(100) + 3 * 100;
    QVERIFY(std::abs(int(p[0]) - 128) <= 1 && p[0] == p[1] && p[1] == p[2]);
  }

  // The bake runs it on every lens / spot bake: keep it cheap at 45 MP.
  void testPrepareInputSpeed() {
    const int w = 8256, h = 5504;
    std::vector<quint16> px(size_t(w) * h * 4, 30000);
    QElapsedTimer t;
    t.start();
    const QImage in = seg::prepareInput(px.data(), w, h, 4);
    qInfo("prepareInput 45 MP: %lld ms", t.elapsed());
    QCOMPARE(in.size(), QSize(1024, 683));
  }

  // The source key follows the file and the pixel-moving edits only.
  void testSourceKey() {
    QTemporaryDir dir;
    const QString path = dir.filePath("a.jpg");
    QFile f(path);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("x");
    f.close();
    QJsonObject state{{"exposure", 1.0}};
    const QByteArray k = seg::sourceKey(path, state);
    state["exposure"] = 2.0;
    state["lensProfileVignetting"] = 80.0;
    QCOMPARE(seg::sourceKey(path, state), k);  // tonal edits keep it
    QJsonObject lens = state;
    lens["lensProfileEnabled"] = true;
    QVERIFY(seg::sourceKey(path, lens) != k);
    QJsonObject spots = state;
    spots["spots"] = QJsonArray{QJsonObject{{"id", "s1"}}};
    QVERIFY(seg::sourceKey(path, spots) != k);
    QVERIFY(seg::sourceKey(dir.filePath("b.jpg"), state) != k);
  }

  // Disk cache: a stored raster resolves without the model; a missing one is
  // reported.
  void testResolveFromDiskCache() {
    QTemporaryDir dir;
    const QByteArray source = "photo-1";
    mask::Component c;
    c.type = mask::Component::Object;
    c.points = {QPointF(0.5, 0.5)};
    c.labels = {1};
    const QString key = seg::rasterKey(c, source);
    mask::AiRaster r;
    r.width = 4;
    r.height = 3;
    r.values.assign(12, 200);
    QVERIFY(seg::saveRaster(dir.path() + "/" + key + ".mask", r));
    mask::Component other = c;
    other.points = {QPointF(0.1, 0.1)};
    const QJsonArray masks{
        QJsonObject{{"components", QJsonArray{mask::componentToJson(c),
                                              mask::componentToJson(other)}}}};
    QStringList missing;
    const QJsonArray out =
        seg::resolveMasks(masks, source, dir.path(), QImage(), &missing);
    const QJsonArray comps = out.at(0).toObject().value("components").toArray();
    QCOMPARE(comps.at(0).toObject().value("aiKey").toString(), key);
    QVERIFY(!comps.at(1).toObject().contains("aiKey"));
    QCOMPARE(missing, QStringList{"0/1"});
    QVERIFY(mask::aiRaster(key));
    // The op does not change the raster; the clicks and the source do.
    mask::Component sub = c;
    sub.op = mask::Component::Subtract;
    QCOMPARE(seg::rasterKey(sub, source), key);
    QVERIFY(seg::rasterKey(other, source) != key);
    QVERIFY(seg::rasterKey(c, "photo-2") != key);
  }

  void testModelsOnSyntheticDisk() {
    if (!seg::modelPresent(seg::Kind::Subject) ||
        !seg::modelPresent(seg::Kind::Object))
      QSKIP("AI mask models not staged");
    const double cx = 0.45, cy = 0.55, rad = 0.22;
    const std::vector<quint16> src = diskSource(1536, 1024, cx, cy, rad);
    const QImage in = seg::prepareInput(src.data(), 1536, 1024, 3);
    if (!qEnvironmentVariable("PHOTON_AISEG_DUMP").isEmpty())
      in.save(qEnvironmentVariable("PHOTON_AISEG_DUMP") + "/input.png");
    QString err;
    mask::Component s;
    s.type = mask::Component::Subject;
    mask::AiRaster subject;
    QVERIFY2(seg::computeRaster(s, in, subject, &err), qPrintable(err));
    QCOMPARE(QSize(subject.width, subject.height), in.size());
    dump("subject", subject);
    double i = 0, o = 0;
    insideOutside(subject, cx, cy, rad, i, o);
    qInfo("subject: inside %.3f outside %.3f", i, o);
    QVERIFY(i > 0.7);
    QVERIFY(o < 0.2);

    mask::Component c;
    c.type = mask::Component::Object;
    c.points = {QPointF(cx, cy)};
    c.labels = {1};
    mask::AiRaster object;
    QVERIFY2(seg::computeRaster(c, in, object, &err), qPrintable(err));
    dump("object", object);
    insideOutside(object, cx, cy, rad, i, o);
    qInfo("object: inside %.3f outside %.3f", i, o);
    QVERIFY(i > 0.8);
    QVERIFY(o < 0.05);

    // A click on the background selects the background, not the disk.
    c.points = {QPointF(0.05, 0.05)};
    QVERIFY2(seg::computeRaster(c, in, object, &err), qPrintable(err));
    dump("background", object);
    insideOutside(object, cx, cy, rad, i, o);
    qInfo("background click: inside %.3f outside %.3f", i, o);
    QVERIFY(i < 0.2);
  }
};

QTEST_GUILESS_MAIN(TestAiSegmenter)
#include "tst_AiSegmenter.moc"
