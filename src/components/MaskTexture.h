#pragma once

#include <array>

#include <QImage>
#include <QPointer>
#include <QQuickItem>
#include <QVector4D>

class MaskRenderer;
class MaskSGTexture;
class MaskTextureProvider;

// One level of the local delta field (MaskRenderer) as a texture for the
// preview shaders: an RGBA16F atlas with ceil(channels / 4) planes side by
// side, each plane covering `roi` (normalized frame coordinates). Only the
// cells that changed are converted and uploaded, so painting stays cheap.
// Give it to a ShaderEffect as a sampler property; read the layout from
// `roi`, `planes` and the channel slots (-1: the channel is not stored).
class MaskTexture : public QQuickItem {
  Q_OBJECT
  Q_PROPERTY(QQuickItem* viewport READ viewport WRITE setViewport NOTIFY
                 viewportChanged)
  Q_PROPERTY(int level READ level WRITE setLevel NOTIFY levelChanged)
  Q_PROPERTY(bool active READ active NOTIFY layoutChanged)
  Q_PROPERTY(QVector4D roi READ roi NOTIFY layoutChanged)
  Q_PROPERTY(int planes READ planes NOTIFY layoutChanged)
  // Cells of one plane (the atlas is planes x gridSize wide).
  Q_PROPERTY(QSize gridSize READ gridSize NOTIFY layoutChanged)
  // The texture slot of each photon::mask::Channel (-1: not stored):
  // channels 0-3, 4-7, 8-11 and 12-15.
  Q_PROPERTY(QVector4D slotsA READ slotsA NOTIFY layoutChanged)
  Q_PROPERTY(QVector4D slotsB READ slotsB NOTIFY layoutChanged)
  Q_PROPERTY(QVector4D slotsC READ slotsC NOTIFY layoutChanged)
  Q_PROPERTY(QVector4D slotsD READ slotsD NOTIFY layoutChanged)

 public:
  explicit MaskTexture(QQuickItem* parent = nullptr);
  ~MaskTexture() override;

  QQuickItem* viewport() const { return m_viewport; }
  void setViewport(QQuickItem* viewport);
  int level() const { return m_level; }
  void setLevel(int level);
  bool active() const { return m_active; }
  QVector4D roi() const { return m_roi; }
  int planes() const { return m_planes; }
  QSize gridSize() const { return m_gridSize; }
  QVector4D slotsA() const { return m_slots[0]; }
  QVector4D slotsB() const { return m_slots[1]; }
  QVector4D slotsC() const { return m_slots[2]; }
  QVector4D slotsD() const { return m_slots[3]; }

  bool isTextureProvider() const override { return true; }
  QSGTextureProvider* textureProvider() const override;

 signals:
  void viewportChanged();
  void levelChanged();
  void layoutChanged();

 protected:
  QSGNode* updatePaintNode(QSGNode* old, UpdatePaintNodeData*) override;
  void releaseResources() override;

 private:
  void connectRenderer();
  void refreshLayout();
  MaskRenderer* renderer() const;

  QPointer<QQuickItem> m_viewport;
  QMetaObject::Connection m_connection;
  int m_level = 0;
  bool m_active = false;
  QVector4D m_roi{0, 0, 1, 1};
  int m_planes = 1;
  QSize m_gridSize{1, 1};
  std::array<QVector4D, 4> m_slots{QVector4D(-1, -1, -1, -1),
                                   QVector4D(-1, -1, -1, -1),
                                   QVector4D(-1, -1, -1, -1),
                                   QVector4D(-1, -1, -1, -1)};

  // Render thread.
  mutable MaskTextureProvider* m_provider = nullptr;
  QImage m_atlas;  // RGBA16FPx4, CPU copy of the texture
  std::vector<int> m_atlasChannels;
  quint64 m_uploadedVersion = 0;
  bool m_uploadedAny = false;
};
