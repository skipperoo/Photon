#include "AppStateManager.h"
#include "../platform/Background.h"
#include <atomic>
#ifdef Q_OS_IOS
#include "../platform/IosPhotos.h"
#endif
#include "../platform/Haptics.h"
#include "../platform/Motion.h"
#include "../platform/AppIcon.h"
#include "EditStack.h"
#include "LibraryAlbums.h"

#include "../engine/AiDenoiser.h"
#include "../engine/FileNames.h"
#include "../engine/ImageDecoder.h"
#include "../engine/PhotoId.h"

#include <vulkan/vulkan.h>

#include <QCryptographicHash>
#include <QDate>
#include <QDebug>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QGuiApplication>
#include <QLocale>
#include <QMutexLocker>
#include <QScreen>
#include <QSaveFile>
#include <QStandardPaths>
#include <QtConcurrent>
#include <QUrl>

#include "FileScanner.h"
#include "LogManager.h"
#include "PreviewManager.h"
#include "Version.h"

using namespace photon;


AppStateManager* AppStateManager::s_instance = nullptr;

AppStateManager::AppStateManager(const QString& appName, QObject* parent)
    : QObject(parent),
      m_settings(QSettings::IniFormat, QSettings::UserScope, appName, appName) {
  s_instance = this;
  detectGpus();
  loadSettings();
  // Read again whenever the app comes back: the setting may have changed meanwhile.
  m_reduceMotion = photon::motion::reduced();
  if (qGuiApp)
    connect(qGuiApp, &QGuiApplication::applicationStateChanged, this, [this](Qt::ApplicationState state) {
      if (state != Qt::ApplicationActive) return;
      const bool reduce = photon::motion::reduced();
      if (reduce == m_reduceMotion) return;
      m_reduceMotion = reduce;
      emit reduceMotionChanged();
    });
}

AppStateManager::~AppStateManager() { s_instance = nullptr; }

void AppStateManager::reportError(const QString& message) {
  AppStateManager* self = s_instance;
  if (!self) return;
  QMetaObject::invokeMethod(
      self, [self, message]() { emit self->errorReported(message); },
      Qt::QueuedConnection);
}

AppStateManager* AppStateManager::instance(const QString& appName) {
  if (!s_instance) {
    s_instance = new AppStateManager(appName);
  }
  return s_instance;
}

QObject* AppStateManager::createQmlInstance(QQmlEngine* engine,
                                            QJSEngine* scriptEngine) {
  Q_UNUSED(engine)
  Q_UNUSED(scriptEngine)
  return instance();
}

void AppStateManager::detectGpus() {
  m_availableGpus.clear();
  m_availableGpus.append("Auto");

#if !defined(PHOTON_NO_VULKAN) || defined(PHOTON_MOLTENVK)  // iOS: MoltenVK's device
  VkInstance instance = VK_NULL_HANDLE;
  VkInstanceCreateInfo createInfo = {};
  createInfo.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;

  if (vkCreateInstance(&createInfo, nullptr, &instance) == VK_SUCCESS) {
    uint32_t deviceCount = 0;
    vkEnumeratePhysicalDevices(instance, &deviceCount, nullptr);
    if (deviceCount > 0) {
      std::vector<VkPhysicalDevice> devices(deviceCount);
      vkEnumeratePhysicalDevices(instance, &deviceCount, devices.data());
      for (auto device : devices) {
        VkPhysicalDeviceProperties props;
        vkGetPhysicalDeviceProperties(device, &props);
        m_availableGpus.append(QString::fromUtf8(props.deviceName));
      }
    }
    vkDestroyInstance(instance, nullptr);
  } else {
    qWarning() << "Failed to create Vulkan instance for GPU detection";
  }
#endif
  emit availableGpusChanged();
}

QString AppStateManager::version() const { return PHOTON_VERSION_STRING; }

bool AppStateManager::tablet() const {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
  static const bool isTablet = [] {
    const QScreen* screen = QGuiApplication::primaryScreen();
    return screen && qMin(screen->size().width(), screen->size().height()) >= 600;
  }();
  return isTablet;
#else
  return false;
#endif
}

