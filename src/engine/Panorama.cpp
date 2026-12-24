#include "PhotoId.h"
#include "FileNames.h"
#include "Panorama.h"
#include "../managers/LogManager.h"
#include "ImageDecoder.h"
#include "RawDecode.h"

#include <memory>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QImageReader>
#include <QThreadPool>
#include <QtConcurrent>
#include <atomic>
#include <deque>
#include <functional>
#include <numeric>
#include <tuple>

using namespace photon;


static ColorInfo defaultSrgbColorInfo() {
  ColorInfo info;
  // Linear sRGB -> XYZ D50 (Bradford adapted); same direction/convention as
  // the cam_xyz matrix written for RAW inputs.
  static const float srgbToXyzD50[9] = {
      0.4360747f, 0.3850649f, 0.1430804f,
      0.2225045f, 0.7168786f, 0.0606169f,
      0.0139322f, 0.0971045f, 0.7141733f};
  for (int i = 0; i < 9; ++i) info.matrix[i] = srgbToXyzD50[i];
  info.asShotNeutral[0] = 1.0f;
  info.asShotNeutral[1] = 1.0f;
  info.asShotNeutral[2] = 1.0f;
  return info;
}

static cv::Mat bitmap_to_linear(const QString& file, ColorInfo* color) {
  BitmapImage decoded = ImageDecoder::decode(file);
  if (decoded.pixels.empty() || decoded.width <= 0 || decoded.height <= 0) {
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - Cannot decode %1").arg(file), PHOTON_ERROR);
    return cv::Mat();
  }
  if (color) *color = defaultSrgbColorInfo();

  // sRGB-encoded 16-bit -> linear; built once (photos load on several threads).
  static const std::vector<uint16_t> linearLut = [] {
    std::vector<uint16_t> lut(65536);
    for (int i = 0; i < 65536; ++i) {
      const float c = float(i) / 65535.0f;
      const float linear = (c <= 0.04045f)
                               ? (c / 12.92f)
                               : std::pow((c + 0.055f) / 1.055f, 2.4f);
      lut[i] = uint16_t(std::clamp(linear, 0.0f, 1.0f) * 65535.0f + 0.5f);
    }
    return lut;
  }();

  cv::Mat rgb16(decoded.height, decoded.width, CV_16UC3);
  const uint16_t* source = decoded.pixels.data();
  for (int y = 0; y < decoded.height; ++y) {
    uint16_t* row = rgb16.ptr<uint16_t>(y);
    for (int x = 0; x < decoded.width; ++x) {
      const size_t base = (size_t(y) * size_t(decoded.width) + size_t(x)) * 3;
      row[x * 3 + 0] = linearLut[source[base + 0]];
      row[x * 3 + 1] = linearLut[source[base + 1]];
      row[x * 3 + 2] = linearLut[source[base + 2]];
    }
  }

  cv::Mat bgr16;
  cv::cvtColor(rgb16, bgr16, cv::COLOR_RGB2BGR);
  return bgr16;
}

static ColorInfo extractColorInfo(LibRaw *processor) {
  ColorInfo info;

  // cam_xyz is [4][3]: camera-RGB → XYZ D50
  // Only first 3 rows (R,G,B) are needed; row 3 is an unused 4th channel
  double cam2xyz[3][3];
  for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++)
          cam2xyz[i][j] = processor->imgdata.color.cam_xyz[i][j];


  cv::Mat C(3, 3, CV_64F, cam2xyz);
  // NOTE: Not sure if the inverse is neede here. The DNG dump seems to work 
  // without issues, so keeping it here just in case.
  // cv::Mat Cinv = C.inv();   // now XYZ D50 → camera: this is ColorMatrix1

  for (int i = 0; i < 3; i++)
      for (int j = 0; j < 3; j++)
          info.matrix[i * 3 + j] = C.at<double>(i, j);

  // WB is baked in (use_auto_wb=1), so tell DNG "no further WB needed"
  info.asShotNeutral[0] = 1.0f;
  info.asShotNeutral[1] = 1.0f;
  info.asShotNeutral[2] = 1.0f;


  return info;
}

void Panorama::report(const Options&, const QString& stage, double progress) {
  QMetaObject::invokeMethod(
      this,
      [this, stage, progress]() {
        m_stage = stage;
        m_progress = progress;
        emit progressChanged();
      },
      Qt::QueuedConnection);
}

namespace {
// Runs a stitch on its own thread; `done` gets the result on the UI thread.
template <typename Done>
void runStitch(QObject* context, std::function<QVariantMap()> work, Done done) {
  QThread* thread = QThread::create([context, work = std::move(work), done]() {
    QVariantMap result;
    try {
      result = work();
    } catch (const std::exception& e) {
      result["success"] = false;
      result["message"] = QString("Panorama failed: %1").arg(e.what());
    } catch (...) {
      result["success"] = false;
      result["message"] = QStringLiteral("Panorama failed unexpectedly");
    }
    QMetaObject::invokeMethod(context, [done, result]() { done(result); },
                              Qt::QueuedConnection);
  });
  QObject::connect(thread, &QThread::finished, thread, &QObject::deleteLater);
  thread->start();
}
}  // namespace

void Panorama::stitchAsync(const QStringList& inputFiles,
                           bool compensateExposure) {
  if (m_busy || m_previewBusy) return;
  Options options;
  options.compensateExposure = compensateExposure;
  m_cancel = false;
  m_busy = true;
  m_stage = QStringLiteral("Starting");
  m_progress = 0.0;
  emit busyChanged();
  emit progressChanged();
  const QStringList files = photon::photo::filePaths(inputFiles);
  runStitch(
      this, [this, files, options]() { return stitchPhotos(files, options); },
      [this](const QVariantMap& result) {
        m_busy = false;
        emit busyChanged();
        emit stitchCompleted(result);
      });
  LogManager::instance()->log(
      QString("[ Panorama.cpp ] - Started panorama stitching thread"), PHOTON_INFO);
}

void Panorama::previewAsync(const QStringList& inputFiles, bool compensateExposure,
                            int maxEdge) {
  if (m_busy || m_previewBusy) return;
  Options options;
  options.compensateExposure = compensateExposure;
  options.maxEdge = std::max(256, maxEdge);
  options.previewOnly = true;
  options.previewPath = QDir::tempPath() + QStringLiteral("/photon-pano-preview.png");
  m_cancel = false;
  m_previewBusy = true;
  m_stage = QStringLiteral("Starting");
  m_progress = 0.0;
  emit previewBusyChanged();
  emit progressChanged();
  const QStringList files = photon::photo::filePaths(inputFiles);
  runStitch(
      this, [this, files, options]() { return stitchPhotos(files, options); },
      [this](const QVariantMap& result) {
        m_previewBusy = false;
        emit previewBusyChanged();
        emit previewReady(result);
      });
}

