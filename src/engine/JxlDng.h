#pragma once

#include <QByteArray>
#include <QString>

// DNG 1.7 raw data compressed with JPEG XL (TIFF compression 52546): Apple
// ProRAW from iOS 17 on (iPhone 15 Pro and later), Samsung Expert RAW. LibRaw
// reads these files' metadata but has no decoder for the pixels (it needs
// Adobe's DNG SDK), so Photon decodes the tiles with libjxl and hands LibRaw
// the same file with that IFD stored uncompressed; everything else (colour
// matrices, white balance, crop, linearisation) stays LibRaw's.
namespace photon::jxldng {

// False when Photon is built without libjxl (PHOTON_ENABLE_JXL=OFF).
bool available();

// The file rewritten with its JPEG XL raw IFD uncompressed, for
// LibRaw::open_buffer. Empty when the file has no JPEG XL raw data (the
// common case, decided from the TIFF header and IFDs alone) or when decoding
// fails, then with `error` set.
QByteArray uncompressed(const QString& path, QString* error = nullptr);

}  // namespace photon::jxldng
