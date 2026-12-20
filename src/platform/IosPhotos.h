#pragma once

#include <QList>
#include <QString>
#include <QUrl>

#include <functional>

namespace photon::ios {

// Shows the system photo picker (several photos; no library permission
// needed) and calls `done` on the main thread with local copies of the
// originals (RAW when the asset has one), empty when cancelled.
void pickPhotos(std::function<void(const QList<QUrl>&)> done);

// Adds an exported image or video to the Photos library (add-only access,
// asked once). Blocks: call it from a worker thread. Returns false with
// *error set when it fails.
bool addToPhotos(const QString& file, QString* error);

}  // namespace photon::ios
