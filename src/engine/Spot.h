#pragma once

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointF>
#include <QRect>
#include <QString>
#include <functional>
#include <vector>

#include "Mask.h"

// Spot removal: each spot replaces a painted area with pixels from a source
// area, healed so it meets its surroundings without a seam. The preview
// (bake worker) and the export (ImageDeveloper) both apply spots through
// photon::spot::apply on the 16-bit develop source, after lens correction
// and before geometry; the source offset is searched once, when the spot is
// made, and stored, so both paths always heal from the same place.
//
// Coordinates: like brush strokes, normalized to the lens-corrected,
// uncropped source; radius as a fraction of its long edge.
namespace photon::spot {

struct Spot {
  enum Mode { Heal, Clone, Fill };
  QString id;
  Mode mode = Heal;
  float radius = 0.01f;
  float feather = 0.5f;
  float opacity = 1.0f;
  std::vector<QPointF> points;  // a click is one point
  QPointF offset;               // source = target + offset (normalized)
  bool hasSource = false;       // offset searched (or set); Fill needs none
  bool autoSource = true;       // false once the user moved the source
};

Spot spotFromJson(const QJsonObject& obj);
QJsonObject spotToJson(const Spot& spot);
std::vector<Spot> parseSpots(const QJsonArray& spots);

// Fill mode's synthesized pixels (content-aware fill), computed once per
// spot and source (cached in memory by RawEngine and on disk by
// synthesizeCached); a Fill spot without its patch falls back to Heal.
struct FillPatch {
  QRect rect;                   // image pixels the patch covers
  std::vector<quint16> pixels;  // rect.width() * rect.height() * 3
};
using FillLookup = std::function<const FillPatch*(const Spot&)>;

// Heals `image` (Format_RGBX64 / RGBA64, sRGB-curve values) in place, the
// spots in order (each reads the result of the earlier ones). Heal and Clone
// spots without a source are skipped (resolveSources first).
void apply(QImage& image, const std::vector<Spot>& spots,
           const FillLookup& fill = {});

// The target area of a spot on an image of `size`: its bounding box in
// pixels (with the feather) and the feathered coverage inside it.
struct Target {
  QRect rect;
  std::vector<float> alpha;  // rect.width() * rect.height()
};
Target target(const Spot& spot, const QSize& size);

// The best source offsets for a spot, best first (normalized; empty when the
// photo has no room). `guide` is the source image (photon::mask::makeGuide,
// source coordinates); `others` are the earlier spots, whose targets are
// never copied from. Deterministic: the same inputs give the same order.
std::vector<QPointF> findSources(const photon::mask::Guide& guide,
                                 const QSize& sourceSize, const Spot& spot,
                                 const std::vector<Spot>& others,
                                 int count = 8);

// Searches the source of every Heal / Clone spot that has none, on `image`
// (the develop source before any spot). Returns the indices it resolved.
std::vector<int> resolveSources(const QImage& image, std::vector<Spot>& spots,
                                photon::mask::Guide* guideOut = nullptr);

// Content-aware fill of a spot (PatchMatch, fixed seed) on `image`: the
// pixels inside the spot's target, synthesized from the rest of the photo.
FillPatch synthesize(const QImage& image, const Spot& spot);

// The cache key (hex MD5) of a spot's fill on `image`: the spot and the
// pixels the fill reads, so any change upstream (decode, lens, earlier
// spots) gives a new key.
QByteArray fillKey(const QImage& image, const Spot& spot);
// The photo's fill cache folder (<folder>/.PhotonData/cache/fills).
QString fillCacheDir(const QString& photoPath);
// synthesize() through the disk cache in `cacheDir` (none when empty);
// `key` is fillKey() when the caller has it.
FillPatch synthesizeCached(const QImage& image, const Spot& spot,
                           const QString& cacheDir, const QByteArray& key = {});

}  // namespace photon::spot
