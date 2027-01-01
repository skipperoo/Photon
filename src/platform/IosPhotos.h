#pragma once

#include <QDateTime>
#include <QList>
#include <QString>
#include <QUrl>

#include <functional>

namespace photon::ios {

// Shows the system photo picker (several photos; no library permission
// needed) and calls `done` on the main thread with local copies of the
// originals (RAW when the asset has one), empty when cancelled.
void pickPhotos(std::function<void(const QList<QUrl>&)> done);

// Adds an exported image or video to the Photos library, in the album
// named `album` ("Photon" when empty; made the first time, an existing one
// with that name is used) when Photon may read the library (asked once; add-only access
// otherwise, without the album). `taken` (the capture time) orders it in the
// library; invalid: now. Blocks: call it from a worker thread. Returns false
// with *error set when it fails.
bool addToPhotos(const QString& file, const QDateTime& taken, const QString& album,
                 QString* error);

}  // namespace photon::ios
