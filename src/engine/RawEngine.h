#pragma once

#include <libraw/libraw.h>

#include <QFutureWatcher>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QVector3D>
#include <QtConcurrent>
#include <QtQuick/QQuickWindow>
#include <array>
#include <functional>
#include <memory>
#include <vector>

#include "AiDenoiser.h"
#include "ToneMask.h"
#include "CameraLook.h"
#include "DevelopProfile.h"
#include "LensFun.h"
#include "Mask.h"
#include "MaskRenderer.h"
#include "Spot.h"

class QRhi;
namespace photon {
class GpuSearcher;
struct SearchResult;
}  // namespace photon

class RawEngine : public QObject {
  Q_OBJECT
  Q_PROPERTY(QString source READ source WRITE setSource NOTIFY sourceChanged)
  Q_PROPERTY(
      float exposure READ exposure WRITE setExposure NOTIFY exposureChanged)
  Q_PROPERTY(
      float contrast READ contrast WRITE setContrast NOTIFY contrastChanged)
  Q_PROPERTY(float highlights READ highlights WRITE setHighlights NOTIFY
                 highlightsChanged)
  Q_PROPERTY(float shadows READ shadows WRITE setShadows NOTIFY shadowsChanged)
  Q_PROPERTY(float whites READ whites WRITE setWhites NOTIFY whitesChanged)
  Q_PROPERTY(float sceneWhite READ sceneWhite WRITE setSceneWhite NOTIFY sceneWhiteChanged)
  // Exposure the pipeline adds to the RAW (photon::raw::baseExposure), measured
  // at load with the scene white.
  Q_PROPERTY(float baseExposure READ baseExposure NOTIFY sceneWhiteChanged)
  Q_PROPERTY(float sceneDetailScale READ sceneDetailScale NOTIFY sceneStatsChanged)
  Q_PROPERTY(float sceneHighlightPin READ sceneHighlightPin NOTIFY sceneStatsChanged)
  Q_PROPERTY(float sceneCompression READ sceneCompression NOTIFY sceneStatsChanged)
  Q_PROPERTY(float blacks READ blacks WRITE setBlacks NOTIFY blacksChanged)
  Q_PROPERTY(float adaptation READ adaptation WRITE setAdaptation NOTIFY adaptationChanged)
  Q_PROPERTY(
      float vibrance READ vibrance WRITE setVibrance NOTIFY vibranceChanged)
  Q_PROPERTY(float saturation READ saturation WRITE setSaturation NOTIFY
                 saturationChanged)
  Q_PROPERTY(float temperature READ temperature WRITE setTemperature NOTIFY
                 temperatureChanged)
  Q_PROPERTY(float temperatureKelvin READ temperatureKelvin WRITE
                 setTemperatureKelvin NOTIFY temperatureKelvinChanged)
  Q_PROPERTY(float asShotKelvin READ asShotKelvin NOTIFY asShotKelvinChanged)
  Q_PROPERTY(QVector3D whiteBalanceGains READ whiteBalanceGains NOTIFY
                 whiteBalanceGainsChanged)
  Q_PROPERTY(bool isBitmapSource READ isBitmapSource NOTIFY
                 isBitmapSourceChanged)
  Q_PROPERTY(float tint READ tint WRITE setTint NOTIFY tintChanged)
  Q_PROPERTY(float calibShadowsTint READ calibShadowsTint WRITE
                 setCalibShadowsTint NOTIFY calibShadowsTintChanged)
  Q_PROPERTY(float calibRedHue READ calibRedHue WRITE setCalibRedHue NOTIFY
                 calibRedHueChanged)
  Q_PROPERTY(float calibRedSat READ calibRedSat WRITE setCalibRedSat NOTIFY
                 calibRedSatChanged)
  Q_PROPERTY(float calibGreenHue READ calibGreenHue WRITE setCalibGreenHue
                 NOTIFY calibGreenHueChanged)
  Q_PROPERTY(float calibGreenSat READ calibGreenSat WRITE setCalibGreenSat
                 NOTIFY calibGreenSatChanged)
  Q_PROPERTY(float calibBlueHue READ calibBlueHue WRITE setCalibBlueHue NOTIFY
                 calibBlueHueChanged)
  Q_PROPERTY(float calibBlueSat READ calibBlueSat WRITE setCalibBlueSat NOTIFY
                 calibBlueSatChanged)
  Q_PROPERTY(QVector3D calibRowR READ calibRowR NOTIFY calibrationMatrixChanged)
  Q_PROPERTY(QVector3D calibRowG READ calibRowG NOTIFY calibrationMatrixChanged)
  Q_PROPERTY(QVector3D calibRowB READ calibRowB NOTIFY calibrationMatrixChanged)
  Q_PROPERTY(
      QString profile READ profile WRITE setProfile NOTIFY profileChanged)
  Q_PROPERTY(float bwMixRed READ bwMixRed WRITE setBwMixRed NOTIFY
                 bwMixRedChanged)
  Q_PROPERTY(float bwMixOrange READ bwMixOrange WRITE setBwMixOrange NOTIFY
                 bwMixOrangeChanged)
  Q_PROPERTY(float bwMixYellow READ bwMixYellow WRITE setBwMixYellow NOTIFY
                 bwMixYellowChanged)
  Q_PROPERTY(float bwMixGreen READ bwMixGreen WRITE setBwMixGreen NOTIFY
                 bwMixGreenChanged)
  Q_PROPERTY(float bwMixAqua READ bwMixAqua WRITE setBwMixAqua NOTIFY
                 bwMixAquaChanged)
  Q_PROPERTY(float bwMixBlue READ bwMixBlue WRITE setBwMixBlue NOTIFY
                 bwMixBlueChanged)
  Q_PROPERTY(float bwMixPurple READ bwMixPurple WRITE setBwMixPurple NOTIFY
                 bwMixPurpleChanged)
  Q_PROPERTY(float bwMixMagenta READ bwMixMagenta WRITE setBwMixMagenta NOTIFY
                 bwMixMagentaChanged)
  Q_PROPERTY(float grainAmount READ grainAmount WRITE setGrainAmount NOTIFY
                 grainAmountChanged)
  Q_PROPERTY(
      float grainSize READ grainSize WRITE setGrainSize NOTIFY grainSizeChanged)
  Q_PROPERTY(float grainRoughness READ grainRoughness WRITE setGrainRoughness
                 NOTIFY grainRoughnessChanged)
  Q_PROPERTY(float vignetteAmount READ vignetteAmount WRITE setVignetteAmount
                 NOTIFY vignetteAmountChanged)
  Q_PROPERTY(float vignetteMidpoint READ vignetteMidpoint WRITE
                 setVignetteMidpoint NOTIFY vignetteMidpointChanged)
  Q_PROPERTY(float vignetteRoundness READ vignetteRoundness WRITE
                 setVignetteRoundness NOTIFY vignetteRoundnessChanged)
  Q_PROPERTY(float vignetteFeather READ vignetteFeather WRITE setVignetteFeather
                 NOTIFY vignetteFeatherChanged)
  Q_PROPERTY(float denoiseAmount READ denoiseAmount WRITE setDenoiseAmount
                 NOTIFY denoiseAmountChanged)
  Q_PROPERTY(int denoiseSearchWindow READ denoiseSearchWindow WRITE
                 setDenoiseSearchWindow NOTIFY denoiseSearchWindowChanged)
  Q_PROPERTY(int denoiseGroupSize READ denoiseGroupSize WRITE
                 setDenoiseGroupSize NOTIFY denoiseGroupSizeChanged)
  Q_PROPERTY(int denoiseChromaRadius READ denoiseChromaRadius WRITE
                 setDenoiseChromaRadius NOTIFY denoiseChromaRadiusChanged)
  Q_PROPERTY(float denoiseChromaAmount READ denoiseChromaAmount WRITE
                 setDenoiseChromaAmount NOTIFY denoiseChromaAmountChanged)
  Q_PROPERTY(float denoiseChromaBm3d READ denoiseChromaBm3d WRITE
                 setDenoiseChromaBm3d NOTIFY denoiseChromaBm3dChanged)
  Q_PROPERTY(float cameraLookAmount READ cameraLookAmount WRITE
                 setCameraLookAmount NOTIFY cameraLookAmountChanged)
  Q_PROPERTY(bool cameraLookAvailable READ cameraLookAvailable NOTIFY
                 cameraLookAvailableChanged)
  Q_PROPERTY(bool cameraLookUnavailable READ cameraLookUnavailable NOTIFY
                 cameraLookAvailableChanged)
  Q_PROPERTY(float clarity READ clarity WRITE setClarity NOTIFY clarityChanged)
  Q_PROPERTY(float dehaze READ dehaze WRITE setDehaze NOTIFY dehazeChanged)
  Q_PROPERTY(float structure READ structure WRITE setStructure NOTIFY
                 structureChanged)
  Q_PROPERTY(float centre READ centre WRITE setCentre NOTIFY centreChanged)
  Q_PROPERTY(float sharpness READ sharpness WRITE setSharpness NOTIFY
                 sharpnessChanged)
  Q_PROPERTY(float sharpenMask READ sharpenMask WRITE setSharpenMask NOTIFY
                 sharpenMaskChanged)
  Q_PROPERTY(float maskFeather READ maskFeather WRITE setMaskFeather NOTIFY
                 maskFeatherChanged)
  Q_PROPERTY(float focusDetect READ focusDetect WRITE setFocusDetect NOTIFY
                 focusDetectChanged)

