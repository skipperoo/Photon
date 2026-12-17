#include <QtTest>
#include <QImage>
#include <QSignalSpy>

#include "Panorama.h"

// Panorama's preview and cancel on real frames (<repo>/testphoton, overlapping
// shots _DSC7870..7872); skipped when they are missing.
class TestPanorama : public QObject {
  Q_OBJECT

 private slots:
  void initTestCase();
  void previewStitches();
  void cancelStops();
  void linksBrokenChain();
  void benchmark();

 private:
  QStringList m_frames;
  QString m_dir;
};

void TestPanorama::initTestCase() {
  const QString dir = m_dir =
      QFileInfo(QStringLiteral(__FILE__)).absolutePath() + QStringLiteral("/../../testphoton");
  for (const char* name : {"_DSC7870.ARW", "_DSC7871.ARW", "_DSC7872.ARW"}) {
    const QString path = dir + QLatin1Char('/') + QLatin1String(name);
    if (!QFileInfo::exists(path)) QSKIP("testphoton panorama frames not present");
    m_frames << path;
  }
}

// The preview stitches at reduced size into a PNG, without the full DNG.
void TestPanorama::previewStitches() {
  photon::Panorama panorama;
  QSignalSpy ready(&panorama, &photon::Panorama::previewReady);
  QSignalSpy progress(&panorama, &photon::Panorama::progressChanged);
  panorama.previewAsync(m_frames, false, 800);
  QVERIFY(panorama.previewBusy());
  // Another run is refused while one is going.
  panorama.stitchAsync(m_frames);
  QVERIFY(!panorama.busy());

  QVERIFY(ready.wait(120000));
  QVERIFY(!panorama.previewBusy());
  const QVariantMap result = ready.first().first().toMap();
  QVERIFY2(result.value("success").toBool(), qPrintable(result.value("message").toString()));
  const QImage image(result.value("filename").toString());
  QVERIFY(!image.isNull());
  // Three 3:2 frames scaled to an 800 px long edge: more than one frame's
  // area, less than three frames laid end to end.
  QVERIFY(qint64(image.width()) * image.height() > 800 * 533);
  QVERIFY(std::max(image.width(), image.height()) < 3 * 800);
  // Previews report their steps too, up to saving.
  QVERIFY(progress.count() > 3);
  QVERIFY(panorama.progress() > 0.9);
}

// Cancel stops at the next step and says so; nothing is written.
void TestPanorama::cancelStops() {
  photon::Panorama panorama;
  QSignalSpy done(&panorama, &photon::Panorama::stitchCompleted);
  const QDir folder = QFileInfo(m_frames.first()).absoluteDir();
  const QStringList before = folder.entryList({QStringLiteral("*.pano*.dng")}, QDir::Files);
  panorama.stitchAsync(m_frames);
  QVERIFY(panorama.busy());
  panorama.cancel();
  QVERIFY(done.wait(120000));
  const QVariantMap result = done.first().first().toMap();
  QVERIFY(!result.value("success").toBool());
  QVERIFY(result.value("cancelled").toBool());
  QVERIFY(!panorama.busy());
  QCOMPARE(folder.entryList({QStringLiteral("*.pano*.dng")}, QDir::Files), before);
}

// Frames out of shooting order at two places, as rows shot from the same side
// (64-67, 80-86, 68-79: no overlap across either break). The groups are
// linked and every photo is placed.
void TestPanorama::linksBrokenChain() {
  QStringList frames;
  std::vector<int> order;
  for (int i = 7864; i <= 7867; ++i) order.push_back(i);
  for (int i = 7880; i <= 7886; ++i) order.push_back(i);
  for (int i = 7868; i <= 7879; ++i) order.push_back(i);
  for (int i : order) {
    const QString path = m_dir + QStringLiteral("/_DSC%1.ARW").arg(i);
    if (!QFileInfo::exists(path)) QSKIP("testphoton _DSC7864..7886 not present");
    frames << path;
  }
  photon::Panorama panorama;
  QSignalSpy ready(&panorama, &photon::Panorama::previewReady);
  panorama.previewAsync(frames, false, 400);
  QVERIFY(ready.wait(300000));
  const QVariantMap result = ready.first().first().toMap();
  QVERIFY2(result.value("success").toBool(), qPrintable(result.value("message").toString()));
  QVERIFY2(result.value("message").toString().isEmpty(), qPrintable(result.value("message").toString()));
}

// Timing only: PHOTON_PANO_BENCH="a.ARW b.ARW ..." (PHOTON_PANO_BENCH_FULL=1
// also runs the full stitch, which writes <first>.pano.dng).
void TestPanorama::benchmark() {
  const QStringList files =
      qEnvironmentVariable("PHOTON_PANO_BENCH").split(QLatin1Char(' '), Qt::SkipEmptyParts);
  if (files.isEmpty()) QSKIP("set PHOTON_PANO_BENCH to time a stitch");
  photon::Panorama panorama;
  QElapsedTimer timer;
  {
    QSignalSpy ready(&panorama, &photon::Panorama::previewReady);
    timer.start();
    panorama.previewAsync(files, false, 1024);
    QVERIFY(ready.wait(3600000));
    const QVariantMap r = ready.first().first().toMap();
    qInfo("preview of %lld photos: %lld ms, %s %dx%d", qlonglong(files.size()), qlonglong(timer.elapsed()),
          qPrintable(r.value("message").toString()), r.value("width").toInt(), r.value("height").toInt());
  }
  if (qEnvironmentVariableIntValue("PHOTON_PANO_BENCH_FULL") == 1) {
    QSignalSpy done(&panorama, &photon::Panorama::stitchCompleted);
    timer.start();
    panorama.stitchAsync(files);
    QVERIFY(done.wait(3600000));
    const QVariantMap r = done.first().first().toMap();
    qInfo("full stitch of %lld photos: %lld ms, %s %dx%d", qlonglong(files.size()), qlonglong(timer.elapsed()),
          qPrintable(r.value("message").toString()), r.value("width").toInt(), r.value("height").toInt());
  }
}

QTEST_MAIN(TestPanorama)
#include "tst_Panorama.moc"
