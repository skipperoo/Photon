#include "MaskTexture.h"

#include <rhi/qrhi.h>

#include <QFloat16>
#include <QQuickWindow>
#include <QSGDynamicTexture>
#include <QSGTextureProvider>

#include "../engine/MaskRenderer.h"
#include "../managers/LogManager.h"
#include "RawViewport.h"

using namespace photon;
using namespace photon::mask;

// The atlas texture: created on the render thread, filled by uploads queued
// from updatePaintNode and committed when the shader binds it.
class MaskSGTexture : public QSGDynamicTexture {
 public:
  ~MaskSGTexture() override { delete m_texture; }

  qint64 comparisonKey() const override { return qint64(quintptr(this)); }
  QRhiTexture* rhiTexture() const override { return m_texture; }
  QSize textureSize() const override { return m_size; }
  bool hasAlphaChannel() const override { return true; }
  bool hasMipmaps() const override { return false; }
  bool updateTexture() override { return false; }

  // `image` is the whole atlas; `rects` the parts that changed (empty:
  // everything).
  void setContent(const QImage& image, const QList<QRect>& rects) {
    const bool resized = image.size() != m_size;
    m_image = image;
    m_size = image.size();
    if (resized || rects.isEmpty() || m_full) {
      m_full = true;
      m_rects.clear();
    } else {
      m_rects += rects;
    }
  }

  void commitTextureOperations(QRhi* rhi,
                               QRhiResourceUpdateBatch* updates) override {
    if (m_image.isNull()) return;
    if (!m_texture || m_texture->pixelSize() != m_size) {
      delete m_texture;
      m_texture = rhi->newTexture(QRhiTexture::RGBA16F, m_image.size());
      if (!m_texture->create()) {
        LogManager::instance()->log(
            "[ MaskTexture.cpp ] - cannot create the mask texture",
            PHOTON_ERROR);
        delete m_texture;
        m_texture = nullptr;
        return;
      }
      m_full = true;
    }
    if (m_full) {
      updates->uploadTexture(
          m_texture, QRhiTextureUploadDescription(
                         {0, 0, QRhiTextureSubresourceUploadDescription(m_image)}));
    } else {
      for (const QRect& r : std::as_const(m_rects)) {
        QRhiTextureSubresourceUploadDescription sub(m_image);
        sub.setSourceTopLeft(r.topLeft());
        sub.setSourceSize(r.size());
        sub.setDestinationTopLeft(r.topLeft());
        updates->uploadTexture(m_texture,
                               QRhiTextureUploadDescription({0, 0, sub}));
      }
    }
    m_full = false;
    m_rects.clear();
    // Uploaded: release the atlas so the item can update it without a copy.
    m_image = QImage();
  }

 private:
  QRhiTexture* m_texture = nullptr;
  QImage m_image;
  QSize m_size;
  QList<QRect> m_rects;
  bool m_full = true;
};

class MaskTextureProvider : public QSGTextureProvider {
 public:
  QSGTexture* texture() const override { return m_texture; }
  MaskSGTexture* maskTexture() {
    if (!m_texture) {
      m_texture = new MaskSGTexture;
      m_texture->setFiltering(QSGTexture::Linear);
      m_texture->setHorizontalWrapMode(QSGTexture::ClampToEdge);
      m_texture->setVerticalWrapMode(QSGTexture::ClampToEdge);
    }
    return m_texture;
  }
  void changed() { emit textureChanged(); }
  ~MaskTextureProvider() override { delete m_texture; }

 private:
  MaskSGTexture* m_texture = nullptr;
};

MaskTexture::MaskTexture(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents, true);
}

MaskTexture::~MaskTexture() {
  // The provider lives on the render thread; schedule its deletion there.
  if (m_provider) {
    if (window())
      window()->scheduleRenderJob(
          QRunnable::create([p = m_provider]() { delete p; }),
          QQuickWindow::BeforeSynchronizingStage);
    else
      delete m_provider;
  }
}

void MaskTexture::releaseResources() {
  if (m_provider && window()) {
    window()->scheduleRenderJob(
        QRunnable::create([p = m_provider]() { delete p; }),
        QQuickWindow::BeforeSynchronizingStage);
    m_provider = nullptr;
  }
  m_uploadedAny = false;
}

MaskRenderer* MaskTexture::renderer() const {
  auto* view = qobject_cast<RawViewport*>(m_viewport.data());
  return view ? view->maskRenderer() : nullptr;
}

void MaskTexture::setViewport(QQuickItem* viewport) {
  if (m_viewport == viewport) return;
  m_viewport = viewport;
  connectRenderer();
  emit viewportChanged();
}

void MaskTexture::setLevel(int level) {
  if (m_level == level) return;
  m_level = level;
  m_uploadedAny = false;
  refreshLayout();
  update();
  emit levelChanged();
}