  // HSL Panel Properties
  Q_PROPERTY(
      float hslRedHue READ hslRedHue WRITE setHslRedHue NOTIFY hslRedHueChanged)
  Q_PROPERTY(float hslRedSaturation READ hslRedSaturation WRITE
                 setHslRedSaturation NOTIFY hslRedSaturationChanged)
  Q_PROPERTY(float hslRedLuminance READ hslRedLuminance WRITE setHslRedLuminance
                 NOTIFY hslRedLuminanceChanged)

  Q_PROPERTY(float hslOrangeHue READ hslOrangeHue WRITE setHslOrangeHue NOTIFY
                 hslOrangeHueChanged)
  Q_PROPERTY(float hslOrangeSaturation READ hslOrangeSaturation WRITE
                 setHslOrangeSaturation NOTIFY hslOrangeSaturationChanged)
  Q_PROPERTY(float hslOrangeLuminance READ hslOrangeLuminance WRITE
                 setHslOrangeLuminance NOTIFY hslOrangeLuminanceChanged)

  Q_PROPERTY(float hslYellowHue READ hslYellowHue WRITE setHslYellowHue NOTIFY
                 hslYellowHueChanged)
  Q_PROPERTY(float hslYellowSaturation READ hslYellowSaturation WRITE
                 setHslYellowSaturation NOTIFY hslYellowSaturationChanged)
  Q_PROPERTY(float hslYellowLuminance READ hslYellowLuminance WRITE
                 setHslYellowLuminance NOTIFY hslYellowLuminanceChanged)

  Q_PROPERTY(float hslGreenHue READ hslGreenHue WRITE setHslGreenHue NOTIFY
                 hslGreenHueChanged)
  Q_PROPERTY(float hslGreenSaturation READ hslGreenSaturation WRITE
                 setHslGreenSaturation NOTIFY hslGreenSaturationChanged)
  Q_PROPERTY(float hslGreenLuminance READ hslGreenLuminance WRITE
                 setHslGreenLuminance NOTIFY hslGreenLuminanceChanged)

  Q_PROPERTY(float hslAquaHue READ hslAquaHue WRITE setHslAquaHue NOTIFY
                 hslAquaHueChanged)
  Q_PROPERTY(float hslAquaSaturation READ hslAquaSaturation WRITE
                 setHslAquaSaturation NOTIFY hslAquaSaturationChanged)
  Q_PROPERTY(float hslAquaLuminance READ hslAquaLuminance WRITE
                 setHslAquaLuminance NOTIFY hslAquaLuminanceChanged)

  Q_PROPERTY(float hslBlueHue READ hslBlueHue WRITE setHslBlueHue NOTIFY
                 hslBlueHueChanged)
  Q_PROPERTY(float hslBlueSaturation READ hslBlueSaturation WRITE
                 setHslBlueSaturation NOTIFY hslBlueSaturationChanged)
  Q_PROPERTY(float hslBlueLuminance READ hslBlueLuminance WRITE
                 setHslBlueLuminance NOTIFY hslBlueLuminanceChanged)

  Q_PROPERTY(float hslPurpleHue READ hslPurpleHue WRITE setHslPurpleHue NOTIFY
                 hslPurpleHueChanged)
  Q_PROPERTY(float hslPurpleSaturation READ hslPurpleSaturation WRITE
                 setHslPurpleSaturation NOTIFY hslPurpleSaturationChanged)
  Q_PROPERTY(float hslPurpleLuminance READ hslPurpleLuminance WRITE
                 setHslPurpleLuminance NOTIFY hslPurpleLuminanceChanged)

  Q_PROPERTY(float hslMagentaHue READ hslMagentaHue WRITE setHslMagentaHue
                 NOTIFY hslMagentaHueChanged)
  Q_PROPERTY(float hslMagentaSaturation READ hslMagentaSaturation WRITE
                 setHslMagentaSaturation NOTIFY hslMagentaSaturationChanged)
  Q_PROPERTY(float hslMagentaLuminance READ hslMagentaLuminance WRITE
                 setHslMagentaLuminance NOTIFY hslMagentaLuminanceChanged)

  // Color Grading Properties
  Q_PROPERTY(float cgShadowsHue READ cgShadowsHue WRITE setCgShadowsHue NOTIFY
                 cgShadowsHueChanged)
  Q_PROPERTY(float cgShadowsSaturation READ cgShadowsSaturation WRITE
                 setCgShadowsSaturation NOTIFY cgShadowsSaturationChanged)
  Q_PROPERTY(float cgShadowsLuminance READ cgShadowsLuminance WRITE
                 setCgShadowsLuminance NOTIFY cgShadowsLuminanceChanged)

  Q_PROPERTY(float cgMidtonesHue READ cgMidtonesHue WRITE setCgMidtonesHue
                 NOTIFY cgMidtonesHueChanged)
  Q_PROPERTY(float cgMidtonesSaturation READ cgMidtonesSaturation WRITE
                 setCgMidtonesSaturation NOTIFY cgMidtonesSaturationChanged)
  Q_PROPERTY(float cgMidtonesLuminance READ cgMidtonesLuminance WRITE
                 setCgMidtonesLuminance NOTIFY cgMidtonesLuminanceChanged)

  Q_PROPERTY(float cgHighlightsHue READ cgHighlightsHue WRITE setCgHighlightsHue
                 NOTIFY cgHighlightsHueChanged)
  Q_PROPERTY(float cgHighlightsSaturation READ cgHighlightsSaturation WRITE
                 setCgHighlightsSaturation NOTIFY cgHighlightsSaturationChanged)
  Q_PROPERTY(float cgHighlightsLuminance READ cgHighlightsLuminance WRITE
                 setCgHighlightsLuminance NOTIFY cgHighlightsLuminanceChanged)

  Q_PROPERTY(
      float cgBalance READ cgBalance WRITE setCgBalance NOTIFY cgBalanceChanged)
  Q_PROPERTY(float cgBlending READ cgBlending WRITE setCgBlending NOTIFY
                 cgBlendingChanged)

  // Tone Curve Properties (control points as [{x,y}, ...])
  Q_PROPERTY(QString toneCurveMode READ toneCurveMode WRITE setToneCurveMode
                 NOTIFY toneCurveModeChanged)
  Q_PROPERTY(QVariantList toneCurveLuma READ toneCurveLuma WRITE
                 setToneCurveLuma NOTIFY toneCurveLumaChanged)
  Q_PROPERTY(QVariantList toneCurveRed READ toneCurveRed WRITE setToneCurveRed
                 NOTIFY toneCurveRedChanged)
  Q_PROPERTY(QVariantList toneCurveGreen READ toneCurveGreen WRITE
                 setToneCurveGreen NOTIFY toneCurveGreenChanged)
  Q_PROPERTY(QVariantList toneCurveBlue READ toneCurveBlue WRITE setToneCurveBlue
                 NOTIFY toneCurveBlueChanged)
  Q_PROPERTY(float toneCurveShadows READ toneCurveShadows WRITE
                 setToneCurveShadows NOTIFY toneCurveShadowsChanged)
  Q_PROPERTY(float toneCurveDarks READ toneCurveDarks WRITE setToneCurveDarks
                 NOTIFY toneCurveDarksChanged)
  Q_PROPERTY(float toneCurveLights READ toneCurveLights WRITE setToneCurveLights
                 NOTIFY toneCurveLightsChanged)
  Q_PROPERTY(float toneCurveHighlights READ toneCurveHighlights WRITE
                 setToneCurveHighlights NOTIFY toneCurveHighlightsChanged)
  Q_PROPERTY(float toneCurveSplitShadows READ toneCurveSplitShadows WRITE
                 setToneCurveSplitShadows NOTIFY toneCurveSplitShadowsChanged)
  Q_PROPERTY(float toneCurveSplitMid READ toneCurveSplitMid WRITE
                 setToneCurveSplitMid NOTIFY toneCurveSplitMidChanged)
  Q_PROPERTY(float toneCurveSplitHighlights READ toneCurveSplitHighlights WRITE
                 setToneCurveSplitHighlights NOTIFY
                     toneCurveSplitHighlightsChanged)
  Q_PROPERTY(int toneLutVersion READ toneLutVersion NOTIFY toneLutVersionChanged)
  // Edge-aware tone mask texture ("image://tonemask/<version>", ToneMask.h).
  Q_PROPERTY(int toneMaskVersion READ toneMaskVersion NOTIFY toneMaskChanged)
  Q_PROPERTY(QSize toneMaskSize READ toneMaskSize NOTIFY toneMaskChanged)
  // Brush masks (Mask.h): the UI model, one map per mask (id, name, visible,
  // invert, strokes, adjust {exposure, temperature, tint, contrast,
  // saturation}), and the mask the brush paints into.
  Q_PROPERTY(QVariantList masks READ masks NOTIFY masksChanged)
  Q_PROPERTY(int selectedMask READ selectedMask WRITE setSelectedMask NOTIFY
                 selectedMaskChanged)
  // AI masks (AiSegmenter.h): the models are installed, a model is running,
  // the last failure ("" when none).
  Q_PROPERTY(bool aiMasksAvailable READ aiMasksAvailable CONSTANT)
  Q_PROPERTY(bool aiMaskBusy READ aiMaskBusy NOTIFY aiMaskStateChanged)
  Q_PROPERTY(QString aiMaskError READ aiMaskError NOTIFY aiMaskStateChanged)
  // Spot removal (Spot.h): one map per spot {id, mode, radius, feather,
  // opacity, points [x, y, ...], hasSource, dx, dy}, source coordinates.
  Q_PROPERTY(QVariantList spots READ spots NOTIFY spotsChanged)
  Q_PROPERTY(int selectedSpot READ selectedSpot WRITE setSelectedSpot NOTIFY
                 selectedSpotChanged)
  Q_PROPERTY(bool lensProfileEnabled READ lensProfileEnabled WRITE
                 setLensProfileEnabled NOTIFY lensProfileEnabledChanged)
  Q_PROPERTY(float lensProfileDistortion READ lensProfileDistortion WRITE
                 setLensProfileDistortion NOTIFY lensProfileDistortionChanged)
  Q_PROPERTY(float lensProfileVignetting READ lensProfileVignetting WRITE
                 setLensProfileVignetting NOTIFY lensProfileVignettingChanged)
  Q_PROPERTY(float lensProfileCA READ lensProfileCA WRITE setLensProfileCA
                 NOTIFY lensProfileCAChanged)
  Q_PROPERTY(QString lensProfileName READ lensProfileName NOTIFY
                 lensProfileNameChanged)
  Q_PROPERTY(QVariantMap lensShader READ lensShader NOTIFY lensShaderChanged)
  Q_PROPERTY(QString lensProfileMaker READ lensProfileMaker WRITE
                 setLensProfileMaker NOTIFY lensProfileMakerChanged)
  Q_PROPERTY(QString lensProfileLens READ lensProfileLens WRITE
                 setLensProfileLens NOTIFY lensProfileLensChanged)
  Q_PROPERTY(QStringList lensProfileMakers READ lensProfileMakers NOTIFY
                 lensProfileMakersChanged)
  Q_PROPERTY(QStringList lensProfileLenses READ lensProfileLenses NOTIFY
                 lensProfileLensesChanged)
  Q_PROPERTY(QString lensProfileEffectiveMaker READ lensProfileEffectiveMaker
                 NOTIFY lensProfileEffectiveChanged)
  Q_PROPERTY(QString lensProfileEffectiveLens READ lensProfileEffectiveLens
                 NOTIFY lensProfileEffectiveChanged)
  Q_PROPERTY(int processVersion READ processVersion WRITE setProcessVersion
                 NOTIFY processVersionChanged)
  Q_PROPERTY(int currentProcessVersion READ currentProcessVersion CONSTANT)
  Q_PROPERTY(QVariantList historySteps READ historySteps NOTIFY historyChanged)
  Q_PROPERTY(bool toneCurveActive READ toneCurveActive NOTIFY toneCurveActiveChanged)