void AppStateManager::loadSettings() {
  QMutexLocker locker(&m_mutex);
  m_lastOpenedFolder = m_settings.value(KEY_LAST_FOLDER, QString()).toString();
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
  // An update can move the app's data (iOS): a folder that is gone is no
  // session to continue, and the albums home is the way back in.
  if (!m_lastOpenedFolder.isEmpty() && !QFileInfo::exists(m_lastOpenedFolder)) m_lastOpenedFolder.clear();
#endif
  m_preferredGpu = m_settings.value(KEY_PREFERRED_GPU, "Auto").toString();
  m_scanIntervalSeconds = m_settings.value(KEY_SCAN_INTERVAL, 10).toInt();
  m_libraryColumns =
      qBound(0, m_settings.value(KEY_LIBRARY_COLUMNS, 0).toInt(), kMaxLibraryColumns);
  m_librarySort = qBound(0, m_settings.value(KEY_LIBRARY_SORT, 0).toInt(), 3);
  m_librarySortAscending = m_settings.value(KEY_LIBRARY_SORT_ASCENDING, true).toBool();
  m_phoneRuler = m_settings.value(KEY_PHONE_RULER, !tablet()).toBool();
  m_libraryByDate = m_settings.value(KEY_LIBRARY_BY_DATE, false).toBool();
  m_haptics = m_settings.value(KEY_HAPTICS, true).toBool();
  // The system's, not a setting: it stays right after a reinstall.
  m_appIcon = photon::appicon::current();
  m_isDarkMode = m_settings.value(KEY_DARK_MODE, true).toBool();
  m_accentColor = m_settings.value(KEY_ACCENT_COLOR, "#3b82f6").toString();
  m_previewDenoiseFull =
      m_settings.value(KEY_PREVIEW_DENOISE_FULL, false).toBool();
  m_denoiseEngine =
      m_settings.value(KEY_DENOISE_ENGINE, QStringLiteral("ai")).toString() ==
              QLatin1String("classic")
          ? QStringLiteral("classic")
          : QStringLiteral("ai");
  m_aiDenoiseDevice =
      m_settings.value(KEY_AI_DENOISE_DEVICE, QStringLiteral("Auto")).toString();
  photon::ai::setDevicePreference(m_aiDenoiseDevice, false);
  QString level = m_settings.value("diagnostics/logLevel", PHOTON_INFO).toString();
  LogManager::instance()->setLogLevel(level);

  emit lastOpenedFolderChanged();
  emit hasLastSessionChanged();
  emit preferredGpuChanged();
  emit isDarkModeChanged();
  emit accentColorChanged();
  emit scanIntervalSecondsChanged();
  emit libraryColumnsChanged();
  emit librarySortChanged();
  emit phoneRulerChanged();
  emit libraryByDateChanged();
  emit hapticsChanged();
}

void AppStateManager::saveSettings() {
  QMutexLocker locker(&m_mutex);
  m_settings.setValue(KEY_LAST_FOLDER, m_lastOpenedFolder);
  m_settings.setValue(KEY_PREFERRED_GPU, m_preferredGpu);
  m_settings.setValue(KEY_SCAN_INTERVAL, m_scanIntervalSeconds);
  m_settings.setValue(KEY_LIBRARY_COLUMNS, m_libraryColumns);
  m_settings.setValue(KEY_LIBRARY_SORT, m_librarySort);
  m_settings.setValue(KEY_LIBRARY_SORT_ASCENDING, m_librarySortAscending);
  m_settings.setValue(KEY_PHONE_RULER, m_phoneRuler);
  m_settings.setValue(KEY_LIBRARY_BY_DATE, m_libraryByDate);
  m_settings.setValue(KEY_HAPTICS, m_haptics);
  m_settings.setValue(KEY_DARK_MODE, m_isDarkMode);
  m_settings.setValue(KEY_ACCENT_COLOR, m_accentColor);
  m_settings.setValue(KEY_PREVIEW_DENOISE_FULL, m_previewDenoiseFull);
  m_settings.setValue(KEY_DENOISE_ENGINE, m_denoiseEngine);
  m_settings.setValue(KEY_AI_DENOISE_DEVICE, m_aiDenoiseDevice);
  m_settings.sync();
}

void AppStateManager::clearLastSession() {
  QMutexLocker locker(&m_mutex);
  m_lastOpenedFolder.clear();
  m_settings.remove(KEY_LAST_FOLDER);
  emit lastOpenedFolderChanged();
  emit hasLastSessionChanged();
}

QVariantMap AppStateManager::continueSession() {
  QVariantMap result;
  result["isSet"] = false;
  result["exists"] = false;
  if (hasLastSession()) {
    result["isSet"] = true;
    if (!QFile::exists(m_lastOpenedFolder)){
      clearLastSession();
      return result;
    }
    setCurrentFolder(m_lastOpenedFolder);
    setCurrentView(ViewState::Library);
    result["exists"] = true;
  }
  return result;
}

QString AppStateManager::createFolder(const QString& parent, const QString& name) {
  const QString base = parent.startsWith(QLatin1String("file:")) ? QUrl(parent).toLocalFile() : parent;
  const QString folder = name.trimmed();
  if (folder.isEmpty() || folder == QLatin1String(".") || folder == QLatin1String("..") ||
      folder.contains('/') || folder.contains('\\')) {
    reportError(QStringLiteral("\"%1\" is not a valid folder name.").arg(folder));
    return QString();
  }
  QDir dir(base);
  if (!dir.exists()) {
    reportError(QStringLiteral("The folder %1 does not exist.").arg(base));
    return QString();
  }
  if (dir.exists(folder)) {
    reportError(QStringLiteral("A folder named \"%1\" already exists here.").arg(folder));
    return QString();
  }
  if (!dir.mkdir(folder)) {
    reportError(QStringLiteral("The folder \"%1\" could not be created.").arg(folder));
    return QString();
  }
  const QString path = dir.absoluteFilePath(folder);
  LogManager::instance()->log(QStringLiteral("[ AppStateManager.cpp ] - created folder %1").arg(path));
  return path;
}

