#pragma once

#include <QString>

namespace photon::android {

// Copies an exported image into the phone's gallery (MediaStore,
// Pictures/Photon), where other apps see it. Android 10+ (no permission
// needed). Returns false with *error set when it fails.
bool addToGallery(const QString& file, QString* error);

}  // namespace photon::android
