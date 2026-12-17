#include <QtTest>
#include <QTemporaryDir>

#include "managers/AppStateManager.h"
#include "managers/EditStack.h"
#include "managers/FileScanner.h"

class TestAppStateManager : public QObject {
  Q_OBJECT

 private slots:
  void initTestCase();
  void cleanupTestCase();
  void testSingleton();
  void testViewState();
  void testCurrentFolder();
  void testHasLastSession();
  void testContinueSession();
  void testCreateFolder();
  void testFolderScanAsync();
  void testThemeSettings();
  void testLogSettings();
  void testGpuDetection();
  void testSettingsPersistence();
  void testClearCacheKeepsUserData();
  void testDamagedSidecarIsMovedAside();
  void testSidecarRoundTrip();

 private:
  AppStateManager* m_manager;
};

void TestAppStateManager::initTestCase() {
  m_manager = AppStateManager::instance("PhotonTest");
  QVERIFY(m_manager != nullptr);
}

void TestAppStateManager::cleanupTestCase() {
  // Cleanup is handled by singleton
}

void TestAppStateManager::testSingleton() {
  AppStateManager* instance1 = AppStateManager::instance();
  AppStateManager* instance2 = AppStateManager::instance();
  QCOMPARE(instance1, instance2);
}

void TestAppStateManager::testViewState() {
  // Test initial state
  QCOMPARE(m_manager->currentView(), AppStateManager::ViewState::Welcome);

  // Test setting view state
  m_manager->setCurrentView(AppStateManager::ViewState::Library);
  QCOMPARE(m_manager->currentView(), AppStateManager::ViewState::Library);

  // Test signal emission
  QSignalSpy spy(m_manager, &AppStateManager::currentViewChanged);
  m_manager->setCurrentView(AppStateManager::ViewState::Develop);
  QCOMPARE(spy.count(), 1);

  // Test no signal on same value
  m_manager->setCurrentView(AppStateManager::ViewState::Develop);
  QCOMPARE(spy.count(), 1);
}

void TestAppStateManager::testCurrentFolder() {
  QSignalSpy folderSpy(m_manager, &AppStateManager::currentFolderChanged);
  QSignalSpy lastFolderSpy(m_manager,
                           &AppStateManager::lastOpenedFolderChanged);
  QSignalSpy sessionSpy(m_manager, &AppStateManager::hasLastSessionChanged);

  QTemporaryDir tempDir;
  QString testPath = tempDir.path();
  m_manager->setCurrentFolder(testPath);

  QCOMPARE(m_manager->currentFolder(), testPath);
  QCOMPARE(m_manager->lastOpenedFolder(), testPath);
  QCOMPARE(folderSpy.count(), 1);
  QCOMPARE(lastFolderSpy.count(), 1);
  QCOMPARE(sessionSpy.count(), 1);
}

void TestAppStateManager::testHasLastSession() {
  // Clear any existing session
  m_manager->clearLastSession();
  QVERIFY(!m_manager->hasLastSession());

  // Set a folder
  QTemporaryDir tempDir;
  QString testPath = tempDir.path();
  m_manager->setCurrentFolder(testPath);
  QVERIFY(m_manager->hasLastSession());

  // Clear again
  m_manager->clearLastSession();
  QVERIFY(!m_manager->hasLastSession());
}

// The remote folder picker's "New folder": a plain name inside the folder,
// nothing that leaves it or already exists.
void TestAppStateManager::testCreateFolder() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QSignalSpy errors(m_manager, &AppStateManager::errorReported);
  const QString made = m_manager->createFolder(QUrl::fromLocalFile(dir.path()).toString(), " Exports ");
  QCOMPARE(made, QDir(dir.path()).absoluteFilePath("Exports"));
  QVERIFY(QFileInfo(made).isDir());
  QVERIFY(m_manager->createFolder(dir.path(), "Exports").isEmpty());  // exists
  QVERIFY(m_manager->createFolder(dir.path(), "..").isEmpty());
  QVERIFY(m_manager->createFolder(dir.path(), "a/b").isEmpty());
  QVERIFY(m_manager->createFolder(dir.path(), "   ").isEmpty());
  QVERIFY(m_manager->createFolder(dir.filePath("missing"), "x").isEmpty());
  QVERIFY(!QFileInfo::exists(dir.filePath("a")));
  // Each refusal reported once (queued: drain them here, not in a later test).
  QTRY_COMPARE(errors.count(), 5);
}

