#pragma once

#include <QString>

namespace photon::android {

// Copies an exported image or video into the phone's gallery (MediaStore,
// Pictures/Photon; videos Movies/Photon), where other apps see it. Android 10+ (no permission
// needed). Returns false with *error set when it fails.
bool addToGallery(const QString& file, QString* error);

}  // namespace photon::android
