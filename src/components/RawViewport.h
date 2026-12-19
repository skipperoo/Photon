#pragma once

#include <QtQmlIntegration/qqmlintegration.h>

#include <QQuickItem>
#include <QQuickItemGrabResult>
#include <QSharedPointer>
#include <QQuickWindow>
#include <QSGNode>
#include <QSGSimpleTextureNode>
#include <memory>

#include "RawEngine.h"

class RawViewport : public QQuickItem {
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
  Q_PROPERTY(float sceneWhite READ sceneWhite NOTIFY sceneWhiteChanged)
  Q_PROPERTY(float baseExposure READ baseExposure NOTIFY sceneWhiteChanged)
  Q_PROPERTY(float sceneDetailScale READ sceneDetailScale NOTIFY sceneStatsChanged)
  Q_PROPERTY(float sceneHighlightPin READ sceneHighlightPin NOTIFY sceneStatsChanged)
  Q_PROPERTY(float sceneCompression READ sceneCompression NOTIFY sceneStatsChanged)
  // Tone band safety scale for the GPU delta pass (photon::tone).
  Q_PROPERTY(float toneBandScale READ toneBandScale NOTIFY toneBandScaleChanged)
  // Edge-aware tone mask texture for the delta pass (ToneMask.h).
  Q_PROPERTY(int toneMaskVersion READ toneMaskVersion NOTIFY toneMaskChanged)
  Q_PROPERTY(QSize toneMaskSize READ toneMaskSize NOTIFY toneMaskChanged)
  // Part of the image the displayed texture covers (a Classic denoise ROI).
  Q_PROPERTY(QRectF toneMaskRoi READ toneMaskRoi NOTIFY toneMaskRoiChanged)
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
  Q_PROPERTY(QString toneCurveMode READ toneCurveMode WRITE setToneCurveMode
                 NOTIFY toneCurveModeChanged)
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
  Q_PROPERTY(QVector3D calibRowR READ calibRowR NOTIFY calibrationMatrixChanged)
  Q_PROPERTY(QVector3D calibRowG READ calibRowG NOTIFY calibrationMatrixChanged)
  Q_PROPERTY(QVector3D calibRowB READ calibRowB NOTIFY calibrationMatrixChanged)
  Q_PROPERTY(QString profile READ profile WRITE setProfile NOTIFY
                 profileChanged)
  Q_PROPERTY(int profileIndex READ profileIndex NOTIFY profileChanged)
  Q_PROPERTY(QVariantList profileOptions READ profileOptions CONSTANT)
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
  // White-balance picker mode; the QML interaction layer shows the pipette
  // cursor and the loupe, and applies a click.
  Q_PROPERTY(bool pickingWhiteBalance READ pickingWhiteBalance WRITE
                 setPickingWhiteBalance NOTIFY pickingWhiteBalanceChanged)
  Q_PROPERTY(bool showSharpenMask READ showSharpenMask WRITE setShowSharpenMask
                 NOTIFY showSharpenMaskChanged)
  Q_PROPERTY(bool denoiseEnabled READ denoiseEnabled WRITE setDenoiseEnabled
                 NOTIFY denoiseEnabledChanged)
  Q_PROPERTY(bool isLoading READ isLoading NOTIFY isLoadingChanged)
  Q_PROPERTY(QString previewPath READ previewPath NOTIFY previewPathChanged)
  Q_PROPERTY(QImage previewImage READ previewImage NOTIFY previewImageChanged)
  Q_PROPERTY(bool isDenoising READ isDenoising NOTIFY isDenoisingChanged)
  // Strength of the shader's live NLM stand-in: only while denoise is on and
  // no finished (BM3D) result is on screen, so it never stacks on top of it.
  Q_PROPERTY(QString denoiseMode READ denoiseMode NOTIFY denoiseModeChanged)
  Q_PROPERTY(float denoiseColor READ denoiseColor WRITE setDenoiseColor NOTIFY
                 denoiseColorChanged)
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
  Q_PROPERTY(
      bool isPanning READ isPanning WRITE setIsPanning NOTIFY isPanningChanged)
  Q_PROPERTY(
      bool showingPreview READ showingPreview NOTIFY showingPreviewChanged)
  Q_PROPERTY(int sourceWidth READ sourceWidth NOTIFY sourceSizeChanged)
  Q_PROPERTY(int sourceHeight READ sourceHeight NOTIFY sourceSizeChanged)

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

