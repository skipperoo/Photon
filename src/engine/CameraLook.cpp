#include "PhotoId.h"
#include "AgxToneMap.h"
#include "ColorSpace.h"
#include "DngProfile.h"
#include "ToneMath.h"
#include "RawDecode.h"
#include "CameraLook.h"
#include "ImageDecoder.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QTransform>

#include <algorithm>
#include <cmath>
#include <memory>

#include <libraw/libraw.h>

#include "../managers/LogManager.h"

namespace photon {
namespace cameralook {
namespace {

constexpr int kProxyEdge = 192;

float luma709(float r, float g, float b) {
  return 0.2126f * r + 0.7152f * g + 0.0722f * b;
}

// The embedded camera JPEG, rotated the way the engine orients its
// thumbnails (the same flip mapping as RawEngine::extractThumbnail), so it
// pairs pixel for pixel with the processed raw.
QImage extractCameraJpeg(const QString& path) {
  // LibRaw is ~770 KB: on the heap, not on a worker thread's stack (~1 MB on Android).
  const auto processorOwner = std::make_unique<LibRaw>();
  LibRaw& processor = *processorOwner;
  if (processor.open_file(photon::photo::filePath(path).toLocal8Bit().data()) != LIBRAW_SUCCESS)
    return QImage();
  if (processor.unpack_thumb() != LIBRAW_SUCCESS) return QImage();

  int flip = processor.imgdata.sizes.flip;
  int orient = 1;
  if (flip == 3)
    orient = 3;
  else if (flip == 5)
    orient = 8;
  else if (flip == 6)
    orient = 6;

  int ret = 0;
  libraw_processed_image_t* thumb = processor.dcraw_make_mem_thumb(&ret);
  if (!thumb) return QImage();
  QImage img;
  if (thumb->type == LIBRAW_IMAGE_JPEG) {
    img.loadFromData(thumb->data, thumb->data_size, "JPEG");
  } else if (thumb->type == LIBRAW_IMAGE_BITMAP) {
    img = QImage(thumb->data, thumb->width, thumb->height,
                 QImage::Format_RGB888)
              .copy();
  }
  LibRaw::dcraw_clear_mem(thumb);

  if (orient <= 1 || img.isNull()) return img;
  QTransform trans;
  if (orient == 3)
    trans.rotate(180);
  else if (orient == 6)
    trans.rotate(90);
  else if (orient == 8)
    trans.rotate(270);
  return img.transformed(trans);
}

// The DNG's ProfileToneCurve (linear in, linear out) as a look: knots evenly
// spaced in sRGB-encoded input, so the shadows get their share.
CameraToneCurve curveFromProfile(const std::vector<std::pair<float, float>>& points) {
  CameraToneCurve curve;
  if (points.size() < 2) return curve;
  for (int i = 0; i < kToneKnots; ++i) {
    const float x = srgbToLinearF(float(i + 1) / float(kToneKnots + 1));
    auto it = std::lower_bound(points.begin(), points.end(), x,
                               [](const std::pair<float, float>& p, float v) { return p.first < v; });
    float y;
    if (it == points.begin()) {
      y = it->second;
    } else if (it == points.end()) {
      y = points.back().second;
    } else {
      const auto& a = *(it - 1);
      const auto& b = *it;
      y = b.first > a.first ? a.second + (x - a.first) / (b.first - a.first) * (b.second - a.second)
                            : b.second;
    }
    curve.knots[i][0] = x;
    curve.knots[i][1] = std::clamp(y, 0.0f, 0.9999f);
  }
  if (!curve.validate()) return CameraToneCurve();
  return curve;
}

}  // namespace

CameraToneCurve agxToneFromSceneTone(const CameraToneCurve& tone) {
  CameraToneCurve agx;
  if (!tone.valid) return agx;
  // AgX of a neutral grey (the same in sRGB primaries); 0 where AgX's toe
  // gives no light (it is NaN there).
  const auto agxGrey = [](float x) {
    float r = x, g = x, b = x;
    photon::agx::tonemap(r, g, b);
    const float l = luma709(r, g, b);
    return std::isfinite(l) ? std::max(l, 0.0f) : 0.0f;
  };
  const float lo = tone.knots[0][0];
  const float hi = tone.knots[kToneKnots - 1][0];
  const float aLo = std::max(agxGrey(lo), 1e-4f);
  const float aHi = agxGrey(hi);
  if (!(aHi > aLo)) return agx;
  // Knots evenly spaced in AgX's sRGB-encoded output over the scene look's
  // range; AgX is monotone, so each one's scene value is found by bisection.
  const float eLo = linearToSrgbF(aLo), eHi = linearToSrgbF(aHi);
  float prevY = 0.0f;
  for (int i = 0; i < kToneKnots; ++i) {
    const float a = srgbToLinearF(eLo + (eHi - eLo) * float(i) / float(kToneKnots - 1));
    float x0 = std::log2(lo) - 4.0f, x1 = std::log2(hi);
    for (int k = 0; k < 40; ++k) {
      const float mid = 0.5f * (x0 + x1);
      (agxGrey(std::exp2(mid)) < a ? x0 : x1) = mid;
    }
    prevY = std::max(prevY, std::min(tone.apply(std::exp2(0.5f * (x0 + x1))), 0.9999f));
    agx.knots[i][0] = a;
    agx.knots[i][1] = prevY;
  }
  if (!agx.validate()) return CameraToneCurve();
  return agx;
}

QString cameraLookCachePath(const QString& sourcePath) {
  const QFileInfo info(photon::photo::filePath(sourcePath));  // shared by virtual copies
  return QDir::toNativeSeparators(
      info.absolutePath() + "/.PhotonData/cache/looks/" + info.fileName() +
      ".json");
}

QJsonObject toneCurveToJson(const CameraToneCurve& curve) {
  QJsonObject obj;
  if (!curve.valid) return obj;
  QJsonArray knots;
  for (int i = 0; i < kToneKnots; ++i) {
    QJsonArray knot;
    knot.append(double(curve.knots[i][0]));
    knot.append(double(curve.knots[i][1]));
    knots.append(knot);
  }
  obj["knots"] = knots;
  return obj;
}

CameraToneCurve toneCurveFromJson(const QJsonObject& obj) {
  CameraToneCurve curve;
  const QJsonArray knots = obj.value("knots").toArray();
  if (knots.size() != kToneKnots) return curve;
  for (int i = 0; i < kToneKnots; ++i) {
    const QJsonArray knot = knots[i].toArray();
    if (knot.size() != 2) return CameraToneCurve();
    curve.knots[i][0] = float(knot[0].toDouble());
    curve.knots[i][1] = float(knot[1].toDouble());
  }
  if (!curve.validate()) return CameraToneCurve();
  return curve;
}

CameraLook loadCameraLook(const QString& sourcePath) {
  CameraLook look;
  QFile file(cameraLookCachePath(sourcePath));
  if (!file.open(QIODevice::ReadOnly)) return look;
  const QJsonObject obj = QJsonDocument::fromJson(file.readAll()).object();
  // The fit is made against the develop decode: refit when it changed.
  if (obj.value("version").toInt() != kCameraLookVersion ||
      obj.value("decode").toInt() != photon::raw::kDevelopDecodeVersion ||
      obj.value("decodeTag").toString() !=
          photon::raw::decodeTag(photon::photo::filePath(sourcePath)))
    return look;
  if (obj.value("unavailable").toBool()) {
    look.unavailable = true;
    return look;
  }
  look.tone = toneCurveFromJson(obj);
  if (!look.tone.valid) return CameraLook();
  look.agxTone = toneCurveFromJson(obj.value("agx").toObject());
  if (!look.agxTone.valid) look.agxTone = agxToneFromSceneTone(look.tone);
  return look;
}

bool saveCameraLook(const QString& sourcePath, const CameraLook& look) {
  if (!look.tone.valid && !look.unavailable) return false;
  const QString path = cameraLookCachePath(sourcePath);
  if (!QDir().mkpath(QFileInfo(path).absolutePath())) return false;
  QJsonObject obj;
  if (look.tone.valid) {
    obj = toneCurveToJson(look.tone);
    if (look.agxTone.valid) obj["agx"] = toneCurveToJson(look.agxTone);
  } else {
    obj["unavailable"] = true;
  }
  obj["version"] = kCameraLookVersion;
  obj["decode"] = photon::raw::kDevelopDecodeVersion;
  const QString tag = photon::raw::decodeTag(photon::photo::filePath(sourcePath));
  if (!tag.isEmpty()) obj["decodeTag"] = tag;
  QFile file(path);
  if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate)) return false;
  return file.write(QJsonDocument(obj).toJson(QJsonDocument::Compact)) > 0;
}