QString AppStateManager::libraryFolder() const {
  // The app's private data (not in the Files app): exports go to the gallery.
  const QString folder =
      QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QStringLiteral("/Library");
#ifdef Q_OS_IOS
  // Earlier iOS builds kept the library in Documents, shown in Files: move it.
  const QString old =
      QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation) + QStringLiteral("/Library");
  if (QFileInfo::exists(old) && !QFileInfo::exists(folder)) {
    QDir().mkpath(QFileInfo(folder).absolutePath());
    const bool moved = QDir().rename(old, folder);
    LogManager::instance()->log(QStringLiteral("[ AppStateManager.cpp ] - library moved out of Documents: %1")
                                    .arg(moved ? QStringLiteral("done") : QStringLiteral("failed")),
                                moved ? PHOTON_INFO : PHOTON_ERROR);
  }
#endif
  QDir().mkpath(folder);
  return folder;
}

void AppStateManager::importFromPhotoLibrary(const QString& albumId) {
#ifdef Q_OS_IOS
  photon::ios::pickPhotos([this, albumId](const QList<QUrl>& files) { importPhotos(files, albumId); });
#else
  Q_UNUSED(albumId);
#endif
}

QVariantList AppStateManager::libraryAlbums() const {
  QStringList filters;
  for (const QString& e : photon::ImageDecoder::rawExtensions() + photon::ImageDecoder::bitmapExtensions())
    filters << QStringLiteral("*.") + e << QStringLiteral("*.") + e.toUpper();
  QVariantList albums;
  QDir library(libraryFolder());
  // Album folders are named by date (ISO), so name order is date order.
  for (const QFileInfo& dir : library.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed)) {
    const QFileInfoList photos = QDir(dir.absoluteFilePath()).entryInfoList(filters, QDir::Files, QDir::Name);
    // An emptied day, or the export staging folder older versions left here.
    if (photos.isEmpty()) continue;
    albums << QVariantMap{{QStringLiteral("path"), dir.absoluteFilePath()},
                          {QStringLiteral("name"), dir.fileName()},
                          {QStringLiteral("count"), photos.size()},
                          {QStringLiteral("cover"), photos.isEmpty() ? QString() : photos.first().absoluteFilePath()}};
  }
  return albums;
}

void AppStateManager::importPhotos(const QList<QUrl>& urls, const QString& albumId) {
  if (urls.isEmpty()) return;
  const QString album =
      libraryFolder() + QLatin1Char('/') + QDate::currentDate().toString(Qt::ISODate);
  if (!QDir().mkpath(album)) {
    reportError(QStringLiteral("The album %1 could not be created.").arg(album));
    return;
  }
  emit importProgress(0, int(urls.size()));
  (void)QtConcurrent::run([this, urls, album, albumId]() {
    std::atomic<int> done{0};
    const photon::background::Activity activity(
        QStringLiteral("Importing %1 photos").arg(urls.size()),
        [&done, total = urls.size()]() { return double(done) / double(total); });
    int imported = 0;
    QStringList failed;
    QStringList targets;
    for (int i = 0; i < urls.size(); ++i) {
      const QUrl& url = urls.at(i);
      // Qt opens content:// addresses as files (Android's content resolver);
      // fileName() is the document's display name.
      const QString source = url.isLocalFile() ? url.toLocalFile() : url.toString();
      const QFileInfo info(source);
      // Split the display name itself: for content:// addresses, suffix()
      // reads the address, which has no extension.
      const QString name = info.fileName();
      const qsizetype dot = name.lastIndexOf(QLatin1Char('.'));
      const QString target = photon::files::freePath(
          album, dot > 0 ? name.left(dot) : name, dot > 0 ? name.mid(dot + 1) : QString());
      if (QFile::copy(source, target)) {
        ++imported;
        targets << target;
      } else {
        failed << info.fileName();
        LogManager::instance()->log(
            QStringLiteral("[ AppStateManager.cpp ] - import failed: %1 -> %2").arg(source, target));
      }
      done = i + 1;
      emit importProgress(i + 1, int(urls.size()));
    }
    LogManager::instance()->log(QStringLiteral("[ AppStateManager.cpp ] - imported %1 of %2 photos into %3")
                                    .arg(imported).arg(urls.size()).arg(album));
    if (!failed.isEmpty())
      reportError(QStringLiteral("Could not import: %1").arg(failed.join(QStringLiteral(", "))));
    // The album list is only written on the UI thread.
    QMetaObject::invokeMethod(this, [this, album, albumId, targets, imported, failedCount = int(failed.size())]() {
      if (!albumId.isEmpty()) addToAlbum(albumId, targets);
      emit importFinished(album, imported, failedCount);
    }, Qt::QueuedConnection);
  });
}

namespace {
QStringList relativeIds(const QString& library, const QStringList& paths) {
  QStringList out;
  for (const QString& p : paths) {
    const QString r = photon::albums::relativeId(library, p);
    if (!r.isEmpty()) out << r;
  }
  return out;
}
}  // namespace

QVariantList AppStateManager::userAlbums() const {
  const QString library = libraryFolder();
  QVariantList out;
  for (const photon::albums::Album& a : photon::albums::load(library)) {
    int count = 0;
    QString cover;
    for (const QString& p : a.photos) {
      const QString id = photon::albums::absoluteId(library, p);
      if (!QFileInfo::exists(photon::photo::filePath(id))) continue;
      if (cover.isEmpty()) cover = id;
      ++count;
    }
    out << QVariantMap{{QStringLiteral("id"), a.id}, {QStringLiteral("name"), a.name},
                       {QStringLiteral("count"), count}, {QStringLiteral("cover"), cover}};
  }
  return out;
}