  // Tone Curve Properties
  Q_PROPERTY(QVariantList toneCurveLuma READ toneCurveLuma WRITE
                 setToneCurveLuma NOTIFY toneCurveLumaChanged)
  Q_PROPERTY(QVariantList toneCurveRed READ toneCurveRed WRITE setToneCurveRed
                 NOTIFY toneCurveRedChanged)
  Q_PROPERTY(QVariantList toneCurveGreen READ toneCurveGreen WRITE
                 setToneCurveGreen NOTIFY toneCurveGreenChanged)
  Q_PROPERTY(QVariantList toneCurveBlue READ toneCurveBlue WRITE
                 setToneCurveBlue NOTIFY toneCurveBlueChanged)
  Q_PROPERTY(int toneLutVersion READ toneLutVersion NOTIFY toneLutVersionChanged)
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

  Q_PROPERTY(QRectF imageRect READ imageRect NOTIFY imageRectChanged)
  Q_PROPERTY(float zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
  Q_PROPERTY(QVariantList editStack READ editStack NOTIFY editStackChanged)
  Q_PROPERTY(bool canUndo READ canUndo NOTIFY canUndoChanged)
  Q_PROPERTY(bool canRedo READ canRedo NOTIFY canRedoChanged)
  Q_PROPERTY(bool isDefault READ isDefault NOTIFY isDefaultChanged)
  Q_PROPERTY(bool geometryBaked READ geometryBaked NOTIFY geometryBakedChanged)
  Q_PROPERTY(QPointF pan READ pan WRITE setPan NOTIFY panChanged)
  // Brush masks (RawEngine): the UI model, the selected mask and whether a
  // stroke is being painted.
  Q_PROPERTY(QVariantList spots READ spots NOTIFY spotsChanged)
  Q_PROPERTY(int selectedSpot READ selectedSpot WRITE setSelectedSpot NOTIFY
                 selectedSpotChanged)
  Q_PROPERTY(QVariantList masks READ masks NOTIFY masksChanged)
  Q_PROPERTY(int selectedMask READ selectedMask WRITE setSelectedMask NOTIFY
                 selectedMaskChanged)
  Q_PROPERTY(bool maskPainting READ maskPainting NOTIFY maskPaintingChanged)
  // AI masks (RawEngine): models installed, a model running, last failure.
  Q_PROPERTY(bool aiMasksAvailable READ aiMasksAvailable CONSTANT)
  Q_PROPERTY(bool aiMaskBusy READ aiMaskBusy NOTIFY aiMaskStateChanged)
  Q_PROPERTY(QString aiMaskError READ aiMaskError NOTIFY aiMaskStateChanged)
  // Screen pixels per unit of brush radius (MaskOverlay's cursor).
  Q_PROPERTY(qreal brushScale READ brushScale NOTIFY brushScaleChanged)
  QML_ELEMENT

 public:
  explicit RawViewport(QQuickItem* parent = nullptr);

  QString source() const { return m_engine.source(); }
  void setSource(const QString& source);

  float exposure() const { return m_engine.exposure(); }
  void setExposure(float ev);

  float contrast() const { return m_engine.contrast(); }
  void setContrast(float val);

  float highlights() const { return m_engine.highlights(); }
  void setHighlights(float val);

  float shadows() const { return m_engine.shadows(); }
  void setShadows(float val);

  float whites() const { return m_engine.whites(); }
  void setWhites(float val);

  float sceneWhite() const { return m_engine.sceneWhite(); }
  float baseExposure() const { return m_engine.baseExposure(); }
  float sceneDetailScale() const { return m_engine.sceneDetailScale(); }
  float sceneHighlightPin() const { return m_engine.sceneHighlightPin(); }
  float toneBandScale() const;
  int toneMaskVersion() const { return m_engine.toneMaskVersion(); }
  QSize toneMaskSize() const { return m_engine.toneMaskSize(); }
  QRectF toneMaskRoi() const {
    return m_engine.hasDenoisedResult() ? m_engine.denoisedRoi()
                                        : QRectF(0, 0, 1, 1);
  }
  float sceneCompression() const { return m_engine.sceneCompression(); }

  float blacks() const { return m_engine.blacks(); }
  void setBlacks(float val);

  float adaptation() const { return m_engine.adaptation(); }
  void setAdaptation(float val);

  float vibrance() const { return m_engine.vibrance(); }
  void setVibrance(float val);

  float saturation() const { return m_engine.saturation(); }
  void setSaturation(float val);

  float temperature() const { return m_engine.temperature(); }
  void setTemperature(float val);

  float temperatureKelvin() const { return m_engine.temperatureKelvin(); }
  void setTemperatureKelvin(float kelvin);
  float asShotKelvin() const { return m_engine.asShotKelvin(); }
  QVector3D whiteBalanceGains() const { return m_engine.whiteBalanceGains(); }
  bool isBitmapSource() const { return m_engine.isBitmapSource(); }

  float tint() const { return m_engine.tint(); }
  void setTint(float val);

  float calibShadowsTint() const { return m_engine.calibShadowsTint(); }
  void setCalibShadowsTint(float val);
  float calibRedHue() const { return m_engine.calibRedHue(); }
  void setCalibRedHue(float val);
  float calibRedSat() const { return m_engine.calibRedSat(); }
  void setCalibRedSat(float val);
  float calibGreenHue() const { return m_engine.calibGreenHue(); }
  void setCalibGreenHue(float val);
  float calibGreenSat() const { return m_engine.calibGreenSat(); }
  void setCalibGreenSat(float val);
  float calibBlueHue() const { return m_engine.calibBlueHue(); }
  void setCalibBlueHue(float val);
  float calibBlueSat() const { return m_engine.calibBlueSat(); }
  void setCalibBlueSat(float val);
  bool lensProfileEnabled() const { return m_engine.lensProfileEnabled(); }
  void setLensProfileEnabled(bool enabled);
  float lensProfileDistortion() const {
    return m_engine.lensProfileDistortion();
  }
  void setLensProfileDistortion(float amount);
  float lensProfileVignetting() const {
    return m_engine.lensProfileVignetting();
  }
  void setLensProfileVignetting(float amount);
  float lensProfileCA() const { return m_engine.lensProfileCA(); }
  void setLensProfileCA(float amount);
  QString lensProfileName() const { return m_engine.lensProfileName(); }
  QVariantMap lensShader() const { return m_engine.lensShader(); }
  QString lensProfileMaker() const { return m_engine.lensProfileMaker(); }
  void setLensProfileMaker(const QString& maker);
  QString lensProfileLens() const { return m_engine.lensProfileLens(); }
  void setLensProfileLens(const QString& lens);
  QStringList lensProfileMakers() { return m_engine.lensProfileMakers(); }
  QStringList lensProfileLenses() { return m_engine.lensProfileLenses(); }
  QString lensProfileEffectiveMaker() const {
    return m_engine.lensProfileEffectiveMaker();
  }
  QString lensProfileEffectiveLens() const {
    return m_engine.lensProfileEffectiveLens();
  }
  Q_INVOKABLE void autoDetectLensProfile() {
    m_engine.autoDetectLensProfile();
  }
  int processVersion() const { return m_engine.processVersion(); }
  void setProcessVersion(int version);
  int currentProcessVersion() const { return m_engine.currentProcessVersion(); }
  QVariantList historySteps() const { return m_engine.historySteps(); }
  Q_INVOKABLE void jumpToHistory(int index) { m_engine.jumpToHistory(index); }
  Q_INVOKABLE void clearHistory() { m_engine.clearHistory(); }
  QString toneCurveMode() const { return m_engine.toneCurveMode(); }
  void setToneCurveMode(const QString& mode);
  float toneCurveShadows() const { return m_engine.toneCurveShadows(); }
  void setToneCurveShadows(float val);
  float toneCurveDarks() const { return m_engine.toneCurveDarks(); }
  void setToneCurveDarks(float val);
  float toneCurveLights() const { return m_engine.toneCurveLights(); }
  void setToneCurveLights(float val);
  float toneCurveHighlights() const { return m_engine.toneCurveHighlights(); }
  void setToneCurveHighlights(float val);
  float toneCurveSplitShadows() const { return m_engine.toneCurveSplitShadows(); }
  void setToneCurveSplitShadows(float val);
  float toneCurveSplitMid() const { return m_engine.toneCurveSplitMid(); }
  void setToneCurveSplitMid(float val);
  float toneCurveSplitHighlights() const {
    return m_engine.toneCurveSplitHighlights();
  }
  void setToneCurveSplitHighlights(float val);
  QVector3D calibRowR() const { return m_engine.calibRowR(); }
  QVector3D calibRowG() const { return m_engine.calibRowG(); }
  QVector3D calibRowB() const { return m_engine.calibRowB(); }

  QString profile() const { return m_engine.profile(); }
  void setProfile(const QString& profile);
  int profileIndex() const { return m_engine.profileIndex(); }
  QVariantList profileOptions() const { return m_engine.profileOptions(); }

  float bwMixRed() const { return m_engine.bwMixRed(); }
  void setBwMixRed(float val);
  float bwMixOrange() const { return m_engine.bwMixOrange(); }
  void setBwMixOrange(float val);
  float bwMixYellow() const { return m_engine.bwMixYellow(); }
  void setBwMixYellow(float val);
  float bwMixGreen() const { return m_engine.bwMixGreen(); }
  void setBwMixGreen(float val);
  float bwMixAqua() const { return m_engine.bwMixAqua(); }
  void setBwMixAqua(float val);
  float bwMixBlue() const { return m_engine.bwMixBlue(); }
  void setBwMixBlue(float val);
  float bwMixPurple() const { return m_engine.bwMixPurple(); }
  void setBwMixPurple(float val);
  float bwMixMagenta() const { return m_engine.bwMixMagenta(); }
  void setBwMixMagenta(float val);

  float grainAmount() const { return m_engine.grainAmount(); }
  void setGrainAmount(float val);

  float grainSize() const { return m_engine.grainSize(); }
  void setGrainSize(float val);

  float grainRoughness() const { return m_engine.grainRoughness(); }
  void setGrainRoughness(float val);

  float vignetteAmount() const { return m_engine.vignetteAmount(); }
  void setVignetteAmount(float val);

  float vignetteMidpoint() const { return m_engine.vignetteMidpoint(); }
  void setVignetteMidpoint(float val);

  float vignetteRoundness() const { return m_engine.vignetteRoundness(); }
  void setVignetteRoundness(float val);

  float vignetteFeather() const { return m_engine.vignetteFeather(); }
  void setVignetteFeather(float val);

  float denoiseAmount() const { return m_engine.denoiseAmount(); }
  void setDenoiseAmount(float val);

  int denoiseSearchWindow() const { return m_engine.denoiseSearchWindow(); }
  void setDenoiseSearchWindow(int val);

  int denoiseGroupSize() const { return m_engine.denoiseGroupSize(); }
  void setDenoiseGroupSize(int val);

  int denoiseChromaRadius() const { return m_engine.denoiseChromaRadius(); }
  void setDenoiseChromaRadius(int val);

  float denoiseChromaAmount() const { return m_engine.denoiseChromaAmount(); }
  void setDenoiseChromaAmount(float val);

  float denoiseChromaBm3d() const { return m_engine.denoiseChromaBm3d(); }
  void setDenoiseChromaBm3d(float val);

  float cameraLookAmount() const { return m_engine.cameraLookAmount(); }
  void setCameraLookAmount(float val);
  bool cameraLookAvailable() const { return m_engine.cameraLookAvailable(); }
  bool cameraLookUnavailable() const {
    return m_engine.cameraLookUnavailable();
  }

  float clarity() const { return m_engine.clarity(); }
  void setClarity(float val);

  float dehaze() const { return m_engine.dehaze(); }
  void setDehaze(float val);

  float structure() const { return m_engine.structure(); }
  void setStructure(float val);

  float centre() const { return m_engine.centre(); }
  void setCentre(float val);

  float sharpness() const { return m_engine.sharpness(); }
  void setSharpness(float val);
  float sharpenMask() const { return m_engine.sharpenMask(); }
  void setSharpenMask(float val);
  float maskFeather() const { return m_engine.maskFeather(); }
  void setMaskFeather(float val);
  float focusDetect() const { return m_engine.focusDetect(); }
  void setFocusDetect(float val);
  bool showSharpenMask() const { return m_showSharpenMask; }
  void setShowSharpenMask(bool val);

  bool denoiseEnabled() const { return m_engine.denoiseEnabled(); }
  void setDenoiseEnabled(bool enabled);

  bool isLoading() const { return m_engine.isLoading(); }
  QString previewPath() const { return m_engine.previewPath(); }
  QImage previewImage() const { return m_engine.previewImage(); }
  bool isDenoising() const { return m_engine.isDenoising(); }
  QString denoiseMode() const { return m_engine.denoiseMode(); }
  float denoiseColor() const { return m_engine.denoiseColor(); }
  void setDenoiseColor(float val);
  bool aiDenoiseAvailable() const { return m_engine.aiDenoiseAvailable(); }
  bool aiDenoiseActive() const { return m_engine.aiDenoiseActive(); }
  bool aiDenoiseRunning() const { return m_engine.aiDenoiseRunning(); }
  float aiDenoiseProgress() const { return m_engine.aiDenoiseProgress(); }
  QString aiDenoiseStatus() const { return m_engine.aiDenoiseStatus(); }
  bool isPanning() const { return m_engine.isPanning(); }
  void setIsPanning(bool panning);

  bool showingPreview() const { return m_showingPreview; }

  int sourceWidth() const { return m_imageWidth; }
  int sourceHeight() const { return m_imageHeight; }

  // HSL Getters & Setters
  float hslRedHue() const { return m_engine.hslRedHue(); }
  void setHslRedHue(float val);
  float hslRedSaturation() const { return m_engine.hslRedSaturation(); }
  void setHslRedSaturation(float val);
  float hslRedLuminance() const { return m_engine.hslRedLuminance(); }
  void setHslRedLuminance(float val);

  float hslOrangeHue() const { return m_engine.hslOrangeHue(); }
  void setHslOrangeHue(float val);
  float hslOrangeSaturation() const { return m_engine.hslOrangeSaturation(); }
  void setHslOrangeSaturation(float val);
  float hslOrangeLuminance() const { return m_engine.hslOrangeLuminance(); }
  void setHslOrangeLuminance(float val);

  float hslYellowHue() const { return m_engine.hslYellowHue(); }
  void setHslYellowHue(float val);
  float hslYellowSaturation() const { return m_engine.hslYellowSaturation(); }
  void setHslYellowSaturation(float val);
  float hslYellowLuminance() const { return m_engine.hslYellowLuminance(); }
  void setHslYellowLuminance(float val);

  float hslGreenHue() const { return m_engine.hslGreenHue(); }
  void setHslGreenHue(float val);
  float hslGreenSaturation() const { return m_engine.hslGreenSaturation(); }
  void setHslGreenSaturation(float val);
  float hslGreenLuminance() const { return m_engine.hslGreenLuminance(); }
  void setHslGreenLuminance(float val);

  float hslAquaHue() const { return m_engine.hslAquaHue(); }
  void setHslAquaHue(float val);
  float hslAquaSaturation() const { return m_engine.hslAquaSaturation(); }
  void setHslAquaSaturation(float val);
  float hslAquaLuminance() const { return m_engine.hslAquaLuminance(); }
  void setHslAquaLuminance(float val);

  float hslBlueHue() const { return m_engine.hslBlueHue(); }
  void setHslBlueHue(float val);
  float hslBlueSaturation() const { return m_engine.hslBlueSaturation(); }
  void setHslBlueSaturation(float val);
  float hslBlueLuminance() const { return m_engine.hslBlueLuminance(); }
  void setHslBlueLuminance(float val);

  float hslPurpleHue() const { return m_engine.hslPurpleHue(); }
  void setHslPurpleHue(float val);
  float hslPurpleSaturation() const { return m_engine.hslPurpleSaturation(); }
  void setHslPurpleSaturation(float val);
  float hslPurpleLuminance() const { return m_engine.hslPurpleLuminance(); }
  void setHslPurpleLuminance(float val);

  float hslMagentaHue() const { return m_engine.hslMagentaHue(); }
  void setHslMagentaHue(float val);
  float hslMagentaSaturation() const { return m_engine.hslMagentaSaturation(); }
  void setHslMagentaSaturation(float val);
  float hslMagentaLuminance() const { return m_engine.hslMagentaLuminance(); }
  void setHslMagentaLuminance(float val);

  // Color Grading Getters & Setters
  float cgShadowsHue() const { return m_engine.cgShadowsHue(); }
  void setCgShadowsHue(float val);
  float cgShadowsSaturation() const { return m_engine.cgShadowsSaturation(); }
  void setCgShadowsSaturation(float val);
  float cgShadowsLuminance() const { return m_engine.cgShadowsLuminance(); }
  void setCgShadowsLuminance(float val);

  float cgMidtonesHue() const { return m_engine.cgMidtonesHue(); }
  void setCgMidtonesHue(float val);
  float cgMidtonesSaturation() const { return m_engine.cgMidtonesSaturation(); }
  void setCgMidtonesSaturation(float val);
  float cgMidtonesLuminance() const { return m_engine.cgMidtonesLuminance(); }
  void setCgMidtonesLuminance(float val);

  float cgHighlightsHue() const { return m_engine.cgHighlightsHue(); }
  void setCgHighlightsHue(float val);
  float cgHighlightsSaturation() const {
    return m_engine.cgHighlightsSaturation();
  }
  void setCgHighlightsSaturation(float val);
  float cgHighlightsLuminance() const {
    return m_engine.cgHighlightsLuminance();
  }
  void setCgHighlightsLuminance(float val);

  float cgBalance() const { return m_engine.cgBalance(); }
  void setCgBalance(float val);
  float cgBlending() const { return m_engine.cgBlending(); }
  void setCgBlending(float val);

  // Tone Curve
  QVariantList toneCurveLuma() const { return m_engine.toneCurveLuma(); }
  void setToneCurveLuma(const QVariantList& pts);
  QVariantList toneCurveRed() const { return m_engine.toneCurveRed(); }
  void setToneCurveRed(const QVariantList& pts);
  QVariantList toneCurveGreen() const { return m_engine.toneCurveGreen(); }
  void setToneCurveGreen(const QVariantList& pts);
  QVariantList toneCurveBlue() const { return m_engine.toneCurveBlue(); }
  void setToneCurveBlue(const QVariantList& pts);
  int toneLutVersion() const { return m_engine.toneLutVersion(); }
  QImage toneLutImage() const { return m_engine.toneLutImage(); }
  bool toneCurveActive() const { return m_engine.toneCurveActive(); }

  // Histogram Getters
  QVariantList histogramRed() const { return m_engine.histogramRed(); }
  QVariantList histogramGreen() const { return m_engine.histogramGreen(); }
  QVariantList histogramBlue() const { return m_engine.histogramBlue(); }
  QVariantList histogramLuma() const { return m_engine.histogramLuma(); }
  QVariantMap metadata() const { return m_engine.metadata(); }
  int orientation() const { return m_engine.orientation(); }

  // Crop & Geometry proxies
  QRectF cropRect() const { return m_engine.cropRect(); }
  void setCropRect(const QRectF& r) { m_engine.setCropRect(r); }
  float cropAspectRatio() const { return m_engine.cropAspectRatio(); }
  void setCropAspectRatio(float r) { m_engine.setCropAspectRatio(r); }
  float straightenAngle() const { return m_engine.straightenAngle(); }
  void setStraightenAngle(float a) { m_engine.setStraightenAngle(a); }
  int orientationSteps() const { return m_engine.orientationSteps(); }
  void setOrientationSteps(int s) { m_engine.setOrientationSteps(s); }
  bool flipHorizontal() const { return m_engine.flipHorizontal(); }
  void setFlipHorizontal(bool f) { m_engine.setFlipHorizontal(f); }
  bool flipVertical() const { return m_engine.flipVertical(); }
  void setFlipVertical(bool f) { m_engine.setFlipVertical(f); }

  QRectF imageRect() const { return m_imageRect; }
  float zoom() const { return m_zoom; }
  void setZoom(float zoom);

  QVariantList editStack() const { return m_engine.editStack(); }
  bool canUndo() const { return m_engine.canUndo(); }
  bool canRedo() const { return m_engine.canRedo(); }
  bool isDefault() const { return m_engine.isDefault(); }
  bool geometryBaked() const { return m_engine.geometryBaked(); }

  Q_INVOKABLE QRectF visibleImageRect();
  Q_INVOKABLE QVariantMap currentSettings() const;
  Q_INVOKABLE void applySettings(const QVariantMap& settings) {
    m_engine.applySettings(settings);
  }
  Q_INVOKABLE void commitEdit() { m_engine.commitEdit(); }

  bool pickingWhiteBalance() const { return m_pickingWhiteBalance; }
  void setPickingWhiteBalance(bool on);
  // Shows the pipette cursor over `item` (the interaction layer above the
  // viewport: the topmost item under the pointer decides the cursor).
  Q_INVOKABLE void setPipetteCursor(QQuickItem* item, bool on);
  // What the picker would set for the point (x, y) in viewport coordinates,
  // from the source under a `size` x `size` viewport-pixel square:
  // {valid, kelvinMode, temperatureKelvin | temperature, tint, clamped,
  //  current values (fromKelvin | fromTemperature, fromTint)}; valid false
  // outside the image, or with busy true while the engine is busy.
  // (A QVariant holding the map: QML's AOT compiler crashed reading the
  // fields of a QVariantMap return type, Qt 6.11.)
  Q_INVOKABLE QVariant whiteBalanceAt(qreal x, qreal y, qreal size = 10.0);
  // Applies the pick at (x, y) as one history step ("White Balance").
  Q_INVOKABLE bool applyWhiteBalanceAt(qreal x, qreal y, qreal size = 10.0);
  // The per-channel median of the rendered pixels in the 10 x 10 viewport
  // square at (x, y): `item` (the loupe's magnified render) is grabbed, or,
  // where items cannot be grabbed (the remote session's offscreen window),
  // the window. Delivered by displayedColorSampled; one grab at a time.
  Q_INVOKABLE void sampleDisplayedColor(QQuickItem* item, qreal x, qreal y);
  Q_INVOKABLE void reloadWithGeometry() { m_engine.reloadWithGeometry(); }
  Q_INVOKABLE void enterCropMode() { m_engine.enterCropMode(); }
  Q_INVOKABLE void exitCropMode() { m_engine.exitCropMode(); }
  Q_INVOKABLE void startAsyncDenoise(bool final = false, float zoom = 1.0f,
                                     const QRectF& roi = QRectF(0, 0, 1, 1));
  Q_INVOKABLE void undo() { m_engine.undo(); }
  Q_INVOKABLE void redo() { m_engine.redo(); }
  Q_INVOKABLE void resetToOriginal() { m_engine.resetToOriginal(); }

  QPointF pan() const { return m_panOffset; }
  void setPan(const QPointF& offset);

  // --- Brush masks ---
  MaskRenderer* maskRenderer() { return m_engine.maskRenderer(); }
  QVariantList masks() const { return m_engine.masks(); }
  int selectedMask() const { return m_engine.selectedMask(); }
  void setSelectedMask(int index) { m_engine.setSelectedMask(index); }
  bool maskPainting() const { return m_engine.maskPainting(); }
  Q_INVOKABLE void setMaskOverlay(bool shown) { m_engine.setMaskOverlay(shown); }
  Q_INVOKABLE void setDenoiseDeferred(bool deferred) { m_engine.setDenoiseDeferred(deferred); }
  Q_INVOKABLE int addMask() { return m_engine.addMask(); }
  Q_INVOKABLE void deleteMask(int index) { m_engine.deleteMask(index); }
  Q_INVOKABLE bool removeLastMaskStroke(int index) { return m_engine.removeLastMaskStroke(index); }
  Q_INVOKABLE int duplicateMask(int index) { return m_engine.duplicateMask(index); }
  Q_INVOKABLE void setMaskEdgeAware(int index, bool on) { m_engine.setMaskEdgeAware(index, on); }
  Q_INVOKABLE int addMaskComponent(int index, const QString& type) {
    return m_engine.addMaskComponent(index, type);
  }
  // A click on an Object component at view point (x, y).
  Q_INVOKABLE bool addMaskObjectPoint(int index, int component, qreal x, qreal y,
                                      bool positive);
  bool aiMasksAvailable() const { return m_engine.aiMasksAvailable(); }
  bool aiMaskBusy() const { return m_engine.aiMaskBusy(); }
  QString aiMaskError() const { return m_engine.aiMaskError(); }
  Q_INVOKABLE void setMaskComponent(int index, int component, const QVariantMap& values) {
    m_engine.setMaskComponent(index, component, values);
  }
  Q_INVOKABLE void commitMaskComponent(int index, int component) {
    m_engine.commitMaskComponent(index, component);
  }
  Q_INVOKABLE void removeMaskComponent(int index, int component) {
    m_engine.removeMaskComponent(index, component);
  }
  // The guide (log luminance, OKLab a/b) under a viewport point.
  Q_INVOKABLE QVariantMap sampleMaskGuideAt(qreal x, qreal y) const;
  // Normalized source coordinates (strokes, gradients) <-> viewport pixels.
  Q_INVOKABLE QPointF sourceToView(qreal sx, qreal sy) const;
  Q_INVOKABLE QPointF viewToSource(qreal x, qreal y) const;
  // A radial component's handles in viewport pixels: centre, the end of its
  // x axis and of its y axis ({cx, cy, xx, xy, yx, yy}) ...
  Q_INVOKABLE QVariantMap radialHandles(int index, int component) const;
  // ... and the component from moved handles (live; commit on release).
  Q_INVOKABLE void setRadialHandles(int index, int component, qreal cx, qreal cy,
                                    qreal xx, qreal xy, qreal yx, qreal yy);
  Q_INVOKABLE void renameMask(int index, const QString& name) {
    m_engine.renameMask(index, name);
  }
  Q_INVOKABLE void setMaskVisible(int index, bool visible) {
    m_engine.setMaskVisible(index, visible);
  }
  Q_INVOKABLE void setMaskInvert(int index, bool invert) {
    m_engine.setMaskInvert(index, invert);
  }
  Q_INVOKABLE void setMaskAdjust(int index, const QString& key, double value) {
    m_engine.setMaskAdjust(index, key, value);
  }
  Q_INVOKABLE void commitMaskAdjust(int index, const QString& key) {
    m_engine.commitMaskAdjust(index, key);
  }
  Q_INVOKABLE void resetMaskAdjust(int index) { m_engine.resetMaskAdjust(index); }
  // Painting at (x, y) in viewport coordinates. radius: fraction of the
  // source's long edge.
  // pressure: stylus pressure 0..1 (1 for a mouse).
  Q_INVOKABLE bool beginMaskStroke(qreal x, qreal y, qreal radius,
                                   qreal feather, qreal flow, bool erase,
                                   qreal pressure = 1.0);
  Q_INVOKABLE void addMaskStrokePoint(qreal x, qreal y, qreal pressure = 1.0);
  Q_INVOKABLE void endMaskStroke();
  // A brush radius (fraction of the source's long edge) in viewport pixels.
  qreal brushScale() const;

  // --- Spot removal (normalized source coordinates) ---
  QVariantList spots() const { return m_engine.spots(); }
  int selectedSpot() const { return m_engine.selectedSpot(); }
  void setSelectedSpot(int index) { m_engine.setSelectedSpot(index); }
  Q_INVOKABLE int addSpot(const QVariantList& points, qreal radius, const QString& mode,
                          qreal feather = 0.5, qreal opacity = 1.0) {
    return m_engine.addSpot(points, radius, mode, feather, opacity);
  }
  Q_INVOKABLE void moveSpot(int index, qreal dx, qreal dy, bool commit) {
    m_engine.moveSpot(index, dx, dy, commit);
  }
  Q_INVOKABLE void setSpotSource(int index, qreal sx, qreal sy, bool commit) {
    m_engine.setSpotSource(index, sx, sy, commit);
  }
  Q_INVOKABLE void setSpotParam(int index, const QString& key, qreal value, bool commit) {
    m_engine.setSpotParam(index, key, value, commit);
  }
  Q_INVOKABLE void setSpotMode(int index, const QString& mode) { m_engine.setSpotMode(index, mode); }
  Q_INVOKABLE void nextSpotSource(int index) { m_engine.nextSpotSource(index); }
  Q_INVOKABLE void removeSpot(int index) { m_engine.removeSpot(index); }
  Q_INVOKABLE void clearSpots() { m_engine.clearSpots(); }

 signals:
  void sourceChanged();
  // The photo could not be opened (LibRaw's reason).
  void loadFailed(const QString& error);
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
  void toneCurveShadowsChanged();
  void toneCurveDarksChanged();
  void toneCurveLightsChanged();
  void toneCurveHighlightsChanged();
  void toneCurveSplitShadowsChanged();
  void toneCurveSplitMidChanged();
  void toneCurveSplitHighlightsChanged();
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
  void showSharpenMaskChanged();
  void pickingWhiteBalanceChanged();
  void displayedColorSampled(const QColor& color, const QString& hex);
  void denoiseEnabledChanged();
  void isDenoisingChanged();
  void toneBandScaleChanged();
  void toneMaskChanged();
  void toneMaskRoiChanged();
  void denoiseModeChanged();
  void denoiseColorChanged();
  void aiDenoiseStateChanged();
  void isLoadingChanged();
  void previewPathChanged();
  void previewImageChanged();
  void isPanningChanged();
  void showingPreviewChanged();
  void sourceSizeChanged();
  void imageRectChanged();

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
  void toneCurveLumaChanged();
  void toneCurveRedChanged();
  void toneCurveGreenChanged();
  void toneCurveBlueChanged();
  void toneLutVersionChanged();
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

  void zoomChanged();
  void editStackChanged();
  void canUndoChanged();
  void canRedoChanged();
  void isDefaultChanged();
  void geometryBakedChanged();
  void panChanged();
  void masksChanged();
  void aiMaskStateChanged();
  void selectedMaskChanged();
  void spotsChanged();
  void selectedSpotChanged();
  void maskPaintingChanged();
  void brushScaleChanged();

 protected:
  QSGNode* updatePaintNode(QSGNode* oldNode, UpdatePaintNodeData*) override;
  void releaseResources() override;

 private slots:
  void onImageLoaded();

 private:
  RawEngine m_engine;
  float m_zoom = 1.0f;
  bool m_showSharpenMask = false;
  bool m_pickingWhiteBalance = false;
  QSharedPointer<QQuickItemGrabResult> m_colorGrab;
  QPointF m_panOffset = QPointF(0, 0);
  QRectF m_imageRect;
  // The detail layer (render thread): the normalized part of the image it
  // covers (empty: none), whether it is a preview denoise result (else a
  // full-resolution tile of the visible part), and whether to cut it again.
  QRectF m_detailRoi;
  bool m_detailDenoise = false;
  bool m_detailDirty = false;
  bool m_imageDirty = false;
  bool m_textureDirty = false;
  bool m_showingPreview = false;
  int m_imageWidth = 0;
  int m_imageHeight = 0;
  int m_bufferWidth = 0;
  int m_bufferHeight = 0;

  QRectF calculateTargetRect();
  // The detail level of the mask field follows the visible part of the
  // frame at screen resolution (MaskRenderer), after the view settles.
  void scheduleMaskDetail();
  void updateMaskDetail();
  QPointF viewToFrame(qreal x, qreal y) const;
  QTimer m_maskDetailTimer;
  QTimer m_resolutionTimer;
};