cv::Mat Panorama::decodeLinear(const QString& file, const QByteArray& bytes, bool halfSize,
                               ColorInfo* color, cv::Size* fullSize) {
  if (ImageDecoder::isBitmap(file)) {
    cv::Mat image = bitmap_to_linear(file, color);
    if (fullSize) *fullSize = image.size();
    return image;
  }

  // LibRaw is ~770 KB: on the heap, not on a worker thread's stack (~1 MB on Android).
  const auto processorOwner = std::make_unique<LibRaw>();
  LibRaw& processor = *processorOwner;
  processor.imgdata.params.output_bps = 16;
  processor.imgdata.params.no_auto_bright = 1;
  processor.imgdata.params.use_camera_wb = 1;
  processor.imgdata.params.output_color = 0;
  processor.imgdata.params.use_camera_matrix = 1;
  processor.imgdata.params.half_size = halfSize ? 1 : 0;
  QByteArray jxlBuffer;  // JPEG XL DNGs (RawDecode.h)
  const int opened = bytes.isEmpty()
                         ? photon::raw::openFile(processor, file, jxlBuffer)
                         // Older LibRaw (Ubuntu 22.04) takes void*; it only reads the buffer.
                         : processor.open_buffer(const_cast<char*>(bytes.constData()),
                                                 size_t(bytes.size()));
  if (opened != LIBRAW_SUCCESS) {
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - Cannot open file %1").arg(file), PHOTON_ERROR);
    return cv::Mat();
  }
  if (fullSize) {
    // The full-resolution output: the sensor's visible size, turned by the
    // camera orientation.
    const auto& sizes = processor.imgdata.sizes;
    *fullSize = (sizes.flip & 4) ? cv::Size(sizes.height, sizes.width)
                                 : cv::Size(sizes.width, sizes.height);
  }

  if (photon::raw::unpack(processor, jxlBuffer) != LIBRAW_SUCCESS) {
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - Cannot unpack data of file %1").arg(file),
        PHOTON_ERROR);
    return cv::Mat();
  }
  if (color) *color = extractColorInfo(&processor);

  if (processor.dcraw_process() != LIBRAW_SUCCESS) {
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - Cannot dcraw file %1").arg(file), PHOTON_ERROR);
    return cv::Mat();
  }

  libraw_processed_image_t* image = processor.dcraw_make_mem_image();
  photon::raw::ensureHalfSize(processor, image);
  if (!image) {
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - Cannot create processed image from %1")
            .arg(file),
        PHOTON_ERROR);
    return cv::Mat();
  }

  cv::Mat rawRGB(image->height, image->width, CV_16UC3, image->data);
  cv::Mat matBGR;
  cv::cvtColor(rawRGB, matBGR, cv::COLOR_RGB2BGR);
  LibRaw::dcraw_clear_mem(image);
  return matBGR;
}

namespace {

// Scales (as OpenCV's stitching_detailed): features and alignment on 6 MP
// copies (the half-size decode of a 24 MP RAW: a feature lands within a pixel
// or two at full resolution; at 0.6 MP straight lines broke at the seams),
// 0.6 MP for the preview (1024 px: those errors stay under a pixel); seams
// and exposure gains on 1 MP copies (each seam mask is dilated a pixel and
// scaled up, so photos overlap by ~2x the scale ratio around it: at 0.1 MP
// that 30 px band doubled misaligned lines; at 1 MP the seams still see the
// lines they must not cut); only the final blend runs at full resolution.
constexpr double kWorkMegapix = 6.0;
constexpr double kPreviewWorkMegapix = 0.6;
constexpr double kSeamMegapix = 1.0;
// Features per photo at the work scale.
constexpr int kSiftFeatures = 3000;
constexpr float kMatchConf = 0.3f;
// Pairs the alignment trusts (BestOf2NearestMatcher confidence).
constexpr double kConfThresh = 1.0;
// Photos decoded at once while loading (each half-size decode holds ~100 MB).
constexpr int kLoadThreads = 4;
// The files are kept in memory between the loading and the blending pass
// (read once from a network mount) up to this total; past it, they are read
// again. shortcut: a fixed budget, not a share of the machine's RAM; size it
// from the physical memory if 4 GB proves too much (or too little).
constexpr qint64 kFileCacheBudget = qint64(4) << 30;

struct Frame {
  QString path;
  QByteArray bytes;       // the file (RAWs, within the budget)
  cv::Size fullSize;      // the full-resolution decode
  cv::Mat seam16;         // linear BGR at the seam scale
  cv::Mat compose16;      // previews: linear BGR at the compose scale
  ColorInfo color{};
  bool ok = false;
};

double scaleFor(const cv::Size& size, double megapix) {
  const double area = double(size.area());
  return area > 0 ? std::min(1.0, std::sqrt(megapix * 1e6 / area)) : 1.0;
}

cv::Size scaled(const cv::Size& size, double scale) {
  return cv::Size(std::max(1, int(std::lround(size.width * scale))),
                  std::max(1, int(std::lround(size.height * scale))));
}

cv::Mat resizedTo(const cv::Mat& image, const cv::Size& size) {
  if (image.size() == size) return image;
  cv::Mat out;
  cv::resize(image, out, size, 0, 0, cv::INTER_AREA);
  return out;
}

// Display-encoded 8-bit, for the feature finder.
cv::Mat encoded8(const cv::Mat& linear16) {
  cv::Mat f, out;
  linear16.convertTo(f, CV_32FC3, 1.0 / 65535.0);
  cv::pow(f, 1.0 / 2.2, f);
  f.convertTo(out, CV_8UC3, 255.0);
  return out;
}

// Groups of photos linked by trusted matches (union-find); component id per photo.
std::vector<int> components(int n, const std::vector<cv::detail::MatchesInfo>& matches) {
  std::vector<int> parent(n);
  std::iota(parent.begin(), parent.end(), 0);
  std::function<int(int)> find = [&](int x) { return parent[x] == x ? x : parent[x] = find(parent[x]); };
  for (int i = 0; i < n; ++i)
    for (int j = i + 1; j < n; ++j)
      if (matches[size_t(i * n + j)].confidence > kConfThresh) parent[find(i)] = find(j);
  std::vector<int> id(n);
  for (int i = 0; i < n; ++i) id[i] = find(i);
  return id;
}

// The camera's intrinsics with the focal length and principal point scaled.
cv::Mat scaledK(const cv::detail::CameraParams& camera, double factor) {
  cv::detail::CameraParams c = camera;
  c.focal *= factor;
  c.ppx *= factor;
  c.ppy *= factor;
  cv::Mat K;
  c.K().convertTo(K, CV_32F);
  return K;
}

// Multi-band blending as OpenCV's MultiBandBlender (16S image, 32F weights,
// the same padding and alignment), for a GPU too small for the whole
// panorama: each photo's laplacian pyramid builds on the GPU (OpenCL); its
// weight pyramid on a CPU worker (`weightPyramid`), the panorama's pyramids
// stay in system memory.
class PyramidBlender {
 public:
  struct Contribution {
    cv::Point offset;                // in the padded panorama, a multiple of 2^bands
    std::vector<cv::Mat> laplace;    // 16SC3
    std::vector<cv::Mat> weights;    // 32F
  };

  // Geometry only; the panorama's pyramids are allocated on the first add.
  PyramidBlender(const cv::Rect& roi, int bands) : m_final(roi) {
    m_bands = std::min(bands, int(std::ceil(std::log2(double(std::max(roi.width, roi.height))))));
    const int step = 1 << m_bands;
    m_roi = roi;
    m_roi.width += (step - roi.width % step) % step;
    m_roi.height += (step - roi.height % step) % step;
  }

  // The panorama padded to a multiple of 2^bands.
  const cv::Rect& paddedPanorama() const { return m_roi; }