QString AppStateManager::albumName(const QString& id) const {
  QList<photon::albums::Album> albums = photon::albums::load(libraryFolder());
  const photon::albums::Album* a = photon::albums::find(albums, id);
  return a ? a->name : QString();
}

QString AppStateManager::createAlbum(const QString& name) {
  const QString trimmed = name.trimmed();
  if (trimmed.isEmpty()) return QString();
  const QString library = libraryFolder();
  QList<photon::albums::Album> albums = photon::albums::load(library);
  albums << photon::albums::Album{photon::albums::newId(), trimmed, {}};
  if (!photon::albums::save(library, albums)) {
    reportError(QStringLiteral("The album could not be created."));
    return QString();
  }
  LogManager::instance()->log(QStringLiteral("[ AppStateManager.cpp ] - album created: %1").arg(trimmed));
  emit albumsChanged();
  return albums.last().id;
}

void AppStateManager::renameAlbum(const QString& id, const QString& name) {
  const QString trimmed = name.trimmed();
  const QString library = libraryFolder();
  QList<photon::albums::Album> albums = photon::albums::load(library);
  photon::albums::Album* a = photon::albums::find(albums, id);
  if (!a || trimmed.isEmpty() || a->name == trimmed) return;
  a->name = trimmed;
  if (photon::albums::save(library, albums)) emit albumsChanged();
}

void AppStateManager::deleteAlbum(const QString& id) {
  const QString library = libraryFolder();
  QList<photon::albums::Album> albums = photon::albums::load(library);
  const qsizetype before = albums.size();
  albums.removeIf([&id](const photon::albums::Album& a) { return a.id == id; });
  if (albums.size() == before || !photon::albums::save(library, albums)) return;
  LogManager::instance()->log(QStringLiteral("[ AppStateManager.cpp ] - album deleted: %1").arg(id));
  emit albumsChanged();
  if (m_currentCollection == QStringLiteral("album:") + id) openCollection(QStringLiteral("library"));
}

void AppStateManager::addToAlbum(const QString& id, const QStringList& paths) {
  moveToAlbum(QString(), id, paths);
}

void AppStateManager::removeFromAlbum(const QString& id, const QStringList& paths) {
  moveToAlbum(id, QString(), paths);
}

void AppStateManager::moveToAlbum(const QString& fromId, const QString& toId,
                                  const QStringList& paths) {
  const QString library = libraryFolder();
  const QStringList relative = relativeIds(library, paths);
  if (relative.isEmpty() || fromId == toId) return;
  QList<photon::albums::Album> albums = photon::albums::load(library);
  photon::albums::Album* to = toId.isEmpty() ? nullptr : photon::albums::find(albums, toId);
  photon::albums::Album* from = fromId.isEmpty() ? nullptr : photon::albums::find(albums, fromId);
  if (!toId.isEmpty() && !to) return;
  bool changed = false;
  if (to) changed = photon::albums::add(*to, relative) || changed;
  if (from) changed = photon::albums::remove(*from, relative) || changed;
  if (!changed) return;
  if (!photon::albums::save(library, albums)) {
    reportError(QStringLiteral("The album could not be saved."));
    return;
  }
  emit albumsChanged();
}

void AppStateManager::openCollection(const QString& collection) {
  setCurrentFolder(libraryFolder());  // clears the collection
  m_currentCollection = collection;
  emit currentCollectionChanged();
}

QStringList AppStateManager::collectionFolders() const {
  QStringList folders;
  if (m_currentCollection == QStringLiteral("library")) {
    for (const QVariant& a : libraryAlbums()) folders << a.toMap().value(QStringLiteral("path")).toString();
  } else if (m_currentCollection.startsWith(QStringLiteral("album:")) ||
             m_currentCollection.startsWith(QStringLiteral("date:"))) {
    for (const QString& id : collectionPhotos()) {
      const QString folder = QFileInfo(photon::photo::filePath(id)).absolutePath();
      if (!folders.contains(folder)) folders << folder;
    }
  }
  return folders;
}

QStringList AppStateManager::collectionPhotos() const {
  if (m_currentCollection.startsWith(QStringLiteral("date:"))) {
    // Shot dates come from each folder's cache (the home's scan fills it).
    const QDate day = QDate::fromString(m_currentCollection.mid(5), Qt::ISODate);
    QStringList extensions;
    for (const QString& e : photon::ImageDecoder::rawExtensions() + photon::ImageDecoder::bitmapExtensions())
      extensions << e.toLower();
    QStringList ids;
    for (const QVariant& a : libraryAlbums())
      for (const QVariant& f : FileScanner::scan(a.toMap().value(QStringLiteral("path")).toString(), extensions, true)) {
        const QVariantMap photo = f.toMap();
        if (photo.value(QStringLiteral("shot")).toDateTime().date() == day)
          ids << photo.value(QStringLiteral("path")).toString();
      }
    return ids;
  }
  if (!m_currentCollection.startsWith(QStringLiteral("album:"))) return {};
  const QString library = libraryFolder();
  QList<photon::albums::Album> albums = photon::albums::load(library);
  const photon::albums::Album* a = photon::albums::find(albums, m_currentCollection.mid(6));
  QStringList ids;
  if (a)
    for (const QString& p : a->photos) ids << photon::albums::absoluteId(library, p);
  return ids;
}

