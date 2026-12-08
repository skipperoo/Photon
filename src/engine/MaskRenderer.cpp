#include "MaskRenderer.h"

#include <utility>

#include <QCryptographicHash>
#include <QJsonDocument>
#include <QtConcurrent/QtConcurrent>


using namespace photon::mask;

namespace {

// Dirty rectangles kept per level, so a texture that missed a few versions
// can still upload only what changed.
constexpr size_t kDirtyHistory = 32;

}  // namespace

MaskRenderer::MaskRenderer(QObject* parent) : QObject(parent) {}

MaskRenderer::~MaskRenderer() {
  for (auto& w : m_watchers) w->waitForFinished();
}

QString MaskRenderer::coverageKey(const Mask& mask, const Grid& grid,
                                  const FrameMap& map, const Guide* guide) {
  QCryptographicHash h(QCryptographicHash::Md5);
  auto add = [&](double v) {
    h.addData(QByteArrayView(reinterpret_cast<const char*>(&v), sizeof(v)));
  };
  add(grid.roi.x());
  add(grid.roi.y());
  add(grid.roi.width());
  add(grid.roi.height());
  add(grid.width);
  add(grid.height);
  const QTransform& t = map.sourceToFrame;
  for (double v : {t.m11(), t.m12(), t.m21(), t.m22(), t.dx(), t.dy(),
                   map.sourceSize.width(), map.sourceSize.height(),
                   map.frameSize.width(), map.frameSize.height()})
    add(v);
  add(mask.edgeAware ? 1.0 : 0.0);
  if (needsGuide(mask)) add(guide ? double(guide->id) : -1.0);
  for (const Component& c : mask.components) {
    const QByteArray j = QJsonDocument(componentToJson(c)).toJson(QJsonDocument::Compact);
    h.addData(j);
  }
  for (const Stroke& s : mask.strokes) {
    add(s.erase ? 1.0 : 0.0);
    for (float p : s.pressure) add(p);
    add(s.radius);
    add(s.feather);
    add(s.flow);
    for (const QPointF& p : s.points) {
      add(p.x());
      add(p.y());
    }
    add(-1.0);
  }
  return QString::fromLatin1(h.result().toHex());
}

Grid MaskRenderer::baseGrid() const {
  const double fw = m_frame.frameSize.width();
  const double fh = m_frame.frameSize.height();
  if (fw <= 0.0 || fh <= 0.0) return Grid{};
  const double scale = std::min(1.0, kBaseLongEdge / std::max(fw, fh));
  return Grid{QRectF(0, 0, 1, 1), std::max(1, int(std::lround(fw * scale))),
              std::max(1, int(std::lround(fh * scale)))};
}

bool MaskRenderer::hasMasks() const {
  QMutexLocker lock(&m_mutex);
  return !m_masks.empty();
}

void MaskRenderer::setMasks(const std::vector<Mask>& masks) {
  m_masks = masks;
  if (m_overlay >= int(m_masks.size())) m_overlay = -1;
  schedule(0);
  schedule(1);
}

void MaskRenderer::setFrame(const FrameMap& map) {
  if (map.sourceToFrame == m_frame.sourceToFrame &&
      map.sourceSize == m_frame.sourceSize &&
      map.frameSize == m_frame.frameSize)
    return;
  m_frame = map;
  m_levels[0].grid = baseGrid();
  schedule(0);
  schedule(1);
}

void MaskRenderer::setOverlayMask(int index) {
  if (index >= int(m_masks.size())) index = -1;
  if (index == m_overlay) return;
  m_overlay = index;
  schedule(0);
  schedule(1);
}

void MaskRenderer::setGuide(std::shared_ptr<const Guide> guide) {
  if (guide == m_guide) return;
  m_guide = std::move(guide);
  schedule(0);
  schedule(1);
}

void MaskRenderer::setDetailGrid(const Grid& grid) {
  Level& level = m_levels[1];
  if (grid.roi == level.grid.roi && grid.width == level.grid.width &&
      grid.height == level.grid.height)
    return;
  level.grid = grid;
  schedule(1);
}

