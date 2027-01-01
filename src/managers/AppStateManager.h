#pragma once

#include "../engine/DeviceMemory.h"

#include <functional>

#include <QDir>
#include <QJsonObject>
#include <QJSEngine>
#include <QMutex>
#include <QObject>
#include <QQmlEngine>
#include <QSettings>
#include <QStandardPaths>
#include <QString>
#include <QStringList>
#include <QVariantMap>

/**
 * @brief Manages application state and persistent settings.
 */
class AppStateManager : public QObject {
  Q_OBJECT
  Q_PROPERTY(ViewState currentView READ currentView WRITE setCurrentView NOTIFY
                 currentViewChanged)
  Q_PROPERTY(QString currentFolder READ currentFolder WRITE setCurrentFolder
                 NOTIFY currentFolderChanged)
  // What the Library lists instead of currentFolder: "library" (every photo
  // in libraryFolder()), "album:<id>" (one of the library's albums), or ""
  // (currentFolder). Set by openCollection, cleared by setCurrentFolder.
  Q_PROPERTY(QString currentCollection READ currentCollection NOTIFY
                 currentCollectionChanged)
  Q_PROPERTY(QString currentImage READ currentImage WRITE setCurrentImage NOTIFY
                 currentImageChanged)
  Q_PROPERTY(QStringList selectedImages READ selectedImages NOTIFY
                 selectedImagesChanged)
  Q_PROPERTY(
      int selectionCount READ selectionCount NOTIFY selectedImagesChanged)
  Q_PROPERTY(QString lastOpenedFolder READ lastOpenedFolder NOTIFY
                 lastOpenedFolderChanged)
  Q_PROPERTY(
      bool hasLastSession READ hasLastSession NOTIFY hasLastSessionChanged)
  Q_PROPERTY(QString lastSessionFolder READ lastSessionFolder NOTIFY hasLastSessionChanged)
  Q_PROPERTY(QString preferredGpu READ preferredGpu WRITE setPreferredGpu NOTIFY
                 preferredGpuChanged)
  Q_PROPERTY(
      QStringList availableGpus READ availableGpus NOTIFY availableGpusChanged)
  Q_PROPERTY(bool isDarkMode READ isDarkMode WRITE setIsDarkMode NOTIFY
                 isDarkModeChanged)
  Q_PROPERTY(QString accentColor READ accentColor WRITE setAccentColor NOTIFY
                 accentColorChanged)
  Q_PROPERTY(QString logLocation READ logLocation WRITE setLogLocation NOTIFY
                 logLocationChanged)
  Q_PROPERTY(bool previewDenoiseFull READ previewDenoiseFull WRITE
                 setPreviewDenoiseFull NOTIFY previewDenoiseFullChanged)
  // Denoise engine for every photo: "ai" (default; Classic fallback when a
  // photo is not supported) or "classic".
  Q_PROPERTY(QString denoiseEngine READ denoiseEngine WRITE setDenoiseEngine
                 NOTIFY denoiseEngineChanged)
  // Device for AI denoise: "Auto", "CPU" or a GPU name from aiDenoiseDevices.
  Q_PROPERTY(QString aiDenoiseDevice READ aiDenoiseDevice WRITE
                 setAiDenoiseDevice NOTIFY aiDenoiseDeviceChanged)
  Q_PROPERTY(QStringList aiDenoiseDevices READ aiDenoiseDevices NOTIFY
                 availableGpusChanged)
  Q_PROPERTY(bool aiDenoiseAvailable READ aiDenoiseAvailable CONSTANT)
  Q_PROPERTY(
      QString logLevel READ logLevel WRITE setLogLevel NOTIFY logLevelChanged)
  Q_PROPERTY(int scanIntervalSeconds READ scanIntervalSeconds WRITE
                 setScanIntervalSeconds NOTIFY scanIntervalSecondsChanged)
  // Library photos per row (0 = as many 440 px cells as fit).
  Q_PROPERTY(int libraryColumns READ libraryColumns WRITE setLibraryColumns
                 NOTIFY libraryColumnsChanged)
  // Library and filmstrip order (0 name, 1 import / file date, 2 rating, 3 shot date), kept.
  Q_PROPERTY(int librarySort READ librarySort WRITE setLibrarySort NOTIFY librarySortChanged)
  Q_PROPERTY(bool librarySortAscending READ librarySortAscending WRITE setLibrarySortAscending
                 NOTIFY librarySortChanged)
  // An Android / iOS device whose shorter screen side is at least 600 logical
  // px (Android's sw600dp): it takes the phone UI, with sliders by default.
  Q_PROPERTY(bool tablet READ tablet CONSTANT)
  // The system asks for less motion (see Motion.h): the UI's transitions are off.
  Q_PROPERTY(bool reduceMotion READ reduceMotion NOTIFY reduceMotionChanged)
  // Phone Adjust: the ruler (true, default; false on tablets) or the full slider lists.
  // The albums home lists the library by shot day instead of import day, kept.
  Q_PROPERTY(bool libraryByDate READ libraryByDate WRITE setLibraryByDate NOTIFY libraryByDateChanged)
  Q_PROPERTY(bool phoneRuler READ phoneRuler WRITE setPhoneRuler NOTIFY phoneRulerChanged)
  Q_PROPERTY(bool haptics READ haptics WRITE setHaptics NOTIFY hapticsChanged)
  // The home-screen icon ("dark-p", see AppIcon.h); phones and tablets only.
  Q_PROPERTY(QString appIcon READ appIcon WRITE setAppIcon NOTIFY appIconChanged)
  Q_PROPERTY(bool appIconSupported READ appIconSupported CONSTANT)
  // Less than 4 GB of memory: the AI masks use their small models.
  Q_PROPERTY(bool lowMemoryDevice READ lowMemoryDevice CONSTANT)
  Q_PROPERTY(QString version READ version CONSTANT)

