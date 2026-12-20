#pragma once

#include <QString>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

// HEIC / HEIF stills (the iPhone camera's format) through the platform's
// decoder: ImageIO on Apple, android.graphics.ImageDecoder on Android, libheif
// elsewhere (PHOTON_ENABLE_HEIF). ImageDecoder turns the result into Photon's
// 16-bit sRGB or working-space pixels and reads the EXIF itself.
namespace photon::heif {

struct LinearImage {
  // RGBA half floats in linear extended sRGB (D65): a wider gamut (Display P3)
  // shows as values outside [0, 1].
  std::vector<uint16_t> rgba;
  int width = 0;
  int height = 0;
  // EXIF-style orientation (1-8) still to apply; 1 when the decoder already
  // turned the pixels upright.
  int orientation = 1;
  QString error;
};

// Float -> IEEE half bits for the pixel loops (the x86-64 baseline has no
// F16C, and the library conversion dominated a 48 MP decode): truncating,
// below 2^-14 flushed to 0, beyond the half range clamped.
inline uint16_t toHalfBits(float value) {
  uint32_t bits;
  std::memcpy(&bits, &value, 4);
  const uint32_t sign = (bits >> 16) & 0x8000u;
  const uint32_t magnitude = bits & 0x7fffffffu;
  if (magnitude < 0x38800000u) return uint16_t(sign);
  if (magnitude >= 0x477fe000u) return uint16_t(sign | 0x7bffu);
  return uint16_t(sign | ((magnitude - 0x38000000u) >> 13));
}

// Runs body(firstRow, endRow) over [0, rows) in bands, one per core.
template <class Body>
void forRowBands(int rows, Body body) {
  const int bands = std::clamp(int(std::thread::hardware_concurrency()), 1,
                               std::max(1, rows / 64));
  std::vector<std::thread> threads;
  for (int band = 1; band < bands; ++band)
    threads.emplace_back(body, rows * band / bands, rows * (band + 1) / bands);
  body(0, rows / bands);
  for (std::thread& thread : threads) thread.join();
}

// False when Photon is built without a HEIF decoder.
bool available();

// Full resolution, or the long edge at most `maxEdge` when > 0 (decoders
// scale while decoding). Empty with `error` set on failure.
LinearImage decode(const QString& path, int maxEdge);

}  // namespace photon::heif