// The Library's scan runs off the UI thread and reads ratings from the
// ratings file, else from an old sidecar; of two requests in a row only the
// latest reports.
void TestAppStateManager::testFolderScanAsync() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  for (const char* name : {"a.jpg", "b.jpg", "c.jpg", "notes.txt"}) {
    QFile f(dir.filePath(name));
    QVERIFY(f.open(QIODevice::WriteOnly));
  }
  QVERIFY(QDir(dir.path()).mkpath(".PhotonData/ratings"));
  QVERIFY(QDir(dir.path()).mkpath(".PhotonData/edits"));
  auto write = [&dir](const QString& rel, const QByteArray& data) {
    QFile f(dir.filePath(rel));
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
  };
  write(".PhotonData/ratings/a.jpg.json", R"({"rating": 4})");
  write(".PhotonData/edits/b.jpg.json", R"([{"rating": 2}])");

  FileScanner scanner;
  QSignalSpy spy(&scanner, &FileScanner::scanFinished);
  scanner.scanAsync(dir.path() + "/missing");
  scanner.scanAsync(dir.path());
  QVERIFY(spy.wait(5000));
  QTest::qWait(100);  // the first request's result, if it were delivered
  QCOMPARE(spy.count(), 1);
  QCOMPARE(spy.first().at(0).toString(), dir.path());

  QHash<QString, int> ratings;
  for (const QVariant& v : spy.first().at(1).toList()) {
    const QVariantMap file = v.toMap();
    ratings.insert(file.value("name").toString(), file.value("rating").toInt());
  }
  QCOMPARE(ratings.size(), 3);  // notes.txt is not a photo
  QCOMPARE(ratings.value("a.jpg"), 4);
  QCOMPARE(ratings.value("b.jpg"), 2);
  QCOMPARE(ratings.value("c.jpg"), 0);
}

void TestAppStateManager::testContinueSession() {
  m_manager->setCurrentView(AppStateManager::ViewState::Welcome);
  m_manager->setCurrentFolder("");
  
  QTemporaryDir tempDir;
  QString testPath = tempDir.path();
  m_manager->setCurrentFolder(testPath);
  
  // Go back to welcome and clear current folder (but lastOpened remains)
  m_manager->setCurrentView(AppStateManager::ViewState::Welcome);
  m_manager->setCurrentFolder("");
  
  QCOMPARE(m_manager->currentFolder(), QString(""));
  QCOMPARE(m_manager->lastOpenedFolder(), testPath);
  QVERIFY(m_manager->hasLastSession());
  
  m_manager->continueSession();
  
  QCOMPARE(m_manager->currentFolder(), testPath);
  QCOMPARE(m_manager->currentView(), AppStateManager::ViewState::Library);
}

void TestAppStateManager::testThemeSettings() {
  m_manager->setIsDarkMode(true);
  QSignalSpy darkSpy(m_manager, &AppStateManager::isDarkModeChanged);
  QSignalSpy accentSpy(m_manager, &AppStateManager::accentColorChanged);

  m_manager->setIsDarkMode(false);
  QCOMPARE(m_manager->isDarkMode(), false);
  QCOMPARE(darkSpy.count(), 1);

  m_manager->setIsDarkMode(true);
  QCOMPARE(m_manager->isDarkMode(), true);
  QCOMPARE(darkSpy.count(), 2);

  QString newAccent = "#ff0000";
  m_manager->setAccentColor(newAccent);
  QCOMPARE(m_manager->accentColor(), newAccent);
  QCOMPARE(accentSpy.count(), 1);
}

void TestAppStateManager::testLogSettings() {
  QSignalSpy logSpy(m_manager, &AppStateManager::logLocationChanged);

  QString newLog = "/tmp/photon_test.log";
  m_manager->setLogLocation(newLog);
  QCOMPARE(m_manager->logLocation(), newLog);
  QCOMPARE(logSpy.count(), 1);
}

void TestAppStateManager::testGpuDetection() {
  QStringList gpus = m_manager->availableGpus();
  QVERIFY(!gpus.isEmpty());
  QVERIFY(gpus.contains("Auto"));
}

void TestAppStateManager::testSettingsPersistence() {
  // Set some values
  QTemporaryDir tempDir;
  QString testPath = tempDir.path();
  m_manager->setCurrentFolder(testPath);
  m_manager->setPreferredGpu("Vulkan");
  m_manager->setIsDarkMode(false);
  m_manager->setAccentColor("#ff00ff");

  // Force save
  m_manager->saveSettings();

  // Values should persist
  QCOMPARE(m_manager->lastOpenedFolder(), testPath);
  QCOMPARE(m_manager->preferredGpu(), QString("Vulkan"));
  QCOMPARE(m_manager->isDarkMode(), false);
  QCOMPARE(m_manager->accentColor(), QString("#ff00ff"));
}