 public:
  enum class ViewState { Welcome, Library, Develop, Settings };
  Q_ENUM(ViewState)

  explicit AppStateManager(const QString& appName = "Photon",
                           QObject* parent = nullptr);
  ~AppStateManager() override;

  // Singleton accessor
  static AppStateManager* instance(const QString& appName = "Photon");
  // Shows `message` as an error toast; safe from any thread, and a no-op
  // before the app state exists (tests, command-line tools).
  static void reportError(const QString& message);

  // QML singleton factory
  static QObject* createQmlInstance(QQmlEngine* engine,
                                    QJSEngine* scriptEngine);

  // Getters
  ViewState currentView() const { return m_currentView; }
  QString currentFolder() const { return m_currentFolder; }
  QString currentCollection() const { return m_currentCollection; }
  QString currentImage() const { return m_currentImage; }
  QStringList selectedImages() const { return m_selectedImages; }
  int selectionCount() const { return m_selectedImages.size(); }
  QString lastOpenedFolder() const { return m_lastOpenedFolder; }
  bool hasLastSession() const { return !m_lastOpenedFolder.isEmpty(); }
  QString lastSessionFolder() const { return m_lastOpenedFolder; }
  QString preferredGpu() const { return m_preferredGpu; }
  QStringList availableGpus() const { return m_availableGpus; }
  bool isDarkMode() const { return m_isDarkMode; }
  QString accentColor() const { return m_accentColor; }
  bool previewDenoiseFull() const { return m_previewDenoiseFull; }
  QString denoiseEngine() const { return m_denoiseEngine; }
  QString aiDenoiseDevice() const { return m_aiDenoiseDevice; }
  QStringList aiDenoiseDevices() const;
  bool aiDenoiseAvailable() const;
  QString logLocation() const;
  QString logLevel() const;
  int scanIntervalSeconds() const { return m_scanIntervalSeconds; }
  int libraryColumns() const { return m_libraryColumns; }
  int librarySort() const { return m_librarySort; }
  bool librarySortAscending() const { return m_librarySortAscending; }
  bool phoneRuler() const { return m_phoneRuler; }
  bool libraryByDate() const { return m_libraryByDate; }
  void setLibraryByDate(bool byDate);
  bool tablet() const;
  bool reduceMotion() const { return m_reduceMotion; }
  bool lowMemoryDevice() const { return photon::lowMemoryDevice(); }
  // A light haptic tick and a firmer bump on the default (phones; nothing on
  // the desktop). Off with the Haptics setting.
  Q_INVOKABLE void hapticTick() const;
  Q_INVOKABLE void hapticDetent() const;
  bool haptics() const { return m_haptics; }
  void setHaptics(bool on);
  QString appIcon() const { return m_appIcon; }
  void setAppIcon(const QString& id);
  bool appIconSupported() const;
  void setPhoneRuler(bool ruler);
  QString version() const;

