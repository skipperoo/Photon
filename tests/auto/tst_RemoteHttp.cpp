#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QtTest>

#include "ImageDecoder.h"
#include "RemoteHttp.h"

// Remote mode's request parsing: everything that reads names, ranges and
// hosts sent by the device.
class TestRemoteHttp : public QObject {
  Q_OBJECT

 private slots:
  void sanitizeUploadName_data();
  void sanitizeUploadName();
  void exportFileStaysInFolder();
  void parseRange_data();
  void parseRange();
  void validHost_data();
  void validHost();
};

namespace {
QStringList extensions() {
  return photon::ImageDecoder::rawExtensions() +
         photon::ImageDecoder::bitmapExtensions();
}

bool touch(const QString& path) {
  QFile f(path);
  return f.open(QIODevice::WriteOnly) && f.write("x") == 1;
}
}  // namespace

void TestRemoteHttp::sanitizeUploadName_data() {
  QTest::addColumn<QString>("input");
  QTest::addColumn<QString>("expected");
  QTest::newRow("plain") << "IMG_0001.CR2" << "IMG_0001.CR2";
  QTest::newRow("unix path") << "../../etc/x.jpg" << "x.jpg";
  QTest::newRow("windows path") << "C:\\Users\\a\\b.jpg" << "b.jpg";
  QTest::newRow("hidden") << ".hidden.jpg" << "hidden.jpg";
  QTest::newRow("only dots") << "....jpg" << "";
  QTest::newRow("reserved chars") << "a<b>:c|d?.jpg" << "abcd.jpg";
  QTest::newRow("control chars") << QString("a\x01\x1f" "b.jpg") << "ab.jpg";
  QTest::newRow("trailing dot") << "photo.jpg." << "photo.jpg";
  QTest::newRow("reserved name") << "CON.jpg" << "_CON.jpg";
  QTest::newRow("reserved lower") << "lpt1.jpg" << "_lpt1.jpg";
  QTest::newRow("not a photo") << "x.exe" << "";
  QTest::newRow("no extension") << "README" << "";
  QTest::newRow("empty base") << ".jpg" << "";
  QTest::newRow("long base") << QString(300, 'a') + ".jpg"
                             << QString(180, 'a') + ".jpg";
}

void TestRemoteHttp::sanitizeUploadName() {
  QFETCH(QString, input);
  QFETCH(QString, expected);
  QCOMPARE(photon::remote::sanitizeUploadName(input, extensions()), expected);
}

void TestRemoteHttp::exportFileStaysInFolder() {
  QTemporaryDir root;
  QVERIFY(root.isValid());
  const QString dir = root.filePath("Export");
  QVERIFY(QDir().mkpath(dir));
  QVERIFY(touch(dir + "/ok.jpg"));
  QVERIFY(touch(dir + "/.hidden.jpg"));
  QVERIFY(touch(dir + "/notes.txt"));
  QVERIFY(touch(root.filePath("secret.jpg")));
  QVERIFY(QDir().mkpath(dir + "/sub"));
  QVERIFY(touch(dir + "/sub/inner.jpg"));
  const bool linked =
      QFile::link(root.filePath("secret.jpg"), dir + "/link.jpg");

  using photon::remote::exportFileIn;
  QCOMPARE(exportFileIn(dir, "ok.jpg"), QFileInfo(dir + "/ok.jpg").absoluteFilePath());
  QCOMPARE(exportFileIn(dir, "../secret.jpg"), QString());
  QCOMPARE(exportFileIn(dir, "..\\secret.jpg"), QString());
  QCOMPARE(exportFileIn(dir, "sub/inner.jpg"), QString());
  QCOMPARE(exportFileIn(dir, ".hidden.jpg"), QString());
  QCOMPARE(exportFileIn(dir, "notes.txt"), QString());
  QCOMPARE(exportFileIn(dir, "missing.jpg"), QString());
  QCOMPARE(exportFileIn(dir, ""), QString());
  QCOMPARE(exportFileIn(QString(), "ok.jpg"), QString());
  if (linked) QCOMPARE(exportFileIn(dir, "link.jpg"), QString());
}

void TestRemoteHttp::parseRange_data() {
  using R = photon::remote::ByteRange;
  QTest::addColumn<QByteArray>("header");
  QTest::addColumn<int>("kind");
  QTest::addColumn<qint64>("start");
  QTest::addColumn<qint64>("end");
  // A 1000-byte file.
  QTest::newRow("none") << QByteArray() << int(R::Whole) << 0LL << 999LL;
  QTest::newRow("a-b") << QByteArray("bytes=10-19") << int(R::Partial) << 10LL << 19LL;
  QTest::newRow("a-") << QByteArray("bytes=900-") << int(R::Partial) << 900LL << 999LL;
  QTest::newRow("-n") << QByteArray("bytes=-100") << int(R::Partial) << 900LL << 999LL;
  QTest::newRow("-n too big") << QByteArray("bytes=-5000") << int(R::Partial) << 0LL << 999LL;
  QTest::newRow("end past size") << QByteArray("bytes=0-5000") << int(R::Partial) << 0LL << 999LL;
  QTest::newRow("start past size") << QByteArray("bytes=1000-") << int(R::Unsatisfiable) << 1000LL << 999LL;
  QTest::newRow("reversed") << QByteArray("bytes=50-10") << int(R::Unsatisfiable) << 50LL << 10LL;
  QTest::newRow("negative end") << QByteArray("bytes=5--3") << int(R::Unsatisfiable) << 5LL << -3LL;
  QTest::newRow("empty suffix") << QByteArray("bytes=-0") << int(R::Unsatisfiable) << 0LL << 999LL;
  QTest::newRow("several") << QByteArray("bytes=0-1,5-6") << int(R::Whole) << 0LL << 999LL;
  QTest::newRow("garbage") << QByteArray("bytes=x-y") << int(R::Whole) << 0LL << 999LL;
  QTest::newRow("other unit") << QByteArray("items=0-1") << int(R::Whole) << 0LL << 999LL;
}

void TestRemoteHttp::parseRange() {
  QFETCH(QByteArray, header);
  QFETCH(int, kind);
  QFETCH(qint64, start);
  QFETCH(qint64, end);
  const photon::remote::ByteRange r = photon::remote::parseRange(header, 1000);
  QCOMPARE(int(r.kind), kind);
  if (r.kind != photon::remote::ByteRange::Unsatisfiable) {
    QCOMPARE(r.start, start);
    QCOMPARE(r.end, end);
  }
}

void TestRemoteHttp::validHost_data() {
  QTest::addColumn<QByteArray>("host");
  QTest::addColumn<bool>("valid");
  QTest::newRow("ip:port") << QByteArray("192.168.1.20:8443") << true;
  QTest::newRow("name") << QByteArray("studio.local:8443") << true;
  QTest::newRow("empty") << QByteArray() << false;
  QTest::newRow("cr") << QByteArray("evil\r\nSet-Cookie: x") << false;
  QTest::newRow("bare cr") << QByteArray("a\rb") << false;
  QTest::newRow("slash") << QByteArray("evil.com/path") << false;
  QTest::newRow("at") << QByteArray("user@evil.com") << false;
  QTest::newRow("too long") << QByteArray(300, 'a') << false;
}

void TestRemoteHttp::validHost() {
  QFETCH(QByteArray, host);
  QFETCH(bool, valid);
  QCOMPARE(photon::remote::validHost(host), valid);
}

QTEST_MAIN(TestRemoteHttp)
#include "tst_RemoteHttp.moc"