  // The padded area a photo's pyramids cover.
  cv::Rect padded(const cv::Point& tl, const cv::Size& size) const {
    const int step = 1 << m_bands;
    const int gap = 3 * step;
    cv::Point tlNew(std::max(m_roi.x, tl.x - gap), std::max(m_roi.y, tl.y - gap));
    const cv::Point brNew(std::min(m_roi.br().x, tl.x + size.width + gap),
                          std::min(m_roi.br().y, tl.y + size.height + gap));
    tlNew.x = m_roi.x + (((tlNew.x - m_roi.x) >> m_bands) << m_bands);
    tlNew.y = m_roi.y + (((tlNew.y - m_roi.y) >> m_bands) << m_bands);
    int width = brNew.x - tlNew.x, height = brNew.y - tlNew.y;
    width += (step - width % step) % step;
    height += (step - height % step) % step;
    // Keep it inside the panorama.
    tlNew.x -= std::max(tlNew.x + width - m_roi.br().x, 0);
    tlNew.y -= std::max(tlNew.y + height - m_roi.br().y, 0);
    return cv::Rect(tlNew, cv::Size(width, height));
  }

  // The weight pyramid of a photo's (warped, seam-cut) mask, on the CPU.
  std::vector<cv::Mat> weightPyramid(const cv::Mat& mask, const cv::Point& tl) const {
    std::vector<cv::Mat> weights(size_t(m_bands) + 1);
    cv::Mat weight;
    mask.convertTo(weight, CV_32F, 1.0 / 255.0);
    border(weight, tl, weights[0], cv::BORDER_CONSTANT);
    for (int i = 0; i < m_bands; ++i) cv::pyrDown(weights[size_t(i)], weights[size_t(i) + 1]);
    return weights;
  }

  // A photo's laplacian pyramid, built on the GPU (only the 16S levels and one
  // temporary live there: ~20 B/px of the padded area, with the upload).
  // Weighted on the CPU, in `add`.
  Contribution contribution(const cv::Mat& image16S, std::vector<cv::Mat> weights,
                            const cv::Point& tl) const {
    std::vector<cv::UMat> laplace(size_t(m_bands) + 1);
    border(image16S, tl, laplace[0], cv::BORDER_REFLECT);
    for (int i = 0; i < m_bands; ++i) cv::pyrDown(laplace[size_t(i)], laplace[size_t(i) + 1]);
    Contribution c;
    c.offset = padded(tl, image16S.size()).tl() - m_roi.tl();
    c.laplace.resize(size_t(m_bands) + 1);
    c.weights = std::move(weights);
    {
      cv::UMat up;
      for (int i = 0; i < m_bands; ++i) {
        cv::pyrUp(laplace[size_t(i) + 1], up, laplace[size_t(i)].size());
        cv::subtract(laplace[size_t(i)], up, laplace[size_t(i)]);
        laplace[size_t(i)].copyTo(c.laplace[size_t(i)]);
        laplace[size_t(i)].release();
      }
    }
    laplace[size_t(m_bands)].copyTo(c.laplace[size_t(m_bands)]);
    return c;
  }

  void add(const Contribution& c) {
    if (m_laplace.empty()) {
      m_laplace.resize(size_t(m_bands) + 1);
      m_weights.resize(size_t(m_bands) + 1);
      cv::Size size = m_roi.size();
      for (int i = 0; i <= m_bands; ++i) {
        m_laplace[size_t(i)] = cv::Mat::zeros(size, CV_16SC3);
        m_weights[size_t(i)] = cv::Mat::zeros(size, CV_32F);
        size = cv::Size((size.width + 1) / 2, (size.height + 1) / 2);
      }
    }
    for (int i = 0; i <= m_bands; ++i) {
      const cv::Rect r(c.offset.x >> i, c.offset.y >> i, c.laplace[size_t(i)].cols,
                       c.laplace[size_t(i)].rows);
      cv::Mat lap = m_laplace[size_t(i)](r), w = m_weights[size_t(i)](r);
      const cv::Mat& srcLap = c.laplace[size_t(i)];
      const cv::Mat& srcW = c.weights[size_t(i)];
      // As MultiBandBlender's feed: laplacian * weight summed, weights summed.
      cv::parallel_for_(cv::Range(0, r.height), [&](const cv::Range& rows) {
        for (int y = rows.start; y < rows.end; ++y) {
          short* dl = lap.ptr<short>(y);
          float* dw = w.ptr<float>(y);
          const short* sl = srcLap.ptr<short>(y);
          const float* sw = srcW.ptr<float>(y);
          for (int x = 0; x < r.width; ++x) {
            const float k = sw[x];
            if (k == 0.0f) continue;
            for (int ch = 0; ch < 3; ++ch)
              dl[x * 3 + ch] = cv::saturate_cast<short>(dl[x * 3 + ch] + sl[x * 3 + ch] * k);
            dw[x] += k;
          }
        }
      });
    }
  }

  void clear() {
    m_laplace.clear();
    m_weights.clear();
  }

  // The panorama, 16SC3, black where no photo reaches; frees the pyramids.
  cv::Mat blend() {
    if (m_laplace.empty()) return cv::Mat();
    constexpr float kEps = 1e-5f;
    for (int i = 0; i <= m_bands; ++i) {
      cv::Mat& lap = m_laplace[size_t(i)];
      const cv::Mat& w = m_weights[size_t(i)];
      cv::parallel_for_(cv::Range(0, lap.rows), [&](const cv::Range& rows) {
        for (int y = rows.start; y < rows.end; ++y) {
          short* l = lap.ptr<short>(y);
          const float* wr = w.ptr<float>(y);
          for (int x = 0; x < lap.cols; ++x) {
            const float k = 1.0f / (wr[x] + kEps);
            for (int ch = 0; ch < 3; ++ch) l[x * 3 + ch] = cv::saturate_cast<short>(l[x * 3 + ch] * k);
          }
        }
      });
      if (i > 0) m_weights[size_t(i)].release();
    }
    cv::Mat up;
    for (int i = m_bands; i > 0; --i) {
      cv::pyrUp(m_laplace[size_t(i)], up, m_laplace[size_t(i) - 1].size());
      cv::add(up, m_laplace[size_t(i) - 1], m_laplace[size_t(i) - 1]);
      m_laplace[size_t(i)].release();
    }
    const cv::Rect final(0, 0, m_final.width, m_final.height);
    cv::Mat out = m_laplace[0](final);
    out.setTo(cv::Scalar::all(0), m_weights[0](final) <= kEps);
    m_laplace.clear();
    m_weights.clear();
    return out;
  }

 private:
  // `image` (a photo at `tl`) extended to its padded area.
  template <typename In, typename Out>
  void border(const In& image, const cv::Point& tl, Out& out, int type) const {
    const cv::Rect area = padded(tl, image.size());
    cv::copyMakeBorder(image, out, tl.y - area.y, area.br().y - tl.y - image.rows, tl.x - area.x,
                       area.br().x - tl.x - image.cols, type);
  }

  cv::Rect m_final;  // the panorama
  cv::Rect m_roi;    // padded to a multiple of 2^bands
  int m_bands = 0;
  std::vector<cv::Mat> m_laplace;
  std::vector<cv::Mat> m_weights;
};

}  // namespace

