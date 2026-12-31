#include "FileScanner.h"

#include <QDateTime>
#include <QString>
#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include "EditStack.h"
#include "LogManager.h"
#include "../engine/ImageDecoder.h"
#include "../engine/PhotoId.h"

#include <libraw/libraw.h>

#include <algorithm>
#include <memory>
#include <QCoreApplication>
#include <QFile>
#include <QPointer>
#include <QSaveFile>
#include <QSet>
#include <QThreadPool>

FileScanner::FileScanner(QObject* parent) : QObject(parent) {
  // Initialize supported RAW and rendered (JPEG/TIFF) file extensions
  m_supportedExtensions = photon::ImageDecoder::rawExtensions();
  m_supportedExtensions += photon::ImageDecoder::bitmapExtensions();
}

namespace {
// Ratings live in their own per-photo file; fall back to the legacy rating
// stored in the edit sidecar (older builds). `id` is a library id;
// `ratingFiles` / `sidecars` list the folder's .PhotonData/ratings and
// .PhotonData/edits, so only files that exist are opened (each open is a
// round trip on a network mount).
int readRating(const QString& id, const QSet<QString>& ratingFiles,
               const QSet<QString>& sidecars) {
  const QFileInfo idInfo(id);
  const QString name = idInfo.fileName() + QStringLiteral(".json");
  if (ratingFiles.contains(name)) {
    QFile ratingFile(QDir::toNativeSeparators(idInfo.absolutePath() + "/.PhotonData/ratings/" + name));
    if (ratingFile.open(QIODevice::ReadOnly))
      return QJsonDocument::fromJson(ratingFile.readAll()).object().value("rating").toInt(0);
  }
  if (!sidecars.contains(QFileInfo(photon::editstack::sidecarPath(id)).fileName())) return 0;
  const QJsonArray arr = photon::editstack::load(id).entries;
  if (arr.isEmpty()) return 0;
  const QJsonObject lastState = arr.last().toObject();
  if (lastState.contains("rating")) return lastState["rating"].toInt();
  // Old sidecars keep the rating in the current state, behind the trailing
  // {"__index": N} marker.
  const int index = lastState.value("__index").toInt(-1);
  if (index >= 0 && index < arr.size() - 1) {
    const QJsonObject state = arr[index].toObject();
    if (state.contains("rating")) return state["rating"].toInt();
  }
  return 0;
}
// Capture time: LibRaw's for RAW files (headers only), EXIF DateTimeOriginal
// for JPEG / TIFF / HEIC; invalid when the file has none.
QDateTime readShotTime(const QFileInfo& file) {
  const QString ext = file.suffix().toLower();
  if (photon::ImageDecoder::rawExtensions().contains(ext)) {
    // On the heap: LibRaw is too big for a worker thread's stack (512 KB on iOS).
    const auto lr = std::make_unique<LibRaw>();
    // The timestamp is parsed with the metadata, also for files LibRaw
    // cannot decode (JPEG XL DNGs).
    lr->open_file(file.absoluteFilePath().toLocal8Bit().constData());
    const time_t t = lr->imgdata.other.timestamp;
    return t > 0 ? QDateTime::fromSecsSinceEpoch(qint64(t)) : QDateTime();
  }
  const QString stamp = photon::ImageDecoder::readMetadata(file.absoluteFilePath())
                            .value(QStringLiteral("timestamp")).toString();
  return QDateTime::fromString(stamp, QStringLiteral("yyyy-MM-dd HH:mm:ss"));
}

// The folder's capture times, by file name, for files whose size and time
// still match: {"name": [size, modified ms, shot ms or 0]}.
QJsonObject loadShotCache(const QString& path) {
  QFile f(path);
  if (!f.open(QIODevice::ReadOnly)) return {};
  return QJsonDocument::fromJson(f.readAll()).object();
}
}  // namespace

QDateTime FileScanner::shotTime(const QString& file) {
  return readShotTime(QFileInfo(file));
}

QVariantList FileScanner::scanForRawFiles(const QString& folderPath) const {
  return scan(folderPath, m_supportedExtensions);
}

namespace {
// One scan at a time: a burst of refreshes queues instead of piling up.
QThreadPool* scanPool() {
  static QThreadPool* pool = [] {
    auto* p = new QThreadPool(QCoreApplication::instance());
    p->setMaxThreadCount(1);
    p->setStackSize(4 * 1024 * 1024);  // as the global pool (main.cpp): iOS threads get 512 KB
    return p;
  }();
  return pool;
}
}  // namespace

void FileScanner::scanAsync(const QString& folderPath, bool shotDates) {
  scanCollectionAsync(folderPath, {folderPath}, {}, shotDates);
}