void AppStateManager::clearCache() {
  if (m_currentFolder.isEmpty()) return;

  qint64 freed = 0;
  bool ok = true;
  for (const char* sub : {"/.PhotonData/cache", "/.PhotonData/denoise"}) {
    QDir dir(QDir::toNativeSeparators(m_currentFolder + sub));
    if (!dir.exists()) continue;
    QDirIterator it(dir.absolutePath(), QDir::Files | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
      it.next();
      freed += it.fileInfo().size();
    }
    if (!dir.removeRecursively()) ok = false;
  }
  const QString size = QLocale().formattedDataSize(freed);
  LogManager::instance()->log(
      QString("[ AppStateManager.cpp ] - cache cleared for %1 (%2)%3")
          .arg(m_currentFolder, size, ok ? "" : ", some files were in use"),
      ok ? PHOTON_INFO : PHOTON_WARNING);
  emit cacheCleared(
      {{"success", ok},
       {"message", ok ? QString("Cache cleared (%1 freed)").arg(size)
                      : QString("Cache partly cleared (%1 freed); some files "
                                "were in use")
                            .arg(size)}});
}

void AppStateManager::setCurrentView(ViewState view) {
  if (m_currentView != view) {
    m_currentView = view;
    emit currentViewChanged();
  }
}

void AppStateManager::setCurrentFolder(const QString& folder) {
  // Convert file:// URLs to local paths (handles both QUrl objects and string
  // URLs)
  QString localPath = folder;
  if (folder.startsWith("file://")) {
    QUrl url(folder);
    if (url.isValid()) {
      localPath = url.toLocalFile();
    }
  }

  // Ensure native path separators for cross-platform compatibility
  localPath = QDir::toNativeSeparators(localPath);

  // A folder replaces whatever collection the Library listed.
  if (!m_currentCollection.isEmpty()) {
    m_currentCollection.clear();
    emit currentCollectionChanged();
  }

  if (m_currentFolder != localPath) {
    m_currentFolder = localPath;

    if (!localPath.isEmpty()) {
      // Create .PhotonData folder structure if it doesn't exist
      QDir folderDir(localPath);
      if (folderDir.exists()) {
        m_lastOpenedFolder = localPath;
        QString photonDataPath =
            QDir::toNativeSeparators(localPath + "/.PhotonData");

        // Create .PhotonData directory
        QDir photonDir(photonDataPath);
        if (!photonDir.exists()) {
          folderDir.mkpath(".PhotonData");
        }

        // Create subdirectories
        photonDir.mkpath("edits");
        photonDir.mkpath("cache/thumbnails");
        photonDir.mkpath("cache/previews");

        emit lastOpenedFolderChanged();
        emit hasLastSessionChanged();
        saveSettings();

        // Start background preview generation
        if (PreviewManager::instance()) {
          PreviewManager::instance()->startFolderScan(m_currentFolder);
        }
      } else {
        qWarning() << "Folder does not exist:" << localPath;
      }
    }

    emit currentFolderChanged();
  }
}

void AppStateManager::setCurrentImage(const QString& image) {
  LogManager::instance()->log(
      QString("[ AppStateManager ] - setCurrentImage START: %1").arg(image),
      PHOTON_DEBUG);

  if (m_currentImage != image) {
    m_currentImage = image;
    emit currentImageChanged();

    // Auto-select if nothing is selected or if current selection was just the
    // old current image
    if (m_selectedImages.isEmpty() || (m_selectedImages.size() <= 1)) {
      m_selectedImages.clear();
      m_selectedImages.append(image);
      emit selectedImagesChanged();
    }
  }

  LogManager::instance()->log("[ AppStateManager ] - setCurrentImage END",
                              PHOTON_DEBUG);
}

void AppStateManager::toggleSelection(const QString& path) {
  if (m_selectedImages.contains(path)) {
    m_selectedImages.removeAll(path);
  } else {
    m_selectedImages.append(path);
  }
  emit selectedImagesChanged();
}

void AppStateManager::selectRange(const QString& path,
                                  const QStringList& allPaths) {
  if (allPaths.isEmpty()) return;

  int firstIdx = -1;
  if (!m_selectedImages.isEmpty()) {
    firstIdx = allPaths.indexOf(m_selectedImages.first());
  } else if (!m_currentImage.isEmpty()) {
    firstIdx = allPaths.indexOf(m_currentImage);
  }

  int lastIdx = allPaths.indexOf(path);

  if (firstIdx == -1 || lastIdx == -1) {
    toggleSelection(path);
    return;
  }

  int start = std::min(firstIdx, lastIdx);
  int end = std::max(firstIdx, lastIdx);

  m_selectedImages.clear();
  for (int i = start; i <= end; ++i) {
    m_selectedImages.append(allPaths[i]);
  }
  emit selectedImagesChanged();
}

void AppStateManager::selectAll(const QStringList& allPaths) {
  m_selectedImages = allPaths;
  emit selectedImagesChanged();
}

void AppStateManager::clearSelection() {
  if (!m_selectedImages.isEmpty()) {
    m_selectedImages.clear();
    emit selectedImagesChanged();
  }
}

bool AppStateManager::isSelected(const QString& path) const {
  return m_selectedImages.contains(path);
}

