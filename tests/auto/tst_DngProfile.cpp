#include <QtTest>

#include <cmath>
#include <cstring>
#include <cstdint>
#include <vector>

#include "ColorSpace.h"
#include "DngProfile.h"

// The DNG's own rendering (Apple ProRAW): ProfileGainTableMap, BaselineExposure
// and ProfileToneCurve are read in either byte order, and the gain table map
// is interpolated and applied as DNG 1.6 specifies.
class TestDngProfile : public QObject {
  Q_OBJECT

 private slots:
  void testParse_data();
  void testParse();
  void testGainInterpolation();
  void testApply();
};

namespace {

// A minimal DNG: IFD 0 (preview, BaselineExposure, ProfileToneCurve, one
// SubIFD) and the raw SubIFD (NewSubFileType 0, ProfileGainTableMap).
struct Writer {
  bool big;
  QByteArray out;
  void u(quint64 v, int n) {
    for (int i = 0; i < n; ++i)
      out.append(char((v >> (8 * (big ? n - 1 - i : i))) & 0xff));
  }
  void f(float v) {
    quint32 b;
    std::memcpy(&b, &v, 4);
    u(b, 4);
  }
  void d(double v) {
    quint64 b;
    std::memcpy(&b, &v, 8);
    u(b, 8);
  }
};

QByteArray gainTableMap(bool big, int v, int h, int n, const std::vector<float>& gains) {
  Writer w{big};
  w.u(quint32(v), 4);
  w.u(quint32(h), 4);
  w.d(0.5);   // spacing V
  w.d(0.5);   // spacing H
  w.d(0.25);  // origin V
  w.d(0.25);  // origin H
  w.u(quint32(n), 4);
  for (float weight : {1.0f, 0.0f, 0.0f, 0.0f, 0.0f}) w.f(weight);
  for (float g : gains) w.f(g);
  return w.out;
}

QByteArray dng(bool big, const QByteArray& gtm, float baselineExposure) {
  Writer w{big};
  w.out.append(big ? "MM" : "II");
  w.u(42, 2);
  w.u(8, 4);
  // IFD 0 at 8: 4 entries.
  const quint32 ifd0 = 8, ifd0Size = 2 + 4 * 12 + 4;
  const quint32 toneAt = ifd0 + ifd0Size, toneSize = 4 * 4 * 2;
  const quint32 beAt = toneAt + toneSize;
  const quint32 subAt = beAt + 8, subSize = 2 + 2 * 12 + 4;
  const quint32 gtmAt = subAt + subSize;
  w.u(4, 2);
  w.u(254, 2), w.u(4, 2), w.u(1, 4), w.u(1, 4);  // NewSubFileType: preview
  w.u(330, 2), w.u(4, 2), w.u(1, 4), w.u(subAt, 4);
  w.u(50730, 2), w.u(10, 2), w.u(1, 4), w.u(beAt, 4);
  w.u(50940, 2), w.u(11, 2), w.u(8, 4), w.u(toneAt, 4);
  w.u(0, 4);
  for (float v : {0.0f, 0.0f, 0.25f, 0.2f, 0.5f, 0.55f, 1.0f, 1.0f}) w.f(v);
  w.u(quint32(qint32(std::lround(baselineExposure * 1000))), 4);
  w.u(1000, 4);
  w.u(2, 2);
  w.u(254, 2), w.u(4, 2), w.u(1, 4), w.u(0, 4);
  w.u(52525, 2), w.u(7, 2), w.u(quint32(gtm.size()), 4), w.u(gtmAt, 4);
  w.u(0, 4);
  w.out.append(gtm);
  return w.out;
}

photon::dngprofile::Profile parseBytes(const QByteArray& bytes) {
  return photon::dngprofile::parse([&bytes](qint64 offset, qint64 size) {
    return bytes.mid(int(offset), int(size));
  });
}

}  // namespace

void TestDngProfile::testParse_data() {
  QTest::addColumn<bool>("big");
  QTest::newRow("big-endian") << true;
  QTest::newRow("little-endian") << false;
}