QVariantMap Panorama::stitchPhotos(const QStringList& inputFiles, const Options& options) {
  // OpenCL on. OpenCV keeps the switch on the shared context, where a CPU
  // blend of an earlier run turned it off; it only applies once this thread
  // has attached to that context.
  if (cv::ocl::haveOpenCL()) {
    cv::ocl::OpenCLExecutionContext::getCurrent();
    cv::ocl::setUseOpenCL(true);
  }
  QVariantMap result;
  auto stopped = [&result]() {
    result["success"] = false;
    result["cancelled"] = true;
    result["message"] = QStringLiteral("Panorama cancelled");
    return result;
  };
  auto fail = [&result](const QString& message) {
    LogManager::instance()->log("[ Panorama.cpp ] - " + message, PHOTON_ERROR);
    result["success"] = false;
    result["message"] = message;
    return result;
  };
  QElapsedTimer phaseTimer;
  phaseTimer.start();
  auto phaseDone = [&phaseTimer](const char* phase) {
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - %1: %2 ms").arg(QLatin1String(phase)).arg(phaseTimer.restart()),
        PHOTON_INFO);
  };

  if (inputFiles.size() < 2) return fail(QStringLiteral("Select more photos!"));
  LogManager::instance()->log(
      QString("[ Panorama.cpp ] - Stitching %1 photos%2").arg(inputFiles.size())
          .arg(options.previewOnly ? QStringLiteral(" (preview)") : QString()),
      PHOTON_INFO);

  // --- Scales, from the first photo's full size (its header only).
  cv::Size firstSize;
  if (ImageDecoder::isBitmap(inputFiles.first())) {
    const QSize s = QImageReader(inputFiles.first()).size();
    firstSize = cv::Size(s.width(), s.height());
  } else {
    // LibRaw is ~770 KB: on the heap, not on a worker thread's stack (~1 MB on Android).
    const auto probeOwner = std::make_unique<LibRaw>();
    LibRaw& probe = *probeOwner;
    if (probe.open_file(inputFiles.first().toStdString().c_str()) == LIBRAW_SUCCESS) {
      const auto& sizes = probe.imgdata.sizes;
      firstSize = (sizes.flip & 4) ? cv::Size(sizes.height, sizes.width)
                                   : cv::Size(sizes.width, sizes.height);
    }
  }
  if (firstSize.area() <= 0)
    return fail(QString("Cannot read %1").arg(QFileInfo(inputFiles.first()).fileName()));
  const double workScale =
      scaleFor(firstSize, options.previewOnly ? kPreviewWorkMegapix : kWorkMegapix);
  const double seamScale = scaleFor(firstSize, kSeamMegapix);
  const double composeScale =
      options.maxEdge > 0
          ? std::min(1.0, double(options.maxEdge) / std::max(firstSize.width, firstSize.height))
          : 1.0;

  // --- Load: decode, small copies and features, several photos at a time.
  const int count = inputFiles.size();
  std::vector<Frame> loaded(static_cast<size_t>(count));
  std::vector<cv::detail::ImageFeatures> loadedFeatures(static_cast<size_t>(count));
  std::atomic<int> loadedCount{0};
  std::atomic<qint64> cached{0};
  {
    QThreadPool pool;
    pool.setMaxThreadCount(kLoadThreads);
    std::vector<int> indices(static_cast<size_t>(count));
    std::iota(indices.begin(), indices.end(), 0);
    QtConcurrent::blockingMap(&pool, indices, [&](int i) {
      if (cancelled()) return;
      Frame& frame = loaded[size_t(i)];
      frame.path = inputFiles[i];
      QByteArray bytes;
      if (!ImageDecoder::isBitmap(frame.path)) {
        QFile file(frame.path);
        if (file.open(QIODevice::ReadOnly)) bytes = file.readAll();
      }
      cv::Mat half = decodeLinear(frame.path, bytes, true, &frame.color, &frame.fullSize);
      if (!half.empty()) {
        cv::Ptr<cv::Feature2D> finder = cv::SIFT::create(kSiftFeatures);
        const cv::Mat work8 = encoded8(resizedTo(half, scaled(frame.fullSize, workScale)));
        cv::detail::computeImageFeatures(finder, work8, loadedFeatures[size_t(i)]);
        frame.seam16 = resizedTo(half, scaled(frame.fullSize, seamScale));
        if (options.previewOnly)
          frame.compose16 = resizedTo(half, scaled(frame.fullSize, composeScale));
        else if (!bytes.isEmpty() && cached.fetch_add(bytes.size()) + bytes.size() <= kFileCacheBudget)
          frame.bytes = bytes;
        frame.ok = true;
      } else {
        LogManager::instance()->log(
            QString("[ Panorama.cpp ] - Failed to process image %1").arg(frame.path),
            PHOTON_ERROR);
      }
      const int done = ++loadedCount;
      report(options, QStringLiteral("Loading photos (%1/%2)").arg(done).arg(count),
             0.4 * done / count);
    });
  }
  if (cancelled()) return stopped();

  // The photos that decoded, in shooting order.
  std::vector<Frame> frames;
  std::vector<cv::detail::ImageFeatures> features;
  for (int i = 0; i < count; ++i) {
    if (!loaded[size_t(i)].ok) continue;
    features.push_back(loadedFeatures[size_t(i)]);
    features.back().img_idx = int(frames.size());
    frames.push_back(std::move(loaded[size_t(i)]));
  }
  loaded.clear();
  loadedFeatures.clear();
  if (frames.size() < 2) return fail(QStringLiteral("Not enough valid images to stitch"));
  phaseDone("loading and features");

  // --- Matching. Photos are expected in shooting order, each overlapping the
  // next: neighbours are matched first, then the rows (or any other break in
  // the chain) are linked, then the pairs the rough alignment says overlap.
  int n = int(frames.size());
  std::vector<cv::detail::MatchesInfo> matches(size_t(n) * size_t(n));
  std::vector<char> tried(size_t(n) * size_t(n), 0);
  cv::detail::BestOf2NearestMatcher matcher(false, kMatchConf);
  auto matchPairs = [&](const std::vector<std::pair<int, int>>& pairs) {
    if (pairs.empty()) return;
    cv::Mat mask = cv::Mat::zeros(n, n, CV_8U);
    for (const auto& [i, j] : pairs) {
      mask.at<uchar>(std::min(i, j), std::max(i, j)) = 1;
      tried[size_t(i * n + j)] = tried[size_t(j * n + i)] = 1;
    }
    std::vector<cv::detail::MatchesInfo> got;
    matcher(features, got, mask.getUMat(cv::ACCESS_READ));
    for (const auto& [i, j] : pairs) {
      matches[size_t(i * n + j)] = got[size_t(i * n + j)];
      matches[size_t(j * n + i)] = got[size_t(j * n + i)];
    }
    matcher.collectGarbage();
  };

  report(options, QStringLiteral("Matching neighbours"), 0.4);
  {
    std::vector<std::pair<int, int>> pairs;
    for (int i = 0; i < n; ++i)
      for (int d = 1; d <= 2 && i + d < n; ++d) pairs.emplace_back(i, i + d);
    matchPairs(pairs);
  }
  if (cancelled()) return stopped();

  // Breaks in the chain (a row shot again from the same side): link each
  // group with the next one in shooting order, then any groups still apart.
  for (int pass = 0; pass < 2; ++pass) {
    const std::vector<int> id = components(n, matches);
    std::vector<int> roots;
    for (int i = 0; i < n; ++i)
      if (std::find(roots.begin(), roots.end(), id[i]) == roots.end()) roots.push_back(id[i]);
    if (roots.size() < 2) break;
    std::vector<std::pair<int, int>> pairs;
    for (size_t a = 0; a < roots.size(); ++a)
      for (size_t b = a + 1; b < roots.size(); ++b) {
        if (pass == 0 && b != a + 1) continue;
        for (int i = 0; i < n; ++i)
          for (int j = 0; j < n; ++j)
            if (id[i] == roots[a] && id[j] == roots[b] && !tried[size_t(i * n + j)])
              pairs.emplace_back(std::min(i, j), std::max(i, j));
      }
    report(options, QStringLiteral("Linking rows"), 0.42);
    matchPairs(pairs);
    if (cancelled()) return stopped();
  }

  // Photos no match ties to the rest are left out (and named).
  QStringList leftOut;
  {
    std::vector<int> kept =
        cv::detail::leaveBiggestComponent(features, matches, float(kConfThresh));
    if (int(kept.size()) < 2)
      return fail(QStringLiteral("Stitching failed: not enough matching features found."));
    if (int(kept.size()) < n) {
      std::vector<Frame> keptFrames;
      for (int i : kept) keptFrames.push_back(std::move(frames[size_t(i)]));
      for (int i = 0; i < n; ++i)
        if (std::find(kept.begin(), kept.end(), i) == kept.end())
          leftOut << QFileInfo(frames[size_t(i)].path).fileName();
      std::vector<char> keptTried(kept.size() * kept.size(), 0);
      for (size_t a = 0; a < kept.size(); ++a)
        for (size_t b = 0; b < kept.size(); ++b)
          keptTried[a * kept.size() + b] = tried[size_t(kept[a] * n + kept[b])];
      frames = std::move(keptFrames);
      tried = std::move(keptTried);
      n = int(frames.size());
    }
  }
  phaseDone("matching neighbours");

  // --- Rough alignment from those matches.
  report(options, QStringLiteral("Aligning"), 0.45);
  std::vector<cv::detail::CameraParams> cameras;
  if (!cv::detail::HomographyBasedEstimator()(features, matches, cameras))
    return fail(QStringLiteral("Stitching failed: failed to align the images."));
  for (auto& camera : cameras) camera.R.convertTo(camera.R, CV_32F);
  auto adjust = [&](int iterations) {
    cv::Ptr<cv::detail::BundleAdjusterBase> adjuster = cv::makePtr<cv::detail::BundleAdjusterRay>();
    adjuster->setConfThresh(kConfThresh);
    adjuster->setTermCriteria(
        cv::TermCriteria(cv::TermCriteria::COUNT + cv::TermCriteria::EPS, iterations, 1e-6));
    return (*adjuster)(features, matches, cameras);
  };
  if (!adjust(100))
    return fail(QStringLiteral("Stitching failed: failed to optimize camera parameters."));
  if (cancelled()) return stopped();
  phaseDone("rough alignment");

  // --- The other overlapping pairs: photos whose views (half diagonal field
  // of view each) reach each other.
  report(options, QStringLiteral("Matching overlaps"), 0.5);
  {
    std::vector<cv::Vec3d> axis(static_cast<size_t>(n));
    std::vector<double> reach(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
      cv::Mat R;
      cameras[size_t(i)].R.convertTo(R, CV_64F);
      axis[size_t(i)] = cv::Vec3d(R.at<double>(0, 2), R.at<double>(1, 2), R.at<double>(2, 2));
      const cv::Size work = scaled(frames[size_t(i)].fullSize, workScale);
      reach[size_t(i)] = std::atan(std::hypot(work.width, work.height) / 2.0 /
                                   std::max(1.0, cameras[size_t(i)].focal));
    }
    std::vector<std::pair<int, int>> pairs;
    for (int i = 0; i < n; ++i)
      for (int j = i + 1; j < n; ++j) {
        if (tried[size_t(i * n + j)]) continue;
        const double angle =
            std::acos(std::clamp(axis[size_t(i)].dot(axis[size_t(j)]) /
                                     (cv::norm(axis[size_t(i)]) * cv::norm(axis[size_t(j)])),
                                 -1.0, 1.0));
        if (angle < reach[size_t(i)] + reach[size_t(j)]) pairs.emplace_back(i, j);
      }
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - %1 more overlapping pairs to match").arg(pairs.size()),
        PHOTON_DEBUG);
    matchPairs(pairs);
  }
  if (cancelled()) return stopped();
  phaseDone("matching overlaps");

  // --- Refined alignment with every overlap, then again without the pairs
  // that disagree with it: a few weak, false pairs (repeated structure such
  // as windows, ~20 matches just over the confidence threshold) pull the whole
  // alignment off by tens of pixels, which shows on straight lines. A pair
  // is dropped when its matches miss by more than 3x the typical pair (and
  // 8 px at full resolution), unless a photo would lose its last link. Every
  // pass judges all the pairs again, dropped ones too: a false pair also
  // throws its photos' true pairs off (one at 5600 px put a photo's
  // 1300-match pairs at 30 px), and those come back once it is gone.
  // How far a pair's inlier matches land from each other under the cameras,
  // RMS in full-resolution pixels.
  auto pairError = [&](int i, int j) {
    const cv::detail::MatchesInfo& m = matches[size_t(i * n + j)];
    cv::Mat Ki, Kj, Ri, Rj;
    cameras[size_t(i)].K().convertTo(Ki, CV_64F);
    cameras[size_t(j)].K().convertTo(Kj, CV_64F);
    cameras[size_t(i)].R.convertTo(Ri, CV_64F);
    cameras[size_t(j)].R.convertTo(Rj, CV_64F);
    const cv::Matx33d H(cv::Mat(Kj * Rj.t() * Ri * Ki.inv()));
    double sum = 0;
    int count = 0;
    for (size_t k = 0; k < m.matches.size(); ++k) {
      if (!m.inliers_mask[k]) continue;
      const cv::Point2f a = features[size_t(i)].keypoints[size_t(m.matches[k].queryIdx)].pt;
      const cv::Point2f b = features[size_t(j)].keypoints[size_t(m.matches[k].trainIdx)].pt;
      const cv::Vec3d p = H * cv::Vec3d(a.x, a.y, 1.0);
      const double e = std::hypot(p[0] / p[2] - b.x, p[1] / p[2] - b.y) / workScale;
      sum += e * e;
      ++count;
    }
    return count ? std::sqrt(sum / count) : 0.0;
  };
  report(options, QStringLiteral("Refining alignment"), 0.6);
  std::vector<double> linked(static_cast<size_t>(n * n));  // the confidences before any drop
  for (size_t k = 0; k < linked.size(); ++k) linked[k] = matches[k].confidence;
  std::vector<std::pair<int, int>> droppedPairs;
  for (int round = 0;; ++round) {
    if (!adjust(200))
      return fail(QStringLiteral("Stitching failed: failed to optimize camera parameters."));
    if (cancelled()) return stopped();
    if (round == 3) break;
    std::vector<std::tuple<double, int, int>> pairs;  // error, i, j
    for (int i = 0; i < n; ++i)
      for (int j = i + 1; j < n; ++j)
        if (linked[size_t(i * n + j)] > kConfThresh)
          pairs.emplace_back(pairError(i, j), i, j);
    if (pairs.size() < 2) break;
    for (size_t k = 0; k < linked.size(); ++k) matches[k].confidence = linked[k];
    std::vector<double> errs;
    for (const auto& pair : pairs) errs.push_back(std::get<0>(pair));
    std::nth_element(errs.begin(), errs.begin() + errs.size() / 2, errs.end());
    const double limit = std::max(3.0 * errs[errs.size() / 2], 8.0);
    std::sort(pairs.rbegin(), pairs.rend());  // worst first
    std::vector<std::pair<int, int>> dropping;
    for (const auto& [error, i, j] : pairs) {
      if (error <= limit) break;
      const double confidence = matches[size_t(i * n + j)].confidence;
      matches[size_t(i * n + j)].confidence = matches[size_t(j * n + i)].confidence = 0;
      const std::vector<int> id = components(n, matches);
      if (std::all_of(id.begin(), id.end(), [&](int c) { return c == id[0]; })) {
        dropping.emplace_back(i, j);
        LogManager::instance()->log(
            QString("[ Panorama.cpp ] - Dropped pair %1-%2: %3 px off (typical %4 px)")
                .arg(QFileInfo(frames[size_t(i)].path).fileName(),
                     QFileInfo(frames[size_t(j)].path).fileName())
                .arg(error, 0, 'f', 1).arg(errs[errs.size() / 2], 0, 'f', 1),
            PHOTON_DEBUG);
      } else {
        matches[size_t(i * n + j)].confidence = matches[size_t(j * n + i)].confidence = confidence;
      }
    }
    std::sort(dropping.begin(), dropping.end());
    if (dropping == droppedPairs) break;  // the cameras already fit this set
    droppedPairs = std::move(dropping);
  }
  phaseDone("refined alignment");

  // How well the photos line up, in the log.
  {
    double sum = 0, worst = 0;
    int pairs = 0;
    for (int i = 0; i < n; ++i)
      for (int j = i + 1; j < n; ++j)
        if (matches[size_t(i * n + j)].confidence > kConfThresh) {
          const double e = pairError(i, j);
          sum += e * e;
          worst = std::max(worst, e);
          ++pairs;
        }
    if (pairs)
      LogManager::instance()->log(
          QString("[ Panorama.cpp ] - Alignment error: %1 px RMS over %2 pairs, worst pair %3 px (full resolution)")
              .arg(std::sqrt(sum / pairs), 0, 'f', 2).arg(pairs).arg(worst, 0, 'f', 2),
          PHOTON_INFO);
  }

  std::vector<double> focals;
  for (const auto& camera : cameras) focals.push_back(camera.focal);
  std::sort(focals.begin(), focals.end());
  const double warpedScale = focals[focals.size() / 2];  // the median, at work scale
  cv::Ptr<cv::WarperCreator> warperCreator = cv::makePtr<cv::CylindricalWarper>();

  // --- Seams and exposure gains at the seam scale.
  report(options, QStringLiteral("Finding seams"), 0.65);
  const double seamAspect = seamScale / workScale;
  std::vector<cv::Point> seamCorners(static_cast<size_t>(n));
  std::vector<cv::UMat> seamMasks(static_cast<size_t>(n));
  std::vector<cv::UMat> seamImages8(static_cast<size_t>(n));
  std::vector<cv::UMat> seamEncoded8(static_cast<size_t>(n));
  {
    cv::Ptr<cv::detail::RotationWarper> warper =
        warperCreator->create(float(warpedScale * seamAspect));
    for (int i = 0; i < n; ++i) {
      const cv::Mat K = scaledK(cameras[size_t(i)], seamAspect);
      const cv::Mat image = resizedTo(frames[size_t(i)].seam16,
                                      scaled(frames[size_t(i)].fullSize, seamScale));
      cv::Mat warped, warped8, mask;
      seamCorners[size_t(i)] =
          warper->warp(image, K, cameras[size_t(i)].R, cv::INTER_LINEAR, cv::BORDER_REFLECT, warped);
      warper->warp(cv::Mat(image.size(), CV_8U, cv::Scalar(255)), K, cameras[size_t(i)].R,
                   cv::INTER_NEAREST, cv::BORDER_CONSTANT, mask);
      warped.convertTo(warped8, CV_8U, 255.0 / 65535.0);  // linear, for the gains
      seamImages8[size_t(i)] = warped8.getUMat(cv::ACCESS_READ).clone();
      seamEncoded8[size_t(i)] = encoded8(warped).getUMat(cv::ACCESS_READ).clone();  // as seen
      seamMasks[size_t(i)] = mask.getUMat(cv::ACCESS_READ).clone();
      frames[size_t(i)].seam16.release();
    }
  }
  cv::Ptr<cv::detail::ExposureCompensator> compensator;
  if (options.compensateExposure) {
    compensator = cv::makePtr<cv::detail::GainCompensator>();
    compensator->feed(seamCorners, seamImages8, seamMasks);
  }
  seamImages8.clear();
  // Seams where the photos agree (colour and gradient, dynamic programming):
  // a rotation-only alignment cannot fit near and far things at once
  // (parallax: the camera moves a few cm between rows), so near walls and
  // windows differ between photos by ~20 px however well the rest lines up.
  // Geometric (Voronoi) seams cut straight through them; OpenCV's graph cut
  // still broke a downpipe and took 20x longer (2 min for 21 photos).
  cv::makePtr<cv::detail::DpSeamFinder>(cv::detail::DpSeamFinder::COLOR_GRAD)
      ->find(seamEncoded8, seamCorners, seamMasks);
  seamEncoded8.clear();
  if (cancelled()) return stopped();
  phaseDone("seams");

  // --- Blend at the compose scale (multi-band): photos are prepared on
  // worker threads and fed in order.
  const double composeAspect = composeScale / workScale;
  cv::Ptr<cv::detail::RotationWarper> warper =
      warperCreator->create(float(warpedScale * composeAspect));
  std::vector<cv::Point> corners(static_cast<size_t>(n));
  std::vector<cv::Size> sizes(static_cast<size_t>(n));
  std::vector<cv::Size> composeSizes(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) {
    composeSizes[size_t(i)] = scaled(frames[size_t(i)].fullSize, composeScale);
    const cv::Rect roi = warper->warpRoi(composeSizes[size_t(i)],
                                         scaledK(cameras[size_t(i)], composeAspect),
                                         cameras[size_t(i)].R);
    corners[size_t(i)] = roi.tl();
    sizes[size_t(i)] = roi.size();
  }
  const cv::Rect dstRoi = cv::detail::resultRoi(corners, sizes);
  const int blendWidth = std::max(2, std::min(dstRoi.width, dstRoi.height) / 8);
  const int numBands =
      int(std::ceil(std::log(double(blendWidth)) / std::log(2.0)));
  LogManager::instance()->log(
      QString("[ Panorama.cpp ] - Blending %1 photos into %2x%3, %4 bands")
          .arg(n).arg(dstRoi.width).arg(dstRoi.height).arg(numBands),
      PHOTON_INFO);
  // Three ways to the same multi-band blend:
  // - OpenCV's MultiBandBlender on OpenCL, when the whole panorama's pyramid
  //   fits the GPU: its largest buffer (16S BGR, 6 B/px of the padded
  //   panorama) within the allocation limit, the pyramid (16S + 32F, 4/3 for
  //   the levels: ~14 B/px) plus one photo's working copies (~30 B/px of its
  //   padded area) within half its memory. The fastest.
  // - Else, when one photo's laplacian fits (~24 B/px): PyramidBlender, that
  //   on the GPU, the rest in system memory. A 4 GB GTX 1650 caps one buffer
  //   at 933 MB; a 184 MP panorama needs 1.1 GB.
  // - Else OpenCV's blender on the CPU.
  // The budgets are generous on purpose: OpenCL cannot say how much memory is
  // free, and when an allocation fails OpenCV can abort the whole process
  // while unwinding (seen: OpenCLAllocator::deallocate throwing), which the
  // retry below cannot catch.
  enum class BlendOn { Gpu, GpuPhotos, Cpu };
  PyramidBlender hybrid(dstRoi, numBands);
  BlendOn blendOn = BlendOn::Cpu;
  {
    double largest = 0;
    for (int i = 0; i < n; ++i)
      largest = std::max(largest, double(hybrid.padded(corners[size_t(i)], sizes[size_t(i)]).area()));
    const double panorama = double(hybrid.paddedPanorama().area());
    if (cv::ocl::haveOpenCL() && cv::ocl::useOpenCL()) {
      const cv::ocl::Device& device = cv::ocl::Device::getDefault();
      const double maxBuffer = 0.9 * double(device.maxMemAllocSize());
      const double memory = 0.5 * double(device.globalMemSize());
      if (panorama * 6.0 <= maxBuffer && panorama * 14.0 + largest * 30.0 <= memory)
        blendOn = BlendOn::Gpu;
      else if (largest * 6.0 <= maxBuffer && largest * 24.0 <= memory)
        blendOn = BlendOn::GpuPhotos;
    }
    // Shared switch (see the start); the next run turns it back on.
    if (blendOn == BlendOn::Cpu) cv::ocl::setUseOpenCL(false);
    LogManager::instance()->log(
        QString("[ Panorama.cpp ] - Blending on %1 (panorama %2 MP, largest photo %3 MP padded)")
            .arg(blendOn == BlendOn::Gpu         ? QStringLiteral("the GPU")
                 : blendOn == BlendOn::GpuPhotos ? QStringLiteral("the GPU per photo, summed in RAM")
                                                 : QStringLiteral("the CPU"))
            .arg(qint64(panorama / 1e6)).arg(qint64(largest / 1e6)),
        PHOTON_INFO);
  }
  // The seams in system memory: the workers read them, and the GPU (OpenCL)
  // is used from this thread only.
  std::vector<cv::Mat> seams(static_cast<size_t>(n));
  for (int i = 0; i < n; ++i) seams[size_t(i)] = seamMasks[size_t(i)].getMat(cv::ACCESS_READ).clone();
  seamMasks.clear();

  // A photo ready for the blend: decoded, warped, gain applied, cut to its
  // seam, as 16S (and its weight pyramid for PyramidBlender). Independent per
  // photo, so it runs ahead on several threads (a warper each: it keeps state
  // between calls). Mats only: CPU.
  constexpr float kBlendScale = 2.0f;  // 16U -> 16S without overflow
  struct Prepared {
    cv::Mat image16S;
    cv::Mat mask;
    std::vector<cv::Mat> weights;
  };
  auto prepare = [&](int i) -> Prepared {
    Frame& frame = frames[size_t(i)];
    cv::Mat image;
    if (options.previewOnly) {
      image = resizedTo(frame.compose16, composeSizes[size_t(i)]);  // kept for a retry
    } else {
      cv::Mat full = decodeLinear(frame.path, frame.bytes, false, nullptr, nullptr);
      frame.bytes.clear();  // a retry reads the file again
      if (!full.empty()) image = resizedTo(full, composeSizes[size_t(i)]);
    }
    if (image.empty() || cancelled()) return {};

    cv::Ptr<cv::detail::RotationWarper> photoWarper =
        warperCreator->create(float(warpedScale * composeAspect));
    const cv::Mat K = scaledK(cameras[size_t(i)], composeAspect);
    cv::Mat warped, mask;
    photoWarper->warp(image, K, cameras[size_t(i)].R, cv::INTER_LINEAR, cv::BORDER_REFLECT, warped);
    photoWarper->warp(cv::Mat(image.size(), CV_8U, cv::Scalar(255)), K, cameras[size_t(i)].R,
                      cv::INTER_NEAREST, cv::BORDER_CONSTANT, mask);
    image.release();
    if (compensator) compensator->apply(i, corners[size_t(i)], warped, mask);

    // The seam, found at the seam scale, on this photo's mask.
    cv::Mat seam, dilated;
    cv::dilate(seams[size_t(i)], dilated, cv::Mat());
    cv::resize(dilated, seam, mask.size(), 0, 0, cv::INTER_LINEAR_EXACT);
    Prepared prepared;
    prepared.mask = seam & mask;
    warped.convertTo(prepared.image16S, CV_16SC3, 1.0 / kBlendScale);
    if (blendOn == BlendOn::GpuPhotos)
      prepared.weights = hybrid.weightPyramid(prepared.mask, corners[size_t(i)]);
    return prepared;
  };

  // A GPU blend can still fail (other programs share its memory, and OpenCL
  // cannot say how much is free): it is redone on the CPU.
  cv::Mat blended16S;
  for (;;) {
    cv::Ptr<cv::detail::Blender> blender;
    try {
      if (blendOn != BlendOn::GpuPhotos) {
        blender = cv::makePtr<cv::detail::MultiBandBlender>(false, numBands);
        blender->prepare(corners, sizes);
      }
      // Up to kLoadThreads photos prepare ahead (~0.3 GB each at 24 MP, ~1 GB
      // with a weight pyramid).
      QThreadPool preparePool;
      preparePool.setMaxThreadCount(kLoadThreads);
      std::deque<QFuture<Prepared>> ahead;
      int queued = 0;
      auto fillAhead = [&]() {
        while (queued < n && int(ahead.size()) < kLoadThreads)
          ahead.push_back(QtConcurrent::run(&preparePool, prepare, queued++));
      };
      fillAhead();
      for (int i = 0; i < n; ++i) {
        Prepared prepared = ahead.front().result();
        ahead.pop_front();
        if (cancelled()) {
          for (auto& future : ahead) future.waitForFinished();
          return stopped();
        }
        fillAhead();
        report(options, QStringLiteral("Blending (%1/%2)").arg(i + 1).arg(n),
               0.7 + 0.25 * i / n);
        if (prepared.image16S.empty()) {
          for (auto& future : ahead) future.waitForFinished();
          return fail(QString("Cannot decode %1").arg(QFileInfo(frames[size_t(i)].path).fileName()));
        }
        if (blendOn == BlendOn::GpuPhotos)
          hybrid.add(hybrid.contribution(prepared.image16S, std::move(prepared.weights),
                                         corners[size_t(i)]));
        else
          blender->feed(prepared.image16S, prepared.mask, corners[size_t(i)]);
        // OpenCL reads the photo from its memory asynchronously: wait before
        // `prepared` is freed (without it, sporadic corrupt blends).
        if (blendOn != BlendOn::Cpu) cv::ocl::finish();
      }
      if (cancelled()) return stopped();
      if (blendOn == BlendOn::GpuPhotos) {
        blended16S = hybrid.blend();
      } else {
        cv::Mat blendedMask;
        blender->blend(blended16S, blendedMask);
      }
      break;
    } catch (const cv::Exception& e) {
      if (blendOn == BlendOn::Cpu) throw;
      LogManager::instance()->log(
          QString("[ Panorama.cpp ] - GPU blend failed (%1), blending on the CPU")
              .arg(QString::fromStdString(e.msg)),
          PHOTON_WARNING);
      hybrid.clear();
      blendOn = BlendOn::Cpu;
      cv::ocl::setUseOpenCL(false);
    }
  }
  if (blended16S.empty()) return fail(QStringLiteral("Stitching failed during blending!"));
  phaseDone("blending");

  const int width = blended16S.cols, height = blended16S.rows;
  // A row of the result as 16-bit RGB (the blend is BGR at half scale).
  auto rgbRow = [&blended16S](int y, uint16_t* out) {
    const int16_t* in = blended16S.ptr<int16_t>(y);
    for (int x = 0; x < blended16S.cols; ++x)
      for (int c = 0; c < 3; ++c)
        out[x * 3 + c] = cv::saturate_cast<uint16_t>(in[x * 3 + (2 - c)] * int(kBlendScale));
  };
  // Display-encoded 8-bit RGB of the result, at most `maxEdge` px.
  auto encodedSmall = [&](int maxEdge) {
    const double k = std::min(1.0, double(maxEdge) / std::max(width, height));
    cv::Mat small16S, f, out8, rgb8;
    cv::resize(blended16S, small16S, cv::Size(), k, k, cv::INTER_AREA);
    small16S.convertTo(f, CV_32FC3, kBlendScale / 65535.0);
    cv::max(f, 0.0, f);
    cv::pow(f, 1.0 / 2.2, f);
    f.convertTo(out8, CV_8UC3, 255.0);
    cv::cvtColor(out8, rgb8, cv::COLOR_BGR2RGB);
    return rgb8;
  };

  if (options.previewOnly) {
    report(options, QStringLiteral("Saving"), 0.95);
    const cv::Mat preview8 = encodedSmall(std::max(width, height));
    const QImage previewImage = QImage(preview8.data, preview8.cols, preview8.rows,
                                       int(preview8.step), QImage::Format_RGB888).copy();
    if (!previewImage.save(options.previewPath, "PNG"))
      return fail(QStringLiteral("Could not write the preview."));
    result["success"] = true;
    result["filename"] = options.previewPath;
    result["width"] = width;
    result["height"] = height;
    if (!leftOut.isEmpty())
      result["message"] = QString("%1 photos could not be placed and were left out: %2")
                              .arg(leftOut.size()).arg(leftOut.join(", "));
    return result;
  }

  // --- The DNG: a thumbnail, then the full image written row by row.
  report(options, QStringLiteral("Saving"), 0.95);
  const QFileInfo firstFrame(inputFiles[0]);
  const QString filename = QDir::toNativeSeparators(photon::files::freePath(
      firstFrame.absolutePath(), firstFrame.completeBaseName(), QStringLiteral("pano.dng")));
  LogManager::instance()->log(
      QString("[ Panorama.cpp ] - Saving panorama to %1").arg(filename), PHOTON_INFO);

  const cv::Mat thumbnail8 = encodedSmall(256);
  TIFF* out = TIFFOpen(filename.toStdString().c_str(), "w");
  if (!out) return fail(QStringLiteral("Could not open file for writing."));

  TIFFSetField(out, TIFFTAG_MAKE,              "Photon");
  TIFFSetField(out, TIFFTAG_MODEL,             "Panorama Engine");
  TIFFSetField(out, TIFFTAG_UNIQUECAMERAMODEL, "Photon Panorama Engine");
  static const uint8_t dng_ver[] = {1, 4, 0, 0};
  TIFFSetField(out, TIFFTAG_DNGVERSION,         dng_ver);
  TIFFSetField(out, TIFFTAG_DNGBACKWARDVERSION, dng_ver);

  // Uncompressed thumbnail: with TIFF-JPEG the DQT/DHT live in the JPEGTables
  // tag and thumbnail extractors (LibRaw/Qt) cannot decode the bare stream.
  TIFFSetField(out, TIFFTAG_SUBFILETYPE,     FILETYPE_REDUCEDIMAGE);
  TIFFSetField(out, TIFFTAG_IMAGEWIDTH,      thumbnail8.cols);
  TIFFSetField(out, TIFFTAG_IMAGELENGTH,     thumbnail8.rows);
  TIFFSetField(out, TIFFTAG_BITSPERSAMPLE,   8);
  TIFFSetField(out, TIFFTAG_SAMPLESPERPIXEL, 3);
  TIFFSetField(out, TIFFTAG_PHOTOMETRIC,     PHOTOMETRIC_RGB);
  TIFFSetField(out, TIFFTAG_COMPRESSION,     COMPRESSION_NONE);
  TIFFSetField(out, TIFFTAG_PLANARCONFIG,    PLANARCONFIG_CONTIG);
  TIFFSetField(out, TIFFTAG_ORIENTATION,     ORIENTATION_TOPLEFT);
  TIFFSetField(out, TIFFTAG_ROWSPERSTRIP,    thumbnail8.rows);
  for (int row = 0; row < thumbnail8.rows; row++)
    TIFFWriteScanline(out, const_cast<uchar*>(thumbnail8.ptr<uchar>(row)), row, 0);
  TIFFWriteDirectory(out);

  TIFFSetField(out, TIFFTAG_SUBFILETYPE,     0);
  TIFFSetField(out, TIFFTAG_IMAGEWIDTH,      width);
  TIFFSetField(out, TIFFTAG_IMAGELENGTH,     height);
  TIFFSetField(out, TIFFTAG_SAMPLESPERPIXEL, 3);
  TIFFSetField(out, TIFFTAG_BITSPERSAMPLE,   16);
  TIFFSetField(out, TIFFTAG_ORIENTATION,     ORIENTATION_TOPLEFT);
  TIFFSetField(out, TIFFTAG_PLANARCONFIG,    PLANARCONFIG_CONTIG);
  TIFFSetField(out, TIFFTAG_PHOTOMETRIC,     34892); // LINEARRAW
  TIFFSetField(out, TIFFTAG_SAMPLEFORMAT,    SAMPLEFORMAT_UINT);
  TIFFSetField(out, TIFFTAG_ROWSPERSTRIP,    TIFFDefaultStripSize(out, 0));
  uint32_t whiteLevel[3] = {65535, 65535, 65535};
  TIFFSetField(out, TIFFTAG_WHITELEVEL,             3, whiteLevel);
  TIFFSetField(out, TIFFTAG_COLORMATRIX1,           9, frames.front().color.matrix);
  TIFFSetField(out, TIFFTAG_ASSHOTNEUTRAL,          3, frames.front().color.asShotNeutral);
  TIFFSetField(out, TIFFTAG_CALIBRATIONILLUMINANT1, 23);

  std::vector<uint16_t> row(size_t(width) * 3);
  for (int y = 0; y < height; y++) {
    if (y % 256 == 0) {
      if (cancelled()) {
        TIFFClose(out);
        QFile::remove(filename);  // no half-written panorama
        return stopped();
      }
      report(options, QStringLiteral("Saving"), 0.95 + 0.05 * y / height);
    }
    rgbRow(y, row.data());
    if (TIFFWriteScanline(out, row.data(), y, 0) < 0) {
      TIFFClose(out);
      QFile::remove(filename);
      return fail(QStringLiteral("Error writing scanline to DNG."));
    }
  }
  TIFFClose(out);
  phaseDone("saving");

  LogManager::instance()->log(
      "[ Panorama.cpp ] - Panorama stitching completed successfully", PHOTON_INFO);
  result["success"] = true;
  result["message"] = "Success! DNG saved to " + filename +
                      (leftOut.isEmpty() ? QString()
                                         : QString(". %1 photos could not be placed and were left out: %2")
                                               .arg(leftOut.size()).arg(leftOut.join(", ")));
  result["filename"] = filename;
  result["width"] = width;
  result["height"] = height;
  return result;
}