void AppStateManager::setRatingForSelected(int rating) {
  if (m_selectedImages.isEmpty()) {
    return;
  }

  for (const QString& path : m_selectedImages) {
    // Ratings live in their own per-photo file. They used to be stored in the
    // edit sidecar, which the editing engine rewrites (history stack + index
    // marker), silently dropping the rating and making filtered photos vanish.
    const QFileInfo fileInfo(path);
    const QString ratingsDir = QDir::toNativeSeparators(
        fileInfo.absolutePath() + "/.PhotonData/ratings");
    if (!QDir().mkpath(ratingsDir)) continue;
    const QString ratingPath = QDir::toNativeSeparators(
        ratingsDir + "/" + fileInfo.fileName() + ".json");

    QJsonObject obj;
    obj["rating"] = rating;
    QSaveFile file(ratingPath);
    if (!file.open(QIODevice::WriteOnly)) {
      LogManager::instance()->log(
          QString("[ AppStateManager ] - cannot write rating file: %1")
              .arg(ratingPath),
          PHOTON_WARNING);
      continue;
    }
    file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact));
    if (!file.commit()) {
      LogManager::instance()->log(
          QString("[ AppStateManager ] - failed to commit rating file: %1")
              .arg(ratingPath),
          PHOTON_WARNING);
    }
  }

  emit ratingUpdated();
}

QVariantMap AppStateManager::loadSettingsForImage(const QString& path) const {
  const editstack::Loaded sidecar = editstack::load(path);
  if (sidecar.entries.isEmpty()) return {};
  return editstack::currentSettings(sidecar.entries).toVariantMap();
}

void AppStateManager::updateSelected(
    const QString& excludePath,
    const std::function<bool(QJsonObject&)>& change) {
  bool changedAny = false;
  for (const QString& path : m_selectedImages) {
    if (path.isEmpty() || path == excludePath) continue;
    editstack::Loaded sidecar = editstack::load(path);
    if (sidecar.status == editstack::LoadStatus::Unreadable) continue;
    QJsonObject state = editstack::currentState(sidecar.entries);
    if (!change(state)) continue;
    editstack::replaceCurrentState(sidecar.entries, state);
    if (editstack::save(path, sidecar.entries)) {
      changedAny = true;
      // The Library shows the edited preview: render it again.
      if (photon::PreviewManager::instance())
        photon::PreviewManager::instance()->refreshPreview(path);
    }
  }
  if (changedAny) emit editsUpdated();
}

void AppStateManager::applySettingsForSelected(const QVariantMap& settings,
                                               const QString& excludePath) {
  if (settings.isEmpty()) return;
  updateSelected(excludePath, [&settings](QJsonObject& state) {
    bool changed = false;
    for (auto it = settings.constBegin(); it != settings.constEnd(); ++it) {
      const QJsonValue value = QJsonValue::fromVariant(it.value());
      if (!state.contains(it.key()) || state[it.key()] != value) {
        state[it.key()] = value;
        changed = true;
      }
    }
    return changed;
  });
}

void AppStateManager::rotateSelectedRight(const QString& excludePath) {
  updateSelected(excludePath, [](QJsonObject& state) {
    const int steps = state.value("orientationSteps").toInt(0);
    state["orientationSteps"] = ((steps % 4) + 1) % 4;
    return true;
  });
}

void AppStateManager::rotateSelectedLeft(const QString& excludePath) {
  updateSelected(excludePath, [](QJsonObject& state) {
    const int steps = state.value("orientationSteps").toInt(0);
    state["orientationSteps"] = ((steps % 4) + 3) % 4;
    return true;
  });
}

void AppStateManager::flipSelectedHorizontal(const QString& excludePath) {
  updateSelected(excludePath, [](QJsonObject& state) {
    state["flipHorizontal"] = !state.value("flipHorizontal").toBool(false);
    return true;
  });
}

void AppStateManager::flipSelectedVertical(const QString& excludePath) {
  updateSelected(excludePath, [](QJsonObject& state) {
    state["flipVertical"] = !state.value("flipVertical").toBool(false);
    return true;
  });
}

void AppStateManager::setPreferredGpu(const QString& gpu) {
  if (m_preferredGpu != gpu) {
    m_preferredGpu = gpu;
    emit preferredGpuChanged();
    saveSettings();
    LogManager::instance()->log("Preferred GPU changed to " + gpu +
                                ". Restart may be required.");
  }
}

void AppStateManager::setIsDarkMode(bool dark) {
  if (m_isDarkMode != dark) {
    m_isDarkMode = dark;
    emit isDarkModeChanged();
    saveSettings();
  }
}

void AppStateManager::setAccentColor(const QString& color) {
  if (m_accentColor != color) {
    m_accentColor = color;
    emit accentColorChanged();
    saveSettings();
  }
}

void AppStateManager::setPreviewDenoiseFull(bool full) {
  if (m_previewDenoiseFull != full) {
    m_previewDenoiseFull = full;
    emit previewDenoiseFullChanged();
    saveSettings();
  }
}

void AppStateManager::setDenoiseEngine(const QString& engine) {
  const QString e = engine == QLatin1String("classic") ? QStringLiteral("classic")
                                                      : QStringLiteral("ai");
  if (m_denoiseEngine == e) return;
  m_denoiseEngine = e;
  emit denoiseEngineChanged();
  saveSettings();
}