  Q_PROPERTY(
      QVariantList histogramRed READ histogramRed NOTIFY histogramChanged)
  Q_PROPERTY(
      QVariantList histogramGreen READ histogramGreen NOTIFY histogramChanged)
  Q_PROPERTY(
      QVariantList histogramBlue READ histogramBlue NOTIFY histogramChanged)
  Q_PROPERTY(
      QVariantList histogramLuma READ histogramLuma NOTIFY histogramChanged)
  Q_PROPERTY(QVariantMap metadata READ metadata NOTIFY metadataChanged)
  Q_PROPERTY(int orientation READ orientation NOTIFY orientationChanged)

  // Crop & Geometry
  Q_PROPERTY(QRectF cropRect READ cropRect WRITE setCropRect NOTIFY cropRectChanged)
  Q_PROPERTY(float cropAspectRatio READ cropAspectRatio WRITE setCropAspectRatio NOTIFY cropAspectRatioChanged)
  Q_PROPERTY(float straightenAngle READ straightenAngle WRITE setStraightenAngle NOTIFY straightenAngleChanged)
  Q_PROPERTY(int orientationSteps READ orientationSteps WRITE setOrientationSteps NOTIFY orientationStepsChanged)
  Q_PROPERTY(bool flipHorizontal READ flipHorizontal WRITE setFlipHorizontal NOTIFY flipHorizontalChanged)
  Q_PROPERTY(bool flipVertical READ flipVertical WRITE setFlipVertical NOTIFY flipVerticalChanged)

  Q_PROPERTY(bool isLoading READ isLoading NOTIFY isLoadingChanged)
  Q_PROPERTY(bool isDenoising READ isDenoising NOTIFY isDenoisingChanged)
  Q_PROPERTY(
      bool isPanning READ isPanning WRITE setIsPanning NOTIFY isPanningChanged)
  Q_PROPERTY(
      bool hasDenoisedResult READ hasDenoisedResult NOTIFY denoisingFinished)
  Q_PROPERTY(bool denoiseEnabled READ denoiseEnabled WRITE setDenoiseEnabled
                 NOTIFY denoiseEnabledChanged)
  // Denoise engine (global Settings choice): "ai" or "classic".
  Q_PROPERTY(QString denoiseMode READ denoiseMode NOTIFY denoiseModeChanged)
  // Colour noise reduction 0..100 (AI: blend to the colour pass; Classic:
  // chroma BM3D + guided filter strengths).
  Q_PROPERTY(float denoiseColor READ denoiseColor WRITE setDenoiseColor NOTIFY
                 denoiseColorChanged)
  // AI denoise state for the current photo.
  Q_PROPERTY(bool aiDenoiseAvailable READ aiDenoiseAvailable NOTIFY
                 aiDenoiseStateChanged)
  Q_PROPERTY(
      bool aiDenoiseActive READ aiDenoiseActive NOTIFY aiDenoiseStateChanged)
  Q_PROPERTY(
      bool aiDenoiseRunning READ aiDenoiseRunning NOTIFY aiDenoiseStateChanged)
  Q_PROPERTY(float aiDenoiseProgress READ aiDenoiseProgress NOTIFY
                 aiDenoiseStateChanged)
  Q_PROPERTY(
      QString aiDenoiseStatus READ aiDenoiseStatus NOTIFY aiDenoiseStateChanged)
  Q_PROPERTY(QSize viewportSize READ viewportSize WRITE setViewportSize NOTIFY
                 viewportSizeChanged)
  Q_PROPERTY(
      bool halfSize READ halfSize WRITE setHalfSize NOTIFY halfSizeChanged)
  Q_PROPERTY(QVariantList editStack READ editStack NOTIFY editStackChanged)
  Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
  Q_PROPERTY(bool canRedo READ canRedo NOTIFY canRedoChanged)
  Q_PROPERTY(bool isDefault READ isDefault NOTIFY isDefaultChanged)
  Q_PROPERTY(bool geometryBaked READ geometryBaked NOTIFY geometryBakedChanged)
  Q_PROPERTY(QString previewPath READ previewPath NOTIFY previewPathChanged)
  Q_PROPERTY(QImage previewImage READ previewImage NOTIFY previewImageChanged)

 public:
  explicit RawEngine(QObject* parent = nullptr);
  ~RawEngine();

  void setRhi(QRhi* rhi) { m_rhi = rhi; }
  void setWindow(QQuickWindow* window) { m_window = window; }

  QString source() const { return m_source; }
  void setSource(const QString& source);

  QString previewPath() const { return m_previewPath; }
  QImage previewImage() const;

  QSize viewportSize() const { return m_viewportSize; }
  void setViewportSize(const QSize& size);

  float exposure() const { return m_exposure; }
  void setExposure(float ev);

  float contrast() const { return m_contrast; }
  void setContrast(float val);

  float highlights() const { return m_highlights; }
  void setHighlights(float val);

  float shadows() const { return m_shadows; }
  void setShadows(float val);

  float whites() const { return m_whites; }
  void setWhites(float val);

  float sceneWhite() const { return m_sceneWhite; }
  float baseExposure() const { return m_baseExposure; }
  float sceneDetailScale() const { return m_sceneDetailScale; }
  float sceneHighlightPin() const { return m_sceneHighlightPin; }
  float sceneCompression() const { return m_sceneCompression; }
  void setSceneWhite(float val);

  float blacks() const { return m_blacks; }
  void setBlacks(float val);

  float adaptation() const { return m_adaptation; }
  void setAdaptation(float val);

  float vibrance() const { return m_vibrance; }
  void setVibrance(float val);

  float saturation() const { return m_saturation; }
  void setSaturation(float val);

  float temperature() const { return m_temperature; }
  void setTemperature(float val);

  float temperatureKelvin() const { return m_temperatureKelvin; }
  void setTemperatureKelvin(float kelvin);
  void setTemperatureKelvinFromState(float kelvin);
  // An older edit's temperature (relative to the fixed 5500 K anchor):
  // converted to the camera anchor once the photo's as-shot value is known.
  void setLegacyTemperatureKelvinFromState(float kelvin);
  // Converts a pending older temperature (and the tint) to the camera anchor
  // when this photo's as-shot value is known.
  void applyPendingLegacyWhiteBalance();
  // The temperature follows the camera's as-shot value (defaults).
  void setTemperatureKelvinAsShot();
  float asShotKelvin() const { return m_asShotKelvin; }
  QVector3D whiteBalanceGains() const { return m_whiteBalanceGains; }
  bool isBitmapSource() const { return m_isBitmap; }

