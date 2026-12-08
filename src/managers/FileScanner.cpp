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
#include <QFile>

FileScanner::FileScanner(QObject* parent) : QObject(parent) {
  // Initialize supported RAW and rendered (JPEG/TIFF) file extensions
  m_supportedExtensions = photon::ImageDecoder::rawExtensions();
  m_supportedExtensions += photon::ImageDecoder::bitmapExtensions();
}

namespace {
// Ratings live in their own per-photo file; fall back to the legacy rating
// stored in the edit sidecar (older builds). `id` is a library id.
int readRating(const QString& id) {
  const QFileInfo idInfo(id);
  QFile ratingFile(QDir::toNativeSeparators(idInfo.absolutePath() + "/.PhotonData/ratings/" +
                                            idInfo.fileName() + ".json"));
  if (ratingFile.open(QIODevice::ReadOnly))
    return QJsonDocument::fromJson(ratingFile.readAll()).object().value("rating").toInt(0);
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
  const QStringList copySidecars =
      QDir(dir.absoluteFilePath(QStringLiteral(".PhotonData/edits")))
          .entryList({QStringLiteral("*.vc*.json")}, QDir::Files);

  for (const QFileInfo& fileInfo : fileInfoList) {
    if (!isSupportedFile(fileInfo)) continue;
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
      fileMap["rating"] = readRating(id);
      rawFiles.append(fileMap);
    }
  }

  return rawFiles;
}

bool FileScanner::isSupportedFile(const QFileInfo& fileInfo) const {
  QString extension = fileInfo.suffix().toLower();
  return m_supportedExtensions.contains(extension);
}
