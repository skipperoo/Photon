#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <QTransform>
#include <QtGlobal>
#include <array>
#include <memory>
#include <vector>

// Local adjustment masks (brush masks): the stroke model, the mapping from
// stroke coordinates to the rendered frame, the analytic rasterizer and the
// compositor that turns every mask into per-pixel slider deltas. The GPU
// preview (MaskTexture), the CPU export (ImageDeveloper) and the histogram
// (RawEngine) all render masks through these functions.
//
// Coordinates: stroke points are normalized to the lens-corrected,
// uncropped source (x, y in [0, 1] of its width and height); radii are a
// fraction of its long edge. Orientation, flip, straighten and crop map them
// to the frame at render time, so strokes stay on the pixels they were
// painted on when the geometry changes.
namespace photon::mask {

struct Stroke {
  bool erase = false;
  float radius = 0.02f;   // fraction of the source's long edge
  float feather = 0.5f;   // 0 = hard edge, 1 = soft from the centre
  float flow = 1.0f;      // peak coverage
  std::vector<QPointF> points;  // normalized source coordinates
  // Stylus pressure per point (scales the flow); empty = full pressure.
  std::vector<float> pressure;
  float pressureAt(size_t i) const {
    return i < pressure.size() ? pressure[i] : 1.0f;
  }
};

// The local sliders, in their UI units (-100..100 unless noted).
struct Adjust {
  float exposure = 0.0f;  // EV
  float temperature = 0.0f;
  float tint = 0.0f;
  float contrast = 0.0f;  // engine contrast = 1 + v / 200
  float highlights = 0.0f;
  float shadows = 0.0f;
  float whites = 0.0f;
  float blacks = 0.0f;
  float clarity = 0.0f;
  float dehaze = 0.0f;
  float saturation = 0.0f;
  float sharpness = 0.0f;
  bool isZero() const;
  // The sidecar keys, in panel order, and the field each one sets.
  static const std::vector<std::pair<QString, float Adjust::*>>& keys();
};

// A mask part besides the brush strokes, combined in order after them.
// Gradient points and radii use the strokes' units (normalized source, radii
// as a fraction of the long edge, angles in source degrees); range targets
// are values of the guide (log2 luminance, OKLab a/b of the source).
// An AI mask (photon::ai::segment): soft coverage 0..255 over the whole
// source (normalized source coordinates, like strokes).
struct AiRaster {
  int width = 0;
  int height = 0;
  std::vector<quint8> values;  // width * height
  bool isEmpty() const { return width <= 0 || height <= 0; }
  // Bilinear at normalized source coordinates (0 outside), 0..1.
  float sample(double u, double v) const;
};
// The rasters of the AI components, by key (see Component::aiKey): filled
// by whoever computed or loaded them (RawEngine, ImageDeveloper), read by
// the rasterizer. Thread-safe; keeps the most recent ones (LRU).
void registerAiRaster(const QString& key, std::shared_ptr<const AiRaster> raster);
std::shared_ptr<const AiRaster> aiRaster(const QString& key);

struct Component {
  enum Type { Linear, Radial, ColorRange, LumaRange, Subject, Object };
  enum Op { Add, Subtract, Intersect };
  Type type = Linear;
  Op op = Add;
  // Linear: full effect at p0, none at p1 (smooth in between).
  QPointF p0{0.5, 0.3}, p1{0.5, 0.7};
  // Radial: an ellipse; full effect inside, fading over `feather` of the
  // radius outside (or the reverse when !inside).
  QPointF center{0.5, 0.5};
  float radiusX = 0.25f, radiusY = 0.2f;
  float angle = 0.0f;
  float feather = 0.5f;  // radial and range softness, 0..1
  bool inside = true;
  // ColorRange: OKLab a/b target; `range` is the a/b distance as a fraction
  // of the target's chroma (at least 0.02).
  float a = 0.0f, b = 0.0f;
  float range = 0.5f;
  // LumaRange: log2 luminance window [lo, hi] (feather widens it).
  float lo = -4.0f, hi = 0.0f;
  // Object: the clicks that select it (normalized source coordinates;
  // label 1 = part of the object, 0 = not).
  std::vector<QPointF> points;
  std::vector<int> labels;
  // Subject and Object: the key of their raster for the current source
  // (registerAiRaster). Not saved: set when the masks are resolved for a
  // source; without it (or its raster) the component adds nothing.
  QString aiKey;
};
// Subject and Object components (their coverage comes from a model).
bool isAiComponent(const Component& c);

struct Mask {
  QString id;
  QString name;
  bool visible = true;
  bool invert = false;
  // Snap the coverage to the photo's edges (guided filter on the guide).
  bool edgeAware = false;
  std::vector<Stroke> strokes;
  std::vector<Component> components;
  Adjust adjust;
};

// The photo the mask renderers look at: log2 luminance and OKLab a/b of the
// develop source (no white balance, no tone: range masks do not move with
// the sliders), in frame coordinates, at most kGuideLongEdge on the long edge
// so the preview, the export and the histogram see the same values.
// shortcut: above that size, edge-aware edges and range masks are sampled
// from the capped guide (soft by up to long-edge / 3072 px at 100 %).
// Upgrade: a full-resolution guide pass in the export and the detail level.
constexpr int kGuideLongEdge = 3072;
struct Guide {
  int width = 0;
  int height = 0;
  std::vector<float> logLuma, okA, okB;
  quint64 id = 0;  // unique per guide (cache keys)
  bool isEmpty() const { return width <= 0 || height <= 0; }
  // Bilinear at normalized frame coordinates; out = {logLuma, a, b}.
  void sample(double u, double v, float* out) const;
};
// From 16-bit RGB (`channels` 3 or 4) with the sRGB curve (the develop
// source), downscaled by box averaging to `maxLongEdge`.
Guide makeGuide(const quint16* rgb, int width, int height, int channels,
                int maxLongEdge = kGuideLongEdge);
QJsonObject componentToJson(const Component& c);
// Masks that read the guide (edge-aware, range components).
bool needsGuide(const Mask& mask);
bool needsGuide(const std::vector<Mask>& masks);
Component componentFromJson(const QJsonObject& obj);

// Per-pixel delta channels. WbR/G/B are natural-log gains; Contrast is in
// engine units (v / 200); the rest in slider units. The shaders use these
// numbers (mask_value in the .frag files).
enum Channel : int {
  Exposure = 0,
  Contrast,
  Saturation,
  WbR,
  WbG,
  WbB,
  Highlights,
  Shadows,
  Whites,
  Blacks,
  Clarity,
  Dehaze,
  Sharpness,
  Overlay,  // preview only: coverage of the mask shown with the overlay
  kChannelCount
};

// --- JSON -------------------------------------------------------------------
// A mask's "strokes" holds stroke objects (resolved) or stroke ids (the
// sidecar's pool, see photon::editstack); parseMasks reads only objects.
Stroke strokeFromJson(const QJsonObject& obj);
QJsonObject strokeToJson(const Stroke& stroke);
Adjust adjustFromJson(const QJsonObject& obj);
QJsonObject adjustToJson(const Adjust& adjust);
std::vector<Mask> parseMasks(const QJsonArray& masks);

// Ramer-Douglas-Peucker on a stroke's points; `tolerance` in the same
// normalized units (the stroke code uses 5 % of the radius).
std::vector<QPointF> simplify(const std::vector<QPointF>& points,
                              double tolerance);
// The indices simplify keeps (to keep per-point data such as pressure).
std::vector<size_t> simplifyIndices(const std::vector<QPointF>& points,
                                    double tolerance);

// --- Frame mapping ------------------------------------------------------------
// Maps normalized source coordinates to normalized frame coordinates through
// the geometry the bake and the export apply (orientation, flip, straighten,
// crop: RawEngine::applyGeometryTransforms / ImageDeveloper applyGeometry).
struct FrameMap {
  QTransform sourceToFrame;  // source pixels -> frame pixels
  QSizeF sourceSize;
  QSizeF frameSize;