  float tint() const { return m_tint; }
  void setTint(float val);

  float calibShadowsTint() const { return m_calibShadowsTint; }
  void setCalibShadowsTint(float val);
  float calibRedHue() const { return m_calibRedHue; }
  void setCalibRedHue(float val);
  float calibRedSat() const { return m_calibRedSat; }
  void setCalibRedSat(float val);
  float calibGreenHue() const { return m_calibGreenHue; }
  void setCalibGreenHue(float val);
  float calibGreenSat() const { return m_calibGreenSat; }
  void setCalibGreenSat(float val);
  float calibBlueHue() const { return m_calibBlueHue; }
  void setCalibBlueHue(float val);
  float calibBlueSat() const { return m_calibBlueSat; }
  void setCalibBlueSat(float val);
  QVector3D calibRowR() const { return m_calibRowR; }
  QVector3D calibRowG() const { return m_calibRowG; }
  QVector3D calibRowB() const { return m_calibRowB; }

  QString profile() const { return m_profile; }
  void setProfile(const QString& profile);
  int profileIndex() const { return photon::develop::profileToIndex(m_profile); }
  QVariantList profileOptions() const {
    return photon::develop::profileOptions();
  }

  float bwMixRed() const { return m_bwMixRed; }
  void setBwMixRed(float val);
  float bwMixOrange() const { return m_bwMixOrange; }
  void setBwMixOrange(float val);
  float bwMixYellow() const { return m_bwMixYellow; }
  void setBwMixYellow(float val);
  float bwMixGreen() const { return m_bwMixGreen; }
  void setBwMixGreen(float val);
  float bwMixAqua() const { return m_bwMixAqua; }
  void setBwMixAqua(float val);
  float bwMixBlue() const { return m_bwMixBlue; }
  void setBwMixBlue(float val);
  float bwMixPurple() const { return m_bwMixPurple; }
  void setBwMixPurple(float val);
  float bwMixMagenta() const { return m_bwMixMagenta; }
  void setBwMixMagenta(float val);

  float grainAmount() const { return m_grainAmount; }
  void setGrainAmount(float val);

  float grainSize() const { return m_grainSize; }
  void setGrainSize(float val);

  float grainRoughness() const { return m_grainRoughness; }
  void setGrainRoughness(float val);

  float vignetteAmount() const { return m_vignetteAmount; }
  void setVignetteAmount(float val);

  float vignetteMidpoint() const { return m_vignetteMidpoint; }
  void setVignetteMidpoint(float val);

  float vignetteRoundness() const { return m_vignetteRoundness; }
  void setVignetteRoundness(float val);

  float vignetteFeather() const { return m_vignetteFeather; }
  void setVignetteFeather(float val);

  float denoiseAmount() const { return m_denoiseAmount; }
  void setDenoiseAmount(float val);

  int denoiseSearchWindow() const { return m_denoiseSearchWindow; }
  void setDenoiseSearchWindow(int val);

  int denoiseGroupSize() const { return m_denoiseGroupSize; }
  void setDenoiseGroupSize(int val);

  int denoiseChromaRadius() const { return m_denoiseChromaRadius; }
  void setDenoiseChromaRadius(int val);

  float denoiseChromaAmount() const { return m_denoiseChromaAmount; }
  void setDenoiseChromaAmount(float val);

  float denoiseChromaBm3d() const { return m_denoiseChromaBm3d; }
  void setDenoiseChromaBm3d(float val);

  float cameraLookAmount() const { return m_cameraLookAmount; }
  void setCameraLookAmount(float val);
  bool cameraLookAvailable() const { return m_cameraLook.tone.valid; }
  bool cameraLookUnavailable() const { return m_cameraLook.unavailable; }

  float clarity() const { return m_clarity; }
  void setClarity(float val);

  float dehaze() const { return m_dehaze; }
  void setDehaze(float val);

  float structure() const { return m_structure; }
  void setStructure(float val);

  float centre() const { return m_centre; }
  void setCentre(float val);

  float sharpness() const { return m_sharpness; }
  void setSharpness(float val);
  float sharpenMask() const { return m_sharpenMask; }
  void setSharpenMask(float val);
  float maskFeather() const { return m_maskFeather; }
  void setMaskFeather(float val);
  float focusDetect() const { return m_focusDetect; }
  void setFocusDetect(float val);

  // HSL Getters & Setters
  float hslRedHue() const { return m_hslRedHue; }
  void setHslRedHue(float val);
  float hslRedSaturation() const { return m_hslRedSaturation; }
  void setHslRedSaturation(float val);
  float hslRedLuminance() const { return m_hslRedLuminance; }
  void setHslRedLuminance(float val);

  float hslOrangeHue() const { return m_hslOrangeHue; }
  void setHslOrangeHue(float val);
  float hslOrangeSaturation() const { return m_hslOrangeSaturation; }
  void setHslOrangeSaturation(float val);
  float hslOrangeLuminance() const { return m_hslOrangeLuminance; }
  void setHslOrangeLuminance(float val);

  float hslYellowHue() const { return m_hslYellowHue; }
  void setHslYellowHue(float val);
  float hslYellowSaturation() const { return m_hslYellowSaturation; }
  void setHslYellowSaturation(float val);
  float hslYellowLuminance() const { return m_hslYellowLuminance; }
  void setHslYellowLuminance(float val);

  float hslGreenHue() const { return m_hslGreenHue; }
  void setHslGreenHue(float val);
  float hslGreenSaturation() const { return m_hslGreenSaturation; }
  void setHslGreenSaturation(float val);
  float hslGreenLuminance() const { return m_hslGreenLuminance; }
  void setHslGreenLuminance(float val);

  float hslAquaHue() const { return m_hslAquaHue; }
  void setHslAquaHue(float val);
  float hslAquaSaturation() const { return m_hslAquaSaturation; }
  void setHslAquaSaturation(float val);
  float hslAquaLuminance() const { return m_hslAquaLuminance; }
  void setHslAquaLuminance(float val);

  float hslBlueHue() const { return m_hslBlueHue; }
  void setHslBlueHue(float val);
  float hslBlueSaturation() const { return m_hslBlueSaturation; }
  void setHslBlueSaturation(float val);
  float hslBlueLuminance() const { return m_hslBlueLuminance; }
  void setHslBlueLuminance(float val);

  float hslPurpleHue() const { return m_hslPurpleHue; }
  void setHslPurpleHue(float val);
  float hslPurpleSaturation() const { return m_hslPurpleSaturation; }
  void setHslPurpleSaturation(float val);
  float hslPurpleLuminance() const { return m_hslPurpleLuminance; }
  void setHslPurpleLuminance(float val);

  float hslMagentaHue() const { return m_hslMagentaHue; }
  void setHslMagentaHue(float val);
  float hslMagentaSaturation() const { return m_hslMagentaSaturation; }
  void setHslMagentaSaturation(float val);
  float hslMagentaLuminance() const { return m_hslMagentaLuminance; }
  void setHslMagentaLuminance(float val);

  // Color Grading Getters & Setters
  float cgShadowsHue() const { return m_cgShadowsHue; }
  void setCgShadowsHue(float val);
  float cgShadowsSaturation() const { return m_cgShadowsSaturation; }
  void setCgShadowsSaturation(float val);
  float cgShadowsLuminance() const { return m_cgShadowsLuminance; }
  void setCgShadowsLuminance(float val);

  float cgMidtonesHue() const { return m_cgMidtonesHue; }
  void setCgMidtonesHue(float val);
  float cgMidtonesSaturation() const { return m_cgMidtonesSaturation; }
  void setCgMidtonesSaturation(float val);
  float cgMidtonesLuminance() const { return m_cgMidtonesLuminance; }
  void setCgMidtonesLuminance(float val);

  float cgHighlightsHue() const { return m_cgHighlightsHue; }
  void setCgHighlightsHue(float val);
  float cgHighlightsSaturation() const { return m_cgHighlightsSaturation; }
  void setCgHighlightsSaturation(float val);
  float cgHighlightsLuminance() const { return m_cgHighlightsLuminance; }
  void setCgHighlightsLuminance(float val);

  float cgBalance() const { return m_cgBalance; }
  void setCgBalance(float val);
  float cgBlending() const { return m_cgBlending; }
  void setCgBlending(float val);

  // Tone Curve
  QString toneCurveMode() const { return m_toneCurveMode; }
  void setToneCurveMode(const QString& mode);

  QVariantList toneCurveLuma() const { return m_toneCurveLuma; }
  void setToneCurveLuma(const QVariantList& pts);
  QVariantList toneCurveRed() const { return m_toneCurveRed; }
  void setToneCurveRed(const QVariantList& pts);
  QVariantList toneCurveGreen() const { return m_toneCurveGreen; }
  void setToneCurveGreen(const QVariantList& pts);
  QVariantList toneCurveBlue() const { return m_toneCurveBlue; }
  void setToneCurveBlue(const QVariantList& pts);

