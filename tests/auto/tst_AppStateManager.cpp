#include <QtTest>
#include <QThread>

#include <memory>
#include <QTemporaryDir>

#include "managers/AppStateManager.h"
#include "managers/EditStack.h"
#include "managers/FileScanner.h"
#include "managers/LibraryAlbums.h"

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
  void testLibraryAlbums();
  void testCollectionScan();
  void testImportIntoAlbum();
  void testShotDayCollection();
  void testScanOnSmallStack();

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

// Albums are lists of library-relative ids: no duplicates, survive a round
// trip, and ids outside the library are not taken.
void TestAppStateManager::testLibraryAlbums() {
  QTemporaryDir library;
  QVERIFY(library.isValid());
  const QString root = library.path();
  namespace albums = photon::albums;

  QCOMPARE(albums::relativeId(root, root + "/2026-12-26/a.dng"), QString("2026-12-26/a.dng"));
  QCOMPARE(albums::relativeId(root, root + "/2026-12-26/a.dng.vc1"), QString("2026-12-26/a.dng.vc1"));
  QVERIFY(albums::relativeId(root, "/elsewhere/a.dng").isEmpty());
  QVERIFY(albums::relativeId(root, root + "-other/a.dng").isEmpty());
  QCOMPARE(albums::absoluteId(root, "2026-12-26/a.dng"), root + "/2026-12-26/a.dng");

  QList<albums::Album> list{{albums::newId(), "Trip", {}}, {albums::newId(), "Family", {}}};
  QVERIFY(albums::add(list[0], {"d/a.dng", "d/b.dng", "d/a.dng"}));
  QVERIFY(!albums::add(list[0], {"d/b.dng"}));
  QCOMPARE(list[0].photos, QStringList({"d/a.dng", "d/b.dng"}));
  QVERIFY(albums::remove(list[0], {"d/a.dng", "d/missing.dng"}));
  QVERIFY(!albums::remove(list[0], {"d/a.dng"}));
  QVERIFY(albums::save(root, list));

  QList<albums::Album> loaded = albums::load(root);
  QCOMPARE(loaded.size(), 2);
  QCOMPARE(loaded[0].name, QString("Trip"));
  QCOMPARE(loaded[0].photos, QStringList({"d/b.dng"}));
  QVERIFY(albums::find(loaded, list[1].id) != nullptr);
  QVERIFY(albums::find(loaded, "nope") == nullptr);

  // A damaged file reads as no albums (and is replaced on the next save).
  QFile damaged(albums::storePath(root));
  QVERIFY(damaged.open(QIODevice::WriteOnly | QIODevice::Truncate));
  damaged.write("{not json");
  damaged.close();
  QVERIFY(albums::load(root).isEmpty());
}

// A collection lists several folders as one (keeping only `only` when given);
// import-day folders give their date as the import date.
void TestAppStateManager::testCollectionScan() {
  QTemporaryDir library;
  QVERIFY(library.isValid());
  QDir root(library.path());
  QVERIFY(root.mkpath("2026-12-25"));
  QVERIFY(root.mkpath("2026-12-26"));
  for (const char* name : {"2026-12-25/a.jpg", "2026-12-26/b.jpg", "2026-12-26/c.jpg"}) {
    QFile f(root.filePath(name));
    QVERIFY(f.open(QIODevice::WriteOnly));
  }
  const QStringList folders{root.filePath("2026-12-25"), root.filePath("2026-12-26")};

  FileScanner scanner;
  QSignalSpy spy(&scanner, &FileScanner::scanFinished);
  scanner.scanCollectionAsync("library", folders, {}, true);
  QVERIFY(spy.wait(5000));
  QCOMPARE(spy.last().at(0).toString(), QString("library"));
  const QVariantList all = spy.last().at(1).toList();
  QCOMPARE(all.size(), 3);
  for (const QVariant& v : all) {
    const QVariantMap f = v.toMap();
    const QString day = QFileInfo(f["path"].toString()).dir().dirName();
    QCOMPARE(f["imported"].toDateTime().date(), QDate::fromString(day, Qt::ISODate));
    // No EXIF in these files: the shot time falls back to the file's.
    QCOMPARE(f["shot"].toDateTime(), f["modified"].toDateTime());
  }
  QVERIFY(QFileInfo::exists(root.filePath("2026-12-26/.PhotonData/cache/shot-dates.json")));

  scanner.scanCollectionAsync("album:x", folders, {root.filePath("2026-12-26/c.jpg")});
  QVERIFY(spy.wait(5000));
  const QVariantList album = spy.last().at(1).toList();
  QCOMPARE(album.size(), 1);
  QCOMPARE(album[0].toMap()["path"].toString(), root.filePath("2026-12-26/c.jpg"));
  QVERIFY(!album[0].toMap().contains("shot"));
}

