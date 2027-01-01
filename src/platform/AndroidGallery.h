#pragma once

#include <QDateTime>
#include <QString>

namespace photon::android {

// Copies an exported image or video into the phone's gallery (MediaStore,
// DCIM/<album>, "Photon" when empty: one album for both), where other apps
// see it. `taken` (the capture time) orders it in the gallery; invalid: now.
// Android 10+ (no permission needed). Returns false with *error set when it
// fails.
bool addToGallery(const QString& file, const QDateTime& taken, const QString& album,
                  QString* error);

// The DCIM folder name for an album: characters a path cannot hold become
// "_"; empty (or nothing left): "Photon".
QString albumFolder(const QString& album);

}  // namespace photon::android