  float toneCurveShadows() const { return m_toneCurveShadows; }
  void setToneCurveShadows(float val);
  float toneCurveDarks() const { return m_toneCurveDarks; }
  void setToneCurveDarks(float val);
  float toneCurveLights() const { return m_toneCurveLights; }
  void setToneCurveLights(float val);
  float toneCurveHighlights() const { return m_toneCurveHighlights; }
  void setToneCurveHighlights(float val);
  float toneCurveSplitShadows() const { return m_toneCurveSplitShadows; }
  void setToneCurveSplitShadows(float val);
  float toneCurveSplitMid() const { return m_toneCurveSplitMid; }
  void setToneCurveSplitMid(float val);
  float toneCurveSplitHighlights() const { return m_toneCurveSplitHighlights; }
  void setToneCurveSplitHighlights(float val);
  int toneLutVersion() const { return m_toneLutVersion; }
  int toneMaskVersion() const { return m_toneMaskVersion; }
  QSize toneMaskSize() const { return m_toneMaskSize; }

  // --- Brush masks ---
  MaskRenderer* maskRenderer() { return &m_maskRenderer; }
  QVariantList masks() const;
  int selectedMask() const { return m_selectedMask; }
  void setSelectedMask(int index);
  // The Masks tab is open: the selected mask's coverage is rendered too (the
  // overlay channel), so the overlay shows without a re-render.
  void setMaskOverlay(bool shown);
  // Adds an empty mask, selects it and returns its index (one history step).
  int addMask();
  void deleteMask(int index);
  // Removes the mask's newest stroke (Ctrl+Z in brush mode); false if none.
  bool removeLastMaskStroke(int index);
  // A copy after the original (same strokes and sliders), selected.
  int duplicateMask(int index);
  void setMaskEdgeAware(int index, bool on);
  // Gradient, range and AI parts: type "linear", "radial", "color", "luma",
  // "subject" or "object" (no clicks yet). index -1 creates a mask. Returns
  // the component's index.
  int addMaskComponent(int index, const QString& type);
  // A click on an Object component (frame point): part of the object
  // (positive) or not. One history step; false if it is not an Object or the
  // point is off the photo.
  bool addMaskObjectPoint(int index, int component, const QPointF& framePoint,
                          bool positive);
  bool aiMasksAvailable() const;
  bool aiMaskBusy() const { return m_aiMaskBusy; }
  QString aiMaskError() const { return m_aiMaskError; }
  // Live while dragging a handle or a slider (no history step) ...
  void setMaskComponent(int index, int component, const QVariantMap& values);
  // ... and one step when it is released.
  void commitMaskComponent(int index, int component);
  void removeMaskComponent(int index, int component);
  // The guide at a frame point: {logLuma, a, b} (empty without a guide).
  QVariantMap sampleMaskGuide(const QPointF& framePoint) const;
  void renameMask(int index, const QString& name);
  void setMaskVisible(int index, bool visible);
  void setMaskInvert(int index, bool invert);
  // A local slider while it moves (no history step), then its commit.
  void setMaskAdjust(int index, const QString& key, double value);
  void commitMaskAdjust(int index, const QString& key);
  void resetMaskAdjust(int index);
  // Painting into the selected mask; points are normalized coordinates of
  // the displayed frame. radius: fraction of the source's long edge.
  bool beginMaskStroke(const QPointF& framePoint, float radius, float feather,
                       float flow, bool erase, float pressure = 1.0f);
  void addMaskStrokePoint(const QPointF& framePoint, float pressure = 1.0f);
  void endMaskStroke();
  bool maskPainting() const { return m_strokeMask >= 0; }
  // A source-relative radius as a fraction of the displayed frame's width.
  double maskRadiusInFrame(double radius) const;
  // Edit-state form (strokes by id; see photon::editstack). The setter takes
  // ids or inline strokes (a pasted state) and keeps the selection.
  QJsonArray masksState() const { return m_masks; }
  void setMasksFromJson(const QJsonArray& masks);

  // --- Spot removal ---
  QVariantList spots() const;
  int selectedSpot() const { return m_selectedSpot; }
  void setSelectedSpot(int index);
  // A spot over `points` (normalized source coordinates; one point for a
  // click), mode "heal", "clone" or "fill". The source is searched in the
  // next bake. Returns its index (selected; one history step).
  int addSpot(const QVariantList& points, double radius, const QString& mode,
              double feather = 0.5, double opacity = 1.0);
  // Live while dragging (commit = false), one history step on release.
  void moveSpot(int index, double dx, double dy, bool commit);
  void setSpotSource(int index, double sx, double sy, bool commit);
  void setSpotParam(int index, const QString& key, double value, bool commit);
  void setSpotMode(int index, const QString& mode);
  // The next-best automatic source ("/").
  void nextSpotSource(int index);
  void removeSpot(int index);
  void clearSpots();
  QJsonArray spotsState() const { return m_spots; }
  void setSpotsFromJson(const QJsonArray& spots);

  bool lensProfileEnabled() const { return m_lensProfileEnabled; }
  void setLensProfileEnabled(bool enabled);
  float lensProfileDistortion() const { return m_lensProfileDistortion; }
  void setLensProfileDistortion(float amount);
  float lensProfileVignetting() const { return m_lensProfileVignetting; }
  void setLensProfileVignetting(float amount);
  float lensProfileCA() const { return m_lensProfileCA; }
  void setLensProfileCA(float amount);
  QString lensProfileName() const { return m_lensProfileName; }
  QVariantMap lensShader() const { return m_lensShader; }

  QString lensProfileMaker() const { return m_lensProfileMaker; }
  void setLensProfileMaker(const QString& maker);
  QString lensProfileLens() const { return m_lensProfileLens; }
  void setLensProfileLens(const QString& lens);
  QStringList lensProfileMakers();
  QStringList lensProfileLenses();
  QString lensProfileEffectiveMaker() const;
  QString lensProfileEffectiveLens() const;
  Q_INVOKABLE void autoDetectLensProfile();

  // Geometry mapping of the original image centre into the baked image.
  struct GeometryBakeInfo {
    int preCropW = 0;
    int preCropH = 0;
    int cropLeft = 0;
    int cropTop = 0;
  };

  static constexpr int kHistoryLimit = 100;
  static constexpr int kCurrentProcessVersion = 1;
  int processVersion() const { return m_processVersion; }
  void setProcessVersion(int version);
  int currentProcessVersion() const { return kCurrentProcessVersion; }
  QVariantList historySteps() const;
  Q_INVOKABLE void jumpToHistory(int index);
  Q_INVOKABLE void clearHistory();
  QImage toneLutImage() const { return m_toneLutImage; }
  bool toneCurveActive() const { return m_toneCurveActive; }

  // Histogram
  QVariantList histogramRed() const { return m_histRed; }
  QVariantList histogramGreen() const { return m_histGreen; }
  QVariantList histogramBlue() const { return m_histBlue; }
  QVariantList histogramLuma() const { return m_histLuma; }
  QVariantMap metadata() const { return m_metadata; }
  int orientation() const { return m_orientation; }
  void requestHistogramUpdate();

  // Crop & Geometry
  QRectF cropRect() const { return m_cropRect; }
  void setCropRect(const QRectF& rect);
  float cropAspectRatio() const { return m_cropAspectRatio; }
  void setCropAspectRatio(float ratio);
  float straightenAngle() const { return m_straightenAngle; }
  void setStraightenAngle(float angle);
  int orientationSteps() const { return m_orientationSteps; }
  void setOrientationSteps(int steps);
  bool flipHorizontal() const { return m_flipHorizontal; }
  void setFlipHorizontal(bool flip);
  bool flipVertical() const { return m_flipVertical; }
  void setFlipVertical(bool flip);

  bool isLoading() const { return m_isLoading; }
  bool isDenoising() const { return m_isDenoising; }
  bool hasDenoisedResult() const { return m_hasDenoisedResult; }
  bool denoiseEnabled() const { return m_denoiseEnabled; }
  void setDenoiseEnabled(bool enabled);
  QRectF denoisedRoi() const { return m_denoisedRoi; }

  QString denoiseMode() const;
  float denoiseColor() const { return m_denoiseColor; }
  void setDenoiseColor(float val);
  // Built with AI denoise and the model was found (current photo aside).
  bool aiDenoiseAvailable() const;
  // AI denoise is what currently denoises this photo (mode "ai", enabled,
  // Amount > 0 and the photo is a supported Bayer RAW). When false while the
  // mode is "ai" (unsupported photo, no model), Classic is used instead.
  bool aiDenoiseActive() const;
  bool aiDenoiseRunning() const { return m_aiRunning; }
  float aiDenoiseProgress() const { return m_aiProgress; }
  QString aiDenoiseStatus() const { return m_aiStatus; }

  bool isPanning() const { return m_isPanning; }
  void setIsPanning(bool panning);

  bool halfSize() const { return m_halfSize; }
  void setHalfSize(bool half);

  // Asynchronous load
  void loadRawFileAsync(const QString& path);
  // While set, the live (classic) denoise does not start: each spot edit
  // re-bakes the photo and would restart it. The caller runs it on release.
  void setDenoiseDeferred(bool deferred) { m_denoiseDeferred = deferred; }
  Q_INVOKABLE void startAsyncDenoise(bool final = false, float zoom = 1.0f,
                                     const QRectF& roi = QRectF(0, 0, 1, 1));
  Q_INVOKABLE void clearDenoisedResult();

  QImage getThumbnail();

  static QImage extractThumbnail(const QString& path);