  QPointF toFrame(const QPointF& sourceNorm) const;
  QPointF toSource(const QPointF& frameNorm) const;
  // A source-relative radius in frame pixels.
  double radiusPixels(float radius) const;
};

// `geometry` holds orientationSteps, flipHorizontal, flipVertical,
// straightenAngle and cropRect ({x, y, w, h}) as in an edit state. Without
// `applyGeometry` the frame is the source (an unbaked preview).
FrameMap frameMap(const QSize& sourceSize, const QJsonObject& geometry,
                  bool applyGeometry = true);

// --- Rasterizing --------------------------------------------------------------
// A grid of `width` x `height` cells covering `roi` (normalized frame
// coordinates); cell (x, y) samples the frame at its centre.
struct Grid {
  QRectF roi{0, 0, 1, 1};
  int width = 0;
  int height = 0;
  bool isEmpty() const { return width <= 0 || height <= 0; }
};

// Coverage of one stroke at distance `d` from its polyline (grid pixels),
// for a radius `r` in grid pixels: flow inside r * (1 - feather), a smooth
// fall to 0 at r (at least one pixel wide, so hard edges are antialiased).
float strokeCoverage(float d, float r, float feather, float flow);

// A mask's coverage on the grid (0..1, not inverted), and the box of cells
// any paint stroke touches (empty: no coverage anywhere).
struct Coverage {
  std::vector<float> values;  // grid.width * grid.height
  QRect box;
};
// Brush strokes, then the components in order, then the edge-aware
// refinement; components that need the photo (ranges, edge-aware) are
// skipped without a guide.
Coverage rasterize(const Mask& mask, const FrameMap& map, const Grid& grid,
                   const Guide* guide = nullptr);

// --- Compositing --------------------------------------------------------------
// The value a mask adds to `channel` per unit of coverage.
float channelValue(const Adjust& adjust, Channel channel);
// Natural-log white-balance gains of a local temperature / tint (-100..100),
// the relative white-balance multipliers of the global sliders.
std::array<float, 3> whiteBalanceLogGains(float temperature, float tint);

// The channels any visible mask changes (Overlay is never included).
std::vector<int> activeChannels(const std::vector<Mask>& masks);

// Per-pixel deltas: for each active channel, the sum over visible masks of
// coverage (inverted for inverted masks) times the mask's channel value.
struct Field {
  Grid grid;
  std::vector<int> channels;  // Channel ids, in storage order
  std::vector<float> data;    // grid.width * grid.height * channels.size()