void AppStateManager::setAiDenoiseDevice(const QString& device) {
  if (m_aiDenoiseDevice == device) return;
  m_aiDenoiseDevice = device;
  photon::ai::setDevicePreference(device, true);
  emit aiDenoiseDeviceChanged();
  saveSettings();
}

QStringList AppStateManager::aiDenoiseDevices() const {
  QStringList list{QStringLiteral("Auto"), QStringLiteral("CPU")};
  for (const QString& gpu : m_availableGpus) {
    if (gpu == QLatin1String("Auto")) continue;
    // Software rasterisers are slower than the CPU path.
    if (gpu.contains(QLatin1String("llvmpipe"), Qt::CaseInsensitive) ||
        gpu.contains(QLatin1String("SwiftShader"), Qt::CaseInsensitive))
      continue;
    if (!list.contains(gpu)) list.append(gpu);
  }
  return list;
}

bool AppStateManager::aiDenoiseAvailable() const {
  return photon::ai::isCompiledIn() && photon::ai::modelFilesPresent();
}

QString AppStateManager::logLocation() const {
  return LogManager::instance()->logLocation();
}

void AppStateManager::setLogLocation(const QString& location) {
  // Convert file:// URLs to local paths
  QString localPath = location;
  if (location.startsWith("file://")) {
    QUrl url(location);
    if (url.isValid()) {
      localPath = url.toLocalFile();
    }
  }

  // Ensure native path separators for cross-platform compatibility
  localPath = QDir::toNativeSeparators(localPath);

  LogManager::instance()->setLogLocation(localPath);
  emit logLocationChanged();
  m_settings.setValue("diagnostics/logLocation", localPath);
  m_settings.sync();
}

QString AppStateManager::logLevel() const {
  return LogManager::instance()->logLevel();
}

void AppStateManager::setLogLevel(const QString& level) {
  LogManager::instance()->setLogLevel(level);
  emit logLevelChanged();
  m_settings.setValue("diagnostics/logLevel", level);
  m_settings.sync();
}

void AppStateManager::hapticTick() const {
  if (m_haptics) photon::haptics::tick();
}

void AppStateManager::hapticDetent() const {
  if (m_haptics) photon::haptics::detent();
}

void AppStateManager::setHaptics(bool on) {
  if (m_haptics == on) return;
  m_haptics = on;
  emit hapticsChanged();
  saveSettings();
}

void AppStateManager::setAppIcon(const QString& id) {
  if (id == m_appIcon) return;
  photon::appicon::set(id, [this, id](bool ok) {
    if (!ok || id == m_appIcon) return;
    m_appIcon = id;
    emit appIconChanged();
  });
}

bool AppStateManager::appIconSupported() const { return photon::appicon::supported(); }

void AppStateManager::setLibrarySort(int sort) {
  sort = qBound(0, sort, 3);
  if (m_librarySort == sort) return;
  m_librarySort = sort;
  emit librarySortChanged();
  saveSettings();
}

void AppStateManager::setLibrarySortAscending(bool ascending) {
  if (m_librarySortAscending == ascending) return;
  m_librarySortAscending = ascending;
  emit librarySortChanged();
  saveSettings();
}

void AppStateManager::setLibraryByDate(bool byDate) {
  if (m_libraryByDate == byDate) return;
  m_libraryByDate = byDate;
  emit libraryByDateChanged();
  saveSettings();
}

void AppStateManager::setPhoneRuler(bool ruler) {
  if (m_phoneRuler == ruler) return;
  m_phoneRuler = ruler;
  emit phoneRulerChanged();
  saveSettings();
}

void AppStateManager::setLibraryColumns(int columns) {
  columns = qBound(0, columns, kMaxLibraryColumns);
  if (m_libraryColumns != columns) {
    m_libraryColumns = columns;
    emit libraryColumnsChanged();
    saveSettings();
  }
}

void AppStateManager::setScanIntervalSeconds(int seconds) {
  if (m_scanIntervalSeconds != seconds) {
    m_scanIntervalSeconds = qBound(1, seconds, 300);
    emit scanIntervalSecondsChanged();
    saveSettings();
  }
}

QString AppStateManager::createVirtualCopy(const QString& path) {
  const QString file = photon::photo::filePath(path);
  if (path.isEmpty() || !QFileInfo::exists(file)) return QString();

  // Next free number: one past the highest copy (numbers are never reused
  // while a higher copy exists).
  const QFileInfo fi(file);
  const QString editsDir = QFileInfo(photon::editstack::sidecarPath(file)).absolutePath();
  int highest = 0;
  for (const QString& name :
       QDir(editsDir).entryList({fi.fileName() + QStringLiteral(".vc*.json")}, QDir::Files)) {
    const QString id = fi.absoluteFilePath() + QLatin1Char('.') +
                       name.mid(fi.fileName().size() + 1).chopped(5);
    if (photon::photo::filePath(id) == fi.absoluteFilePath())
      highest = std::max(highest, photon::photo::copyIndex(id));
  }
  const QString id = photon::photo::copyId(fi.absoluteFilePath(), highest + 1);

  // The copy starts with the source's edits (its whole history), or none.
  const photon::editstack::Loaded source = photon::editstack::load(path);
  if (source.status == photon::editstack::LoadStatus::Unreadable ||
      !photon::editstack::save(id, source.entries)) {
    reportError(QStringLiteral("The virtual copy of %1 could not be created.")
                    .arg(photon::photo::displayName(path)));
    return QString();
  }
  LogManager::instance()->log(
      QStringLiteral("[ AppStateManager.cpp ] - created virtual copy %1 from %2")
          .arg(photon::photo::displayName(id), photon::photo::displayName(path)));
  // Its edited thumbnail (otherwise only rendered once the copy is edited).
  if (!source.entries.isEmpty())
    if (auto* previews = PreviewManager::instance()) previews->refreshPreview(id);
  emit editsUpdated();
  return id;
}