  // Returns a fully owned, display-ready copy of the current processed image.
  // The copy is made while holding the processor mutex so the underlying
  // buffers can never be freed or resized underneath the caller.
  // The displayed source as a deep copy, converted to `format` in the same
  // pass (Format_Invalid: its native 16-bit format). With `busy`, never waits:
  // *busy is set and a null image returned while a decode or geometry bake
  // holds the engine (the render thread keeps its texture and retries).
  // `roi` gets the part of the image the result covers (normalized; a
  // partial denoise result covers less than the whole).
  QImage getProcessedImage(QImage::Format format = QImage::Format_Invalid,
                           bool* busy = nullptr, QRectF* roi = nullptr);
  // The viewport's half-float texture: `region` (normalised, empty = all)
  // of the displayed source, box-averaged by the largest whole step that
  // keeps its long edge at least `minLongEdge` (0: full resolution).
  // `Denoised`: the finished preview denoise result instead (whole, its own
  // region; null without one). Never waits (`busy`, as getProcessedImage).
  // `roi`: the
  // part of the image returned; `sourceSize`: the whole source's size.
  enum class DisplayLayer { Source, Denoised };
  QImage displayTexture(const QRectF& region, int minLongEdge, DisplayLayer layer, bool* busy,
                        QRectF* roi, QSize* sourceSize);

  QVariantMap currentSettings() const;

  // Persistence
  void loadEdits();
  void commitEdit();
  void undo();
  void redo();
  void resetToOriginal();
  void applySettings(const QVariantMap& settings);
  void releaseGpuResources();

  QVariantList editStack() const { return m_editStack; }
  bool canUndo() const { return m_editIndex > 0; }
  bool canRedo() const { return m_editIndex < (int)m_editStack.size() - 1; }
  bool isDefault() const;

  bool geometryBaked() const { return m_geometryBaked; }
  // White-balance picker: the per-channel median, in linear working RGB
  // before any white balance, of the displayed source inside `rect`
  // (normalized image coordinates). False when no source is ready, the rect
  // misses the image, or the engine is busy (it never waits for the lock).
  bool sampleSourceLinear(const QRectF& rect, float linear[3]) const;
  bool hasNonDefaultGeometry() const;
  // Lens correction is on and the profile has something to correct.
  bool lensCorrectionActive() const;
  // The develop source needs baking: geometry, or lens correction (applied
  // on the CPU like the export, so it is exact at any zoom; the shader only
  // corrects live in crop mode, where the unbaked image is shown).
  bool needsBake() const {
    return hasNonDefaultGeometry() || lensCorrectionActive() || !m_spots.isEmpty();
  }

  // Geometry pipeline: bake lens correction, then orient/flip/straighten/crop
  // into the pixel buffer. showLoading: report it as loading (the embedded
  // preview covers the view) - only for a photo not shown yet; a re-bake
  // keeps the current image on screen until the new one is ready.
  void reloadWithGeometry(bool showLoading = false);
  void enterCropMode();
  void exitCropMode();
  // Every key a saved edit (and so a preset) may hold.
  static QStringList settingKeys();
  static QImage applyGeometryTransforms(const QImage& input, int orientSteps,
                                        bool flipH, bool flipV,
                                        double straighten,
                                        const QRectF& cropRect,
                                        GeometryBakeInfo* bakeInfo = nullptr);

 signals:
  void sourceChanged();
  void exposureChanged();
  void contrastChanged();
  void highlightsChanged();
  void shadowsChanged();
  void whitesChanged();
  void sceneWhiteChanged();
  void sceneStatsChanged();
  void blacksChanged();
  void adaptationChanged();
  void vibranceChanged();
  void saturationChanged();
  void temperatureChanged();
  void temperatureKelvinChanged();
  void asShotKelvinChanged();
  void whiteBalanceGainsChanged();
  void isBitmapSourceChanged();
  void tintChanged();
  void calibShadowsTintChanged();
  void calibRedHueChanged();
  void calibRedSatChanged();
  void calibGreenHueChanged();
  void calibGreenSatChanged();
  void calibBlueHueChanged();
  void calibBlueSatChanged();
  void calibrationMatrixChanged();
  void profileChanged();
  void bwMixRedChanged();
  void bwMixOrangeChanged();
  void bwMixYellowChanged();
  void bwMixGreenChanged();
  void bwMixAquaChanged();
  void bwMixBlueChanged();
  void bwMixPurpleChanged();
  void bwMixMagentaChanged();
  void grainAmountChanged();
  void grainSizeChanged();
  void grainRoughnessChanged();
  void vignetteAmountChanged();
  void vignetteMidpointChanged();
  void vignetteRoundnessChanged();
  void vignetteFeatherChanged();
  void denoiseAmountChanged();
  void denoiseSearchWindowChanged();
  void denoiseGroupSizeChanged();
  void denoiseChromaRadiusChanged();
  void denoiseChromaAmountChanged();
  void denoiseChromaBm3dChanged();
  void cameraLookAmountChanged();
  void cameraLookAvailableChanged();
  void clarityChanged();
  void dehazeChanged();
  void structureChanged();
  void centreChanged();
  void sharpnessChanged();
  void sharpenMaskChanged();
  void maskFeatherChanged();
  void focusDetectChanged();

  // HSL Signals
  void hslRedHueChanged();
  void hslRedSaturationChanged();
  void hslRedLuminanceChanged();
  void hslOrangeHueChanged();
  void hslOrangeSaturationChanged();
  void hslOrangeLuminanceChanged();
  void hslYellowHueChanged();
  void hslYellowSaturationChanged();
  void hslYellowLuminanceChanged();
  void hslGreenHueChanged();
  void hslGreenSaturationChanged();
  void hslGreenLuminanceChanged();
  void hslAquaHueChanged();
  void hslAquaSaturationChanged();
  void hslAquaLuminanceChanged();
  void hslBlueHueChanged();
  void hslBlueSaturationChanged();
  void hslBlueLuminanceChanged();
  void hslPurpleHueChanged();
  void hslPurpleSaturationChanged();
  void hslPurpleLuminanceChanged();
  void hslMagentaHueChanged();
  void hslMagentaSaturationChanged();
  void hslMagentaLuminanceChanged();

  // Color Grading Signals
  void cgShadowsHueChanged();
  void cgShadowsSaturationChanged();
  void cgShadowsLuminanceChanged();
  void cgMidtonesHueChanged();
  void cgMidtonesSaturationChanged();
  void cgMidtonesLuminanceChanged();
  void cgHighlightsHueChanged();
  void cgHighlightsSaturationChanged();
  void cgHighlightsLuminanceChanged();
  void cgBalanceChanged();
  void cgBlendingChanged();
  void lensProfileEnabledChanged();
  void lensProfileDistortionChanged();
  void lensProfileVignettingChanged();
  void lensProfileCAChanged();
  void lensProfileNameChanged();
  void lensShaderChanged();
  void lensProfileMakerChanged();
  void lensProfileLensChanged();
  void lensProfileMakersChanged();
  void lensProfileLensesChanged();
  void lensProfileEffectiveChanged();
  void processVersionChanged();
  void historyChanged();
  void toneCurveModeChanged();
  void toneCurveLumaChanged();
  void toneCurveRedChanged();
  void toneCurveGreenChanged();
  void toneCurveBlueChanged();
  void toneCurveShadowsChanged();
  void toneCurveDarksChanged();
  void toneCurveLightsChanged();
  void toneCurveHighlightsChanged();
  void toneCurveSplitShadowsChanged();
  void toneCurveSplitMidChanged();
  void toneCurveSplitHighlightsChanged();
  void toneLutVersionChanged();
  void toneMaskChanged();
  void masksChanged();
  void aiMaskStateChanged();
  // The brush masks' frame (photo size, geometry) changed.
  void maskFrameChanged();
  void selectedMaskChanged();
  void spotsChanged();
  void selectedSpotChanged();
  void toneCurveActiveChanged();
  void histogramChanged();
  void metadataChanged();
  void orientationChanged();
  void cropRectChanged();
  void cropAspectRatioChanged();
  void straightenAngleChanged();
  void orientationStepsChanged();
  void flipHorizontalChanged();
  void flipVerticalChanged();

  void imageLoaded();
  void isLoadingChanged();
  void isDenoisingChanged();
  void isPanningChanged();
  void denoiseEnabledChanged();
  void viewportSizeChanged();
  void denoisingFinished();
  void denoiseModeChanged();
  void denoiseColorChanged();
  void aiDenoiseStateChanged();
  // The develop source pixels changed in place (AI denoise blend).
  void sourcePixelsChanged();
  void halfSizeChanged();
  void previewPathChanged();
  void previewImageChanged();
  void editStackChanged();
  void canUndoChanged();
  void canRedoChanged();
  void isDefaultChanged();
  void geometryBakedChanged();
  void errorOccurred(const QString& error);

 private:
  struct LoadResult {
    bool success;
    int id;
    // Spot sources the bake searched: (spot id, offset).
    std::vector<std::pair<QString, QPointF>> spotSources = {};
    // The AI masks' input (photon::ai::segment::prepareInput) of the bake's
    // lens-corrected, spot-healed source; null without lens or spots (the
    // decoded source is the same pixels).
    QImage aiInput = {};
  };

  void clearProcessedImage();

  void ensureHistogramBlurCache(const ushort* src, int width, int height,
                                int step, int sampleCount);