void TestAppStateManager::testClearCacheKeepsUserData() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString root = dir.path() + "/.PhotonData/";
  auto put = [&](const QString& rel, const QByteArray& data) {
    QVERIFY(QDir().mkpath(QFileInfo(root + rel).absolutePath()));
    QFile f(root + rel);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(data);
  };
  put("cache/thumbnails/a.jpg", QByteArray(1000, 'x'));
  put("cache/previews/a.jpg", QByteArray(1000, 'x'));
  put("cache/looks/a.ARW.json", "{}");
  put("denoise/a.ARW.ai-0123.pdn", QByteArray(4000, 'x'));
  put("edits/a.ARW.json", "[]");
  put("ratings/a.ARW", "5");

  m_manager->setCurrentFolder(dir.path());
  QSignalSpy cleared(m_manager, &AppStateManager::cacheCleared);
  m_manager->clearCache();
  QCOMPARE(cleared.count(), 1);
  const QVariantMap result = cleared.first().first().toMap();
  QVERIFY(result.value("success").toBool());
  QVERIFY(!QDir(root + "cache").exists());
  QVERIFY(!QDir(root + "denoise").exists());
  QVERIFY(QFile::exists(root + "edits/a.ARW.json"));
  QVERIFY(QFile::exists(root + "ratings/a.ARW"));
}

// A sidecar that is not a JSON list (a crash mid-write in older builds) is
// kept as <name>.json.<time>.bad, reported, and never written over.
void TestAppStateManager::testDamagedSidecarIsMovedAside() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString photo = dir.filePath("damaged.jpg");
  QVERIFY(QFile(photo).open(QIODevice::WriteOnly));
  const QString sidecar = photon::editstack::sidecarPath(photo);
  QVERIFY(QDir().mkpath(QFileInfo(sidecar).absolutePath()));
  const QByteArray garbage = "[{\"exposure\": 1.5}, {\"__ind";  // truncated
  {
    QFile f(sidecar);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write(garbage);
  }

  QSignalSpy errors(m_manager, &AppStateManager::errorReported);
  m_manager->clearSelection();
  m_manager->toggleSelection(photo);
  m_manager->rotateSelectedRight(QString());

  // The damaged file is kept aside, byte for byte.
  const QStringList bad = QDir(QFileInfo(sidecar).absolutePath())
                              .entryList({"damaged.jpg.json.*.bad"}, QDir::Files);
  QCOMPARE(bad.size(), 1);
  QFile kept(QFileInfo(sidecar).absolutePath() + "/" + bad.first());
  QVERIFY(kept.open(QIODevice::ReadOnly));
  QCOMPARE(kept.readAll(), garbage);

  // The rotation went into a fresh, valid sidecar.
  const photon::editstack::Loaded now = photon::editstack::load(photo);
  QCOMPARE(int(now.status), int(photon::editstack::LoadStatus::Ok));
  QCOMPARE(photon::editstack::currentState(now.entries)
               .value("orientationSteps")
               .toInt(),
           1);

  QTRY_COMPARE(errors.count(), 1);
  QVERIFY(errors.first().first().toString().contains("damaged.jpg"));
  m_manager->clearSelection();
}

void TestAppStateManager::testSidecarRoundTrip() {
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const QString photo = dir.filePath("photo.CR2");
  QCOMPARE(int(photon::editstack::load(photo).status),
           int(photon::editstack::LoadStatus::Missing));
  QJsonObject state{{"exposure", 0.7}};
  QJsonObject marker{{"__index", 0}};
  QVERIFY(photon::editstack::save(photo, QJsonArray{state, marker}));
  const photon::editstack::Loaded back = photon::editstack::load(photo);
  QCOMPARE(int(back.status), int(photon::editstack::LoadStatus::Ok));
  QCOMPARE(photon::editstack::currentState(back.entries).value("exposure")
               .toDouble(),
           0.7);
  // No temporary files left next to it.
  QCOMPARE(QDir(QFileInfo(photon::editstack::sidecarPath(photo)).absolutePath())
               .entryList(QDir::Files | QDir::Hidden)
               .size(),
           1);
}

QTEST_MAIN(TestAppStateManager)
#include "tst_AppStateManager.moc"