CameraLook fitCameraLook(const QString& sourcePath) {
  CameraLook look;

  // A DNG that renders itself (Apple ProRAW): the decode already has its
  // local tone map (RawDecode.h), and the look is the profile's tone curve.
  const photon::dngprofile::Profile profile =
      photon::dngprofile::read(photon::photo::filePath(sourcePath));
  if (profile.gainTableMap.valid()) {
    look.tone = curveFromProfile(profile.toneCurve);
    look.agxTone = agxToneFromSceneTone(look.tone);
    look.unavailable = !look.tone.valid;
    LogManager::instance()->log(
        QString("[ CameraLook.cpp ] - %1: %2")
            .arg(QFileInfo(sourcePath).fileName(),
                 look.tone.valid ? QStringLiteral("the DNG's own tone curve")
                                 : QStringLiteral("DNG tone map without a tone curve, no look")),
        PHOTON_DEBUG);
    return look;
  }

  // Decode the sensor proxy the way the render does: the same LibRaw
  // parameters as the engine (camera white balance, auto-bright threshold),
  // at half resolution for speed. Both sides end up in scene-linear sRGB.
  // LibRaw is ~770 KB: on the heap, not on a worker thread's stack (~1 MB on Android).
  const auto processorOwner = std::make_unique<LibRaw>();
  LibRaw& processor = *processorOwner;
  photon::raw::configureDevelopDecode(processor);
  processor.imgdata.params.half_size = 1;
  QByteArray jxlBuffer;
  if (photon::raw::openFile(processor, photon::photo::filePath(sourcePath), jxlBuffer) !=
      LIBRAW_SUCCESS)
    return look;
  if (photon::raw::unpack(processor, jxlBuffer) != LIBRAW_SUCCESS) return look;
  if (processor.dcraw_process() != LIBRAW_SUCCESS) return look;
  int ret = 0;
  libraw_processed_image_t* raw = processor.dcraw_make_mem_image(&ret);
  photon::raw::ensureHalfSize(processor, raw);
  std::unique_ptr<libraw_processed_image_t, void (*)(libraw_processed_image_t*)>
      guard(raw, [](libraw_processed_image_t* image) {
        if (image) LibRaw::dcraw_clear_mem(image);
      });
  if (!raw || raw->type != LIBRAW_IMAGE_BITMAP || raw->width < 16 ||
      raw->height < 16)
    return look;

  // The camera JPEG supplies the correspondences only, never output pixels.
  const QImage reference = extractCameraJpeg(sourcePath);
  if (reference.isNull()) {
    LogManager::instance()->log(
        QString("[ CameraLook.cpp ] - %1: no embedded camera JPEG, skipping "
                "the look")
            .arg(QFileInfo(sourcePath).fileName()),
        PHOTON_DEBUG);
    look.unavailable = true;
    return look;
  }

  const int sensorWidth = int(raw->width);
  const int sensorHeight = int(raw->height);
  const double sensorAspect = double(sensorWidth) / double(sensorHeight);
  const double referenceAspect =
      double(reference.width()) / double(reference.height());
  if (std::abs(referenceAspect / sensorAspect - 1.0) > 0.02) {
    LogManager::instance()->log(
        QString("[ CameraLook.cpp ] - %1: embedded JPEG aspect does not "
                "match the sensor, skipping the look")
            .arg(QFileInfo(sourcePath).fileName()),
        PHOTON_DEBUG);
    look.unavailable = true;
    return look;
  }

  // Fixed, bounded proxies so the look cannot depend on the decode size.
  int proxyWidth = kProxyEdge;
  int proxyHeight = kProxyEdge;
  if (sensorWidth >= sensorHeight)
    proxyHeight = std::max(1, int(std::lround(kProxyEdge / sensorAspect)));
  else
    proxyWidth = std::max(1, int(std::lround(kProxyEdge * sensorAspect)));
  const QImage referenceProxy =
      reference.scaled(proxyWidth, proxyHeight, Qt::IgnoreAspectRatio,
                       Qt::SmoothTransformation)
          .convertToFormat(QImage::Format_RGB888);
  if (referenceProxy.isNull()) return look;

  const ushort* data = reinterpret_cast<const ushort*>(raw->data);
  // The render adds the RAW base exposure (with its roll-off) before the
  // tone curve stage the look is applied at: do the same to the proxy.
  const float baseEv =
      photon::raw::baseExposure(data, sensorWidth, sensorHeight, 3);
  std::vector<std::pair<float, float>> pairs;
  pairs.reserve(std::size_t(proxyWidth) * std::size_t(proxyHeight));
  // The same samples through the AgX profile (its look maps AgX's output).
  std::vector<std::pair<float, float>> agxPairs;
  agxPairs.reserve(pairs.capacity());
  const float baseGain = photon::tone::exposureGain(baseEv);
  for (int py = 0; py < proxyHeight; ++py) {
    const int y0 = py * sensorHeight / proxyHeight;
    const int y1 = std::max(y0 + 1, (py + 1) * sensorHeight / proxyHeight);
    const uchar* refLine = referenceProxy.constScanLine(py);
    for (int px = 0; px < proxyWidth; ++px) {
      const int x0 = px * sensorWidth / proxyWidth;
      const int x1 = std::max(x0 + 1, (px + 1) * sensorWidth / proxyWidth);
      double sumR = 0.0;
      double sumG = 0.0;
      double sumB = 0.0;
      int count = 0;
      for (int y = y0; y < y1; ++y) {
        const ushort* row = data + std::size_t(y) * sensorWidth * 3;
        for (int x = x0; x < x1; ++x) {
          sumR += row[x * 3 + 0];
          sumG += row[x * 3 + 1];
          sumB += row[x * 3 + 2];
          ++count;
        }
      }
      if (count == 0) continue;
      const float sceneR = srgbToLinearF(float(sumR / count / 65535.0));
      const float sceneG = srgbToLinearF(float(sumG / count / 65535.0));
      const float sceneB = srgbToLinearF(float(sumB / count / 65535.0));
      if (!(sceneR > 0.001f && sceneR < 1.5f) ||
          !(sceneG > 0.001f && sceneG < 1.5f) ||
          !(sceneB > 0.001f && sceneB < 1.5f))
        continue;
      const float jpegR = srgbToLinearF(refLine[px * 3 + 0] / 255.0f);
      const float jpegG = srgbToLinearF(refLine[px * 3 + 1] / 255.0f);
      const float jpegB = srgbToLinearF(refLine[px * 3 + 2] / 255.0f);
      if (!(jpegR > 0.004f && jpegR < 0.98f) ||
          !(jpegG > 0.004f && jpegG < 0.98f) ||
          !(jpegB > 0.004f && jpegB < 0.98f))
        continue;
      const float target = luma709(jpegR, jpegG, jpegB);
      if (target < 0.015f || target > 0.85f) continue;
      const float scene =
          photon::tone::exposureLuma(
              photon::colorspace::luma(sceneR, sceneG, sceneB), baseEv);  // working space
      pairs.emplace_back(scene, target);

      // As the render does before AgX: exposure (gain, highlight roll-off
      // with its desaturation), working space -> sRGB primaries, AgX.
      float r = sceneR * baseGain, g = sceneG * baseGain, b = sceneB * baseGain;
      if (baseEv > 0.0f) {
        const float gained = photon::colorspace::luma(r, g, b);
        const float rolled = photon::tone::exposureLuma(gained / baseGain, baseEv);
        if (rolled < gained && gained > 1e-6f) {
          const float k = rolled / gained;
          r *= k;
          g *= k;
          b *= k;
          const float s = photon::tone::exposureDesaturation(gained, rolled);
          r += (rolled - r) * s;
          g += (rolled - g) * s;
          b += (rolled - b) * s;
        }
      }
      const float y = photon::colorspace::luma(r, g, b);
      photon::colorspace::rec2020ToSrgb(r, g, b);
      photon::colorspace::gamutMapToPositive(r, g, b, y);
      photon::agx::tonemap(r, g, b);
      const float agxLuma = luma709(std::max(r, 0.0f), std::max(g, 0.0f), std::max(b, 0.0f));
      if (agxLuma > 0.0f) agxPairs.emplace_back(agxLuma, target);
    }
  }

  if (pairs.size() < kMinPairs) {
    LogManager::instance()->log(
        QString("[ CameraLook.cpp ] - %1: only %2 usable samples, skipping "
                "the look")
            .arg(QFileInfo(sourcePath).fileName())
            .arg(pairs.size()),
        PHOTON_DEBUG);
    look.unavailable = true;
    return look;
  }
  look.tone = fitCameraToneCurve(pairs);
  look.agxTone = fitCameraToneCurve(agxPairs);
  const bool agxFitted = look.agxTone.valid;
  if (!agxFitted) look.agxTone = agxToneFromSceneTone(look.tone);
  if (!look.tone.valid) {
    LogManager::instance()->log(
        QString("[ CameraLook.cpp ] - %1: fit did not pass the acceptance "
                "gates (%2 samples)")
            .arg(QFileInfo(sourcePath).fileName())
            .arg(pairs.size()),
        PHOTON_DEBUG);
    look.agxTone = CameraToneCurve();
    look.unavailable = true;
    return look;
  }
  LogManager::instance()->log(
      QString("[ CameraLook.cpp ] - fitted camera tone curve from %1 samples "
              "for %2 (scene %3..%4), AgX curve %5")
          .arg(pairs.size())
          .arg(QFileInfo(sourcePath).fileName())
          .arg(double(look.tone.knots[0][0]))
          .arg(double(look.tone.knots[kToneKnots - 1][0]))
          .arg(agxFitted ? "fitted" : look.agxTone.valid ? "derived" : "unavailable"),
      PHOTON_DEBUG);
  return look;
}

CameraLook obtainCameraLook(const QString& sourcePath) {
  CameraLook look = loadCameraLook(sourcePath);
  if (look.tone.valid || look.unavailable) return look;
  look = fitCameraLook(sourcePath);
  saveCameraLook(sourcePath, look);
  return look;
}

void applyToSettings(const QString& sourcePath, QJsonObject& settings) {
  if (ImageDecoder::isBitmap(photon::photo::filePath(sourcePath)) ||
      settings.value("cameraLookAmount").toDouble(0.0) <= 0.0)
    return;
  const CameraLook look = obtainCameraLook(sourcePath);
  if (look.tone.valid) settings["cameraLook"] = toneCurveToJson(look.tone);
  if (look.agxTone.valid) settings["cameraLookAgx"] = toneCurveToJson(look.agxTone);
}

}  // namespace cameralook
}  // namespace photon
