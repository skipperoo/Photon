#pragma once

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QString>

#include "AppStateManager.h"
#include "LogManager.h"

namespace photon::editstack {

// <photo folder>/.PhotonData/edits/<file name>.json
inline QString sidecarPath(const QString& imagePath) {
  if (imagePath.isEmpty()) return QString();
  const QFileInfo fi(imagePath);
  return QDir::toNativeSeparators(fi.absolutePath() +
                                  QStringLiteral("/.PhotonData/edits/") +
                                  fi.fileName() + QStringLiteral(".json"));
}

enum class LoadStatus {
  Missing,     // no sidecar: the photo has no edits yet
  Ok,          // entries holds the sidecar
  Damaged,     // not a JSON array: moved aside, the photo starts fresh
  Unreadable,  // exists but cannot be opened: leave it, do not write
};

struct Loaded {
  LoadStatus status = LoadStatus::Missing;
  QJsonArray entries;
};

// Reads a photo's sidecar. A damaged one (a crash mid-write in older
// builds, a bad hand edit) is renamed to <name>.json.<time>.bad so nothing
// writes over it, logged, and reported to the UI.
inline Loaded load(const QString& imagePath) {
  Loaded out;
  const QString path = sidecarPath(imagePath);
  if (path.isEmpty() || !QFileInfo::exists(path)) return out;
  QFile file(path);
  if (!file.open(QIODevice::ReadOnly)) {
    out.status = LoadStatus::Unreadable;
    LogManager::instance()->log(
        QStringLiteral("[ EditStack.h ] - cannot read edits file %1: %2")
            .arg(path, file.errorString()),
        PHOTON_ERROR);
    return out;
  }
  QJsonParseError error;
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &error);
  file.close();
  if (error.error == QJsonParseError::NoError && doc.isArray()) {
    out.status = LoadStatus::Ok;
    out.entries = doc.array();
    return out;
  }
  const QString aside =
      path + QLatin1Char('.') +
      QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss")) +
      QStringLiteral(".bad");
  if (!QFile::rename(path, aside)) {
    // Another reader moved it first: the photo now has no sidecar.
    if (!QFileInfo::exists(path)) return out;
    out.status = LoadStatus::Unreadable;
    LogManager::instance()->log(
        QStringLiteral("[ EditStack.h ] - damaged edits file %1 could not be "
                       "moved aside")
            .arg(path),
        PHOTON_ERROR);
    return out;
  }
  out.status = LoadStatus::Damaged;
  LogManager::instance()->log(
      QStringLiteral("[ EditStack.h ] - damaged edits file %1 (%2), moved to %3")
          .arg(path,
               error.error == QJsonParseError::NoError ? QStringLiteral("not a list")
                                                       : error.errorString(),
               aside),
      PHOTON_ERROR);
  AppStateManager::reportError(
      QStringLiteral("The edits of %1 were damaged and could not be read. "
                     "The file was kept as %2.")
          .arg(QFileInfo(imagePath).fileName(), QFileInfo(aside).fileName()));
  return out;
}

// Writes a photo's sidecar atomically: the old file stays intact until the
// new one is complete (a crash or full disk never leaves it half written).
inline bool save(const QString& imagePath, const QJsonArray& entries) {
  const QString path = sidecarPath(imagePath);
  if (path.isEmpty() || !QDir().mkpath(QFileInfo(path).absolutePath()))
    return false;
  QSaveFile file(path);
  const QByteArray data = QJsonDocument(entries).toJson();
  if (!file.open(QIODevice::WriteOnly) || file.write(data) != data.size() ||
      !file.commit()) {
    LogManager::instance()->log(
        QStringLiteral("[ EditStack.h ] - cannot write edits file %1: %2")
            .arg(path, file.errorString()),
        PHOTON_ERROR);
    return false;
  }
  return true;
}

// Edit sidecars (.PhotonData/edits/<file>.json) are an array of edit states
// (the history), optionally followed by a marker {"__index": i} (which may
// also carry a legacy "rating") that selects the current state. This mirrors
// RawEngine::loadEdits(): readers must use the selected state, never blindly
// the last array element (that is the marker whenever the history was used).

inline bool isMarker(const QJsonObject& entry) {
  return entry.contains(QStringLiteral("__index"));
}

// Index in `arr` of the current state, or -1 when there is no state.
inline int currentIndex(const QJsonArray& arr) {
  if (arr.isEmpty()) return -1;
  const QJsonObject last = arr.last().toObject();
  if (!isMarker(last)) return int(arr.size()) - 1;
  const int states = int(arr.size()) - 1;  // entries before the marker
  if (states <= 0) return -1;
  const int index = last.value(QStringLiteral("__index")).toInt(-1);
  return (index >= 0 && index < states) ? index : states - 1;
}

// The current edit state (empty when the sidecar has none).
inline QJsonObject currentState(const QJsonArray& arr) {
  const int i = currentIndex(arr);
  return i >= 0 ? arr.at(i).toObject() : QJsonObject();
}

// The current state without history metadata (__step, __delta, ...), for
// copying settings to other photos.
inline QJsonObject currentSettings(const QJsonArray& arr) {
  QJsonObject state = currentState(arr);
  for (const QString& key : state.keys()) {
    if (key.startsWith(QStringLiteral("__"))) state.remove(key);
  }
  return state;
}

// Replace the current state in place, keeping the history and the marker.
inline void replaceCurrentState(QJsonArray& arr, const QJsonObject& state) {
  const int i = currentIndex(arr);
  if (i < 0) {
    // No state yet: insert it before a lone marker, or as the only entry.
    if (!arr.isEmpty() && isMarker(arr.last().toObject())) {
      arr.insert(arr.size() - 1, state);
      QJsonObject marker = arr.last().toObject();
      marker[QStringLiteral("__index")] = 0;
      arr.replace(arr.size() - 1, marker);
    } else {
      arr.append(state);
    }
    return;
  }
  arr.replace(i, state);
}

}  // namespace photon::editstack
