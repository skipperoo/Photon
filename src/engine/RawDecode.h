#pragma once

#include <libraw/libraw.h>

#include <QByteArray>
#include <QJsonObject>
#include <QString>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>

#include "DngProfile.h"
#include "JxlDng.h"
#include "../managers/LogManager.h"
#include "WhiteBalance.h"

// Develop-source RAW decoding shared by every path that renders a photo
// (RawEngine, ExportManager, PreviewManager, AI denoise products, camera look),
// so preview, export and library previews cannot drift apart.
//
// Full sensor range: no LibRaw auto-bright (it brightened until 1 % of the
// pixels clipped, destroying that highlight detail before editing), clipped
// channels blended instead of turning magenta. The brightness auto-bright used
// to add is applied by the pipeline as `baseExposure` (exposure slider units)
// through the exposure roll-off, so highlights get a soft shoulder and stay
// recoverable with -Exposure / -Highlights / -Whites.
namespace photon::raw {

// Bumped whenever configureDevelopDecode's output changes (range, primaries,
// curve). Caches of decode-derived data (AI denoise products, camera looks)
// include it in their key/version, so they are rebuilt instead of mixing
// pixels from two different decodes.
//   1: auto-bright, sRGB primaries, BT.709 curve
//   2: full range (baseExposure), Rec.2020 primaries, sRGB curve
inline constexpr int kDevelopDecodeVersion = 2;

// Opens `path` in `lr`, as LibRaw::open_file. JPEG XL DNGs (ProRAW from iOS 17
// on) open from `buffer` instead, the file with that raw data decoded
// (JxlDng.h): keep `buffer` alive while `lr` is used.
inline int openFile(LibRaw& lr, const QString& path, QByteArray& buffer) {
  QString error;
  buffer = photon::jxldng::uncompressed(path, &error);
  if (!error.isEmpty())
    LogManager::instance()->log(
        QStringLiteral("[ RawDecode.h ] - Cannot decode the JPEG XL raw data of %1: %2").arg(path, error),
        PHOTON_ERROR);
  if (!buffer.isEmpty()) return lr.open_buffer(buffer.data(), size_t(buffer.size()));
  return lr.open_file(path.toLocal8Bit().constData());
}

// unpack() for files opened with openFile: frees the JPEG XL decode (a full
// uncompressed copy, ~370 MB at 48 MP) at once, since nothing reads the stream
// after unpack (embedded thumbnails open the file on their own).
inline int unpack(LibRaw& lr, QByteArray& buffer) {
  const int ret = lr.unpack();
  if (!buffer.isEmpty()) {
    lr.recycle_datastream();
    buffer = QByteArray();
  }
  return ret;
}

// LibRaw's half_size halves mosaic (Bayer, X-Trans) data only: linear DNGs
// (ProRAW) come out full size. Halves `image` in place (2x2 box) when `lr`
// was asked for half size and gave the full one, so half-size callers get the
// size they plan for (48 MP ProRAW library previews ran an iPhone out of
// memory).
inline void ensureHalfSize(const LibRaw& lr, libraw_processed_image_t* image) {
  if (!image || !lr.imgdata.params.half_size || image->type != LIBRAW_IMAGE_BITMAP ||
      image->colors != 3 || image->bits != 16)
    return;
  const int full = std::max<int>(lr.imgdata.sizes.width, lr.imgdata.sizes.height);
  if (std::max<int>(image->width, image->height) <= (full + 1) / 2) return;
  const int width = image->width, w = width / 2, h = image->height / 2;
  auto* px = reinterpret_cast<uint16_t*>(image->data);
  // Each output pixel sits at or before the inputs still to be read.
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const uint16_t* a = px + (size_t(2 * y) * width + 2 * x) * 3;
      const uint16_t* b = a + size_t(width) * 3;
      uint32_t sum[3];
      for (int c = 0; c < 3; ++c) sum[c] = uint32_t(a[c]) + a[c + 3] + b[c] + b[c + 3] + 2;
      uint16_t* out = px + (size_t(y) * w + x) * 3;
      for (int c = 0; c < 3; ++c) out[c] = uint16_t(sum[c] >> 2);
    }
  image->width = ushort(w);
  image->height = ushort(h);
  image->data_size = unsigned(size_t(w) * h * 6);
}