void FileScanner::scanCollectionAsync(const QString& key, const QStringList& folders,
                                      const QStringList& only, bool shotDates) {
  const quint64 id = ++m_scanId;
  QPointer<FileScanner> self(this);
  scanPool()->start([self, id, key, folders, only, shotDates, extensions = m_supportedExtensions]() {
    const QSet<QString> keep(only.cbegin(), only.cend());
    QVariantList files;
    for (const QString& folder : folders) {
      for (const QVariant& f : scan(folder, extensions, shotDates))
        if (keep.isEmpty() || keep.contains(f.toMap().value(QStringLiteral("path")).toString()))
          files << f;
    }
    QMetaObject::invokeMethod(QCoreApplication::instance(), [self, id, key, files]() {
      if (self && id == self->m_scanId) emit self->scanFinished(key, files);
    });
  });
}

QVariantList FileScanner::scan(const QString& folderPath, const QStringList& extensions,
                               bool shotDates) {
  QVariantList rawFiles;

  QDir dir(folderPath);
  if (!dir.exists()) {
    photon::LogManager::instance()->log(
      QString("Folder %1 does not exists").arg(folderPath)
    );
    return rawFiles;
  }

  // Get all files in the directory
  QFileInfoList fileInfoList =
      dir.entryInfoList(QDir::Files | QDir::NoDotAndDotDot,
                        QDir::Time);  // Sort by modification time

  // Virtual copies: one ".PhotonData/edits/<file>.vc<N>.json" per copy.
  const QStringList allSidecars =
      QDir(dir.absoluteFilePath(QStringLiteral(".PhotonData/edits")))
          .entryList({QStringLiteral("*.json")}, QDir::Files);
  const QStringList copySidecars = allSidecars.filter(QStringLiteral(".vc"));
  const QSet<QString> sidecars(allSidecars.cbegin(), allSidecars.cend());
  const QStringList ratingList =
      QDir(dir.absoluteFilePath(QStringLiteral(".PhotonData/ratings")))
          .entryList({QStringLiteral("*.json")}, QDir::Files);
  const QSet<QString> ratingFiles(ratingList.cbegin(), ratingList.cend());

  // An import-day folder (the phones' library): its date is the import date.
  const QDate folderDate = QDate::fromString(dir.dirName(), Qt::ISODate);
  const QString shotCachePath =
      dir.absoluteFilePath(QStringLiteral(".PhotonData/cache/shot-dates.json"));
  QJsonObject shotCache = shotDates ? loadShotCache(shotCachePath) : QJsonObject();
  bool shotCacheChanged = false;

  for (const QFileInfo& fileInfo : fileInfoList) {
    if (!extensions.contains(fileInfo.suffix().toLower())) continue;
    QList<int> copies;
    const QString prefix = fileInfo.fileName() + QStringLiteral(".vc");
    for (const QString& sidecar : copySidecars) {
      if (!sidecar.startsWith(prefix)) continue;
      const QString id = fileInfo.absoluteFilePath() + QLatin1Char('.') +
                         sidecar.mid(fileInfo.fileName().size() + 1).chopped(5);
      if (photon::photo::filePath(id) == fileInfo.absoluteFilePath())
        copies << photon::photo::copyIndex(id);
    }
    std::sort(copies.begin(), copies.end());
    copies.prepend(0);  // the original

    const QDateTime modified = fileInfo.lastModified();
    const QDateTime imported = folderDate.isValid() ? QDateTime(folderDate, modified.time()) : modified;
    QDateTime shot;
    if (shotDates) {
      const QJsonArray cached = shotCache.value(fileInfo.fileName()).toArray();
      if (cached.size() == 3 && cached.at(0).toInteger() == fileInfo.size() &&
          cached.at(1).toInteger() == modified.toMSecsSinceEpoch()) {
        const qint64 ms = cached.at(2).toInteger();
        shot = ms > 0 ? QDateTime::fromMSecsSinceEpoch(ms) : QDateTime();
      } else {
        shot = readShotTime(fileInfo);
        shotCache.insert(fileInfo.fileName(),
                         QJsonArray{fileInfo.size(), modified.toMSecsSinceEpoch(),
                                    shot.isValid() ? shot.toMSecsSinceEpoch() : 0});
        shotCacheChanged = true;
      }
      if (!shot.isValid()) shot = modified;
    }

    for (const int n : copies) {
      const QString id = photon::photo::copyId(fileInfo.absoluteFilePath(), n);
      QVariantMap fileMap;
      fileMap["path"] = id;
      fileMap["name"] = photon::photo::displayName(id);
      fileMap["copyIndex"] = n;
      fileMap["size"] = fileInfo.size();
      fileMap["modified"] = modified;
      fileMap["imported"] = imported;
      if (shotDates) fileMap["shot"] = shot;
      fileMap["extension"] = fileInfo.suffix().toLower();
      fileMap["rating"] = readRating(id, ratingFiles, sidecars);
      rawFiles.append(fileMap);
    }
  }

  if (shotCacheChanged) {
    QDir().mkpath(QFileInfo(shotCachePath).absolutePath());
    QSaveFile out(shotCachePath);
    if (out.open(QIODevice::WriteOnly)) {
      out.write(QJsonDocument(shotCache).toJson(QJsonDocument::Compact));
      out.commit();
    }
  }
  return rawFiles;
}
