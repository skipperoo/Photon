#pragma once

// The library's own albums (phones and tablets): named lists of photos kept in
// <library>/.PhotonData/albums.json. Photos stay in their import-day folder;
// an album only lists them, by id relative to the library ("2026-12-26/IMG_1.DNG",
// virtual copies with their ".vcN"), so a photo can be in several albums and
// always shows in All photos and in its day.
//   {"albums": [{"id": "…", "name": "…", "photos": ["2026-12-26/IMG_1.DNG"]}]}

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QList>
#include <QSaveFile>
#include <QStringList>
#include <QUuid>

#include "LogManager.h"

namespace photon::albums {

struct Album {
  QString id;
  QString name;
  QStringList photos;  // relative to the library, in the order they were added
};

inline QString storePath(const QString& library) {
  return library + QStringLiteral("/.PhotonData/albums.json");
}

// `id` (an absolute photo id) relative to `library`, or "" when outside it.
inline QString relativeId(const QString& library, const QString& id) {
  const QString root = QDir::cleanPath(library) + QLatin1Char('/');
  const QString clean = QDir::cleanPath(id);
  return clean.startsWith(root) ? clean.mid(root.size()) : QString();
}

inline QString absoluteId(const QString& library, const QString& relative) {
  return QDir::cleanPath(library) + QLatin1Char('/') + relative;
}

inline QList<Album> load(const QString& library) {
  QList<Album> albums;
  QFile file(storePath(library));
  if (!file.exists() || !file.open(QIODevice::ReadOnly)) return albums;
  const QJsonDocument doc = QJsonDocument::fromJson(file.readAll());
  for (const QJsonValue& v : doc.object().value(QStringLiteral("albums")).toArray()) {
    const QJsonObject o = v.toObject();
    Album a{o.value(QStringLiteral("id")).toString(), o.value(QStringLiteral("name")).toString(), {}};
    if (a.id.isEmpty()) continue;
    for (const QJsonValue& p : o.value(QStringLiteral("photos")).toArray())
      if (!p.toString().isEmpty() && !a.photos.contains(p.toString())) a.photos << p.toString();
    albums << a;
  }
  return albums;
}

inline bool save(const QString& library, const QList<Album>& albums) {
  QJsonArray list;
  for (const Album& a : albums)
    list << QJsonObject{{QStringLiteral("id"), a.id},
                        {QStringLiteral("name"), a.name},
                        {QStringLiteral("photos"), QJsonArray::fromStringList(a.photos)}};
  QDir().mkpath(library + QStringLiteral("/.PhotonData"));
  // Written whole or not at all: a crash mid-write keeps the previous albums.
  QSaveFile file(storePath(library));
  if (!file.open(QIODevice::WriteOnly) ||
      file.write(QJsonDocument(QJsonObject{{QStringLiteral("albums"), list}}).toJson()) < 0 ||
      !file.commit()) {
    LogManager::instance()->log(
        QStringLiteral("[ LibraryAlbums.h ] - cannot write %1").arg(storePath(library)), PHOTON_ERROR);
    return false;
  }
  return true;
}

inline Album* find(QList<Album>& albums, const QString& id) {
  for (Album& a : albums)
    if (a.id == id) return &a;
  return nullptr;
}

inline QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }

// Adds the photos not already in the album, after the others. Returns whether
// anything changed.
inline bool add(Album& album, const QStringList& relative) {
  bool changed = false;
  for (const QString& p : relative)
    if (!p.isEmpty() && !album.photos.contains(p)) {
      album.photos << p;
      changed = true;
    }
  return changed;
}

inline bool remove(Album& album, const QStringList& relative) {
  bool changed = false;
  for (const QString& p : relative) changed = album.photos.removeAll(p) > 0 || changed;
  return changed;
}

}  // namespace photon::albums