// The DNG's own local tone map (DngProfile.h: Apple ProRAW's
// ProfileGainTableMap with its BaselineExposure) applied to a develop decode
// of `path`, always, as Lightroom does: call it after dcraw_make_mem_image
// (and ensureHalfSize) wherever a develop source is decoded, so every path
// renders the same pixels. Not for HDR merges and panoramas, which want the
// scene-linear frames. True when applied: the decode is then display-referred
// and takes no RAW base exposure.
inline bool applyDngProfile(const LibRaw& lr, libraw_processed_image_t* image,
                            const QString& path) {
  if (!image || image->type != LIBRAW_IMAGE_BITMAP || image->colors != 3 ||
      image->bits != 16 || !photon::dngprofile::hasGainTableMap(path))
    return false;
  const photon::dngprofile::Profile profile = photon::dngprofile::read(path);
  if (!profile.gainTableMap.valid()) return false;
  photon::dngprofile::apply(profile, reinterpret_cast<uint16_t*>(image->data), image->width,
                            image->height, lr.imgdata.sizes.flip);
  return true;
}

// Added to the keys of caches of decode-derived data (AI denoise products,
// AI masks, camera looks) for files whose decode applyDngProfile changes;
// empty otherwise, so the other files keep their caches.
inline QString decodeTag(const QString& path) {
  return photon::dngprofile::hasGainTableMap(path) ? QStringLiteral("|gtm1") : QString();
}

inline void configureDevelopDecode(LibRaw& lr) {
  auto& p = lr.imgdata.params;
  p.output_bps = 16;
  p.use_camera_wb = 1;
  p.no_auto_bright = 1;
  p.highlight = 2;  // blend clipped channels
  // Working space: Rec.2020 primaries (ColorSpace.h) with the sRGB transfer
  // curve, which every source decode LUT of the pipeline assumes.
  p.output_color = 8;  // Rec.2020
  p.gamm[0] = 1.0 / 2.4;
  p.gamm[1] = 12.92;
}

// Exposure (slider EV; positive gain is 2^(0.85 EV)) equivalent to LibRaw's
// auto-bright at a 1 % threshold, measured on a 16-bit sRGB-encoded image
// decoded with configureDevelopDecode: the brightest 1 % of each channel
// reaches white.
inline float baseExposure(const uint16_t* rgb, int width, int height,
                          int channels) {
  if (!rgb || width <= 0 || height <= 0 || channels < 3) return 0.0f;
  constexpr int kBins = 4096;
  std::array<std::array<uint32_t, kBins>, 3> hist{};
  const size_t count = size_t(width) * size_t(height);
  constexpr size_t kStep = 4;  // subsample
  size_t sampled = 0;
  for (size_t i = 0; i < count; i += kStep, ++sampled)
    for (int c = 0; c < 3; ++c) ++hist[c][rgb[i * channels + c] >> 4];
  const size_t clipCount = std::max<size_t>(1, sampled / 100);
  int white = 0;
  for (int c = 0; c < 3; ++c) {
    size_t total = 0;
    int bin = kBins - 1;
    for (; bin > 0; --bin) {
      total += hist[c][bin];
      if (total > clipCount) break;
    }
    white = std::max(white, bin);
  }
  const float e = (float(white) + 0.5f) / float(kBins);
  const float linear =
      e <= 0.04045f ? e / 12.92f : std::pow((e + 0.055f) / 1.055f, 2.4f);
  if (linear <= 1e-4f || linear >= 1.0f) return 0.0f;
  return std::log2(1.0f / linear) / 0.85f;
}