  // Settings operations
  Q_INVOKABLE void loadSettings();
  Q_INVOKABLE void saveSettings();
  Q_INVOKABLE void clearLastSession();
  Q_INVOKABLE QVariantMap continueSession();
  // A new folder `name` inside `parent` (a path or file:// URL) for the remote
  // folder picker: its path, or "" (and an error toast) when the name is not a
  // plain folder name or it cannot be created.
  Q_INVOKABLE QString createFolder(const QString& parent, const QString& name);
  // Where imported photos go: <app data>/Library, one album folder per day.
  // On Android this is the only place Photon reads photos from.
  Q_INVOKABLE QString libraryFolder() const;
  // The library's albums for the phone home, newest first: {path, name,
  // count (photos), cover (first photo by name, "" when empty)}.
  Q_INVOKABLE QVariantList libraryAlbums() const;
  // Copies `urls` (content:// from Android's file picker, or file:// URLs)
  // into today's album on a worker thread, never replacing a file ("name (2)"),
  // and lists them in the library album `albumId` too when one is given.
  // Emits importProgress per photo, then importFinished.
  Q_INVOKABLE void importPhotos(const QList<QUrl>& urls, const QString& albumId = QString());
  // iOS: the system photo picker, then importPhotos (no-op elsewhere).
  Q_INVOKABLE void importFromPhotoLibrary(const QString& albumId = QString());

  // The library's albums (LibraryAlbums.h), in creation order: {id, name,
  // count, cover}; photos no longer in the library are not counted.
  Q_INVOKABLE QVariantList userAlbums() const;
  Q_INVOKABLE QString albumName(const QString& id) const;
  // A new, empty album; returns its id ("" when the name is blank).
  Q_INVOKABLE QString createAlbum(const QString& name);
  Q_INVOKABLE void renameAlbum(const QString& id, const QString& name);
  // Deletes the album only: its photos stay in the library.
  Q_INVOKABLE void deleteAlbum(const QString& id);
  // `paths` are photo ids inside libraryFolder() (others are ignored).
  Q_INVOKABLE void addToAlbum(const QString& id, const QStringList& paths);
  Q_INVOKABLE void removeFromAlbum(const QString& id, const QStringList& paths);
  Q_INVOKABLE void moveToAlbum(const QString& fromId, const QString& toId,
                               const QStringList& paths);
  // Lists "library", "album:<id>" or "date:<yyyy-MM-dd>" (the library's
  // photos shot that day) in the Library (see currentCollection).
  Q_INVOKABLE void openCollection(const QString& collection);
  // The folders to scan for the current collection, and (albums, days) the
  // photo ids to keep from them; empty `collectionPhotos` keeps every photo.
  Q_INVOKABLE QStringList collectionFolders() const;
  Q_INVOKABLE QStringList collectionPhotos() const;
  // Deletes the workspace's generated data (.PhotonData/cache: thumbnails,
  // library previews, camera looks; .PhotonData/denoise: AI products), never
  // edits or ratings. Everything is rebuilt on demand. Emits cacheCleared.
  Q_INVOKABLE void clearCache();

  // Selection operations
  Q_INVOKABLE void toggleSelection(const QString& path);
  Q_INVOKABLE void selectRange(const QString& path,
                               const QStringList& allPaths);
  Q_INVOKABLE void selectAll(const QStringList& allPaths);
  Q_INVOKABLE void clearSelection();
  Q_INVOKABLE bool isSelected(const QString& path) const;
  Q_INVOKABLE void setRatingForSelected(int rating);
  Q_INVOKABLE QVariantMap loadSettingsForImage(const QString& path) const;
  Q_INVOKABLE void applySettingsForSelected(const QVariantMap& settings,
                                            const QString& excludePath);
  Q_INVOKABLE void rotateSelectedRight(const QString& excludePath);
  Q_INVOKABLE void rotateSelectedLeft(const QString& excludePath);
  Q_INVOKABLE void flipSelectedHorizontal(const QString& excludePath);
  Q_INVOKABLE void flipSelectedVertical(const QString& excludePath);

  // Virtual copies (see engine/PhotoId.h): a new library entry for the same
  // file, starting from `path`'s edits. Returns the copy's id.
  Q_INVOKABLE QString createVirtualCopy(const QString& path);
  // Deletes the copies among `paths` (their edits, rating and preview);
  // originals are ignored.
  Q_INVOKABLE void removeVirtualCopies(const QStringList& paths);
  // Phones: deletes Photon's copies of the photos (the library holds copies;
  // the originals in Photos / the gallery stay) with their edits and caches.
  // Virtual copies in the list are removed as copies. Only acts inside
  // libraryFolder(). Returns how many were removed.
  Q_INVOKABLE int removeFromLibrary(const QStringList& paths);
  Q_INVOKABLE QString photoName(const QString& path) const;
  Q_INVOKABLE bool isVirtualCopy(const QString& path) const;

