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

#include <algorithm>
#include <QCoreApplication>
#include <QFile>
#include <QPointer>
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
}  // namespace

QVariantList FileScanner::scanForRawFiles(const QString& folderPath) const {
  return scan(folderPath, m_supportedExtensions);
}

void FileScanner::scanAsync(const QString& folderPath) {
  // One scan at a time: a burst of refreshes queues instead of piling up.
  static QThreadPool* pool = [] {
    auto* p = new QThreadPool(QCoreApplication::instance());
    p->setMaxThreadCount(1);
    return p;
  }();
  const quint64 id = ++m_scanId;
  QPointer<FileScanner> self(this);
  pool->start([self, id, folderPath, extensions = m_supportedExtensions]() {
    const QVariantList files = scan(folderPath, extensions);
    QMetaObject::invokeMethod(QCoreApplication::instance(), [self, id, folderPath, files]() {
      if (self && id == self->m_scanId) emit self->scanFinished(folderPath, files);
    });
  });
}

QVariantList FileScanner::scan(const QString& folderPath, const QStringList& extensions) {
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

    for (const int n : copies) {
      const QString id = photon::photo::copyId(fileInfo.absoluteFilePath(), n);
      QVariantMap fileMap;
      fileMap["path"] = id;
      fileMap["name"] = photon::photo::displayName(id);
      fileMap["copyIndex"] = n;
      fileMap["size"] = fileInfo.size();
      fileMap["modified"] = fileInfo.lastModified();
      fileMap["extension"] = fileInfo.suffix().toLower();
      fileMap["rating"] = readRating(id, ratingFiles, sidecars);
      rawFiles.append(fileMap);
    }
  }

  return rawFiles;
}