  void recomputeSceneWhite();
  void computeSceneStats(const ushort* rgb, int width, int height,
                         int channels);
  float computeSceneWhite(const ushort* rgb, int width, int height,
                          int channels, float percentile = 0.97f);
  void updateProcessingParams();
  void resolveLensProfile();
  void updateLensShader();
  void applyHistoryIndex(int index);
  void persistEditStack();
  void rebuildToneLut();
  void loadCameraLookForSource();
  void startAsyncCameraLookFit();
  bool cameraLookUsable() const;
  void resolveAsShotWhiteBalance();
  void recomputeWhiteBalanceGains();
  void refreshCalibrationMatrix();
  static std::vector<float> evalMonotonicSpline(const QVariantList& pts,
                                                 int lutSize = 256);
  bool loadRawFileSync(const QString& path, int loadId);
  bool loadBitmapFileSync(const QString& path, int loadId);
  const ushort* activeRgbSource(int& width, int& height) const;

  QString m_source;
  QString m_previewPath;
  QImage m_previewImage;
  mutable QMutex m_previewImageMutex;
  QRhi* m_rhi = nullptr;
  class QQuickWindow* m_window = nullptr;

  QSize m_viewportSize;
  float m_exposure = 0.0f;
  float m_contrast = 1.0f;
  float m_highlights = 0.0f;
  float m_shadows = 0.0f;
  float m_whites = 0.0f;
  float m_sceneWhite = 0.0f;
  float m_baseExposure = 0.0f;
  float m_sceneDetailScale = 1.0f;
  float m_sceneHighlightPin = 0.0f;
  float m_sceneCompression = 1.0f;
  float m_blacks = 0.0f;
  float m_adaptation = 0.0f;
  float m_vibrance = 0.0f;
  float m_saturation = 0.0f;
  float m_temperature = 0.0f;
  float m_temperatureKelvin = 5500.0f;
  float m_asShotKelvin = 5500.0f;
  bool m_temperatureKelvinLoaded = false;
  // The camera's as-shot temperature (photon::raw::asShotKelvin), read by the
  // load worker; m_asShotKelvin takes it when the decode completes.
  float m_cameraAsShotKelvin = 5500.0f;
  bool m_whiteBalanceResolved = false;  // m_asShotKelvin is this photo's
  float m_pendingLegacyKelvin = 0.0f;   // > 0: convert once resolved
  QVector3D m_whiteBalanceGains = QVector3D(1.0f, 1.0f, 1.0f);
  float m_tint = 0.0f;
  float m_calibShadowsTint = 0.0f;
  float m_calibRedHue = 0.0f;
  float m_calibRedSat = 0.0f;
  float m_calibGreenHue = 0.0f;
  float m_calibGreenSat = 0.0f;
  float m_calibBlueHue = 0.0f;
  float m_calibBlueSat = 0.0f;
  QVector3D m_calibRowR{1.0f, 0.0f, 0.0f};
  QVector3D m_calibRowG{0.0f, 1.0f, 0.0f};
  QVector3D m_calibRowB{0.0f, 0.0f, 1.0f};
  QString m_profile = QStringLiteral("normal");
  float m_bwMixRed = 0.0f;
  float m_bwMixOrange = 0.0f;
  float m_bwMixYellow = 0.0f;
  float m_bwMixGreen = 0.0f;
  float m_bwMixAqua = 0.0f;
  float m_bwMixBlue = 0.0f;
  float m_bwMixPurple = 0.0f;
  float m_bwMixMagenta = 0.0f;
  float m_grainAmount = 0.0f;
  float m_grainSize = 1.0f;
  float m_grainRoughness = 0.5f;
  float m_vignetteAmount = 0.0f;
  float m_vignetteMidpoint = 0.5f;
  float m_vignetteRoundness = 0.0f;
  float m_vignetteFeather = 0.5f;
  float m_denoiseAmount = 0.0f;
  int m_denoiseSearchWindow = 19;
  int m_denoiseGroupSize = 16;
  int m_denoiseChromaRadius = 4;
  float m_denoiseChromaAmount = 50.0f;
  float m_denoiseChromaBm3d = 50.0f;
  float m_cameraLookAmount = 0.0f;
  float m_clarity = 0.0f;
  float m_dehaze = 0.0f;
  float m_structure = 0.0f;
  float m_centre = 0.0f;
  float m_sharpness = 0.0f;
  float m_sharpenMask = 0.0f;
  float m_maskFeather = 0.0f;
  float m_focusDetect = 0.0f;
  bool m_denoiseEnabled = false;

  // HSL Member Variables
  float m_hslRedHue = 0.0f;
  float m_hslRedSaturation = 0.0f;
  float m_hslRedLuminance = 0.0f;
  float m_hslOrangeHue = 0.0f;
  float m_hslOrangeSaturation = 0.0f;
  float m_hslOrangeLuminance = 0.0f;
  float m_hslYellowHue = 0.0f;
  float m_hslYellowSaturation = 0.0f;
  float m_hslYellowLuminance = 0.0f;
  float m_hslGreenHue = 0.0f;
  float m_hslGreenSaturation = 0.0f;
  float m_hslGreenLuminance = 0.0f;
  float m_hslAquaHue = 0.0f;
  float m_hslAquaSaturation = 0.0f;
  float m_hslAquaLuminance = 0.0f;
  float m_hslBlueHue = 0.0f;
  float m_hslBlueSaturation = 0.0f;
  float m_hslBlueLuminance = 0.0f;
  float m_hslPurpleHue = 0.0f;
  float m_hslPurpleSaturation = 0.0f;
  float m_hslPurpleLuminance = 0.0f;
  float m_hslMagentaHue = 0.0f;
  float m_hslMagentaSaturation = 0.0f;
  float m_hslMagentaLuminance = 0.0f;

  // Color Grading Member Variables
  float m_cgShadowsHue = 0.0f;
  float m_cgShadowsSaturation = 0.0f;
  float m_cgShadowsLuminance = 0.0f;
  float m_cgMidtonesHue = 0.0f;
  float m_cgMidtonesSaturation = 0.0f;
  float m_cgMidtonesLuminance = 0.0f;
  float m_cgHighlightsHue = 0.0f;
  float m_cgHighlightsSaturation = 0.0f;
  float m_cgHighlightsLuminance = 0.0f;
  float m_cgBalance = 0.0f;
  float m_cgBlending = 50.0f;

  // Tone Curve data
  bool m_lensProfileEnabled = false;
  float m_lensProfileDistortion = 50.0f;
  float m_lensProfileVignetting = 50.0f;
  float m_lensProfileCA = 50.0f;
  QString m_lensProfileName;
  photon::lensfun::Profile m_lensProfileResolved;
  QString m_lensProfileMaker;
  QString m_lensProfileLens;
  QVariantMap m_lensShader;
  GeometryBakeInfo m_lensBakeInfo;
  int m_lensBakedWidth = 0;
  int m_lensBakedHeight = 0;
  // Lens settings of the last bake started ("" = no lens correction baked),
  // and the debounce that re-bakes after a lens setting changes.
  QString m_bakedLensKey;
  QTimer m_lensBakeTimer;
  QString lensBakeKey() const;
  // Bakes or unbakes to match needsBake() (outside crop mode).
  void refreshBake();
  void unbakeGeometry();
  int m_processVersion = kCurrentProcessVersion;
  QString m_pendingStepLabel;
  QString m_toneCurveMode = QStringLiteral("manual");
  QVariantList m_toneCurveLuma;
  QVariantList m_toneCurveRed;
  QVariantList m_toneCurveGreen;
  QVariantList m_toneCurveBlue;
  float m_toneCurveShadows = 0.0f;
  float m_toneCurveDarks = 0.0f;
  float m_toneCurveLights = 0.0f;
  float m_toneCurveHighlights = 0.0f;
  float m_toneCurveSplitShadows = 25.0f;
  float m_toneCurveSplitMid = 50.0f;
  float m_toneCurveSplitHighlights = 75.0f;
  std::shared_ptr<std::vector<float>> m_toneLutL;
  std::shared_ptr<std::vector<float>> m_toneLutR;
  std::shared_ptr<std::vector<float>> m_toneLutG;
  std::shared_ptr<std::vector<float>> m_toneLutB;
  QImage m_toneLutImage;
  int m_toneLutVersion = 0;
  bool m_toneCurveActive = false;

  // Histogram data
  QVariantList m_histRed;
  QVariantList m_histGreen;
  QVariantList m_histBlue;
  QVariantList m_histLuma;
  QImage m_downsampledImage;  // Used for fast histogram computation
  bool m_histogramUpdatePending = false;
  bool m_histogramNeedsUpdate = false;
  std::shared_ptr<std::vector<float>> m_histFineBlurCache;
  std::shared_ptr<std::vector<float>> m_histCoarseBlurCache;
  const void* m_histBlurSource = nullptr;
  int m_histBlurStep = 0;
  QVariantMap m_metadata;
  int m_orientation = 1;

  // Crop & Geometry
  QRectF m_cropRect{0, 0, 1, 1};
  float m_cropAspectRatio = -1.0f;  // -1 = free, 0 = original, >0 = locked
  float m_straightenAngle = 0.0f;
  int m_orientationSteps = 0;  // 0-3, each step = 90° CW
  bool m_flipHorizontal = false;
  bool m_flipVertical = false;

  // Geometry baking state
  std::vector<uint8_t> m_geometryBuffer;
  int m_geometryWidth = 0;
  int m_geometryHeight = 0;
  bool m_geometryBaked = false;
  bool m_inCropMode = false;