void MaskTexture::connectRenderer() {
  disconnect(m_connection);
  m_uploadedAny = false;
  if (MaskRenderer* r = renderer()) {
    m_connection = connect(r, &MaskRenderer::fieldChanged, this,
                           [this](int level) {
                             if (level != m_level) return;
                             refreshLayout();
                             update();
                           });
  }
  refreshLayout();
  update();
}

void MaskTexture::refreshLayout() {
  bool active = false;
  QVector4D roi(0, 0, 1, 1);
  int planes = 1;
  QSize gridSize(1, 1);
  float slot[16];
  static_assert(kChannelCount <= 16, "MaskTexture passes 16 slots");
  std::fill(slot, slot + 16, -1.0f);
  if (MaskRenderer* r = renderer()) {
    QMutexLocker lock(&r->mutex());
    const MaskRenderer::Snapshot s = r->snapshot(m_level, ~quint64(0));
    if (s.field && !s.field->isEmpty()) {
      const Field& f = *s.field;
      active = true;
      roi = QVector4D(f.grid.roi.x(), f.grid.roi.y(), f.grid.roi.width(),
                      f.grid.roi.height());
      planes = int((f.channels.size() + 3) / 4);
      gridSize = QSize(f.grid.width, f.grid.height);
      for (size_t i = 0; i < f.channels.size(); ++i)
        slot[f.channels[i]] = float(i);
    }
  }
  std::array<QVector4D, 4> slotVectors;
  for (int k = 0; k < 4; ++k)
    slotVectors[k] = QVector4D(slot[k * 4], slot[k * 4 + 1], slot[k * 4 + 2],
                         slot[k * 4 + 3]);
  if (active == m_active && roi == m_roi && planes == m_planes &&
      gridSize == m_gridSize && slotVectors == m_slots)
    return;
  m_gridSize = gridSize;
  m_active = active;
  m_roi = roi;
  m_planes = planes;
  m_slots = slotVectors;
  emit layoutChanged();
}

QSGTextureProvider* MaskTexture::textureProvider() const {
  if (!m_provider) m_provider = new MaskTextureProvider;
  return m_provider;
}

QSGNode* MaskTexture::updatePaintNode(QSGNode* old, UpdatePaintNodeData*) {
  textureProvider();
  MaskSGTexture* texture = m_provider->maskTexture();
  MaskRenderer* r = renderer();

  QImage atlas;
  QList<QRect> rects;
  {
    std::unique_ptr<QMutexLocker<QMutex>> lock;
    MaskRenderer::Snapshot s;
    if (r) {
      lock = std::make_unique<QMutexLocker<QMutex>>(&r->mutex());
      s = r->snapshot(m_level, m_uploadedAny ? m_uploadedVersion : 0);
    }
    const bool empty = !s.field || s.field->isEmpty();
    if (empty) {
      if (m_uploadedAny && m_atlas.size() == QSize(1, 1) &&
          m_atlasChannels.empty())
        return old;
      m_atlas = QImage(1, 1, QImage::Format_RGBA16FPx4);
      m_atlas.fill(Qt::transparent);
      m_atlasChannels.clear();
      m_uploadedVersion = s.version;
      m_uploadedAny = true;
      texture->setContent(m_atlas, {});
      m_provider->changed();
      return old;
    }
    if (m_uploadedAny && s.version == m_uploadedVersion) return old;

    const Field& f = *s.field;
    const int w = f.grid.width;
    const int h = f.grid.height;
    const int n = int(f.channels.size());
    const int planes = (n + 3) / 4;
    QRect dirty = s.dirty & QRect(0, 0, w, h);
    const QSize size(w * planes, h);
    if (m_atlas.size() != size || m_atlasChannels != f.channels ||
        !m_uploadedAny) {
      m_atlas = QImage(size, QImage::Format_RGBA16FPx4);
      m_atlasChannels = f.channels;
      dirty = QRect(0, 0, w, h);
      rects.clear();  // whole upload
    } else {
      for (int p = 0; p < planes; ++p) rects.append(dirty.translated(p * w, 0));
    }
    // float -> half for the cells that changed.
    for (int y = dirty.top(); y <= dirty.bottom(); ++y) {
      qfloat16* row = reinterpret_cast<qfloat16*>(m_atlas.scanLine(y));
      const float* src = f.data.data() + size_t(y) * w * n;
      for (int x = dirty.left(); x <= dirty.right(); ++x) {
        const float* cell = src + size_t(x) * n;
        for (int p = 0; p < planes; ++p) {
          qfloat16* out = row + (size_t(p) * w + x) * 4;
          for (int k = 0; k < 4; ++k) {
            const int c = p * 4 + k;
            out[k] = qfloat16(c < n ? cell[c] : 0.0f);
          }
        }
      }
    }
    m_uploadedVersion = s.version;
    m_uploadedAny = true;
    atlas = m_atlas;
  }
  texture->setContent(atlas, rects);
  m_provider->changed();
  return old;
}
