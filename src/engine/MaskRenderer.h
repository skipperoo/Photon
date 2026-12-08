#pragma once

#include <QFutureWatcher>
#include <QMutex>
#include <QObject>
#include <QRect>
#include <array>
#include <deque>
#include <memory>

#include "Mask.h"

// Renders the masks of the photo in the viewport into local delta fields for
// the GPU preview (MaskTexture), on worker threads:
//   level 0 (base):   the whole frame, long edge up to kBaseLongEdge cells;
//   level 1 (detail): the visible part of the frame at screen resolution,
//                     only when the view is finer than the base level.
// While a stroke is painted, both levels are updated on the calling thread
// around each new segment only (photon::mask::StrokeRaster).
class MaskRenderer : public QObject {
  Q_OBJECT
 public:
  static constexpr int kLevels = 2;
  static constexpr int kBaseLongEdge = 1024;

  explicit MaskRenderer(QObject* parent = nullptr);
  ~MaskRenderer() override;

  // Inputs (GUI thread). Each one re-renders what it affects.
  void setMasks(const std::vector<photon::mask::Mask>& masks);
  void setFrame(const photon::mask::FrameMap& map);
  void setOverlayMask(int index);  // -1: no overlay
  // The detail level's region (normalized frame) and size in cells; an empty
  // grid drops the detail level.
  void setDetailGrid(const photon::mask::Grid& grid);
  // The photo for edge-aware and range masks (frame coordinates; null: none).
  void setGuide(std::shared_ptr<const photon::mask::Guide> guide);
  const photon::mask::FrameMap& frame() const { return m_frame; }
  const photon::mask::Grid& detailGrid() const { return m_levels[1].grid; }

  // Painting (GUI thread). `params` without points.
  void beginStroke(int maskIndex, const photon::mask::Stroke& params);
  void addStrokePoint(const QPointF& sourcePoint, float pressure = 1.0f);
  // Ends the stroke; the masks set afterwards (with the stroke) re-render
  // nothing that the live stroke already drew.
  void endStroke();
  bool painting() const { return m_strokeMask >= 0; }

  // Output (any thread). The field of a level and its version; `dirty`
  // receives the cells changed since `sinceVersion` (the whole grid when
  // unknown). Hold lock() while reading the field.
  struct Snapshot {
    const photon::mask::Field* field = nullptr;
    quint64 version = 0;
    QRect dirty;
  };
  QMutex& mutex() { return m_mutex; }
  Snapshot snapshot(int level, quint64 sinceVersion) const;  // under mutex()
  bool hasMasks() const;

 signals:
  // A level's field changed (from any thread).
  void fieldChanged(int level);

 private:
  // Shared with the jobs that reuse them (read-only there); the live stroke
  // copies its mask's coverage before writing it if a job holds it too.
  using CoveragePtr = std::shared_ptr<photon::mask::Coverage>;
  struct Level {
    photon::mask::Grid grid;
    photon::mask::Field field;
    std::vector<CoveragePtr> coverages;
    std::vector<QString> coverageKeys;  // per mask: strokes + grid key
    quint64 version = 0;
    std::deque<std::pair<quint64, QRect>> history;  // version -> dirty
    quint64 generation = 0;
    photon::mask::StrokeRaster stroke;
    // One job at a time; a change while it runs starts one more after it.
    bool running = false;
    bool pending = false;
  };
  struct JobResult {
    int level = 0;
    quint64 generation = 0;
    photon::mask::Field field;
    std::vector<CoveragePtr> coverages;
    std::vector<QString> coverageKeys;
  };

  photon::mask::Grid baseGrid() const;
  void schedule(int level);
  void startJob(int level);
  // Under the mutex: records the change. emitPublished() sends the signals
  // after the mutex is released (the receivers lock it to read the field).
  void publish(Level& level, int index, const QRect& dirty);
  void emitPublished();
  void beginStrokeLocked(int maskIndex, const photon::mask::Stroke& params);
  unsigned m_published = 0;  // bit per level
  static QString coverageKey(const photon::mask::Mask& mask,
                             const photon::mask::Grid& grid,
                             const photon::mask::FrameMap& map,
                             const photon::mask::Guide* guide);
  std::shared_ptr<const photon::mask::Guide> m_guide;

  mutable QMutex m_mutex;
  std::array<Level, kLevels> m_levels;
  std::vector<photon::mask::Mask> m_masks;
  photon::mask::FrameMap m_frame;
  int m_overlay = -1;
  int m_strokeMask = -1;
  photon::mask::Stroke m_strokeParams;
  std::vector<std::unique_ptr<QFutureWatcher<JobResult>>> m_watchers;
};