  bool m_isLoading = false;
  bool m_isDenoising = false;
  bool m_isPanning = false;
  bool m_halfSize = false;
  QVariantList m_editStack;
  int m_editIndex = -1;
  std::unique_ptr<LibRaw> m_processor;
  // m_processor's source when it is a decoded JPEG XL DNG (RawDecode.h openFile).
  QByteArray m_rawBuffer;
  std::unique_ptr<photon::GpuSearcher> m_gpuSearcher;
  libraw_processed_image_t* m_processedImage = nullptr;
  // Decoded RGB16 base buffer for rendered formats (JPEG/TIFF); kept in memory
  // so denoise, geometry bake and histogram reuse it instead of LibRaw.
  std::vector<uint16_t> m_customPixels;
  int m_customWidth = 0;
  int m_customHeight = 0;
  bool m_isBitmap = false;
  std::vector<uint8_t> m_denoisedBuffer;
  int m_denoisedWidth = 0;
  int m_denoisedHeight = 0;
  QRectF m_denoisedRoi{0, 0, 1, 1};
  mutable QMutex m_processorMutex;
  std::atomic<bool> m_abortDenoise{false};
  bool m_denoiseDeferred = false;  // the Spot removal tool is open
  std::atomic<int> m_currentLoadId{0};
  // Bumped whenever the displayed source changes geometry (bake/unbake,
  // crop/rotate apply). A denoise result from an older generation is stale.
  std::atomic<int> m_geometryGeneration{0};
  bool m_hasDenoisedResult = false;
  std::atomic<bool> m_isLoaded{false};

  QFutureWatcher<LoadResult> m_loadWatcher;
  QFutureWatcher<QImage> m_denoiseWatcher;
  QFutureWatcher<QImage> m_previewWatcher;
  QFutureWatcher<LoadResult> m_geometryLoadWatcher;
  QFutureWatcher<photon::cameralook::CameraLook> m_cameraLookWatcher;

  // --- AI denoise -----------------------------------------------------------
  struct AiJobResult {
    QString source;
    photon::ai::Status status = photon::ai::Status::Failed;
    QString message;
    int support = -1;  // -1 unknown, 0 unsupported, 1 supported
    std::shared_ptr<photon::ai::Product> product;
  };
  bool wantsAiDenoise() const;
  // Start / apply / revert AI denoise for the current state (GUI thread).
  void updateAiDenoise();
  // Re-blend the develop source (debounced; re-bakes geometry if needed).
  void scheduleAiBlend();
  // With m_processorMutex held: write plain + amount * (product - plain)
  // into m_processedImage (captures the plain pixels on first use).
  void applyAiBlendLocked();
  // The buffer the viewport shows (m_processorMutex held). `pending`: the
  // develop source is not built and `mayDecode` is false.
  struct DisplaySource {
    const ushort* data = nullptr;
    int width = 0;
    int height = 0;
    int channels = 3;
    QRectF roi{0, 0, 1, 1};
    bool pending = false;
    bool denoised = false;  // the preview denoise result
  };
  DisplaySource displaySourceLocked(bool withDenoised, bool mayDecode);
  // Low memory: swaps the AI product for one at the source's size (the
  // cached full-size one, or a smaller copy), in a worker.
  void matchAiProductSize();
  // Builds m_processedImage from the unpacked RAW (seconds at full size);
  // m_processorMutex held. False when LibRaw fails.
  bool ensureProcessedImageLocked();
  // The same on a worker, for the render thread (which never decodes: iOS
  // kills an app whose frame waits that long).
  void requestProcessedImage();
  void setAiStatus(const QString& status);
  void onDenoiseEngineChanged();

  float m_denoiseColor = 50.0f;
  int m_aiSupport = -1;
  QString m_aiSupportSource;
  std::shared_ptr<photon::ai::Product> m_aiProduct;
  QString m_aiProductSource;
  std::vector<ushort> m_aiPlain;   // plain pixels of m_processedImage
  // Blend wanted by the GUI thread / blend currently in m_processedImage.
  // Atomic: applyAiBlendLocked() may run on the render or load thread.
  // GPU preview tone mask: computed (debounced, on a worker) for the
  // displayed source with the current white balance.
  struct ToneMaskJob {
    int generation = 0;
    QImage encoded;
  };
  void scheduleToneMaskUpdate();
  void updateToneMask();
  void resetToneMask();
  QTimer m_toneMaskTimer;
  QFutureWatcher<ToneMaskJob> m_toneMaskWatcher;
  int m_toneMaskGeneration = 0;
  int m_toneMaskRetries = 0;
  int m_toneMaskVersion = 0;
  QSize m_toneMaskSize{3, 1};

  // Brush masks: the current masks (strokes by id), the stroke pool shared by
  // every history state (saved in the sidecar marker, see
  // photon::editstack::strokePool) and the preview renderer.
  QJsonArray resolvedMasks() const;  // strokes inline
  void masksEdited(bool histogram = true);  // renderer + UI after a change
  void updateMaskFrame();
  QString nextStrokeId();
  QJsonObject newMaskObject() const;
  QString maskStepLabel(int index, const QString& what) const;
  QJsonArray m_masks;
  QJsonArray m_spots;
  int m_selectedSpot = -1;
  // Spot edits: a re-bake (the spots are in the develop source).
  void spotsEdited(const QString& stepLabel);
  QString nextSpotId() const;
  // Sources the bake searched: into the spots and the current history state
  // (not a new step: the search completes the step that added the spot).
  void storeSpotSources(const std::vector<std::pair<QString, QPointF>>& sources);
  // The bake's source guide (before any spot) for "next source"; its own
  // mutex (the bake holds m_processorMutex for seconds).
  mutable QMutex m_spotGuideMutex;
  std::shared_ptr<const photon::mask::Guide> m_spotGuide;
  QSize m_spotGuideSize;
  // Fill patches by spot and source state (bake worker only).
  QHash<QByteArray, std::shared_ptr<const photon::spot::FillPatch>> m_fillCache;
  QHash<QString, QJsonObject> m_strokePool;
  int m_nextStrokeId = 1;
  int m_selectedMask = -1;
  bool m_maskOverlay = false;
  QSize m_maskSourceSize;   // the lens-corrected, uncropped source
  QSize m_bakeSourceSize;   // its size in the last bake
  MaskRenderer m_maskRenderer;
  // The guide of edge-aware and range masks (the displayed frame), built on
  // a worker when a mask needs it.
  std::shared_ptr<const photon::mask::Guide> m_maskGuide;
  QFutureWatcher<std::shared_ptr<const photon::mask::Guide>> m_guideWatcher;
  bool m_guideStale = true;
  bool m_guidePending = false;
  void ensureMaskGuide();
  // AI masks: rasters by source key (lens geometry, spots, the file); the
  // last bake's model input and its key; the job computing missing rasters;
  // keys that failed (not retried for this photo).
  QByteArray aiSourceKey() const;
  void ensureAiMasks();
  QImage m_aiMaskInput;
  QByteArray m_aiMaskInputKey;
  QFutureWatcher<QString> m_aiMaskWatcher;
  bool m_aiMaskBusy = false;
  bool m_aiMaskPending = false;
  QString m_aiMaskError;
  QSet<QString> m_aiMaskFailed;
  void editMask(int index, const std::function<void(QJsonObject&)>& change,
                const QString& stepLabel);
  int m_strokeMask = -1;
  photon::mask::Stroke m_stroke;  // the stroke being painted

  // Histogram: cached edge-aware tone mask of its source (ToneMask.h).
  // The histogram's tone mask and what it was made from: the source
  // generation (bumped whenever the histogram source's pixels change) and
  // the white-balance multipliers.
  std::shared_ptr<const photon::tone::ToneMask> m_histToneMask;
  quint64 m_histSourceGeneration = 0;
  quint64 m_histToneMaskGeneration = ~quint64(0);
  const void* m_histToneMaskSource = nullptr;
  std::array<float, 3> m_histToneMaskWb = {0.0f, 0.0f, 0.0f};

  std::atomic<float> m_aiTargetAmount{0.0f};
  std::atomic<float> m_aiAppliedAmount{0.0f};
  std::atomic<float> m_aiTargetColor{0.0f};
  std::atomic<float> m_aiAppliedColor{0.0f};
  bool m_aiRunning = false;
  QString m_aiRunningSource;
  float m_aiProgress = 0.0f;
  QString m_aiStatus;
  std::atomic<bool> m_abortAi{false};
  QFutureWatcher<AiJobResult> m_aiWatcher;
  QTimer m_aiBlendTimer;
  // The debounced AI blend runs here, off the UI thread.
  QFutureWatcher<void> m_aiBlendWatcher;
  bool m_aiBlendRunning = false;
  photon::cameralook::CameraLook m_cameraLook;
  QString m_cameraLookSource;
  bool m_cameraLookFitting = false;
  QFuture<void> m_histogramFuture;
  QFuture<void> m_processFuture;  // requestProcessedImage()
  QFuture<void> m_aiResizeFuture;  // matchAiProductSize(), under m_processFutureMutex
  QMutex m_processFutureMutex;    // render thread and GUI thread start it

  // Debounce timer for preview refresh (avoid piling up heavy tasks)
  QTimer m_previewRefreshTimer;
};