 public slots:
  void setCurrentView(ViewState view);
  void setCurrentFolder(const QString& folder);
  void setCurrentImage(const QString& image);
  void setPreferredGpu(const QString& gpu);
  void setIsDarkMode(bool dark);
  void setAccentColor(const QString& color);
  void setPreviewDenoiseFull(bool full);
  void setDenoiseEngine(const QString& engine);
  void setAiDenoiseDevice(const QString& device);
  void setLogLocation(const QString& location);
  void setLogLevel(const QString& level);
  void setScanIntervalSeconds(int seconds);
  void setLibraryColumns(int columns);
  void setLibrarySort(int sort);
  void setLibrarySortAscending(bool ascending);

 signals:
  void cacheCleared(const QVariantMap& result);  // {success, message}
  void importProgress(int done, int total);
  void importFinished(const QString& folder, int imported, int failed);
  void errorReported(const QString& message);
  void currentViewChanged();
  void currentFolderChanged();
  void currentCollectionChanged();
  void albumsChanged();
  void currentImageChanged();
  void selectedImagesChanged();
  void lastOpenedFolderChanged();
  void ratingUpdated();
  void editsUpdated();
  void hasLastSessionChanged();
  void preferredGpuChanged();
  void availableGpusChanged();
  void isDarkModeChanged();
  void accentColorChanged();
  void previewDenoiseFullChanged();
  void denoiseEngineChanged();
  void aiDenoiseDeviceChanged();
  void logLocationChanged();
  void logLevelChanged();
  void scanIntervalSecondsChanged();
  void libraryColumnsChanged();
  void librarySortChanged();
  void phoneRulerChanged();
  void libraryByDateChanged();
  void hapticsChanged();
  void reduceMotionChanged();
  void appIconChanged();

 private:
  void detectGpus();
  // Applies `change` to the current edit state of every selected photo but
  // `excludePath` (the one open in the editor, which saves its own).
  void updateSelected(const QString& excludePath,
                      const std::function<bool(QJsonObject&)>& change);

  static AppStateManager* s_instance;

  ViewState m_currentView = ViewState::Welcome;
  QString m_currentFolder;
  QString m_currentCollection;
  QString m_currentImage;
  QStringList m_selectedImages;
  QString m_lastOpenedFolder;
  QString m_preferredGpu = "Auto";
  QStringList m_availableGpus;
  bool m_isDarkMode = true;
  QString m_accentColor = "#3b82f6";  // Default Blue
  bool m_previewDenoiseFull = false;
  QString m_denoiseEngine = QStringLiteral("ai");
  QString m_aiDenoiseDevice = QStringLiteral("Auto");
  int m_scanIntervalSeconds = 10;
  int m_libraryColumns = 0;
  int m_librarySort = 0;
  bool m_librarySortAscending = true;
  bool m_phoneRuler = true;
  bool m_libraryByDate = false;
  bool m_haptics = true;
  bool m_reduceMotion = false;
  QString m_appIcon;  // the system's, read at start

  QSettings m_settings;
  mutable QMutex m_mutex;

  static constexpr const char* KEY_LAST_FOLDER = "workspace/lastOpenedFolder";
  static constexpr const char* KEY_PREFERRED_GPU = "performance/preferredGpu";
  static constexpr const char* KEY_DARK_MODE = "ui/darkMode";
  static constexpr const char* KEY_ACCENT_COLOR = "ui/accentColor";
  static constexpr const char* KEY_DENOISE_ENGINE = "denoise/engine";
  static constexpr const char* KEY_AI_DENOISE_DEVICE = "denoise/aiDevice";
  static constexpr const char* KEY_PREVIEW_DENOISE_FULL =
      "performance/previewDenoiseFull";
  static constexpr const char* KEY_SCAN_INTERVAL =
      "library/scanIntervalSeconds";
  static constexpr const char* KEY_LIBRARY_COLUMNS = "library/columns";
  static constexpr const char* KEY_LIBRARY_SORT = "library/sort";
  static constexpr const char* KEY_LIBRARY_SORT_ASCENDING = "library/sortAscending";
  static constexpr const char* KEY_LIBRARY_BY_DATE = "library/byDate";
  static constexpr const char* KEY_PHONE_RULER = "phone/ruler";
  static constexpr const char* KEY_HAPTICS = "phone/haptics";

 public:
  static constexpr int kMaxLibraryColumns = 10;

 private:
};