void MaskRenderer::publish(Level& level, int index, const QRect& dirty) {
  level.version++;
  level.history.emplace_back(level.version, dirty);
  while (level.history.size() > kDirtyHistory) level.history.pop_front();
  m_published |= 1u << index;
}

void MaskRenderer::emitPublished() {
  const unsigned levels = std::exchange(m_published, 0u);
  for (int i = 0; i < kLevels; ++i)
    if (levels & (1u << i)) emit fieldChanged(i);
}

MaskRenderer::Snapshot MaskRenderer::snapshot(int index,
                                              quint64 sinceVersion) const {
  Snapshot out;
  if (index < 0 || index >= kLevels) return out;
  const Level& level = m_levels[index];
  out.field = &level.field;
  out.version = level.version;
  const QRect all(0, 0, level.field.grid.width, level.field.grid.height);
  if (sinceVersion == level.version) return out;
  if (level.history.empty() || sinceVersion + 1 < level.history.front().first) {
    out.dirty = all;
    return out;
  }
  for (const auto& [version, rect] : level.history)
    if (version > sinceVersion) out.dirty |= rect;
  return out;
}

namespace {
std::vector<const Coverage*> coveragePointers(
    const std::vector<std::shared_ptr<Coverage>>& coverages) {
  std::vector<const Coverage*> out;
  out.reserve(coverages.size());
  for (const auto& c : coverages) out.push_back(c.get());
  return out;
}
}  // namespace

void MaskRenderer::schedule(int index) {
  Level& level = m_levels[index];
  if (index == 0) level.grid = baseGrid();
  level.generation++;
  if (m_strokeMask >= 0) return;  // the live stroke owns the fields
  if (level.running) {
    level.pending = true;  // started with the latest inputs when this ends
    return;
  }
  startJob(index);
}

void MaskRenderer::startJob(int index) {
  Level& level = m_levels[index];
  level.running = true;
  level.pending = false;
  const quint64 generation = level.generation;
  const Grid grid = level.grid;
  const FrameMap map = m_frame;
  const std::vector<Mask> masks = m_masks;
  const int overlay = m_overlay;
  std::vector<CoveragePtr> previous;
  std::vector<QString> previousKeys;
  {
    QMutexLocker lock(&m_mutex);
    previous = level.coverages;
    previousKeys = level.coverageKeys;
  }
  // Coverages are reused by key (shared, never written by the job).
  const std::shared_ptr<const Guide> guide = m_guide;
  auto job = [index, generation, grid, map, masks, overlay, previous,
              previousKeys, guide]() {
    JobResult r;
    r.level = index;
    r.generation = generation;
    if (grid.isEmpty() || masks.empty()) {
      r.field.grid = grid;
      return r;
    }
    r.coverages.resize(masks.size());
    r.coverageKeys.resize(masks.size());
    for (size_t i = 0; i < masks.size(); ++i) {
      const bool needed = int(i) == overlay ||
                          (masks[i].visible && !masks[i].adjust.isZero());
      if (!needed) continue;
      const QString key = coverageKey(masks[i], grid, map, guide.get());
      r.coverageKeys[i] = key;
      for (size_t k = 0; k < previousKeys.size() && k < previous.size(); ++k) {
        if (previousKeys[k] == key && previous[k]) {
          r.coverages[i] = previous[k];
          break;
        }
      }
      if (!r.coverages[i])
        r.coverages[i] =
            std::make_shared<Coverage>(rasterize(masks[i], map, grid, guide.get()));
    }
    r.field = compositeCoverages(masks, coveragePointers(r.coverages), grid,
                                 overlay);
    return r;
  };

  auto watcher = std::make_unique<QFutureWatcher<JobResult>>();
  QFutureWatcher<JobResult>* w = watcher.get();
  connect(w, &QFutureWatcher<JobResult>::finished, this, [this, w]() {
    JobResult r = w->result();
    // Drop finished watchers (this one is deleted later, outside its signal).
    for (auto it = m_watchers.begin(); it != m_watchers.end(); ++it) {
      if (it->get() == w) {
        it->release()->deleteLater();
        m_watchers.erase(it);
        break;
      }
    }
    Level& level = m_levels[r.level];
    level.running = false;
    if (r.generation == level.generation && m_strokeMask < 0) {
      {
        QMutexLocker lock(&m_mutex);
        level.field = std::move(r.field);
        level.coverages = std::move(r.coverages);
        level.coverageKeys = std::move(r.coverageKeys);
        publish(level, r.level,
                QRect(0, 0, level.field.grid.width, level.field.grid.height));
      }
      emitPublished();
    }
    if (level.pending && m_strokeMask < 0) startJob(r.level);
  });
  w->setFuture(QtConcurrent::run(job));
  m_watchers.push_back(std::move(watcher));
}

