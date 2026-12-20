#include "RawViewport.h"

#include "../engine/DeviceMemory.h"
#include "../engine/ToneMath.h"
#include "../engine/WhiteBalance.h"

#include <QBuffer>
#include <QCursor>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QPainter>
#include <QRgba64>
#include <QSGTexture>
#include <QtMath>
#include <cstdio>

#include "managers/AppStateManager.h"
#include "managers/LogManager.h"

using namespace photon;

RawViewport::RawViewport(QQuickItem* parent) : QQuickItem(parent) {
  setFlag(ItemHasContents, true);

  connect(this, &QQuickItem::windowChanged, this, [this](QQuickWindow* window) {
    if (window) {
      connect(window, &QQuickWindow::sceneGraphInitialized, this,
              [this, window]() {
                m_engine.setRhi(window->rhi());
                m_engine.setWindow(window);
              });
      if (window->isSceneGraphInitialized()) {
        m_engine.setRhi(window->rhi());
        m_engine.setWindow(window);
      }
    }
  });

  connect(this, &QQuickItem::widthChanged, this,
          [this]() { m_engine.setViewportSize(QSize(width(), height())); });
  connect(this, &QQuickItem::heightChanged, this,
          [this]() { m_engine.setViewportSize(QSize(width(), height())); });

  connect(&m_engine, &RawEngine::imageLoaded, this,
          &RawViewport::onImageLoaded);
  connect(&m_engine, &RawEngine::errorOccurred, this, [this](const QString& error) {
    LogManager::instance()->log(QString("[ RawViewport.cpp ] - %1 (%2)").arg(error, m_engine.source()),
                                PHOTON_ERROR);
    emit loadFailed(error);
  });
  connect(&m_engine, &RawEngine::sourceChanged, this, [this]() {
    emit sourceChanged();
    update();
  });

  // Basic Adjustment Connections
  connect(&m_engine, &RawEngine::exposureChanged, this, [this]() {
    emit exposureChanged();
    update();
  });
  connect(&m_engine, &RawEngine::contrastChanged, this, [this]() {
    emit contrastChanged();
    update();
  });
  connect(&m_engine, &RawEngine::highlightsChanged, this, [this]() {
    emit highlightsChanged();
    update();
  });
  connect(&m_engine, &RawEngine::shadowsChanged, this, [this]() {
    emit shadowsChanged();
    update();
  });
  connect(&m_engine, &RawEngine::whitesChanged, this, [this]() {
    emit whitesChanged();
    update();
  });
  connect(&m_engine, &RawEngine::sceneWhiteChanged, this, [this]() {
    emit sceneWhiteChanged();
    update();
  });
  connect(&m_engine, &RawEngine::sceneStatsChanged, this, [this]() {
    emit sceneStatsChanged();
    update();
  });
  connect(&m_engine, &RawEngine::blacksChanged, this, [this]() {
    emit blacksChanged();
    update();
  });

  connect(&m_engine, &RawEngine::adaptationChanged, this, [this]() {
    emit adaptationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::vibranceChanged, this, [this]() {
    emit vibranceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::saturationChanged, this, [this]() {
    emit saturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::temperatureKelvinChanged, this, [this]() {
    emit temperatureKelvinChanged();
    update();
  });
  connect(&m_engine, &RawEngine::asShotKelvinChanged, this, [this]() {
    emit asShotKelvinChanged();
  });
  connect(&m_engine, &RawEngine::whiteBalanceGainsChanged, this, [this]() {
    emit whiteBalanceGainsChanged();
    update();
  });
  connect(&m_engine, &RawEngine::isBitmapSourceChanged, this, [this]() {
    emit isBitmapSourceChanged();
  });
  connect(&m_engine, &RawEngine::temperatureChanged, this, [this]() {
    emit temperatureChanged();
    update();
  });
  connect(&m_engine, &RawEngine::tintChanged, this, [this]() {
    emit tintChanged();
    update();
  });
  connect(&m_engine, &RawEngine::lensProfileEnabledChanged, this, [this]() {
    emit lensProfileEnabledChanged();
    update();
  });
  connect(&m_engine, &RawEngine::lensProfileDistortionChanged, this, [this]() {
    emit lensProfileDistortionChanged();
  });
  connect(&m_engine, &RawEngine::lensProfileVignettingChanged, this, [this]() {
    emit lensProfileVignettingChanged();
  });
  connect(&m_engine, &RawEngine::lensProfileCAChanged, this, [this]() {
    emit lensProfileCAChanged();
  });
  connect(&m_engine, &RawEngine::lensProfileNameChanged, this, [this]() {
    emit lensProfileNameChanged();
  });
  connect(&m_engine, &RawEngine::lensShaderChanged, this, [this]() {
    emit lensShaderChanged();
    update();
  });
  connect(&m_engine, &RawEngine::lensProfileMakerChanged, this, [this]() {
    emit lensProfileMakerChanged();
  });
  connect(&m_engine, &RawEngine::lensProfileLensChanged, this, [this]() {
    emit lensProfileLensChanged();
  });
  connect(&m_engine, &RawEngine::lensProfileMakersChanged, this, [this]() {
    emit lensProfileMakersChanged();
  });
  connect(&m_engine, &RawEngine::lensProfileLensesChanged, this, [this]() {
    emit lensProfileLensesChanged();
  });
  connect(&m_engine, &RawEngine::lensProfileEffectiveChanged, this, [this]() {
    emit lensProfileEffectiveChanged();
  });
  connect(&m_engine, &RawEngine::processVersionChanged, this, [this]() {
    emit processVersionChanged();
  });
  connect(&m_engine, &RawEngine::historyChanged, this, [this]() {
    emit historyChanged();
  });
  connect(&m_engine, &RawEngine::toneCurveModeChanged, this, [this]() {
    emit toneCurveModeChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveShadowsChanged, this,
          [this]() {
            emit toneCurveShadowsChanged();
            update();
          });
  connect(&m_engine, &RawEngine::toneCurveDarksChanged, this, [this]() {
    emit toneCurveDarksChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveLightsChanged, this, [this]() {
    emit toneCurveLightsChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveHighlightsChanged, this, [this]() {
    emit toneCurveHighlightsChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveSplitShadowsChanged, this,
          [this]() {
            emit toneCurveSplitShadowsChanged();
            update();
          });
  connect(&m_engine, &RawEngine::toneCurveSplitMidChanged, this, [this]() {
    emit toneCurveSplitMidChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveSplitHighlightsChanged, this,
          [this]() {
            emit toneCurveSplitHighlightsChanged();
            update();
          });
  connect(&m_engine, &RawEngine::calibShadowsTintChanged, this, [this]() {
    emit calibShadowsTintChanged();
    update();
  });
  connect(&m_engine, &RawEngine::calibRedHueChanged, this, [this]() {
    emit calibRedHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::calibRedSatChanged, this, [this]() {
    emit calibRedSatChanged();
    update();
  });
  connect(&m_engine, &RawEngine::calibGreenHueChanged, this, [this]() {
    emit calibGreenHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::calibGreenSatChanged, this, [this]() {
    emit calibGreenSatChanged();
    update();
  });
  connect(&m_engine, &RawEngine::calibBlueHueChanged, this, [this]() {
    emit calibBlueHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::calibBlueSatChanged, this, [this]() {
    emit calibBlueSatChanged();
    update();
  });
  connect(&m_engine, &RawEngine::calibrationMatrixChanged, this, [this]() {
    emit calibrationMatrixChanged();
    update();
  });
  connect(&m_engine, &RawEngine::profileChanged, this, [this]() {
    emit profileChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixRedChanged, this, [this]() {
    emit bwMixRedChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixOrangeChanged, this, [this]() {
    emit bwMixOrangeChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixYellowChanged, this, [this]() {
    emit bwMixYellowChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixGreenChanged, this, [this]() {
    emit bwMixGreenChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixAquaChanged, this, [this]() {
    emit bwMixAquaChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixBlueChanged, this, [this]() {
    emit bwMixBlueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixPurpleChanged, this, [this]() {
    emit bwMixPurpleChanged();
    update();
  });
  connect(&m_engine, &RawEngine::bwMixMagentaChanged, this, [this]() {
    emit bwMixMagentaChanged();
    update();
  });
  connect(&m_engine, &RawEngine::isDefaultChanged, this,
          &RawViewport::isDefaultChanged);
  connect(&m_engine, &RawEngine::geometryBakedChanged, this,
          &RawViewport::geometryBakedChanged);

  // Creative Connections
  connect(&m_engine, &RawEngine::grainAmountChanged, this, [this]() {
    emit grainAmountChanged();
    update();
  });
  connect(&m_engine, &RawEngine::grainSizeChanged, this, [this]() {
    emit grainSizeChanged();
    update();
  });
  connect(&m_engine, &RawEngine::grainRoughnessChanged, this, [this]() {
    emit grainRoughnessChanged();
    update();
  });
  connect(&m_engine, &RawEngine::vignetteAmountChanged, this, [this]() {
    emit vignetteAmountChanged();
    update();
  });
  connect(&m_engine, &RawEngine::vignetteMidpointChanged, this, [this]() {
    emit vignetteMidpointChanged();
    update();
  });
  connect(&m_engine, &RawEngine::vignetteRoundnessChanged, this, [this]() {
    emit vignetteRoundnessChanged();
    update();
  });
  connect(&m_engine, &RawEngine::vignetteFeatherChanged, this, [this]() {
    emit vignetteFeatherChanged();
    update();
  });
  connect(&m_engine, &RawEngine::denoiseAmountChanged, this, [this]() {
    emit denoiseAmountChanged();
    update();
  });
  connect(&m_engine, &RawEngine::denoiseSearchWindowChanged, this, [this]() {
    emit denoiseSearchWindowChanged();
    update();
  });
  connect(&m_engine, &RawEngine::denoiseGroupSizeChanged, this, [this]() {
    emit denoiseGroupSizeChanged();
    update();
  });
  connect(&m_engine, &RawEngine::denoiseChromaRadiusChanged, this, [this]() {
    emit denoiseChromaRadiusChanged();
    update();
  });
  connect(&m_engine, &RawEngine::denoiseChromaAmountChanged, this, [this]() {
    emit denoiseChromaAmountChanged();
    update();
  });
  connect(&m_engine, &RawEngine::denoiseChromaBm3dChanged, this, [this]() {
    emit denoiseChromaBm3dChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cameraLookAmountChanged, this, [this]() {
    emit cameraLookAmountChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cameraLookAvailableChanged, this, [this]() {
    emit cameraLookAvailableChanged();
  });
  connect(&m_engine, &RawEngine::clarityChanged, this, [this]() {
    emit clarityChanged();
    update();
  });
  connect(&m_engine, &RawEngine::dehazeChanged, this, [this]() {
    emit dehazeChanged();
    update();
  });
  connect(&m_engine, &RawEngine::structureChanged, this, [this]() {
    emit structureChanged();
    update();
  });
  connect(&m_engine, &RawEngine::centreChanged, this, [this]() {
    emit centreChanged();
    update();
  });
  connect(&m_engine, &RawEngine::sharpnessChanged, this, [this]() {
    emit sharpnessChanged();
    update();
  });
  connect(&m_engine, &RawEngine::sharpenMaskChanged, this, [this]() {
    emit sharpenMaskChanged();
    update();
  });
  connect(&m_engine, &RawEngine::maskFeatherChanged, this, [this]() {
    emit maskFeatherChanged();
    update();
  });
  connect(&m_engine, &RawEngine::focusDetectChanged, this, [this]() {
    emit focusDetectChanged();
    update();
  });
  connect(&m_engine, &RawEngine::denoiseEnabledChanged, this, [this]() {
    emit denoiseEnabledChanged();
    update();
  });
  connect(&m_engine, &RawEngine::isDenoisingChanged, this,
          [this]() { emit isDenoisingChanged(); });
  connect(&m_engine, &RawEngine::isLoadingChanged, this,
          [this]() { emit isLoadingChanged(); });
  connect(&m_engine, &RawEngine::previewPathChanged, this,
          [this]() { emit previewPathChanged(); });
  connect(&m_engine, &RawEngine::previewImageChanged, this, [this]() {
    emit previewImageChanged();
    m_textureDirty = true;
    update();
  });
  connect(&m_engine, &RawEngine::isPanningChanged, this,
          [this]() { emit isPanningChanged(); });
  connect(&m_engine, &RawEngine::denoisingFinished, this, [this]() {
    m_textureDirty = true;
    update();
  });
  connect(&m_engine, &RawEngine::masksChanged, this,
          &RawViewport::masksChanged);
  connect(&m_engine, &RawEngine::aiMaskStateChanged, this,
          &RawViewport::aiMaskStateChanged);
  connect(&m_engine, &RawEngine::masksChanged, this,
          &RawViewport::scheduleMaskDetail);
  connect(&m_engine, &RawEngine::spotsChanged, this, &RawViewport::spotsChanged);
  connect(&m_engine, &RawEngine::selectedSpotChanged, this,
          &RawViewport::selectedSpotChanged);
  connect(&m_engine, &RawEngine::selectedMaskChanged, this,
          &RawViewport::selectedMaskChanged);
  // Low memory: the decode's resolution follows the zoom once it settles
  // (a pinch crosses the threshold back and forth).
  m_resolutionTimer.setSingleShot(true);
  m_resolutionTimer.setInterval(300);
  connect(&m_resolutionTimer, &QTimer::timeout, this, [this]() {
    if (m_imageWidth <= 0) return;
    // Half size while it has as many pixels as the screen shows of the
    // photo; back to it below 90% (no switching back and forth).
    const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
    const double shown = calculateTargetRect().width() * dpr;
    const bool half = m_engine.halfSize();
    const double halfPixels = half ? m_imageWidth : m_imageWidth / 2.0;
    m_engine.setHalfSize(half ? shown <= halfPixels : shown < halfPixels * 0.9);
  });
  m_maskDetailTimer.setSingleShot(true);
  m_maskDetailTimer.setInterval(60);
  connect(&m_maskDetailTimer, &QTimer::timeout, this,
          &RawViewport::updateMaskDetail);
  connect(this, &RawViewport::imageRectChanged, this,
          &RawViewport::scheduleMaskDetail);
  connect(this, &RawViewport::imageRectChanged, this,
          &RawViewport::brushScaleChanged);
  connect(&m_engine, &RawEngine::maskFrameChanged, this,
          &RawViewport::brushScaleChanged);
  connect(&m_engine, &RawEngine::maskFrameChanged, this,
          &RawViewport::scheduleMaskDetail);
  connect(&m_engine, &RawEngine::imageLoaded, this,
          &RawViewport::scheduleMaskDetail);
  connect(this, &QQuickItem::widthChanged, this,
          &RawViewport::scheduleMaskDetail);
  connect(this, &QQuickItem::heightChanged, this,
          &RawViewport::scheduleMaskDetail);
  connect(&m_engine, &RawEngine::toneMaskChanged, this,
          &RawViewport::toneMaskChanged);
  connect(&m_engine, &RawEngine::denoisingFinished, this,
          &RawViewport::toneMaskRoiChanged);

  // The tone band safety scale depends on the four band sliders and the
  // Highlights centre (scene white, exposure).
  for (auto sig : {&RawEngine::highlightsChanged, &RawEngine::shadowsChanged,
                   &RawEngine::whitesChanged, &RawEngine::blacksChanged,
                   &RawEngine::sceneStatsChanged, &RawEngine::sceneWhiteChanged,
                   &RawEngine::exposureChanged}) {
    connect(&m_engine, sig, this, &RawViewport::toneBandScaleChanged);
  }

  connect(&m_engine, &RawEngine::denoiseModeChanged, this, [this]() {
    emit denoiseModeChanged();
    m_textureDirty = true;
    update();
  });
  connect(&m_engine, &RawEngine::denoiseColorChanged, this,
          &RawViewport::denoiseColorChanged);
  connect(&m_engine, &RawEngine::aiDenoiseStateChanged, this,
          &RawViewport::aiDenoiseStateChanged);
  // AI denoise blends into the develop source in place: re-upload it.
  connect(&m_engine, &RawEngine::sourcePixelsChanged, this, [this]() {
    m_textureDirty = true;
    update();
  });

  // HSL Connections
  connect(&m_engine, &RawEngine::hslRedHueChanged, this, [this]() {
    emit hslRedHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslRedSaturationChanged, this, [this]() {
    emit hslRedSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslRedLuminanceChanged, this, [this]() {
    emit hslRedLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslOrangeHueChanged, this, [this]() {
    emit hslOrangeHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslOrangeSaturationChanged, this, [this]() {
    emit hslOrangeSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslOrangeLuminanceChanged, this, [this]() {
    emit hslOrangeLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslYellowHueChanged, this, [this]() {
    emit hslYellowHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslYellowSaturationChanged, this, [this]() {
    emit hslYellowSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslYellowLuminanceChanged, this, [this]() {
    emit hslYellowLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslGreenHueChanged, this, [this]() {
    emit hslGreenHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslGreenSaturationChanged, this, [this]() {
    emit hslGreenSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslGreenLuminanceChanged, this, [this]() {
    emit hslGreenLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslAquaHueChanged, this, [this]() {
    emit hslAquaHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslAquaSaturationChanged, this, [this]() {
    emit hslAquaSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslAquaLuminanceChanged, this, [this]() {
    emit hslAquaLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslBlueHueChanged, this, [this]() {
    emit hslBlueHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslBlueSaturationChanged, this, [this]() {
    emit hslBlueSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslBlueLuminanceChanged, this, [this]() {
    emit hslBlueLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslPurpleHueChanged, this, [this]() {
    emit hslPurpleHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslPurpleSaturationChanged, this, [this]() {
    emit hslPurpleSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslPurpleLuminanceChanged, this, [this]() {
    emit hslPurpleLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslMagentaHueChanged, this, [this]() {
    emit hslMagentaHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslMagentaSaturationChanged, this, [this]() {
    emit hslMagentaSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::hslMagentaLuminanceChanged, this, [this]() {
    emit hslMagentaLuminanceChanged();
    update();
  });

  // Color Grading Connections
  connect(&m_engine, &RawEngine::cgShadowsHueChanged, this, [this]() {
    emit cgShadowsHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgShadowsSaturationChanged, this, [this]() {
    emit cgShadowsSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgShadowsLuminanceChanged, this, [this]() {
    emit cgShadowsLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgMidtonesHueChanged, this, [this]() {
    emit cgMidtonesHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgMidtonesSaturationChanged, this, [this]() {
    emit cgMidtonesSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgMidtonesLuminanceChanged, this, [this]() {
    emit cgMidtonesLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgHighlightsHueChanged, this, [this]() {
    emit cgHighlightsHueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgHighlightsSaturationChanged, this, [this]() {
    emit cgHighlightsSaturationChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgHighlightsLuminanceChanged, this, [this]() {
    emit cgHighlightsLuminanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgBalanceChanged, this, [this]() {
    emit cgBalanceChanged();
    update();
  });
  connect(&m_engine, &RawEngine::cgBlendingChanged, this, [this]() {
    emit cgBlendingChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveLumaChanged, this, [this]() {
    emit toneCurveLumaChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveRedChanged, this, [this]() {
    emit toneCurveRedChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveGreenChanged, this, [this]() {
    emit toneCurveGreenChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveBlueChanged, this, [this]() {
    emit toneCurveBlueChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneLutVersionChanged, this, [this]() {
    emit toneLutVersionChanged();
    update();
  });
  connect(&m_engine, &RawEngine::toneCurveActiveChanged, this, [this]() {
    emit toneCurveActiveChanged();
    update();
  });
  connect(&m_engine, &RawEngine::histogramChanged, this,
          &RawViewport::histogramChanged);
  connect(&m_engine, &RawEngine::metadataChanged, this,
          &RawViewport::metadataChanged);
  connect(&m_engine, &RawEngine::orientationChanged, this,
          &RawViewport::orientationChanged);
  connect(&m_engine, &RawEngine::cropRectChanged, this,
          &RawViewport::cropRectChanged);
  connect(&m_engine, &RawEngine::cropAspectRatioChanged, this,
          &RawViewport::cropAspectRatioChanged);
  connect(&m_engine, &RawEngine::straightenAngleChanged, this,
          &RawViewport::straightenAngleChanged);
  connect(&m_engine, &RawEngine::orientationStepsChanged, this,
          &RawViewport::orientationStepsChanged);
  connect(&m_engine, &RawEngine::flipHorizontalChanged, this,
          &RawViewport::flipHorizontalChanged);
  connect(&m_engine, &RawEngine::flipVerticalChanged, this,
          &RawViewport::flipVerticalChanged);

  // History Connections
  connect(&m_engine, &RawEngine::editStackChanged, this,
          &RawViewport::editStackChanged);
  connect(&m_engine, &RawEngine::canUndoChanged, this,
          [this]() { emit canUndoChanged(); });
  connect(&m_engine, &RawEngine::canRedoChanged, this,
          [this]() { emit canRedoChanged(); });
}

void RawViewport::setSource(const QString& source) {
  LogManager::instance()->log(QString("[ RawViewport ] - setSource START: %1").arg(source), PHOTON_DEBUG);

  if (m_engine.source() == source) {
    LogManager::instance()->log("[ RawViewport ] - setSource: same source, skipping", PHOTON_DEBUG);
    return;
  }

  // Clear all image state immediately to prevent showing old image
  m_imageWidth = 0;
  m_imageHeight = 0;
  m_bufferWidth = 0;
  m_bufferHeight = 0;
  m_showingPreview = false;
  m_textureDirty = true;

  // Force immediate clear of the texture node
  // This ensures the old image is removed before the new one loads
  update();

  LogManager::instance()->log("[ RawViewport ] - setSource: calling m_engine.setSource", PHOTON_DEBUG);
  m_engine.setSource(source);

  LogManager::instance()->log("[ RawViewport ] - setSource: emitting sourceChanged", PHOTON_DEBUG);
  emit sourceChanged();
  update();

  LogManager::instance()->log("[ RawViewport ] - setSource END", PHOTON_DEBUG);
}

void RawViewport::setExposure(float ev) {
  if (qFuzzyCompare(m_engine.exposure(), ev)) return;
  m_engine.setExposure(ev);
  emit exposureChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setContrast(float val) {
  if (qFuzzyCompare(m_engine.contrast(), val)) return;
  m_engine.setContrast(val);
  emit contrastChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setHighlights(float val) {
  if (qFuzzyCompare(m_engine.highlights(), val)) return;
  m_engine.setHighlights(val);
  emit highlightsChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setShadows(float val) {
  if (qFuzzyCompare(m_engine.shadows(), val)) return;
  m_engine.setShadows(val);
  emit shadowsChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setWhites(float val) {
  if (qFuzzyCompare(m_engine.whites(), val)) return;
  m_engine.setWhites(val);
  emit whitesChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBlacks(float val) {
  if (qFuzzyCompare(m_engine.blacks(), val)) return;
  m_engine.setBlacks(val);
  emit blacksChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setAdaptation(float val) {
  if (qFuzzyCompare(m_engine.adaptation(), val)) return;
  m_engine.setAdaptation(val);
  emit adaptationChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setVibrance(float val) {
  if (qFuzzyCompare(m_engine.vibrance(), val)) return;
  m_engine.setVibrance(val);
  emit vibranceChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setSaturation(float val) {
  if (qFuzzyCompare(m_engine.saturation(), val)) return;
  m_engine.setSaturation(val);
  emit saturationChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setTemperature(float val) {
  if (qFuzzyCompare(m_engine.temperature(), val)) return;
  m_engine.setTemperature(val);
  emit temperatureChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setTemperatureKelvin(float kelvin) {
  if (qFuzzyCompare(m_engine.temperatureKelvin(), kelvin)) return;
  m_engine.setTemperatureKelvin(kelvin);
  emit temperatureKelvinChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setTint(float val) {
  if (qFuzzyCompare(m_engine.tint(), val)) return;
  m_engine.setTint(val);
  emit tintChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setLensProfileMaker(const QString& maker) {
  if (m_engine.lensProfileMaker() == maker) return;
  m_engine.setLensProfileMaker(maker);
  emit lensProfileMakerChanged();
}

void RawViewport::setLensProfileLens(const QString& lens) {
  if (m_engine.lensProfileLens() == lens) return;
  m_engine.setLensProfileLens(lens);
  emit lensProfileLensChanged();
}

void RawViewport::setLensProfileEnabled(bool enabled) {
  if (m_engine.lensProfileEnabled() == enabled) return;
  m_engine.setLensProfileEnabled(enabled);
  emit lensProfileEnabledChanged();
}

void RawViewport::setLensProfileDistortion(float amount) {
  if (qFuzzyCompare(m_engine.lensProfileDistortion(), amount)) return;
  m_engine.setLensProfileDistortion(amount);
  emit lensProfileDistortionChanged();
}

void RawViewport::setLensProfileVignetting(float amount) {
  if (qFuzzyCompare(m_engine.lensProfileVignetting(), amount)) return;
  m_engine.setLensProfileVignetting(amount);
  emit lensProfileVignettingChanged();
}

void RawViewport::setLensProfileCA(float amount) {
  if (qFuzzyCompare(m_engine.lensProfileCA(), amount)) return;
  m_engine.setLensProfileCA(amount);
  emit lensProfileCAChanged();
}

void RawViewport::setProcessVersion(int version) {
  if (m_engine.processVersion() == version) return;
  m_engine.setProcessVersion(version);
  emit processVersionChanged();
}

void RawViewport::setToneCurveMode(const QString& mode) {
  if (m_engine.toneCurveMode() == mode) return;
  m_engine.setToneCurveMode(mode);
  emit toneCurveModeChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveShadows(float val) {
  if (qFuzzyCompare(m_engine.toneCurveShadows(), val)) return;
  m_engine.setToneCurveShadows(val);
  emit toneCurveShadowsChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveDarks(float val) {
  if (qFuzzyCompare(m_engine.toneCurveDarks(), val)) return;
  m_engine.setToneCurveDarks(val);
  emit toneCurveDarksChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveLights(float val) {
  if (qFuzzyCompare(m_engine.toneCurveLights(), val)) return;
  m_engine.setToneCurveLights(val);
  emit toneCurveLightsChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveHighlights(float val) {
  if (qFuzzyCompare(m_engine.toneCurveHighlights(), val)) return;
  m_engine.setToneCurveHighlights(val);
  emit toneCurveHighlightsChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveSplitShadows(float val) {
  if (qFuzzyCompare(m_engine.toneCurveSplitShadows(), val)) return;
  m_engine.setToneCurveSplitShadows(val);
  emit toneCurveSplitShadowsChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveSplitMid(float val) {
  if (qFuzzyCompare(m_engine.toneCurveSplitMid(), val)) return;
  m_engine.setToneCurveSplitMid(val);
  emit toneCurveSplitMidChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveSplitHighlights(float val) {
  if (qFuzzyCompare(m_engine.toneCurveSplitHighlights(), val)) return;
  m_engine.setToneCurveSplitHighlights(val);
  emit toneCurveSplitHighlightsChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setCalibShadowsTint(float val) {
  if (qFuzzyCompare(m_engine.calibShadowsTint(), val)) return;
  m_engine.setCalibShadowsTint(val);
  emit calibShadowsTintChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setCalibRedHue(float val) {
  if (qFuzzyCompare(m_engine.calibRedHue(), val)) return;
  m_engine.setCalibRedHue(val);
  emit calibRedHueChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setCalibRedSat(float val) {
  if (qFuzzyCompare(m_engine.calibRedSat(), val)) return;
  m_engine.setCalibRedSat(val);
  emit calibRedSatChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setCalibGreenHue(float val) {
  if (qFuzzyCompare(m_engine.calibGreenHue(), val)) return;
  m_engine.setCalibGreenHue(val);
  emit calibGreenHueChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setCalibGreenSat(float val) {
  if (qFuzzyCompare(m_engine.calibGreenSat(), val)) return;
  m_engine.setCalibGreenSat(val);
  emit calibGreenSatChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setCalibBlueHue(float val) {
  if (qFuzzyCompare(m_engine.calibBlueHue(), val)) return;
  m_engine.setCalibBlueHue(val);
  emit calibBlueHueChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setCalibBlueSat(float val) {
  if (qFuzzyCompare(m_engine.calibBlueSat(), val)) return;
  m_engine.setCalibBlueSat(val);
  emit calibBlueSatChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setProfile(const QString& profile) {
  if (m_engine.profile() == profile) return;
  m_engine.setProfile(profile);
  emit profileChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixRed(float val) {
  if (qFuzzyCompare(m_engine.bwMixRed(), val)) return;
  m_engine.setBwMixRed(val);
  emit bwMixRedChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixOrange(float val) {
  if (qFuzzyCompare(m_engine.bwMixOrange(), val)) return;
  m_engine.setBwMixOrange(val);
  emit bwMixOrangeChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixYellow(float val) {
  if (qFuzzyCompare(m_engine.bwMixYellow(), val)) return;
  m_engine.setBwMixYellow(val);
  emit bwMixYellowChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixGreen(float val) {
  if (qFuzzyCompare(m_engine.bwMixGreen(), val)) return;
  m_engine.setBwMixGreen(val);
  emit bwMixGreenChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixAqua(float val) {
  if (qFuzzyCompare(m_engine.bwMixAqua(), val)) return;
  m_engine.setBwMixAqua(val);
  emit bwMixAquaChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixBlue(float val) {
  if (qFuzzyCompare(m_engine.bwMixBlue(), val)) return;
  m_engine.setBwMixBlue(val);
  emit bwMixBlueChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixPurple(float val) {
  if (qFuzzyCompare(m_engine.bwMixPurple(), val)) return;
  m_engine.setBwMixPurple(val);
  emit bwMixPurpleChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setBwMixMagenta(float val) {
  if (qFuzzyCompare(m_engine.bwMixMagenta(), val)) return;
  m_engine.setBwMixMagenta(val);
  emit bwMixMagentaChanged();
  m_engine.requestHistogramUpdate();
}

void RawViewport::setGrainAmount(float val) {
  if (qFuzzyCompare(m_engine.grainAmount(), val)) return;
  m_engine.setGrainAmount(val);
  emit grainAmountChanged();
}

void RawViewport::setGrainSize(float val) {
  if (qFuzzyCompare(m_engine.grainSize(), val)) return;
  m_engine.setGrainSize(val);
  emit grainSizeChanged();
}

void RawViewport::setGrainRoughness(float val) {
  if (qFuzzyCompare(m_engine.grainRoughness(), val)) return;
  m_engine.setGrainRoughness(val);
  emit grainRoughnessChanged();
}

void RawViewport::setVignetteAmount(float val) {
  if (qFuzzyCompare(m_engine.vignetteAmount(), val)) return;
  m_engine.setVignetteAmount(val);
  emit vignetteAmountChanged();
}

void RawViewport::setVignetteMidpoint(float val) {
  if (qFuzzyCompare(m_engine.vignetteMidpoint(), val)) return;
  m_engine.setVignetteMidpoint(val);
  emit vignetteMidpointChanged();
}

void RawViewport::setVignetteRoundness(float val) {
  if (qFuzzyCompare(m_engine.vignetteRoundness(), val)) return;
  m_engine.setVignetteRoundness(val);
  emit vignetteRoundnessChanged();
}

void RawViewport::setVignetteFeather(float val) {
  if (qFuzzyCompare(m_engine.vignetteFeather(), val)) return;
  m_engine.setVignetteFeather(val);
  emit vignetteFeatherChanged();
}

void RawViewport::setDenoiseAmount(float val) {
  if (qFuzzyCompare(m_engine.denoiseAmount(), val)) return;

  // If we currently have a finalized denoised result displayed, we must switch
  // back to the noisy texture so the user can see the real-time GPU bilateral
  // filter while dragging. We only do this ONCE (when hasDenoisedResult is
  // true).
  if (m_engine.hasDenoisedResult()) {
    m_textureDirty = true;
  }

  m_engine.setDenoiseAmount(val);
  emit denoiseAmountChanged();
  update();
}

void RawViewport::setDenoiseSearchWindow(int val) {
  if (m_engine.denoiseSearchWindow() == val) return;
  if (m_engine.hasDenoisedResult()) m_textureDirty = true;
  m_engine.setDenoiseSearchWindow(val);
  emit denoiseSearchWindowChanged();
  update();
}

void RawViewport::setDenoiseGroupSize(int val) {
  if (m_engine.denoiseGroupSize() == val) return;
  if (m_engine.hasDenoisedResult()) m_textureDirty = true;
  m_engine.setDenoiseGroupSize(val);
  emit denoiseGroupSizeChanged();
  update();
}

void RawViewport::setDenoiseChromaRadius(int val) {
  if (m_engine.denoiseChromaRadius() == val) return;
  if (m_engine.hasDenoisedResult()) m_textureDirty = true;
  m_engine.setDenoiseChromaRadius(val);
  emit denoiseChromaRadiusChanged();
  update();
}

void RawViewport::setDenoiseChromaAmount(float val) {
  if (qFuzzyCompare(m_engine.denoiseChromaAmount(), val)) return;
  if (m_engine.hasDenoisedResult()) m_textureDirty = true;
  m_engine.setDenoiseChromaAmount(val);
  emit denoiseChromaAmountChanged();
  update();
}

void RawViewport::setDenoiseChromaBm3d(float val) {
  if (qFuzzyCompare(m_engine.denoiseChromaBm3d(), val)) return;
  if (m_engine.hasDenoisedResult()) m_textureDirty = true;
  m_engine.setDenoiseChromaBm3d(val);
  emit denoiseChromaBm3dChanged();
  update();
}

void RawViewport::setCameraLookAmount(float val) {
  if (qFuzzyCompare(m_engine.cameraLookAmount(), val)) return;
  m_engine.setCameraLookAmount(val);
  emit cameraLookAmountChanged();
  update();
}

void RawViewport::setClarity(float val) {
  if (qFuzzyCompare(m_engine.clarity(), val)) return;
  m_engine.setClarity(val);
  emit clarityChanged();
  update();
}

void RawViewport::setDehaze(float val) {
  if (qFuzzyCompare(m_engine.dehaze(), val)) return;
  m_engine.setDehaze(val);
  emit dehazeChanged();
  update();
}

void RawViewport::setStructure(float val) {
  if (qFuzzyCompare(m_engine.structure(), val)) return;
  m_engine.setStructure(val);
  emit structureChanged();
  update();
}

void RawViewport::setCentre(float val) {
  if (qFuzzyCompare(m_engine.centre(), val)) return;
  m_engine.setCentre(val);
  emit centreChanged();
  update();
}

void RawViewport::setSharpness(float val) {
  if (qFuzzyCompare(m_engine.sharpness(), val)) return;
  m_engine.setSharpness(val);
  emit sharpnessChanged();
  update();
}

void RawViewport::setSharpenMask(float val) {
  if (qFuzzyCompare(m_engine.sharpenMask(), val)) return;
  m_engine.setSharpenMask(val);
  emit sharpenMaskChanged();
  update();
}

void RawViewport::setMaskFeather(float val) {
  if (qFuzzyCompare(m_engine.maskFeather(), val)) return;
  m_engine.setMaskFeather(val);
  emit maskFeatherChanged();
  update();
}

void RawViewport::setFocusDetect(float val) {
  if (qFuzzyCompare(m_engine.focusDetect(), val)) return;
  m_engine.setFocusDetect(val);
  emit focusDetectChanged();
  update();
}

namespace {
// The pipette cursor: the Lucide pipette, white over a dark outline so it
// reads on any photo, hot spot at its tip.
QCursor pipetteCursor() {
  static const QCursor cursor = [] {
    QFile file(QStringLiteral(":/Main/assets/icons/pipette.svg"));
    if (!file.open(QIODevice::ReadOnly)) return QCursor(Qt::CrossCursor);
    const QByteArray svg = file.readAll();
    constexpr int kSize = 32;
    const auto render = [&svg](const char* color, const char* width) {
      QByteArray tinted = svg;
      tinted.replace("currentColor", color);
      tinted.replace("stroke-width=\"2\"",
                     QByteArray("stroke-width=\"") + width + "\"");
      QBuffer buffer(&tinted);
      buffer.open(QIODevice::ReadOnly);
      QImageReader reader(&buffer, "svg");
      reader.setScaledSize(QSize(kSize, kSize));
      return reader.read();
    };
    const QImage outline = render("#09090b", "4");
    const QImage fill = render("#fafafa", "2");
    if (outline.isNull() || fill.isNull()) return QCursor(Qt::CrossCursor);
    QPixmap pixmap(kSize, kSize);
    pixmap.fill(Qt::transparent);
    QPainter painter(&pixmap);
    painter.drawImage(0, 0, outline);
    painter.drawImage(0, 0, fill);
    painter.end();
    // The tip is at (2, 22) of the 24-unit icon.
    return QCursor(pixmap, 2 * kSize / 24, 22 * kSize / 24);
  }();
  return cursor;
}
}  // namespace

void RawViewport::setPickingWhiteBalance(bool on) {
  if (m_pickingWhiteBalance == on) return;
  m_pickingWhiteBalance = on;
  emit pickingWhiteBalanceChanged();
}

void RawViewport::setPipetteCursor(QQuickItem* item, bool on) {
  if (!item) return;
  if (on)
    item->setCursor(pipetteCursor());
  else
    item->unsetCursor();
}

QVariant RawViewport::whiteBalanceAt(qreal x, qreal y, qreal size) {
  QVariantMap out{{"valid", false}};
  const QRectF image = calculateTargetRect();
  if (image.width() <= 0 || image.height() <= 0 || !image.contains(x, y))
    return out;
  // The square under the cursor, in normalized image coordinates.
  const qreal half = std::max<qreal>(size, 1.0) * 0.5;
  const QRectF area((x - half - image.x()) / image.width(),
                    (y - half - image.y()) / image.height(),
                    2 * half / image.width(), 2 * half / image.height());
  float linear[3];
  if (!m_engine.sampleSourceLinear(area, linear)) {
    out["busy"] = true;  // inside the photo, but its source is not ready
    return out;
  }
  const bool kelvinMode = !m_engine.isBitmapSource();
  const photon::whitebalance::NeutralResult r =
      photon::whitebalance::solveNeutral(linear, kelvinMode,
                                         m_engine.asShotKelvin());
  if (!r.valid) return out;
  out["valid"] = true;
  out["kelvinMode"] = kelvinMode;
  out["clamped"] = r.clamped;
  out["tint"] = double(r.tint);
  out["fromTint"] = double(m_engine.tint());
  if (kelvinMode) {
    out["temperatureKelvin"] = double(r.kelvin);
    out["fromKelvin"] = double(m_engine.temperatureKelvin());
  } else {
    out["temperature"] = double(r.temperature);
    out["fromTemperature"] = double(m_engine.temperature());
  }
  return out;
}

bool RawViewport::applyWhiteBalanceAt(qreal x, qreal y, qreal size) {
  const QVariantMap pick = whiteBalanceAt(x, y, size).toMap();
  if (!pick.value("valid").toBool()) return false;
  if (pick.value("kelvinMode").toBool())
    setTemperatureKelvin(pick.value("temperatureKelvin").toFloat());
  else
    setTemperature(pick.value("temperature").toFloat());
  setTint(pick.value("tint").toFloat());
  m_engine.commitEdit();  // history: "White Balance"
  LogManager::instance()->log(
      QStringLiteral("[ RawViewport.cpp ] - white balance picked: %1, tint %2")
          .arg(pick.value("kelvinMode").toBool()
                   ? QStringLiteral("%1 K").arg(
                         pick.value("temperatureKelvin").toDouble())
                   : QStringLiteral("temperature %1")
                         .arg(pick.value("temperature").toDouble()))
          .arg(pick.value("tint").toDouble()),
      PHOTON_INFO);
  return true;
}

namespace {
// The per-channel median colour of an image (the loupe's "dominant" colour).
QColor medianColor(const QImage& source) {
  const QImage image = source.convertToFormat(QImage::Format_RGB32);
  std::vector<int> r, g, b;
  for (int y = 0; y < image.height(); ++y) {
    const QRgb* line = reinterpret_cast<const QRgb*>(image.constScanLine(y));
    for (int x = 0; x < image.width(); ++x) {
      r.push_back(qRed(line[x]));
      g.push_back(qGreen(line[x]));
      b.push_back(qBlue(line[x]));
    }
  }
  if (r.empty()) return QColor();
  const auto median = [](std::vector<int>& v) {
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
  };
  return QColor(median(r), median(g), median(b));
}
}  // namespace

void RawViewport::sampleDisplayedColor(QQuickItem* item, qreal x, qreal y) {
  if (!item || m_colorGrab) return;
  // Always answers (an empty hex when nothing could be read), so the loupe
  // never waits for a sample that is not coming.
  const auto deliver = [this](const QColor& color) {
    emit displayedColorSampled(
        color, color.isValid() ? color.name(QColor::HexRgb).toUpper()
                               : QString());
  };
  // Desktop: grab the loupe's magnified render (asynchronous).
  m_colorGrab = item->grabToImage(QSize(10, 10));
  if (m_colorGrab) {
    connect(m_colorGrab.data(), &QQuickItemGrabResult::ready, this,
            [this, deliver]() {
              const QImage image = m_colorGrab->image();
              m_colorGrab.reset();
              deliver(medianColor(image));
            });
    return;
  }
  // The remote session's offscreen window cannot grab items (nor itself):
  // read the same 10 x 10 viewport square from the latest frame it streamed
  // (RemoteSession keeps it on the window), else from a window grab.
  QQuickWindow* w = window();
  QImage frame =
      w ? w->property("photonLastFrame").value<QImage>() : QImage();
  if (frame.isNull() && w) frame = w->grabWindow();
  const qreal dpr = frame.devicePixelRatio() > 0 ? frame.devicePixelRatio() : 1.0;
  const QPointF topLeft = mapToScene(QPointF(x - 5.0, y - 5.0));
  const QRect area = QRectF(topLeft * dpr, QSizeF(10.0, 10.0) * dpr)
                         .toAlignedRect()
                         .intersected(frame.rect());
  const QColor color =
      area.isEmpty() ? QColor() : medianColor(frame.copy(area));
  // Delivered from the event loop, like the asynchronous path.
  QMetaObject::invokeMethod(this, [deliver, color]() { deliver(color); },
                            Qt::QueuedConnection);
}

void RawViewport::setShowSharpenMask(bool val) {
  if (m_showSharpenMask == val) return;
  m_showSharpenMask = val;
  emit showSharpenMaskChanged();
  update();
}

void RawViewport::setDenoiseEnabled(bool enabled) {
  if (m_engine.denoiseEnabled() == enabled) return;
  m_engine.setDenoiseEnabled(enabled);
  if (enabled && m_engine.denoiseAmount() > 0.0f) {
    m_engine.startAsyncDenoise(
        AppStateManager::instance()->previewDenoiseFull(), m_zoom);
  }
  m_textureDirty = true;
  emit denoiseEnabledChanged();
  update();
}

void RawViewport::setIsPanning(bool panning) {
  if (m_engine.isPanning() == panning) return;
  m_engine.setIsPanning(panning);

  if (panning && m_engine.hasDenoisedResult()) {
    m_engine.clearDenoisedResult();
    m_textureDirty = true;
  }

  emit isPanningChanged();
  update();
}

// HSL Setters
void RawViewport::setHslRedHue(float val) {
  m_engine.setHslRedHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslRedSaturation(float val) {
  m_engine.setHslRedSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslRedLuminance(float val) {
  m_engine.setHslRedLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslOrangeHue(float val) {
  m_engine.setHslOrangeHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslOrangeSaturation(float val) {
  m_engine.setHslOrangeSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslOrangeLuminance(float val) {
  m_engine.setHslOrangeLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslYellowHue(float val) {
  m_engine.setHslYellowHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslYellowSaturation(float val) {
  m_engine.setHslYellowSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslYellowLuminance(float val) {
  m_engine.setHslYellowLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslGreenHue(float val) {
  m_engine.setHslGreenHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslGreenSaturation(float val) {
  m_engine.setHslGreenSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslGreenLuminance(float val) {
  m_engine.setHslGreenLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslAquaHue(float val) {
  m_engine.setHslAquaHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslAquaSaturation(float val) {
  m_engine.setHslAquaSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslAquaLuminance(float val) {
  m_engine.setHslAquaLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslBlueHue(float val) {
  m_engine.setHslBlueHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslBlueSaturation(float val) {
  m_engine.setHslBlueSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslBlueLuminance(float val) {
  m_engine.setHslBlueLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslPurpleHue(float val) {
  m_engine.setHslPurpleHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslPurpleSaturation(float val) {
  m_engine.setHslPurpleSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslPurpleLuminance(float val) {
  m_engine.setHslPurpleLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslMagentaHue(float val) {
  m_engine.setHslMagentaHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslMagentaSaturation(float val) {
  m_engine.setHslMagentaSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setHslMagentaLuminance(float val) {
  m_engine.setHslMagentaLuminance(val);
  m_engine.requestHistogramUpdate();
}

// Color Grading Setters
void RawViewport::setCgShadowsHue(float val) {
  m_engine.setCgShadowsHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgShadowsSaturation(float val) {
  m_engine.setCgShadowsSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgShadowsLuminance(float val) {
  m_engine.setCgShadowsLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgMidtonesHue(float val) {
  m_engine.setCgMidtonesHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgMidtonesSaturation(float val) {
  m_engine.setCgMidtonesSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgMidtonesLuminance(float val) {
  m_engine.setCgMidtonesLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgHighlightsHue(float val) {
  m_engine.setCgHighlightsHue(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgHighlightsSaturation(float val) {
  m_engine.setCgHighlightsSaturation(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgHighlightsLuminance(float val) {
  m_engine.setCgHighlightsLuminance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgBalance(float val) {
  m_engine.setCgBalance(val);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setCgBlending(float val) {
  m_engine.setCgBlending(val);
  m_engine.requestHistogramUpdate();
}

void RawViewport::setToneCurveLuma(const QVariantList& pts) {
  m_engine.setToneCurveLuma(pts);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setToneCurveRed(const QVariantList& pts) {
  m_engine.setToneCurveRed(pts);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setToneCurveGreen(const QVariantList& pts) {
  m_engine.setToneCurveGreen(pts);
  m_engine.requestHistogramUpdate();
}
void RawViewport::setToneCurveBlue(const QVariantList& pts) {
  m_engine.setToneCurveBlue(pts);
  m_engine.requestHistogramUpdate();
}

void RawViewport::setZoom(float zoom) {
  if (qFuzzyCompare(m_zoom, zoom)) return;
  m_zoom = zoom;

  if (m_zoom <= 1.0f) {
    m_panOffset = QPointF(0, 0);
    m_engine.clearDenoisedResult();
    emit panChanged();
  } else {
    // Re-clamp current pan to new zoom limits to prevent being stuck out of
    // bounds
    setPan(m_panOffset);
  }

  if (photon::lowMemoryDevice())
    m_resolutionTimer.start();
  else
    m_engine.setHalfSize(m_zoom <= 1.0f);
  emit zoomChanged();
  update();
}

void RawViewport::setPan(const QPointF& offset) {
  // If zoomed out or fit, force center
  if (m_zoom <= 1.0f) {
    if (m_panOffset == QPointF(0, 0)) return;
    m_panOffset = QPointF(0, 0);
    m_engine.clearDenoisedResult();
    emit panChanged();
    update();
    return;
  }

  // Calculate constraints
  // Image is centered at (0,0) pan.
  // Max pan allows the edge of the image to touch the edge of the viewport.
  // Image size in viewport pixels:
  qreal imgW = 0;
  qreal imgH = 0;

  if (m_imageWidth > 0 && m_imageHeight > 0) {
    qreal viewportAspect = width() / height();
    qreal imageAspect =
        static_cast<qreal>(m_imageWidth) / static_cast<qreal>(m_imageHeight);

    if (viewportAspect > imageAspect) {
      imgH = height() * m_zoom;
      imgW = imgH * imageAspect;
    } else {
      imgW = width() * m_zoom;
      imgH = imgW / imageAspect;
    }
  }

  qreal maxX = std::max(0.0, (imgW - width()) / 2.0);
  qreal maxY = std::max(0.0, (imgH - height()) / 2.0);

  QPointF constrained = QPointF(std::clamp(offset.x(), -maxX, maxX),
                                std::clamp(offset.y(), -maxY, maxY));

  if (m_panOffset == constrained) return;
  m_panOffset = constrained;

  // If we were showing a finalized denoised result, we must switch back to the
  // noisy texture for 60fps responsiveness.
  if (m_engine.hasDenoisedResult()) {
    m_engine.clearDenoisedResult();
    m_textureDirty = true;
  }

  emit panChanged();
  update();
}

void RawViewport::onImageLoaded() {
  m_imageDirty = true;
  m_textureDirty = true;

  // Update full image dimensions from metadata
  QVariantMap meta = m_engine.metadata();
  if (meta.contains("width") && meta.contains("height")) {
    m_imageWidth = meta["width"].toInt();
    m_imageHeight = meta["height"].toInt();
    emit sourceSizeChanged();
  }

  update();  // Trigger updatePaintNode
}

QRectF RawViewport::visibleImageRect() {
  if (m_imageWidth <= 0 || m_imageHeight <= 0) return QRectF(0, 0, 1, 1);

  QRectF view = boundingRect();
  QRectF image = calculateTargetRect();

  // Intersection of viewport and image
  QRectF visible = view.intersected(image);

  if (visible.isEmpty() || image.width() <= 0 || image.height() <= 0)
    return QRectF(0, 0, 1, 1);

  // Map to normalized image coordinates (0-1)
  qreal x = (visible.x() - image.x()) / image.width();
  qreal y = (visible.y() - image.y()) / image.height();
  qreal w = visible.width() / image.width();
  qreal h = visible.height() / image.height();

  return QRectF(x, y, w, h).normalized();
}

QVariantMap RawViewport::currentSettings() const {
  return m_engine.currentSettings();
}

float RawViewport::toneBandScale() const {
  return photon::tone::bandSafetyScale(
      m_engine.highlights() / 100.0f, m_engine.shadows() / 100.0f,
      m_engine.whites() / 100.0f, m_engine.blacks() / 100.0f,
      photon::tone::highlightsCenter(m_engine.sceneWhite(), m_engine.exposure()));
}

void RawViewport::setDenoiseColor(float val) {
  if (qFuzzyCompare(m_engine.denoiseColor(), val)) return;
  if (m_engine.hasDenoisedResult()) m_textureDirty = true;
  m_engine.setDenoiseColor(val);
}

void RawViewport::startAsyncDenoise(bool final, float zoom, const QRectF& roi) {
  m_engine.startAsyncDenoise(final, zoom, roi);
}

QRectF RawViewport::calculateTargetRect() {
  if (m_imageWidth <= 0 || m_imageHeight <= 0) {
    return boundingRect();
  }

  QRectF viewport = boundingRect();
  qreal viewportAspect = viewport.width() / viewport.height();
  qreal imageAspect =
      static_cast<qreal>(m_imageWidth) / static_cast<qreal>(m_imageHeight);

  qreal targetWidth, targetHeight;

  if (viewportAspect > imageAspect) {
    // Viewport is wider than image - fit to height
    targetHeight = viewport.height();
    targetWidth = targetHeight * imageAspect;
  } else {
    // Viewport is taller than image - fit to width
    targetWidth = viewport.width();
    targetHeight = targetWidth / imageAspect;
  }

  // Apply zoom
  targetWidth *= m_zoom;
  targetHeight *= m_zoom;

  // Center the image
  qreal x =
      viewport.x() + (viewport.width() - targetWidth) / 2.0 + m_panOffset.x();
  qreal y =
      viewport.y() + (viewport.height() - targetHeight) / 2.0 + m_panOffset.y();

  return QRectF(x, y, targetWidth, targetHeight);
}

QSGNode* RawViewport::updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) {
  QSGSimpleTextureNode* node = static_cast<QSGSimpleTextureNode*>(oldNode);
  using Layer = RawEngine::DisplayLayer;
  const auto requestFrame = [this]() {
    QMetaObject::invokeMethod(this, [this]() { update(); }, Qt::QueuedConnection);
  };
  const auto dropDetail = [&node, this]() {
    if (node && node->firstChild()) delete node->firstChild();
    m_detailRoi = QRectF();
  };

  // 16-bit sources come back as half-float textures (an 8-bit texture would
  // posterize gradients as soon as a tone curve expands contrast), built in
  // one pass. Two layers: the whole photo (the node) and, as its child, a
  // preview denoise result or, zoomed in, the visible part at more detail.
  // Low-memory devices keep the whole photo at about screen size: zoomed
  // in, only the visible part is at full resolution (a 24 MP texture is
  // ~190 MB). Never wait for the engine: while a decode or geometry bake
  // holds it, keep the current textures (zoom and pan still apply) and try
  // again next frame.
  const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
  const int screenLong = int(std::ceil(std::max(width(), height()) * dpr));
  const int baseEdge = photon::lowMemoryDevice() ? screenLong : 0;

  bool engineBusy = false;
  if (m_textureDirty) {
    QRectF roi;
    QSize sourceSize;
    QImage base = m_engine.displayTexture(QRectF(), baseEdge, Layer::Source, &engineBusy, &roi,
                                          &sourceSize);
    if (engineBusy) {
      requestFrame();
    } else if (!base.isNull()) {
      m_bufferWidth = base.width();
      m_bufferHeight = base.height();
      if (m_imageWidth != sourceSize.width() || m_imageHeight != sourceSize.height()) {
        m_imageWidth = sourceSize.width();
        m_imageHeight = sourceSize.height();
        QMetaObject::invokeMethod(this, [this]() { emit sourceSizeChanged(); },
                                  Qt::QueuedConnection);
      }
      if (m_showingPreview) {
        m_showingPreview = false;
        QMetaObject::invokeMethod(this, [this]() { emit showingPreviewChanged(); },
                                  Qt::QueuedConnection);
      }
    } else if (m_engine.isLoading()) {
      // RAW is still loading: its embedded preview (8-bit), if any.
      const QImage previewImg = m_engine.previewImage();
      if (!previewImg.isNull()) {
        base = previewImg.copy();
        m_bufferWidth = base.width();
        m_bufferHeight = base.height();
        if (!m_showingPreview) {
          m_showingPreview = true;
          QMetaObject::invokeMethod(this, [this]() { emit showingPreviewChanged(); },
                                    Qt::QueuedConnection);
        }
        if (m_imageWidth == 0 || m_imageHeight == 0) {
          m_imageWidth = base.width();
          m_imageHeight = base.height();
        }
      }
    }

    if (!engineBusy) {
      if (!base.isNull()) {
        if (!node) {
          node = new QSGSimpleTextureNode();
          node->setFiltering(QSGTexture::Linear);
          node->setOwnsTexture(true);  // setTexture() deletes the old one
        }
        node->setTexture(window()->createTextureFromImage(base));
        dropDetail();
        m_detailDirty = true;
      } else if (node && !m_engine.isLoading()) {
        // The shown photo is being re-baked or re-decoded (a lens or
        // geometry change, crossing the fit zoom): keep its textures; the
        // engine signals when the new ones are ready.
      } else {
        // Nothing to show yet: no old photo meanwhile.
        delete node;
        m_textureDirty = false;
        m_imageDirty = false;
        m_detailRoi = QRectF();
        return nullptr;
      }
      m_textureDirty = false;
      m_imageDirty = false;
    }
  }

  if (!node) return nullptr;

  // imageRect is where the whole image sits (the shaders place the lens
  // centre, vignette, grain and blur passes from it).
  const QRectF rect = calculateTargetRect();

  // The detail layer: a preview denoise result, else (the whole photo
  // coarser than the screen shows it) the visible part with a margin, cut
  // again when the view leaves it.
  if (!m_showingPreview && !engineBusy && rect.width() > 0) {
    const bool needDetail = baseEdge > 0 && rect.width() * dpr > m_bufferWidth * 1.01;
    const QRectF visible = visibleImageRect();
    const bool leftTile = needDetail && !m_detailDenoise && !m_detailRoi.contains(visible);
    if (m_detailDirty || leftTile || (!needDetail && !m_detailDenoise && !m_detailRoi.isEmpty())) {
      QRectF region;
      if (needDetail) {
        const double mx = visible.width() * 0.125, my = visible.height() * 0.125;
        region = visible.adjusted(-mx, -my, mx, my).intersected(QRectF(0, 0, 1, 1));
      }
      bool busy = false;
      QRectF roi;
      QImage detail = m_engine.displayTexture(QRectF(), 0, Layer::Denoised, &busy, &roi, nullptr);
      const bool denoise = !detail.isNull();
      if (!busy && !denoise && needDetail) {
        // At least the screen's resolution of it.
        const int edge = int(std::ceil(std::max(rect.width(), rect.height()) * dpr *
                                       std::max(region.width(), region.height())));
        detail = m_engine.displayTexture(region, edge, Layer::Source, &busy, &roi, nullptr);
      }
      if (busy) {
        requestFrame();
      } else {
        m_detailDirty = false;
        dropDetail();
        m_detailDenoise = false;
        if (!detail.isNull()) {
          auto* child = new QSGSimpleTextureNode();
          child->setFiltering(QSGTexture::Linear);
          child->setOwnsTexture(true);
          child->setTexture(window()->createTextureFromImage(detail));
          node->appendChildNode(child);
          m_detailRoi = roi;
          m_detailDenoise = denoise;
        }
      }
    }
  }

  // --- THREAD-SAFE SIGNAL EMISSION ---
  if (m_imageRect != rect) {
    m_imageRect = rect;
    QMetaObject::invokeMethod(
        this, [this]() { emit imageRectChanged(); }, Qt::QueuedConnection);
  }

  node->setRect(rect);
  if (auto* child = static_cast<QSGSimpleTextureNode*>(node->firstChild())) {
    child->setRect(QRectF(rect.x() + m_detailRoi.x() * rect.width(),
                          rect.y() + m_detailRoi.y() * rect.height(),
                          m_detailRoi.width() * rect.width(),
                          m_detailRoi.height() * rect.height()));
  }

  return node;
}

void RawViewport::releaseResources() { m_engine.releaseGpuResources(); }

// --- Brush masks -------------------------------------------------------------

QPointF RawViewport::viewToFrame(qreal x, qreal y) const {
  if (m_imageRect.width() <= 0.0 || m_imageRect.height() <= 0.0)
    return QPointF(-1, -1);
  return QPointF((x - m_imageRect.x()) / m_imageRect.width(),
                 (y - m_imageRect.y()) / m_imageRect.height());
}

bool RawViewport::addMaskObjectPoint(int index, int component, qreal x, qreal y,
                                     bool positive) {
  return m_engine.addMaskObjectPoint(index, component, viewToFrame(x, y), positive);
}

QVariantMap RawViewport::sampleMaskGuideAt(qreal x, qreal y) const {
  return m_engine.sampleMaskGuide(viewToFrame(x, y));
}

QPointF RawViewport::sourceToView(qreal sx, qreal sy) const {
  const QPointF f =
      const_cast<RawEngine&>(m_engine).maskRenderer()->frame().toFrame(QPointF(sx, sy));
  return QPointF(m_imageRect.x() + f.x() * m_imageRect.width(),
                 m_imageRect.y() + f.y() * m_imageRect.height());
}

QPointF RawViewport::viewToSource(qreal x, qreal y) const {
  return const_cast<RawEngine&>(m_engine).maskRenderer()->frame().toSource(
      viewToFrame(x, y));
}

QVariantMap RawViewport::radialHandles(int index, int component) const {
  QVariantMap out;
  const QVariantList masks = m_engine.masks();
  if (index < 0 || index >= masks.size()) return out;
  const QVariantList comps =
      masks.at(index).toMap().value(QStringLiteral("components")).toList();
  if (component < 0 || component >= comps.size()) return out;
  const photon::mask::Component c = photon::mask::componentFromJson(
      QJsonObject::fromVariantMap(comps.at(component).toMap()));
  const QSizeF s = const_cast<RawEngine&>(m_engine).maskRenderer()->frame().sourceSize;
  if (s.isEmpty()) return out;
  const double L = std::max(s.width(), s.height());
  const double th = c.angle * M_PI / 180.0;
  const QPointF cp(c.center.x() * s.width(), c.center.y() * s.height());
  const QPointF xp = cp + QPointF(std::cos(th), std::sin(th)) * c.radiusX * L;
  const QPointF yp = cp + QPointF(-std::sin(th), std::cos(th)) * c.radiusY * L;
  auto view = [&](const QPointF& px) {
    return sourceToView(px.x() / s.width(), px.y() / s.height());
  };
  const QPointF vc = view(cp), vx = view(xp), vy = view(yp);
  out[QStringLiteral("cx")] = vc.x();
  out[QStringLiteral("cy")] = vc.y();
  out[QStringLiteral("xx")] = vx.x();
  out[QStringLiteral("xy")] = vx.y();
  out[QStringLiteral("yx")] = vy.x();
  out[QStringLiteral("yy")] = vy.y();
  return out;
}

void RawViewport::setRadialHandles(int index, int component, qreal cx, qreal cy,
                                   qreal xx, qreal xy, qreal yx, qreal yy) {
  const QSizeF s = m_engine.maskRenderer()->frame().sourceSize;
  if (s.isEmpty()) return;
  const double L = std::max(s.width(), s.height());
  auto px = [&](qreal x, qreal y) {
    const QPointF n = viewToSource(x, y);
    return QPointF(n.x() * s.width(), n.y() * s.height());
  };
  const QPointF c = px(cx, cy), xh = px(xx, xy), yh = px(yx, yy);
  const QPointF ex = xh - c, ey = yh - c;
  QVariantMap v;
  v[QStringLiteral("cx")] = c.x() / s.width();
  v[QStringLiteral("cy")] = c.y() / s.height();
  v[QStringLiteral("rx")] = std::max(1e-3, std::hypot(ex.x(), ex.y()) / L);
  v[QStringLiteral("ry")] = std::max(1e-3, std::hypot(ey.x(), ey.y()) / L);
  v[QStringLiteral("angle")] = std::atan2(ex.y(), ex.x()) * 180.0 / M_PI;
  m_engine.setMaskComponent(index, component, v);
}

bool RawViewport::beginMaskStroke(qreal x, qreal y, qreal radius,
                                  qreal feather, qreal flow, bool erase,
                                  qreal pressure) {
  const bool ok = m_engine.beginMaskStroke(viewToFrame(x, y), float(radius),
                                           float(feather), float(flow), erase,
                                           float(pressure));
  if (ok) emit maskPaintingChanged();
  return ok;
}

void RawViewport::addMaskStrokePoint(qreal x, qreal y, qreal pressure) {
  m_engine.addMaskStrokePoint(viewToFrame(x, y), float(pressure));
}

void RawViewport::endMaskStroke() {
  if (!m_engine.maskPainting()) return;
  m_engine.endMaskStroke();
  emit maskPaintingChanged();
}

qreal RawViewport::brushScale() const {
  return m_engine.maskRadiusInFrame(1.0) * m_imageRect.width();
}

void RawViewport::scheduleMaskDetail() {
  if (!m_maskDetailTimer.isActive()) m_maskDetailTimer.start();
}

void RawViewport::updateMaskDetail() {
  MaskRenderer* renderer = m_engine.maskRenderer();
  const QSizeF frame = renderer->frame().frameSize;
  const qreal dpr = window() ? window()->effectiveDevicePixelRatio() : 1.0;
  photon::mask::Grid grid;  // empty: base level only
  if (!m_engine.masks().isEmpty() && frame.width() > 0.0 &&
      m_imageRect.width() > 0.0) {
    // Screen pixels per frame pixel, and the base level's cells per frame
    // pixel: the detail level is needed only when the screen is finer.
    const double screen = m_imageRect.width() * dpr / frame.width();
    const double base = std::min(
        1.0, MaskRenderer::kBaseLongEdge / std::max(frame.width(), frame.height()));
    if (screen > base * 1.25) {
      const QRectF visible = visibleImageRect();
      const double density = std::min(screen, 1.0);  // cells per frame pixel
      // Keep the current detail level while the view stays inside it at a
      // similar resolution.
      const photon::mask::Grid& current = renderer->detailGrid();
      if (!current.isEmpty() && current.roi.contains(visible)) {
        const double currentDensity =
            current.width / (current.roi.width() * frame.width());
        if (currentDensity > density * 0.8 && currentDensity < density * 1.25)
          return;
      }
      QRectF roi = visible;
      // A margin around the view, so a short pan stays inside it.
      roi.adjust(-0.25 * roi.width(), -0.25 * roi.height(),
                 0.25 * roi.width(), 0.25 * roi.height());
      roi = roi.intersected(QRectF(0, 0, 1, 1));
      double w = roi.width() * frame.width() * density;
      double h = roi.height() * frame.height() * density;
      constexpr double kMaxCells = 12.0e6;
      if (w * h > kMaxCells) {
        const double k = std::sqrt(kMaxCells / (w * h));
        w *= k;
        h *= k;
      }
      grid = photon::mask::Grid{roi, std::max(1, int(std::lround(w))),
                                std::max(1, int(std::lround(h)))};
    }
  }
  renderer->setDetailGrid(grid);
}