// The camera's as-shot white balance as a temperature: the white the camera
// balanced to (camera RGB 1 / cam_mul) taken to XYZ through the camera
// matrix (cam_xyz: XYZ -> camera RGB) and to its correlated colour
// temperature. The fixed 5500 K when the file has no usable multipliers or
// matrix. Valid after open_file().
inline float asShotKelvin(const LibRaw& lr) {
  const auto& c = lr.imgdata.color;
  const double mul[3] = {c.cam_mul[0], c.cam_mul[1], c.cam_mul[2]};
  if (!(mul[0] > 0.0 && mul[1] > 0.0 && mul[2] > 0.0))
    return whitebalance::kNeutralKelvin;
  double m[3][3];
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) m[i][j] = c.cam_xyz[i][j];
  const double det = m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) -
                     m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                     m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]);
  if (!std::isfinite(det) || std::abs(det) < 1e-12)
    return whitebalance::kNeutralKelvin;
  const double inv[3][3] = {
      {(m[1][1] * m[2][2] - m[1][2] * m[2][1]) / det,
       (m[0][2] * m[2][1] - m[0][1] * m[2][2]) / det,
       (m[0][1] * m[1][2] - m[0][2] * m[1][1]) / det},
      {(m[1][2] * m[2][0] - m[1][0] * m[2][2]) / det,
       (m[0][0] * m[2][2] - m[0][2] * m[2][0]) / det,
       (m[0][2] * m[1][0] - m[0][0] * m[1][2]) / det},
      {(m[1][0] * m[2][1] - m[1][1] * m[2][0]) / det,
       (m[0][1] * m[2][0] - m[0][0] * m[2][1]) / det,
       (m[0][0] * m[1][1] - m[0][1] * m[1][0]) / det}};
  const double cam[3] = {1.0 / mul[0], 1.0 / mul[1], 1.0 / mul[2]};
  double xyz[3] = {0.0, 0.0, 0.0};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) xyz[i] += inv[i][j] * cam[j];
  const double sum = xyz[0] + xyz[1] + xyz[2];
  if (!(sum > 0.0) || xyz[1] <= 0.0) return whitebalance::kNeutralKelvin;
  float duv = 0.0f;
  const float kelvin =
      whitebalance::kelvinFromXy(float(xyz[0] / sum), float(xyz[1] / sum), &duv);
  // Far off the blackbody curve: not a temperature (bad metadata).
  if (duv > 0.05f) return whitebalance::kNeutralKelvin;
  return std::round(kelvin / 10.0f) * 10.0f;
}

// Edit-state keys of the RAW temperature. "whiteBalanceKelvin" is absolute
// (camera-anchored, written since 2026-11-30); "temperatureKelvin" is the
// older value relative to the fixed 5500 K anchor; "temperature" the oldest
// relative slider (each +-100 ~ +-3000 K around that anchor).
inline constexpr const char* kWhiteBalanceKelvinKey = "whiteBalanceKelvin";
inline constexpr const char* kLegacyKelvinKey = "temperatureKelvin";

// RAW renders (export, library previews): the Kelvin white balance of the
// state as the multipliers the develop pipeline applies. A camera-anchored
// temperature is relative to the as-shot `anchorKelvin` (the default is the
// camera's rendering); older edits keep exactly the multipliers they were
// made with (relative to 5500 K). The relative temperature key is not used
// for RAWs.
inline void applyRawWhiteBalance(QJsonObject& state, float anchorKelvin) {
  namespace wb = whitebalance;
  const QString key = QString::fromLatin1(kWhiteBalanceKelvinKey);
  const QString legacyKey = QString::fromLatin1(kLegacyKelvinKey);
  float gains[3] = {1.0f, 1.0f, 1.0f};
  if (state.contains(key)) {
    wb::relativeGains(float(state.value(key).toDouble(anchorKelvin)),
                      anchorKelvin, gains);
  } else if (state.contains(legacyKey)) {
    wb::relativeGains(float(state.value(legacyKey).toDouble(wb::kNeutralKelvin)),
                      wb::kNeutralKelvin, gains);
  } else {
    const float relative =
        float(state.value(QStringLiteral("temperature")).toDouble(0.0));
    if (std::abs(relative) > 1e-4f)
      wb::relativeGains(std::clamp(wb::kNeutralKelvin + relative * 30.0f,
                                   wb::kMinKelvin, wb::kMaxKelvin),
                        wb::kNeutralKelvin, gains);
  }
  state[QStringLiteral("wbGainR")] = gains[0];
  state[QStringLiteral("wbGainG")] = gains[1];
  state[QStringLiteral("wbGainB")] = gains[2];
  state[QStringLiteral("temperature")] = 0.0;
}

}  // namespace photon::raw