void MaskRenderer::beginStroke(int maskIndex, const Stroke& params) {
  if (maskIndex < 0 || maskIndex >= int(m_masks.size())) return;
  m_strokeMask = maskIndex;
  m_strokeParams = params;
  QMutexLocker lock(&m_mutex);
  beginStrokeLocked(maskIndex, params);
  lock.unlock();
  emitPublished();
}

void MaskRenderer::beginStrokeLocked(int maskIndex, const Stroke& params) {
  for (int i = 0; i < kLevels; ++i) {
    Level& level = m_levels[i];
    level.generation++;  // pending jobs are now stale
    level.stroke.reset();
    if (level.grid.isEmpty()) continue;
    // The field must be on this grid with this mask's channels; otherwise
    // composite it here once (a new mask, a grid not rendered yet).
    const std::vector<int> wanted = [&] {
      std::vector<int> c = activeChannels(m_masks);
      if (m_overlay >= 0) c.push_back(Overlay);
      return c;
    }();
    const bool fieldCurrent =
        level.field.grid.width == level.grid.width &&
        level.field.grid.height == level.grid.height &&
        level.field.grid.roi == level.grid.roi &&
        level.field.channels == wanted;
    level.coverages.resize(m_masks.size());
    level.coverageKeys.resize(m_masks.size());
    const size_t cells = size_t(level.grid.width) * size_t(level.grid.height);
    if (!fieldCurrent) {
      for (size_t k = 0; k < m_masks.size(); ++k) {
        if (!level.coverages[k] || level.coverages[k]->values.size() != cells) {
          level.coverages[k] = std::make_shared<Coverage>(
              rasterize(m_masks[k], m_frame, level.grid, m_guide.get()));
          level.coverageKeys[k] =
              coverageKey(m_masks[k], level.grid, m_frame, m_guide.get());
        }
      }
      level.field =
          compositeCoverages(m_masks, coveragePointers(level.coverages),
                             level.grid, m_overlay);
      publish(level, i, QRect(0, 0, level.grid.width, level.grid.height));
    }
    CoveragePtr& cov = level.coverages[maskIndex];
    if (!cov || cov->values.size() != cells)
      cov = std::make_shared<Coverage>(
          rasterize(m_masks[maskIndex], m_frame, level.grid, m_guide.get()));
    else if (cov.use_count() > 1)
      cov = std::make_shared<Coverage>(*cov);  // a job still reads it
    level.coverageKeys[maskIndex].clear();  // changes with the stroke
    level.stroke.begin(level.grid, m_frame, params, *cov);
  }
}

void MaskRenderer::addStrokePoint(const QPointF& sourcePoint, float pressure) {
  if (m_strokeMask < 0) return;
  {
    QMutexLocker lock(&m_mutex);
    for (int i = 0; i < kLevels; ++i) {
      Level& level = m_levels[i];
      if (!level.stroke.isActive()) continue;
      if (!level.coverages[m_strokeMask]) continue;
      Coverage& cov = *level.coverages[m_strokeMask];
      const QRect changed = level.stroke.add(sourcePoint, cov, pressure);
      if (changed.isEmpty()) continue;
      compositeRect(m_masks, coveragePointers(level.coverages), m_overlay,
                    changed, level.field);
      publish(level, i, changed);
    }
  }
  emitPublished();
}

void MaskRenderer::endStroke() {
  if (m_strokeMask < 0) return;
  m_strokeMask = -1;
  QMutexLocker lock(&m_mutex);
  for (Level& level : m_levels) level.stroke.reset();
}
