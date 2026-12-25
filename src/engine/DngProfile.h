#pragma once

#include <QByteArray>
#include <QString>

#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

// The rendering a DNG carries for itself (DNG 1.6 ProfileGainTableMap with
// BaselineExposure, ProfileToneCurve), as Apple ProRAW writes it: Apple's
// local tone mapping is a grid of gain tables over the image. Photon applies
// the gain table map to the develop decode (RawDecode.h, always on, as
// Lightroom does); Camera Look uses the tone curve.
namespace photon::dngprofile {

struct GainTableMap {
  int pointsV = 0;
  int pointsH = 0;
  int pointsN = 0;
  double spacingV = 0.0;
  double spacingH = 0.0;
  double originV = 0.0;
  double originH = 0.0;
  // Weights of R, G, B, min(R,G,B), max(R,G,B) (RIMM, after BaselineExposure).
  float weights[5] = {};
  std::vector<float> gains;  // [V][H][N]

  bool valid() const {
    return pointsV > 0 && pointsH > 0 && pointsN > 1 && spacingV > 0.0 && spacingH > 0.0 &&
           gains.size() == size_t(pointsV) * size_t(pointsH) * size_t(pointsN);
  }
  // The gain at relative image position (u across, v down; pixel centres) for
  // a table input value (DNG 1.6: bilinear between tables, edges replicated,
  // the input times MapPointsN indexes the table, linearly interpolated).
  float gain(float u, float v, float input) const;
};

struct Profile {
  float baselineExposure = 0.0f;
  GainTableMap gainTableMap;
  // ProfileToneCurve (input, output) pairs in linear gamma, empty if absent.
  std::vector<std::pair<float, float>> toneCurve;
};

// Reads `size` bytes at `offset` of the file (fewer at its end).
using ReadAt = std::function<QByteArray(qint64 offset, qint64 size)>;

// The profile tags of a TIFF/DNG: BaselineExposure and ProfileToneCurve from
// IFD 0, ProfileGainTableMap from the main raw IFD (NewSubFileType 0).
Profile parse(const ReadAt& readAt);
// parse() on a file; an empty profile for anything but a readable DNG.
Profile read(const QString& path);

// True when `path` carries a gain table map (cached per file version).
bool hasGainTableMap(const QString& path);

// Applies BaselineExposure and the gain table map to a develop decode in
// place: 16-bit Rec.2020 with the sRGB curve, `flip` LibRaw's sizes.flip (the
// map is relative to the unrotated raw image).
void apply(const Profile& profile, uint16_t* rgb, int width, int height, int flip);

}  // namespace photon::dngprofile
