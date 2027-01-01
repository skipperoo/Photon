#include "../engine/RawDecode.h"
#include "ExportManager.h"
#include "../platform/Background.h"
#include "EditStack.h"

#include "../engine/AiDenoiser.h"
#include "AppStateManager.h"

#include <algorithm>
#include <cmath>
#include <memory>
#include <libraw/libraw.h>

#include <QDebug>
#include <QDir>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStandardPaths>
#include <QUrl>
#include <QtConcurrent>

#include "../engine/CameraLook.h"
#include "../engine/EditVideo.h"
#include "../engine/FileNames.h"
#include "../engine/PhotoId.h"
#include "../engine/VideoEncoder.h"
#include "EditVideoSource.h"
#include "../engine/ImageDeveloper.h"
#include "../engine/Spot.h"
#include "../engine/WhiteBalance.h"
#include "../engine/ImageDecoder.h"
#include "../engine/ExportDates.h"
#include "FileScanner.h"
#include "../engine/RawEngine.h"
#include "CrashReporter.h"
#include "LogManager.h"
#ifdef Q_OS_ANDROID
#include "../platform/AndroidGallery.h"
#elif defined(Q_OS_IOS)
#include "../platform/IosPhotos.h"
#endif

namespace photon {

ExportManager::ExportManager(QObject* parent) : QObject(parent) {
  connect(&m_watcher, &QFutureWatcher<void>::finished, this, [this]() {
    m_isExporting = false;
    m_itemProgress = 0.0f;
    {
      QMutexLocker lock(&m_currentMutex);
      m_currentName.clear();
      m_currentStage.clear();
    }
    emit isExportingChanged();
    emit progressChanged();
    const int failed = m_failedCount;
    emit exportFinished(m_doneCount - failed, failed, m_firstError);
  });
}

QString ExportManager::currentName() const {
  QMutexLocker lock(&m_currentMutex);
  return m_currentName;
}

QString ExportManager::currentStage() const {
  QMutexLocker lock(&m_currentMutex);
  return m_currentStage;
}

void ExportManager::setCurrent(const QString& name, const QString& stage,
                               float progress) {
  {
    QMutexLocker lock(&m_currentMutex);
    m_currentName = name;
    m_currentStage = stage;
  }
  m_itemProgress = std::clamp(progress, 0.0f, 0.999f);
  emit progressChanged();
}

void ExportManager::fail(const QString& error) {
  if (m_failedCount++ == 0) m_firstError = error;
  LogManager::instance()->log("[ ExportManager.cpp ] - " + error,
                              PHOTON_ERROR);
}

namespace {
// The folder field holds a path, or a file:// URL when picked with the
// folder dialog: always write to the local path.
QString localFolder(const QString& folder) {
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
  // The gallery (Photos) is the destination: stage outside the library, whose
  // folders are its albums.
  Q_UNUSED(folder);
  return QStandardPaths::writableLocation(QStandardPaths::TempLocation) + QStringLiteral("/Export");
#else
  return folder.startsWith(QLatin1String("file:")) ? QUrl(folder).toLocalFile()
                                                   : folder;
#endif
}
}  // namespace

void ExportManager::begin(int count) {
  m_isExporting = true;
  m_doneCount = 0;
  m_failedCount = 0;
  m_firstError.clear();
  m_totalCount = count;
  m_itemProgress = 0.0f;
  m_abortExport = false;
  emit isExportingChanged();
  emit progressChanged();
}

ExportManager::~ExportManager() {
  m_abortExport = true;
  m_watcher.waitForFinished();
}

void ExportManager::startExport(const QStringList& paths,
                                const QString& outputFolder,
                                const QString& format, int quality,
                                int bitDepth, const QString& colorSpace,
                                const QString& galleryAlbum) {
  if (m_isExporting) return;
  begin(int(paths.size()));
  const QString folder = localFolder(outputFolder);
  // Read once here: a setting change during the export must not switch
  // engines halfway through, and the worker must not read UI-thread state.
  const QString denoiseEngine = ::AppStateManager::instance()->denoiseEngine();
  m_watcher.setFuture(QtConcurrent::run([this, paths, folder, format, quality,
                                         bitDepth, colorSpace,
                                         denoiseEngine, galleryAlbum]() {
    // Keeps going with the screen locked (iOS).
    const photon::background::Activity activity(
        paths.size() == 1 ? QStringLiteral("Exporting a photo")
                          : QStringLiteral("Exporting %1 photos").arg(paths.size()),
        [this]() { return double(progress()); }, [this]() { m_abortExport = true; });
    processExport(paths, folder, format, quality, bitDepth, colorSpace,
                  denoiseEngine, galleryAlbum);
  }));
}

void ExportManager::startVideoExport(const QString& path,
                                     const QString& outputFolder,
                                     const VideoExportOptions& options) {
  if (m_isExporting) return;
  begin(1);
  const QString folder = localFolder(outputFolder);
  m_watcher.setFuture(QtConcurrent::run([this, path, folder, options]() {
    CrashReporter::setBreadcrumb(QString("video export %1").arg(path));
    const photon::background::Activity activity(
        QStringLiteral("Exporting a video"), [this]() { return double(progress()); },
        [this]() { m_abortExport = true; });
    const QString name = photon::photo::displayName(path);
    setCurrent(name, QStringLiteral("Rendering video"), 0.0f);
    if (!QDir().mkpath(folder)) {
      fail(QStringLiteral("Cannot create the folder %1").arg(folder));
    } else {
      const QString outPath = files::freePath(
          folder, photon::photo::exportBaseName(path), QStringLiteral("mp4"));
      if (!exportVideo(path, outPath, options) && !m_abortExport)
        fail(QStringLiteral("The video of %1 could not be written").arg(name));
    }
    // A cancelled video counts as neither done nor failed.
    if (!m_abortExport) m_doneCount++;
    m_itemProgress = 0.0f;
    emit progressChanged();
  }));
}

bool ExportManager::videoExportAvailable() const {
  return photon::video::isAvailable();
}

void ExportManager::cancelExport() {
  // No wait: the worker stops at its next check and the watcher's finished
  // handler resets the state (waiting here froze the UI until the current
  // photo was done).
  m_abortExport = true;
}

bool loadDevelopSource(const QString& path, DevelopSource& out) {
  out = DevelopSource();
  // `path` is a library id (edits, camera look); a virtual copy reads its file.
  const QString file = photon::photo::filePath(path);

  // 1. Sidecar edits.
  QJsonObject state =
      photon::editstack::renderState(photon::editstack::load(path).entries);

  // 1b. Camera look: the fitted tone curve, so renders match the preview when
  //     the photo's look amount is set.
  photon::cameralook::applyToSettings(path, state);

  // 2. Pixels: LibRaw for RAW, ImageDecoder for JPEG/TIFF.
  if (ImageDecoder::isBitmap(file)) {
    LogManager::instance()->log(
        QString("[ ExportManager.cpp ] - Decoding bitmap file: %1").arg(file),
        PHOTON_DEBUG);
    BitmapImage decoded = ImageDecoder::decode(file, true);
    if (decoded.pixels.empty()) return false;
    out.pixels = std::move(decoded.pixels);
    out.width = decoded.width;
    out.height = decoded.height;
    out.settings = state;
    return true;
  }

  // LibRaw is ~770 KB: on the heap, not on a worker thread's stack (~1 MB on Android).
  const auto processorOwner = std::make_unique<LibRaw>();
  LibRaw& processor = *processorOwner;
  photon::raw::configureDevelopDecode(processor);
  QByteArray jxlBuffer;
  if (photon::raw::openFile(processor, file, jxlBuffer) != LIBRAW_SUCCESS) return false;
  // Transient EXIF fields for lens-profile matching during develop.
  state["exifMake"] =
      QString::fromLocal8Bit(processor.imgdata.idata.make).trimmed();
  state["exifModel"] =
      QString::fromLocal8Bit(processor.imgdata.idata.model).trimmed();
  state["exifLens"] = QString::fromUtf8(processor.imgdata.lens.Lens).trimmed();
  state["exifFocal"] = double(processor.imgdata.other.focal_len);
  state["exifAperture"] = double(processor.imgdata.other.aperture);
  if (photon::raw::unpack(processor, jxlBuffer) != LIBRAW_SUCCESS ||
      processor.dcraw_process() != LIBRAW_SUCCESS)
    return false;
  // Kelvin white balance relative to the camera's as-shot temperature, the
  // same multipliers as the preview (RawEngine::recomputeWhiteBalanceGains).
  photon::raw::applyRawWhiteBalance(state, photon::raw::asShotKelvin(processor));
  int ret = 0;
  libraw_processed_image_t* mem = processor.dcraw_make_mem_image(&ret);
  if (!mem || mem->type != LIBRAW_IMAGE_BITMAP || mem->colors != 3 ||
      mem->bits != 16) {
    if (mem) LibRaw::dcraw_clear_mem(mem);
    return false;
  }
  const bool rendered = photon::raw::applyDngProfile(processor, mem, file);
  const ushort* rgb = reinterpret_cast<const ushort*>(mem->data);
  out.pixels.assign(rgb, rgb + size_t(mem->width) * mem->height * 3);
  out.width = mem->width;
  out.height = mem->height;
  out.raw = true;
  state["baseExposure"] =
      rendered ? 0.0f : photon::raw::baseExposure(rgb, mem->width, mem->height, 3);
  LibRaw::dcraw_clear_mem(mem);
  out.settings = state;
  return true;
}

void ExportManager::processExport(const QStringList& paths,
                                  const QString& outputFolder,
                                  const QString& format, int quality,
                                  int bitDepth, const QString& colorSpace,
                                  const QString& denoiseEngine,
                                  const QString& galleryAlbum) {
#if !defined(Q_OS_ANDROID) && !defined(Q_OS_IOS)
  Q_UNUSED(galleryAlbum);
#endif
  const QString suffix = format.toLower();
  const bool tiff = suffix.startsWith("tif");
  if (!QDir().mkpath(outputFolder)) {
    fail(QStringLiteral("Cannot create the folder %1").arg(outputFolder));
    m_failedCount = int(paths.size());
    m_doneCount = int(paths.size());
    emit progressChanged();
    return;
  }

  for (const QString& path : paths) {
    if (m_abortExport) break;

    CrashReporter::setBreadcrumb(QString("export %1").arg(path));
    const QString name = photon::photo::displayName(path);

    // Per-photo progress: decode, AI denoise (when it runs), develop, save.
    setCurrent(name, QStringLiteral("Decoding"), 0.0f);
    DevelopSource source;
    if (!loadDevelopSource(path, source)) {
      fail(QStringLiteral("%1 could not be read").arg(name));
      m_doneCount++;
      emit progressChanged();
      continue;
    }
    source.settings["denoiseSecondPass"] = true;
    source.settings["fillCacheDir"] = photon::spot::fillCacheDir(path);
    source.settings["sourcePath"] = path;  // AI mask rasters
    source.settings["outputBits"] = tiff && bitDepth == 16 ? 16 : 8;
    source.settings["outputColorSpace"] = colorSpace;

    float developStart = 0.15f;
    if (source.raw) {
      // AI denoise: blend the cached/computed RawNIND product into the
      // develop source (falls back to Classic when the photo is not
      // supported).
      source.settings["denoiseMode"] = denoiseEngine;
      const bool aiWanted =
          denoiseEngine == QLatin1String("ai") &&
          source.settings.value("denoiseEnabled").toBool();
      if (aiWanted) {
        setCurrent(name, QStringLiteral("AI denoise"), developStart);
        photon::ai::applyToDevelopSource(
            path, source.pixels.data(), source.width, source.height,
            source.settings, true,
            [this, name](float f) {
              setCurrent(name, QStringLiteral("AI denoise"),
                         0.15f + 0.45f * f);
            },
            &m_abortExport);
        if (m_abortExport) break;
        developStart = 0.6f;
      }
    }

    setCurrent(name, QStringLiteral("Developing"), developStart);
    const float developSpan = 0.95f - developStart;
    const QImage result = ImageDeveloper::develop(
        source.pixels.data(), source.width, source.height, source.settings,
        m_rhi, m_window, [this, name, developStart, developSpan](float f) {
          setCurrent(name, QStringLiteral("Developing"),
                     developStart + developSpan * f);
        });
    if (m_abortExport) break;

    if (result.isNull()) {
      fail(QStringLiteral("%1 could not be developed").arg(name));
    } else {
      setCurrent(name, QStringLiteral("Saving"), 0.95f);
      const QDateTime shot = FileScanner::shotTime(photon::photo::filePath(path));
      // Never replace an earlier export, another photo's export (RAW+JPEG
      // pairs share a base name) or the source itself.
      const QString outPath = files::freePath(
          outputFolder, photon::photo::exportBaseName(path), suffix,
          photon::photo::filePath(path));
      QImageWriter writer(outPath, format.toUtf8());
      if (suffix == "jpg" || suffix == "jpeg") writer.setQuality(quality);
      if (!writer.write(result)) {
        const QString error = writer.errorString();
        QFile::remove(outPath);  // no half-written file
        fail(QStringLiteral("%1 could not be saved to %2: %3")
                 .arg(name, outPath, error));
      } else {
        if (!photon::exportdates::write(outPath, suffix, shot, QDateTime::currentDateTime()))
          LogManager::instance()->log(
              QString("[ ExportManager.cpp ] - Could not write the capture date into %1").arg(outPath),
              PHOTON_WARNING);
#ifdef Q_OS_ANDROID
        // Android: the gallery is the destination, the app's copy only staging.
        QString error;
        if (!photon::android::addToGallery(outPath, shot, galleryAlbum, &error))
          fail(QStringLiteral("%1 could not be added to the gallery: %2").arg(name, error));
        QFile::remove(outPath);
#elif defined(Q_OS_IOS)
        // iOS: Photos is the destination, as the gallery on Android.
        QString error;
        if (!photon::ios::addToPhotos(outPath, shot, galleryAlbum, &error))
          fail(QStringLiteral("%1 could not be added to Photos: %2").arg(name, error));
        QFile::remove(outPath);
#endif
      }
    }

    m_doneCount++;
    m_itemProgress = 0.0f;
    emit progressChanged();
  }
}

bool ExportManager::exportVideo(const QString& path, const QString& outPath,
                                const VideoExportOptions& options) {
  namespace ev = photon::editvideo;
  auto log = [](const QString& msg, LogLevel level = PHOTON_INFO) {
    LogManager::instance()->log("[ ExportManager.cpp ] - " + msg, level);
  };
  auto setProgress = [this](float f) {
    m_itemProgress = std::clamp(f, 0.0f, 0.999f);
    emit progressChanged();
  };

  EditVideoSource source;
  if (!source.load(path, 0, m_rhi, m_window)) return false;

  const std::vector<ev::StepPlan> plan =
      ev::planSteps(options.shownGroups, options.tweaks);
  if (plan.empty()) return false;
  // The frame, from the developed photo's shape (crop included).
  const QSize developedSize = source.renderedSize(plan.front().groups);
  if (developedSize.isEmpty()) {
    log(QString("video: develop failed for %1").arg(path), PHOTON_WARNING);
    return false;
  }
  const QSize canvas = ev::canvasSize(ev::aspectFromString(options.aspect), developedSize,
                                      options.shortSide);
  const QSize fitted = developedSize.scaled(canvas, Qt::KeepAspectRatio);
  // Each step is developed at twice the frame's size, not the photo's (a
  // 24 MP develop for a 1080p frame took ~20 s per step on a phone): the
  // final downscale still smooths it, and the develop is resolution
  // independent.
  const double frameScale = 2.0 * double(fitted.width()) / developedSize.width();
  if (frameScale < 1.0) {
    const QSize full = source.size();
    source.downscale(int(std::lround(std::max(full.width(), full.height()) * frameScale)));
    log(QString("video: developing at %1x%2 (photo %3x%4, frame %5x%6)")
            .arg(source.size().width())
            .arg(source.size().height())
            .arg(full.width())
            .arg(full.height())
            .arg(fitted.width())
            .arg(fitted.height()),
        PHOTON_INFO);
  }

  std::vector<ev::Step> steps;
  for (size_t i = 0; i < plan.size(); ++i) {
    if (m_abortExport) return false;
    const QImage developed = source.render(plan[i].groups);
    if (developed.isNull()) {
      log(QString("video: develop failed for %1").arg(path), PHOTON_WARNING);
      return false;
    }
    steps.push_back({plan[i].name,
                     developed
                         .scaled(fitted, Qt::IgnoreAspectRatio,
                                 Qt::SmoothTransformation)
                         .convertToFormat(QImage::Format_RGB32)});
    setProgress(0.5f * float(i + 1) / float(plan.size()));
  }

  // Compose and encode.
  const ev::Composer composer(std::move(steps), canvas, ev::Timing(),
                              options.pill, options.showLine);
  // A hardware encoder can fail mid-way (iOS: VideoToolbox once the app is
  // in the background): the clip is encoded again in software.
  photon::video::Encoder encoder;
  QString error;
  const int frames = composer.frameCount();
  for (bool softwareOnly : {false, true}) {
    if (!encoder.open(outPath, canvas, composer.fps(), &error, softwareOnly)) {
      log(QString("video: %1").arg(error), PHOTON_ERROR);
      return false;
    }
    bool ok = true;
    for (int i = 0; i < frames && ok; ++i) {
      if (m_abortExport) {
        encoder.finish(nullptr);
        QFile::remove(outPath);
        return false;
      }
      ok = encoder.write(composer.frame(i), &error);
      if (ok && i % 10 == 0) setProgress(0.5f + 0.5f * float(i) / float(frames));
    }
    if (ok) ok = encoder.finish(&error);
    else encoder.finish(nullptr);
    if (ok) break;
    QFile::remove(outPath);
    log(QString("video: %1 (%2)").arg(error, encoder.encoderName()), PHOTON_ERROR);
    if (softwareOnly || !encoder.isHardware()) return false;
    log("video: encoding again in software", PHOTON_WARNING);
  }
  log(QString("video: wrote %1 (%2 steps, %3 frames, %4x%5, %6)")
          .arg(outPath)
          .arg(int(plan.size()))
          .arg(frames)
          .arg(canvas.width())
          .arg(canvas.height())
          .arg(encoder.encoderName()));
#if defined(Q_OS_ANDROID) || defined(Q_OS_IOS)
  // Android / iOS: the gallery (Photos) is the destination, as for the photos.
#ifdef Q_OS_ANDROID
  const bool added = photon::android::addToGallery(outPath, QDateTime(), QString(), &error);
#else
  const bool added = photon::ios::addToPhotos(outPath, QDateTime(), QString(), &error);
#endif
  QFile::remove(outPath);
  if (!added) {
    log(QString("video: could not be added to the gallery: %1").arg(error), PHOTON_ERROR);
    return false;
  }
#endif
  return true;
}

}  // namespace photon