// A shot day lists the library's photos taken that day, from every import
// day; a day with none lists nothing (not the whole library).
void TestAppStateManager::testShotDayCollection() {
  QStandardPaths::setTestModeEnabled(true);
  const QString library = m_manager->libraryFolder();
  QDir(library).removeRecursively();
  auto photo = [&](const QString& day, const QString& name, const QDateTime& time) {
    QDir().mkpath(library + "/" + day);
    QFile f(library + "/" + day + "/" + name);
    QVERIFY(f.open(QIODevice::WriteOnly));
    f.write("x");
    f.flush();  // else closing writes it, and the time with it
    QVERIFY(f.setFileTime(time, QFileDevice::FileModificationTime));  // no EXIF: the shot time
  };
  const QDateTime may(QDate(2026, 5, 1), QTime(10, 0));
  photo("2026-12-20", "a.jpg", may);
  photo("2026-12-26", "b.jpg", may.addSecs(3600));
  photo("2026-12-26", "c.jpg", may.addDays(1));

  m_manager->openCollection("date:2026-05-01");
  QStringList photos = m_manager->collectionPhotos();
  photos.sort();
  QCOMPARE(photos, QStringList({library + "/2026-12-20/a.jpg", library + "/2026-12-26/b.jpg"}));
  QStringList folders = m_manager->collectionFolders();
  folders.sort();
  QCOMPARE(folders, QStringList({library + "/2026-12-20", library + "/2026-12-26"}));

  m_manager->openCollection("date:2020-01-01");
  QVERIFY(m_manager->collectionPhotos().isEmpty());
  QVERIFY(m_manager->collectionFolders().isEmpty());
  m_manager->setCurrentFolder(library);
  QDir(library).removeRecursively();
}

// A photo imported into an album lands in today's folder, so it is in the
// day and in All photos too, and the album lists it.
void TestAppStateManager::testImportIntoAlbum() {
  QStandardPaths::setTestModeEnabled(true);  // the library under ~/.qttest
  const QString library = m_manager->libraryFolder();
  QDir(library).removeRecursively();
  QDir().mkpath(library);

  QTemporaryDir source;
  QVERIFY(source.isValid());
  QFile photo(source.filePath("IMG_1.jpg"));
  QVERIFY(photo.open(QIODevice::WriteOnly));
  photo.close();

  const QString albumId = m_manager->createAlbum("  Trip  ");
  QVERIFY(!albumId.isEmpty());
  QCOMPARE(m_manager->albumName(albumId), QString("Trip"));
  QVERIFY(m_manager->createAlbum("   ").isEmpty());

  QSignalSpy finished(m_manager, &AppStateManager::importFinished);
  m_manager->importPhotos({QUrl::fromLocalFile(photo.fileName())}, albumId);
  QVERIFY(finished.wait(5000));
  const QString day = finished.last().at(0).toString();
  QCOMPARE(QDir(day).dirName(), QDate::currentDate().toString(Qt::ISODate));
  const QString imported = day + "/IMG_1.jpg";
  QVERIFY(QFileInfo::exists(imported));

  // The day and All photos list it; so does the album.
  QVERIFY(m_manager->libraryAlbums().size() == 1);
  m_manager->openCollection("library");
  QCOMPARE(m_manager->currentCollection(), QString("library"));
  QCOMPARE(m_manager->collectionFolders(), QStringList({day}));
  QVERIFY(m_manager->collectionPhotos().isEmpty());
  m_manager->openCollection("album:" + albumId);
  QCOMPARE(m_manager->collectionPhotos(), QStringList({imported}));
  const QVariantList albums = m_manager->userAlbums();
  QCOMPARE(albums.size(), 1);
  QCOMPARE(albums[0].toMap()["count"].toInt(), 1);
  QCOMPARE(albums[0].toMap()["cover"].toString(), imported);

  // Moving and removing change albums only; the photo stays in the library.
  const QString other = m_manager->createAlbum("Best");
  m_manager->moveToAlbum(albumId, other, {imported, "/outside/x.jpg"});
  QVERIFY(m_manager->collectionPhotos().isEmpty());
  m_manager->removeFromAlbum(other, {imported});
  QCOMPARE(m_manager->userAlbums()[1].toMap()["count"].toInt(), 0);
  QVERIFY(QFileInfo::exists(imported));

  // Deleting the open album goes back to All photos; a folder ends the collection.
  m_manager->deleteAlbum(albumId);
  QCOMPARE(m_manager->currentCollection(), QString("library"));
  QCOMPARE(m_manager->userAlbums().size(), 1);
  m_manager->setCurrentFolder(day);
  QVERIFY(m_manager->currentCollection().isEmpty());

  m_manager->setCurrentFolder(QString());
  QDir(library).removeRecursively();
  QStandardPaths::setTestModeEnabled(false);
}

// iOS gives secondary threads 512 KB of stack (desktop: 8 MB). The scan with
// shot dates must fit in it: a LibRaw (750 KB) on the stack crashed the app
// at launch. An overflow here crashes the test.
void TestAppStateManager::testScanOnSmallStack() {
  QTemporaryDir folder;
  QVERIFY(folder.isValid());
  for (const char* name : {"a.ARW", "b.jpg"}) {
    QFile f(folder.filePath(name));
    QVERIFY(f.open(QIODevice::WriteOnly));  // empty: LibRaw is created before the file is read
  }
  QVariantList files;
  std::unique_ptr<QThread> thread(QThread::create([&] {
    files = FileScanner::scan(folder.path(), {"arw", "jpg"}, true);
  }));
  thread->setStackSize(512 * 1024);
  thread->start();
  QVERIFY(thread->wait(10000));
  QCOMPARE(files.size(), 2);
  for (const QVariant& file : files) QVERIFY(file.toMap().contains("shot"));
}

QTEST_MAIN(TestAppStateManager)
#include "tst_AppStateManager.moc"