void TestDngProfile::testParse() {
  QFETCH(bool, big);
  const std::vector<float> gains{1, 2, 3, 4, 5, 6, 7, 8};  // 2 x 2 tables of 2
  const auto p = parseBytes(dng(big, gainTableMap(big, 2, 2, 2, gains), 1.5f));
  QCOMPARE(p.baselineExposure, 1.5f);
  QCOMPARE(int(p.toneCurve.size()), 4);
  QCOMPARE(p.toneCurve[1].second, 0.2f);
  QVERIFY(p.gainTableMap.valid());
  QCOMPARE(p.gainTableMap.pointsN, 2);
  QCOMPARE(p.gainTableMap.originH, 0.25);
  QCOMPARE(p.gainTableMap.gains[7], 8.0f);

  // A truncated gain table map is dropped, not read past its end.
  QByteArray bad = gainTableMap(big, 2, 2, 2, gains);
  bad.chop(4);
  QVERIFY(!parseBytes(dng(big, bad, 0.0f)).gainTableMap.valid());
  // Not a TIFF.
  QVERIFY(!parseBytes(QByteArray("not a dng at all")).gainTableMap.valid());
}

void TestDngProfile::testGainInterpolation() {
  // Tables at u, v in {0.25, 0.75}; table (row, col) holds {base, base + 1}.
  const std::vector<float> gains{1, 2, 3, 4, 5, 6, 7, 8};
  const auto m = parseBytes(dng(false, gainTableMap(false, 2, 2, 2, gains), 0.0f)).gainTableMap;
  QVERIFY(m.valid());
  QCOMPARE(m.gain(0.25f, 0.25f, 0.0f), 1.0f);
  QCOMPARE(m.gain(0.75f, 0.75f, 0.0f), 7.0f);
  // Edges replicated outside the map.
  QCOMPARE(m.gain(0.0f, 0.0f, 0.0f), 1.0f);
  QCOMPARE(m.gain(1.0f, 1.0f, 0.0f), 7.0f);
  // Bilinear between tables: centre = mean of 1, 3, 5, 7.
  QCOMPARE(m.gain(0.5f, 0.5f, 0.0f), 4.0f);
  // The input times MapPointsN indexes the table: 0.25 * 2 = halfway.
  QCOMPARE(m.gain(0.25f, 0.25f, 0.25f), 1.5f);
  QCOMPARE(m.gain(0.25f, 0.25f, 1.0f), 2.0f);
}

void TestDngProfile::testApply() {
  // BaselineExposure +1 and a flat gain of 0.5: the image is unchanged.
  const std::vector<float> flat(8, 0.5f);
  auto p = parseBytes(dng(true, gainTableMap(true, 2, 2, 2, flat), 1.0f));
  QVERIFY(p.gainTableMap.valid());
  std::vector<uint16_t> rgb{1000, 20000, 40000, 65535, 0, 30000};
  const auto original = rgb;
  photon::dngprofile::apply(p, rgb.data(), 2, 1, 0);
  for (size_t i = 0; i < rgb.size(); ++i) QVERIFY(std::abs(int(rgb[i]) - int(original[i])) <= 1);

  // Position from the unrotated raw image: a left/right gain step, the
  // image rotated 180 degrees (flip 3) swaps it.
  p.gainTableMap.gains = {1, 1, 0.25f, 0.25f, 1, 1, 0.25f, 0.25f};  // left 1, right 0.25
  p.baselineExposure = 0.0f;
  const uint16_t grey = uint16_t(std::lround(photon::colorspace::encodeSrgb(0.5f) * 65535.0f));
  std::vector<uint16_t> pair{grey, grey, grey, grey, grey, grey};
  photon::dngprofile::apply(p, pair.data(), 2, 1, 3);
  const float left = photon::colorspace::decodeSrgb(pair[0] / 65535.0f);
  const float right = photon::colorspace::decodeSrgb(pair[3] / 65535.0f);
  QVERIFY(std::abs(left - 0.125f) < 2e-3f);  // raw right side: gain 0.25
  QVERIFY(std::abs(right - 0.5f) < 2e-3f);
}

QTEST_GUILESS_MAIN(TestDngProfile)
#include "tst_DngProfile.moc"