  bool isEmpty() const { return channels.empty() || grid.isEmpty(); }
  int slot(Channel channel) const;  // index in `channels`, or -1
  // Every channel at cell (x, y) into out[kChannelCount] (0 when inactive).
  void valuesAt(int x, int y, float* out) const;
  // Bilinear at normalized frame coordinates (u, v); 0 outside the grid.
  void sample(float u, float v, float* out) const;
};

// `overlayMask` (>= 0) adds the Overlay channel: that mask's coverage.
// `coverages`, when given, receives each mask's coverage (index = mask) so a
// slider move can recomposite without rasterizing again.
Field composite(const std::vector<Mask>& masks, const FrameMap& map,
                const Grid& grid, int overlayMask = -1,
                std::vector<Coverage>* coverages = nullptr,
                const Guide* guide = nullptr);
// Compositing from coverages already rasterized on `grid`.
Field compositeCoverages(const std::vector<Mask>& masks,
                         const std::vector<Coverage>& coverages,
                         const Grid& grid, int overlayMask = -1);
// Recomputes `field` inside `rect` (grid cells) from the coverages; the
// field's channels must already match the masks (compositeCoverages).
void compositeRect(const std::vector<Mask>& masks,
                   const std::vector<Coverage>& coverages, int overlayMask,
                   const QRect& rect, Field& field);
// The same with coverages held elsewhere (null: no coverage).
Field compositeCoverages(const std::vector<Mask>& masks,
                         const std::vector<const Coverage*>& coverages,
                         const Grid& grid, int overlayMask = -1);
void compositeRect(const std::vector<Mask>& masks,
                   const std::vector<const Coverage*>& coverages,
                   int overlayMask, const QRect& rect, Field& field);

// The stroke being painted, rasterized one segment at a time: each new point
// updates the mask's coverage only around its segment, so painting costs the
// same at the start and at the end of a long stroke.
class StrokeRaster {
 public:
  // `before`: the mask's coverage without this stroke, on `grid`.
  void begin(const Grid& grid, const FrameMap& map, const Stroke& params,
             const Coverage& before);
  // Adds a point (normalized source coordinates) and updates `coverage` (the
  // mask's coverage with the stroke so far). Returns the cells changed.
  QRect add(const QPointF& sourcePoint, Coverage& coverage,
           float pressure = 1.0f);
  bool isActive() const { return !m_grid.isEmpty(); }
  void reset() { *this = StrokeRaster(); }

 private:
  Grid m_grid;
  FrameMap m_map;
  Stroke m_params;
  Coverage m_before;
  std::vector<float> m_best;  // the stroke's coverage per cell so far
  float m_radius = 0.0f;      // grid pixels
  QPointF m_last;
  float m_lastPressure = 1.0f;
  bool m_hasLast = false;
};

}  // namespace photon::mask
