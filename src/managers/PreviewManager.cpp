#include "../engine/RawDecode.h"
#include "../engine/PhotoId.h"
#include "PreviewManager.h"
#include "SystemMemory.h"
#include "EditStack.h"

#include "../engine/AiDenoiser.h"
#include "../engine/DeviceMemory.h"

#include <memory>
#include <libraw/libraw.h>

#include <QDateTime>
#include <QDebug>
#include <QDir>
#include <QFileInfo>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtConcurrent>

#include "../engine/ImageDeveloper.h"
#include "../engine/CameraLook.h"
#include "../engine/ImageDecoder.h"
#include "AppStateManager.h"
#include "CrashReporter.h"
#include "FileScanner.h"
#include "LogManager.h"

namespace photon {

PreviewManager* PreviewManager::s_instance = nullptr;

PreviewManager::PreviewManager(QObject* parent)
    : QObject(parent), m_threadPool(new QThreadPool(this)) {
  s_instance = this;
  // Each job develops a whole RAW (hundreds of MB): one at a time where the
  // memory is short, so they fit beside the open photo and AI denoise.
  m_threadPool->setMaxThreadCount(
      photon::lowMemoryDevice() ? 1 : std::max(1, QThread::idealThreadCount() / 2));
  m_threadPool->setStackSize(4 * 1024 * 1024);
}

PreviewManager::~PreviewManager() {
  cancelAll();
  if (s_instance == this) s_instance = nullptr;
}

PreviewManager* PreviewManager::instance() { return s_instance; }

QString PreviewManager::getCachePath(const QString& rawPath) const {
  QFileInfo fileInfo(rawPath);
  QString folder = fileInfo.absolutePath();
  QString filename = fileInfo.fileName() + ".preview.jpg";
  return QDir::toNativeSeparators(folder + "/.PhotonData/cache/previews/" + filename);
}

bool PreviewManager::isPreviewValid(const QString& rawPath) const {
  QString cachePath = getCachePath(rawPath);
  QFileInfo cacheInfo(cachePath);
  if (!cacheInfo.exists()) return false;

  QFileInfo rawInfo(photon::photo::filePath(rawPath));
  QFileInfo editsInfo(photon::editstack::sidecarPath(rawPath));

  // Valid if newer than RAW AND newer than sidecar
  if (cacheInfo.lastModified() < rawInfo.lastModified()) return false;
  if (editsInfo.exists() && cacheInfo.lastModified() < editsInfo.lastModified())
    return false;

  return true;
}

QString PreviewManager::getPreviewPath(const QString& rawPath) const {
  if (isPreviewValid(rawPath)) {
    return getCachePath(rawPath);
  }
  return QString();
}

void PreviewManager::startFolderScan(const QString& folderPath) {
  if (folderPath.isEmpty()) return;

  // No waiting here (the UI thread): the previous folder's queued renders see
  // the new generation and skip, the ones running finish on their own.
  quint64 generation = 0;
  {
    QMutexLocker locker(&m_mutex);
    generation = ++m_scanGeneration;
    m_abort = false;
    m_total = 0;
    m_done = 0;
    m_isProcessing = true;
  }
  emit isProcessingChanged();
  emit progressChanged();

  // The listing (and the rating files it reads) off the UI thread: on a
  // network mount it takes seconds. Its own pool: the render threads may all
  // be busy with the previous folder.
  QThreadPool::globalInstance()->start([this, folderPath, generation]() {
    FileScanner scanner;
    const QVariantList files = scanner.scanForRawFiles(folderPath);
    QMetaObject::invokeMethod(this, [this, files, generation]() { queueFolder(files, generation); },
                              Qt::QueuedConnection);
  });
}

void PreviewManager::queueFolder(const QVariantList& files, quint64 generation) {
  {
    QMutexLocker locker(&m_mutex);
    if (generation != m_scanGeneration || m_abort) return;
    m_total = files.size();
    m_done = 0;
    if (m_total == 0) m_isProcessing = false;
  }
  emit progressChanged();
  if (files.isEmpty()) {
    emit isProcessingChanged();
    return;
  }

  for (const auto& fileVar : files) {
    const QString path = fileVar.toMap().value("path").toString();
    m_threadPool->start([this, path, generation]() {
      {
        QMutexLocker locker(&m_mutex);
        if (m_abort || generation != m_scanGeneration) return;
      }

      if (!isPreviewValid(path)) {
        processItem(path, true);
      }

      QMetaObject::invokeMethod(this, [this, generation]() {
        bool finished = false;
        {
          QMutexLocker locker(&m_mutex);
          if (generation != m_scanGeneration) return;
          m_done++;
          if (m_done >= m_total) {
            m_isProcessing = false;
            finished = true;
          }
        }
        emit progressChanged();
        if (finished) emit isProcessingChanged();
      });
    });
  }
}

void PreviewManager::refreshPreview(const QString& rawPath) {
  {
    QMutexLocker locker(&m_mutex);
    if (m_refreshRunning) {
      if (!m_pendingRefreshPaths.contains(rawPath))
        m_pendingRefreshPaths.append(rawPath);
      return;
    }
    m_refreshRunning = true;
    m_pendingRefreshPaths.removeAll(rawPath);
  }

  // Pass nullptr for RHI — preview tasks run on thread pool threads
  // and QRhi is NOT thread-safe; GPU search will be skipped (CPU fallback)
  m_threadPool->start([this, rawPath]() {
    processItem(rawPath, true);

    // Next queued refresh, if any.
    QString nextPath;
    {
      QMutexLocker locker(&m_mutex);
      m_refreshRunning = false;
      if (!m_pendingRefreshPaths.isEmpty())
        nextPath = m_pendingRefreshPaths.takeFirst();
    }
    if (!nextPath.isEmpty()) {
      QMetaObject::invokeMethod(this, [this, nextPath]() {
        refreshPreview(nextPath);
      }, Qt::QueuedConnection);
    }
  });
}

void PreviewManager::cancelAll() {
  {
    QMutexLocker locker(&m_mutex);
    m_abort = true;
    m_pendingRefreshPaths.clear();
  }
  m_threadPool->clear();
  m_threadPool->waitForDone();
  {
    QMutexLocker locker(&m_mutex);
    m_isProcessing = false;
    m_refreshRunning = false;
  }
  emit isProcessingChanged();
}

void PreviewManager::processItem(const QString& rawPath, bool skipGpu) {
  LogManager::instance()->log(QString("[ PreviewManager ] - processItem START: %1").arg(rawPath), PHOTON_DEBUG);

  {
    QMutexLocker locker(&m_mutex);
    if (m_abort) {
      LogManager::instance()->log(QString("[ PreviewManager ] - processItem ABORTED: %1").arg(rawPath), PHOTON_DEBUG);
      return;
    }
  }

  CrashReporter::setBreadcrumb(QString("preview %1").arg(rawPath));
  QFileInfo fileInfo(rawPath);
  QString cachePath = getCachePath(rawPath);

  // 1. Load Sidecar Edits
  QJsonObject lastState =
      photon::editstack::renderState(photon::editstack::load(rawPath).entries);

  // Camera look, like the export.
  photon::cameralook::applyToSettings(rawPath, lastState);

  // 2. Load pixels: LibRaw for RAW, ImageDecoder for JPEG/TIFF. Waits for a
  //    slot while other full decodes run (RAM).
  const photon::HeavyDecodeSlot slot;
  QImage result;
  lastState["denoiseSecondPass"] =
      ::AppStateManager::instance()->previewDenoiseFull();
  // AI masks from the editor's cached rasters (never run a model here).
  lastState["sourcePath"] = rawPath;
  lastState["aiMaskCompute"] = false;
  QRhi* rhi = skipGpu ? nullptr : m_rhi;
  QQuickWindow* win = skipGpu ? nullptr : m_window;

  const QString file = photon::photo::filePath(rawPath);  // a virtual copy reads its file
  if (ImageDecoder::isBitmap(file)) {
    LogManager::instance()->log(
        QString("[ PreviewManager ] - Decoding bitmap file: %1").arg(rawPath),
        PHOTON_DEBUG);
    BitmapImage decoded = ImageDecoder::decode(file, true);
    if (!decoded.pixels.empty()) {
      LogManager::instance()->log(
          QString("[ PreviewManager ] - Developing image: %1 (%2x%3)")
              .arg(rawPath)
              .arg(decoded.width)
              .arg(decoded.height));
      result = ImageDeveloper::develop(decoded.pixels.data(), decoded.width,
                                       decoded.height, lastState, rhi, win);
    }
  } else {
    LogManager::instance()->log(
        QString("[ PreviewManager ] - Opening RAW file: %1").arg(rawPath),
        PHOTON_DEBUG);
    // LibRaw is ~770 KB: on the heap, not on a worker thread's stack (~1 MB on Android).
    const auto processorOwner = std::make_unique<LibRaw>();
    LibRaw& processor = *processorOwner;
    photon::raw::configureDevelopDecode(processor);
    processor.imgdata.params.half_size = 1;  // 1080p is enough, half_size is fast

    QByteArray jxlBuffer;
    if (photon::raw::openFile(processor, file, jxlBuffer) == LIBRAW_SUCCESS) {
      LogManager::instance()->log(
          QString("[ PreviewManager ] - Unpacking RAW: %1").arg(rawPath));
      if (photon::raw::unpack(processor, jxlBuffer) == LIBRAW_SUCCESS) {
        LogManager::instance()->log(
            QString("[ PreviewManager ] - Processing RAW: %1").arg(rawPath));
        if (processor.dcraw_process() == LIBRAW_SUCCESS) {
          int ret = 0;
          libraw_processed_image_t* mem = processor.dcraw_make_mem_image(&ret);
          photon::raw::ensureHalfSize(processor, mem);
          const bool rendered = photon::raw::applyDngProfile(processor, mem, file);
          if (mem && mem->type == LIBRAW_IMAGE_BITMAP) {
            // AI denoise: use the cached product only (never run the model
            // for a library preview).
            // Kelvin white balance, as the export applies it (library
            // previews showed RAWs at the as-shot white balance).
            photon::raw::applyRawWhiteBalance(
                lastState, photon::raw::asShotKelvin(processor));
            if (mem->colors == 3 && mem->bits == 16) {
              lastState["baseExposure"] =
                  rendered ? 0.0f
                           : photon::raw::baseExposure(
                                 reinterpret_cast<const ushort*>(mem->data), mem->width,
                                 mem->height, 3);
              lastState["denoiseMode"] =
                  ::AppStateManager::instance()->denoiseEngine();
              photon::ai::applyToDevelopSource(
                  rawPath, reinterpret_cast<ushort*>(mem->data), mem->width,
                  mem->height, lastState, false);
            }
            LogManager::instance()->log(
                QString("[ PreviewManager ] - Developing image: %1 (%2x%3)%4")
                    .arg(rawPath)
                    .arg(mem->width)
                    .arg(mem->height)
#ifdef Q_OS_IOS
                    .arg(QString(", app memory %1 MB").arg(photon::appFootprint() >> 20))
#else
                    .arg(QString())
#endif
                    );
            result = ImageDeveloper::develop(
                reinterpret_cast<const ushort*>(mem->data), mem->width,
                mem->height, lastState, rhi, win);
          }
          if (mem) LibRaw::dcraw_clear_mem(mem);
        }
      }
    }
  }

  LogManager::instance()->log(
      QString("[ PreviewManager ] - Develop complete, result null: %1")
          .arg(result.isNull()));
  if (!result.isNull()) {
    // 3. Scale to 1080p if larger
    if (result.width() > 1920 || result.height() > 1080) {
      LogManager::instance()->log(
          QString("[ PreviewManager ] - Scaling down from %1x%2")
              .arg(result.width())
              .arg(result.height()));
      result = result.scaled(1920, 1080, Qt::KeepAspectRatio,
                             Qt::SmoothTransformation);
    }

    // 4. Save to Disk
    QDir().mkpath(QFileInfo(cachePath).absolutePath());
    LogManager::instance()->log(
        QString("[ PreviewManager ] - Saving to: %1").arg(cachePath));
    if (result.save(cachePath, "JPG", 90)) {
      LogManager::instance()->log(
          "[ PreviewManager ] - Save successful, emitting signal");
      QMetaObject::invokeMethod(this, [this, rawPath, cachePath]() {
        emit previewReady(rawPath, cachePath);
      });
    }
  }

  LogManager::instance()->log(
      QString("[ PreviewManager ] - processItem END: %1").arg(rawPath),
      PHOTON_DEBUG);
}

}  // namespace photon