void AppStateManager::removeVirtualCopies(const QStringList& paths) {
  bool removed = false;
  for (const QString& id : paths) {
    if (photon::photo::copyIndex(id) <= 0) continue;
    // Leave the copy first: the develop view must not write its edits back.
    if (m_currentImage == id) setCurrentImage(photon::photo::filePath(id));
    if (m_selectedImages.removeAll(id) > 0) emit selectedImagesChanged();

    const QFileInfo idInfo(id);
    QStringList files{photon::editstack::sidecarPath(id),
                      idInfo.absolutePath() + QStringLiteral("/.PhotonData/ratings/") +
                          idInfo.fileName() + QStringLiteral(".json")};
    if (auto* previews = PreviewManager::instance()) files << previews->getCachePath(id);
    for (const QString& f : files) {
      if (QFile::exists(f) && !QFile::remove(f))
        LogManager::instance()->log(
            QStringLiteral("[ AppStateManager.cpp ] - cannot remove %1").arg(f), PHOTON_WARNING);
    }
    LogManager::instance()->log(
        QStringLiteral("[ AppStateManager.cpp ] - removed virtual copy %1")
            .arg(photon::photo::displayName(id)));
    removed = true;
  }
  if (removed) emit editsUpdated();
}

int AppStateManager::removeFromLibrary(const QStringList& paths) {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
  const QString library = QDir(libraryFolder()).canonicalPath() + QLatin1Char('/');
  QStringList copies;
  int removed = 0;
  for (const QString& id : paths) {
    if (photon::photo::copyIndex(id) > 0) {
      copies << id;
      continue;
    }
    const QFileInfo info(id);
    if (!info.canonicalFilePath().startsWith(library)) {
      LogManager::instance()->log(
          QStringLiteral("[ AppStateManager.cpp ] - not in the library, kept: %1").arg(id), PHOTON_WARNING);
      continue;
    }
    if (m_currentImage == id || photon::photo::filePath(m_currentImage) == id) setCurrentImage(QString());
    if (!QFile::remove(id)) {
      LogManager::instance()->log(
          QStringLiteral("[ AppStateManager.cpp ] - cannot remove %1").arg(id), PHOTON_WARNING);
      continue;
    }
    // Sidecars and caches named after the file (edits, virtual copies,
    // ratings, previews, camera looks, AI denoise), and the thumbnail.
    const QString album = info.absolutePath();
    const QString prefix = info.fileName() + QLatin1Char('.');
    QDirIterator it(album + QStringLiteral("/.PhotonData"), QDir::Files | QDir::Hidden,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
      it.next();
      if (it.fileName().startsWith(prefix)) QFile::remove(it.filePath());
    }
    QFile::remove(album + QStringLiteral("/.PhotonData/cache/thumbnails/") +
                  QString::fromLatin1(QCryptographicHash::hash(info.fileName().toUtf8(),
                                                               QCryptographicHash::Md5)
                                          .toHex()) +
                  QStringLiteral(".jpg"));
    // An album left with only Photon's data goes too (not one with other files or folders, e.g. Export).
    const QStringList left = QDir(album).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot);
    if (left.isEmpty()) QDir(album).removeRecursively();
    LogManager::instance()->log(
        QStringLiteral("[ AppStateManager.cpp ] - removed from the library: %1").arg(id));
    ++removed;
  }
  QStringList selection = m_selectedImages;
  for (const QString& id : paths) selection.removeAll(id);
  if (selection != m_selectedImages) {
    m_selectedImages = selection;
    emit selectedImagesChanged();
  }
  removeVirtualCopies(copies);
  // Removed photos (and their virtual copies) leave every album.
  const QString root = libraryFolder();
  const QStringList relative = relativeIds(root, paths);
  QList<photon::albums::Album> albums = photon::albums::load(root);
  bool pruned = false;
  for (photon::albums::Album& a : albums) {
    const qsizetype before = a.photos.size();
    a.photos.removeIf([&relative](const QString& p) {
      for (const QString& r : relative)
        if (p == r || p.startsWith(r + QStringLiteral(".vc"))) return true;
      return false;
    });
    pruned = pruned || a.photos.size() != before;
  }
  if (pruned && photon::albums::save(root, albums)) emit albumsChanged();
  if (removed > 0) emit editsUpdated();
  return removed + int(copies.size());
#else
  Q_UNUSED(paths);
  return 0;
#endif
}

QString AppStateManager::photoName(const QString& path) const {
  return photon::photo::displayName(path);
}

bool AppStateManager::isVirtualCopy(const QString& path) const {
  return photon::photo::copyIndex(path) > 0;
}
