#include "AiSegmenter.h"
#include "../platform/Background.h"
#include "DeviceMemory.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QThread>
#include <QtConcurrent/QtConcurrent>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <mutex>
#include <numeric>

#include "../managers/LogManager.h"
#include "AiDenoiser.h"
#include "ColorSpace.h"
#include "PhotoId.h"
#include "RawDecode.h"

#ifdef PHOTON_HAS_AI_DENOISE
#include <gpu.h>
#include <layer.h>
#include <net.h>
#ifdef PHOTON_COREML
#include "CoreMLModel.h"
#endif
#endif

namespace photon::ai::segment {

namespace {

void log(const QString& msg, LogLevel level = PHOTON_INFO) {
  LogManager::instance()->log(QStringLiteral("[ AiSegmenter.cpp ] - ") + msg,
                              level);
}

// Model files (see cmake/AiMaskModels.cmake).
// Subject: ISNet (1024 px), or U2-Net-P (320 px, a few MB of weights, a
// tenth of the memory) on devices with less than 4 GB.
struct SubjectModel {
  const char* files[2];
  int size;           // square input
  float mean[3];      // rembg's normalization: v / max(v), then (v - mean) / std
  float stdv[3];
  bool minMaxOutput;  // the output is stretched to 0..1 (U2-Net)
};
const SubjectModel kIsnet{{"isnet_general_use.ncnn.param", "isnet_general_use.ncnn.bin"},
                          1024, {0.5f, 0.5f, 0.5f}, {1.0f, 1.0f, 1.0f}, false};
const SubjectModel kU2netp{{"u2netp.ncnn.param", "u2netp.ncnn.bin"},
                           320, {0.485f, 0.456f, 0.406f}, {0.229f, 0.224f, 0.225f}, true};
const char* const kEncoderFiles[2] = {"efficientvit_sam_l0_encoder.ncnn.param",
                                      "efficientvit_sam_l0_encoder.ncnn.bin"};
const char* const kDecoderFiles[2] = {"efficientvit_sam_l0_decoder.ncnn.param",
                                      "efficientvit_sam_l0_decoder.ncnn.bin"};

constexpr int kSamEncoderSize =
    512;  // EfficientViT-SAM-L0 input (long side, padded)
constexpr int kSamPromptSize = 1024;  // SAM prompt space (long side)
constexpr int kSamLowRes =
    256;  // decoder mask grid over the padded prompt space
constexpr int kSamPoints = 16;  // static prompt length (padded with label -1)
// SAM's cut is logit 0; a steeper sigmoid than the plain one keeps the edge
// soft (about one low-resolution cell) without a haze over the background
// (plain: ~0.09 at the typical background logit of -2.3).
constexpr float kSamLogitGain = 3.0f;
// The decoder blobs read directly: the four masks and their predicted IoU,
// before the graph's own best-mask pick (ArgMax + Gather, not in ncnn).
// Fixed by the pinned conversion (cmake/AiMaskModels.cmake checks its hash).
const char* const kDecoderMasksBlob = "268";
const char* const kDecoderIouBlob = "271";

QString findModelFile(const char* name) {
  for (const QString& d : photon::ai::modelSearchDirs()) {
    const QString f = QDir(d).filePath(QLatin1String(name));
    if (QFileInfo::exists(f)) return f;
  }
  return QString();
}

bool pairPresent(const char* const files[2]) {
  return !findModelFile(files[0]).isEmpty() && !findModelFile(files[1]).isEmpty();
}

// The small model when the device is short of memory and it is installed.
const SubjectModel& subjectModel() {
  static const bool small = photon::lowMemoryDevice() && pairPresent(kU2netp.files);
  return small ? kU2netp : kIsnet;
}

bool filesPresent(Kind kind) {
  if (kind == Kind::Subject) return pairPresent(subjectModel().files);
  return !findModelFile(kEncoderFiles[0]).isEmpty() &&
         !findModelFile(kEncoderFiles[1]).isEmpty() &&
         !findModelFile(kDecoderFiles[0]).isEmpty() &&
         !findModelFile(kDecoderFiles[1]).isEmpty();
}

// Identity of a model's files without loading them: the param text and the
// weights' size.
QString modelId(Kind kind) {
  static std::mutex mutex;
  static QString ids[2];
  std::lock_guard<std::mutex> lock(mutex);
  QString& id = ids[kind == Kind::Subject ? 0 : 1];
  if (!id.isEmpty()) return id;
  QCryptographicHash h(QCryptographicHash::Sha256);
  const std::vector<const char* const*> files =
      kind == Kind::Subject
          ? std::vector<const char* const*>{subjectModel().files}
          : std::vector<const char* const*>{kEncoderFiles, kDecoderFiles};
  for (const char* const* pair : files) {
    QFile p(findModelFile(pair[0]));
    if (!p.open(QIODevice::ReadOnly)) return QString();
    h.addData(p.readAll());
    h.addData(QByteArray::number(QFileInfo(findModelFile(pair[1])).size()));
  }
  id = QString::fromLatin1(h.result().toHex().left(16));
  return id;
}

// Identity of a model input's pixels (the SAM embedding cache).
QByteArray inputHash(const QImage& input) {
  QCryptographicHash h(QCryptographicHash::Md5);
  h.addData(QByteArray::number(input.width()) + 'x' +
            QByteArray::number(input.height()));
  for (int y = 0; y < input.height(); ++y)
    h.addData(
        QByteArrayView(reinterpret_cast<const char*>(input.constScanLine(y)),
                       qsizetype(input.width()) * 3));
  return h.result().toHex();
}

float sampleBilinear(const float* f, int w, int h, double x, double y) {
  x = std::clamp(x, 0.0, double(w - 1));
  y = std::clamp(y, 0.0, double(h - 1));
  const int x0 = int(x), y0 = int(y);
  const int x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
  const float tx = float(x - x0), ty = float(y - y0);
  const float top =
      f[size_t(y0) * w + x0] * (1 - tx) + f[size_t(y0) * w + x1] * tx;
  const float bot =
      f[size_t(y1) * w + x0] * (1 - tx) + f[size_t(y1) * w + x1] * tx;
  return top * (1 - ty) + bot * ty;
}

#ifdef PHOTON_HAS_AI_DENOISE

// --- Decoder layers ncnn lacks (pnnx keeps them as torch ops) ---------------
// The prompt encoder's label tests: x == other (cmake writes `other` as param
// 0), logical not, and the bool -> float casts. Tiny tensors, CPU only.
class TorchEq : public ncnn::Layer {
 public:
  TorchEq() { one_blob_only = true; }
  int load_param(const ncnn::ParamDict& pd) override {
    m_other = pd.get(0, 0.0f);
    return 0;
  }
  int forward(const ncnn::Mat& bottom, ncnn::Mat& top,
              const ncnn::Option& opt) const override {
    top.create_like(bottom, opt.blob_allocator);
    if (top.empty()) return -100;
    for (int q = 0; q < bottom.c; ++q) {
      const float* in = bottom.channel(q);
      float* out = top.channel(q);
      const int n = bottom.w * bottom.h * bottom.d;
      for (int i = 0; i < n; ++i) out[i] = in[i] == m_other ? 1.0f : 0.0f;
    }
    return 0;
  }

 private:
  float m_other = 0.0f;
};

class TorchLogicalNot : public ncnn::Layer {
 public:
  TorchLogicalNot() { one_blob_only = true; }
  int forward(const ncnn::Mat& bottom, ncnn::Mat& top,
              const ncnn::Option& opt) const override {
    top.create_like(bottom, opt.blob_allocator);
    if (top.empty()) return -100;
    for (int q = 0; q < bottom.c; ++q) {
      const float* in = bottom.channel(q);
      float* out = top.channel(q);
      const int n = bottom.w * bottom.h * bottom.d;
      for (int i = 0; i < n; ++i) out[i] = in[i] != 0.0f ? 0.0f : 1.0f;
    }
    return 0;
  }
};

class TensorTo : public ncnn::Layer {  // dtype cast: already float
 public:
  TensorTo() {
    one_blob_only = true;
    support_inplace = true;
  }
  int forward_inplace(ncnn::Mat&, const ncnn::Option&) const override {
    return 0;
  }
};

// The graph's best-mask pick (ArgMax, Gather; not built in ncnn): never
// extracted, the C++ picks the best mask from the IoU blob.
class NotRun : public ncnn::Layer {
 public:
  int forward(const std::vector<ncnn::Mat>&, std::vector<ncnn::Mat>&,
              const ncnn::Option&) const override {
    return -1;
  }
};

DEFINE_LAYER_CREATOR(TorchEq)
DEFINE_LAYER_CREATOR(TorchLogicalNot)
DEFINE_LAYER_CREATOR(TensorTo)
DEFINE_LAYER_CREATOR(NotRun)

// One model on the CPU and, when the shared GPU is usable, on it too.
struct ModelNets {
  bool fp16Storage = true;  // GPU storage (the SAM encoder overflows fp16)
  QByteArray param;
  QByteArray bin;
  std::unique_ptr<ncnn::Net> cpu;
  std::unique_ptr<ncnn::Net> gpu;
  bool gpuFailed = false;
#ifdef PHOTON_COREML
  std::unique_ptr<photon::coreml::Model> coreml;  // in place of the GPU net
  bool coremlFailed = false;
#endif
};

#ifdef PHOTON_COREML
// The model's Core ML copy (<name>.mlmodelc next to its ncnn files), on the
// planar input; `out` like the ncnn output.
bool runCoreml(photon::coreml::Model& model, const ncnn::Mat& in, ncnn::Mat& out, QString* error) {
  const size_t plane = size_t(in.w) * in.h;
  std::vector<float> planar(plane * in.c);
  for (int q = 0; q < in.c; ++q) std::memcpy(planar.data() + q * plane, in.channel(q), plane * sizeof(float));
  std::vector<float> y;
  int c = 0, h = 0, w = 0;
  if (!model.predict(planar.data(), in.c, in.h, in.w, y, c, h, w, error)) return false;
  out.create(w, h, c);
  for (int q = 0; q < c; ++q)
    std::memcpy(out.channel(q), y.data() + size_t(q) * w * h, size_t(w) * h * sizeof(float));
  return true;
}
#endif

class Engine {
 public:
  static Engine& instance() {
    static Engine e;
    return e;
  }

  std::mutex& mutex() { return m_mutex; }

  QString device() const { return m_device; }

  // The subject model on `in` (3 x size x size planes, normalized); `out`
  // size x size.
  bool runSubject(const ncnn::Mat& in, ncnn::Mat& out, QString* error) {
    return run(m_subject, subjectModel().files, false, "in0", in, "out0", out, error);
  }
  // SAM encoder on `in` (3 x 512 x 512 planes): 256 x 64 x 64 embedding.
  bool runEncoder(const ncnn::Mat& in, ncnn::Mat& out, QString* error) {
    return run(m_encoder, kEncoderFiles, false, "in0", in, "out0", out, error);
  }
  // SAM decoder (CPU): four masks (256 x 256) and their IoU.
  bool runDecoder(const ncnn::Mat& embedding, const ncnn::Mat& coords,
                  const ncnn::Mat& labels, ncnn::Mat& masks, ncnn::Mat& iou,
                  QString* error) {
    if (!load(m_decoder, kDecoderFiles, true, error)) return false;
    ncnn::Extractor ex = m_decoder.cpu->create_extractor();
    ex.input("in0", embedding);
    ex.input("in1", coords);
    ex.input("in2", labels);
    if (ex.extract(kDecoderMasksBlob, masks) != 0 ||
        ex.extract(kDecoderIouBlob, iou) != 0) {
      if (error) *error = QStringLiteral("the object model failed");
      return false;
    }
    return true;
  }

  // The last SAM embedding, by input hash.
  QByteArray embeddingHash;
  ncnn::Mat embedding;

 private:
  bool load(ModelNets& m, const char* const files[2], bool decoder,
            QString* error) {
    if (m.cpu) return true;
    QFile pf(findModelFile(files[0])), bf(findModelFile(files[1]));
    if (!pf.open(QIODevice::ReadOnly) || !bf.open(QIODevice::ReadOnly)) {
      if (error)
        *error = QStringLiteral("model files missing (%1)")
                     .arg(QLatin1String(files[0]));
      return false;
    }
    m.param = pf.readAll();
    m.param.append('\0');
    m.bin = bf.readAll();
    m.cpu = std::make_unique<ncnn::Net>();
    if (!loadNet(*m.cpu, m, decoder, -1)) {
      m.cpu.reset();
      if (error)
        *error =
            QStringLiteral("could not load %1").arg(QLatin1String(files[0]));
      return false;
    }
#ifdef PHOTON_COREML
    if (!decoder && photon::ai::coremlAllowed()) {
      const QString path =
          findModelFile(QByteArray(files[0]).replace(".ncnn.param", ".mlmodelc").constData());
      QString coremlError;
      if (!path.isEmpty()) m.coreml = photon::coreml::Model::load(path, &coremlError);
      if (m.coreml) {
        m_device = QStringLiteral("Core ML");
        log(QStringLiteral("%1 loaded, device: Core ML").arg(QLatin1String(files[0])));
        return true;
      }
      if (!path.isEmpty())
        log(QStringLiteral("cannot load %1: %2").arg(path, coremlError), PHOTON_WARNING);
    }
#endif
    if (!decoder) {
      QString name;
      const int gpu = photon::ai::gpuForOtherModels(
          [this]() {
            std::lock_guard<std::mutex> lock(m_mutex);
            m_subject.gpu.reset();
            m_encoder.gpu.reset();
          },
          &name);
      if (gpu >= 0) {
        auto net = std::make_unique<ncnn::Net>();
        if (loadNet(*net, m, false, gpu)) {
          m.gpu = std::move(net);
          m_device = QStringLiteral("GPU: ") + name;
        }
      }
      if (!m.gpu && m_device.isEmpty()) m_device = QStringLiteral("CPU");
      log(QStringLiteral("%1 loaded, device: %2")
              .arg(QLatin1String(files[0]), m.gpu
                                                ? QStringLiteral("GPU: ") + name
                                                : QStringLiteral("CPU")));
    }
    return true;
  }

  static bool loadNet(ncnn::Net& net, const ModelNets& m, bool decoder,
                      int gpu) {
    net.opt.num_threads = std::max(1, QThread::idealThreadCount());
    net.opt.use_vulkan_compute = gpu >= 0;
    // fp32 arithmetic (attention logits overflow fp16); fp16 storage halves
    // the memory where the activations fit (not the SAM encoder's).
    net.opt.use_fp16_arithmetic = false;
    net.opt.use_fp16_storage = m.fp16Storage;
    net.opt.use_fp16_packed = m.fp16Storage;
#if NCNN_VULKAN
    if (gpu >= 0) net.set_vulkan_device(gpu);
#endif
    if (decoder) {
      net.register_custom_layer("torch.eq", TorchEq_layer_creator);
      net.register_custom_layer("torch.logical_not",
                                TorchLogicalNot_layer_creator);
      net.register_custom_layer("Tensor.to", TensorTo_layer_creator);
      net.register_custom_layer("ArgMax", NotRun_layer_creator);
      net.register_custom_layer("Gather", NotRun_layer_creator);
    }
    if (net.load_param_mem(m.param.constData()) != 0) return false;
    return net.load_model(
               reinterpret_cast<const unsigned char*>(m.bin.constData())) > 0;
  }

  static bool finite(const ncnn::Mat& m) {
    for (int q = 0; q < m.c; ++q) {
      const float* p = m.channel(q);
      const int n = m.w * m.h * m.d;
      for (int i = 0; i < n; ++i)
        if (!std::isfinite(p[i])) return false;
    }
    return !m.empty();
  }

  // Phones: the subject model and the object encoder run once per photo, so
  // they are unloaded after each run (ISNet holds ~0.4 GB; reloading takes
  // well under a second). The small object decoder stays for the clicks.
#ifdef Q_OS_ANDROID
  static constexpr bool kReleaseAfterRun = true;
#else
  static constexpr bool kReleaseAfterRun = false;
#endif

  bool run(ModelNets& m, const char* const files[2], bool decoder,
           const char* inName, const ncnn::Mat& in, const char* outName,
           ncnn::Mat& out, QString* error) {
    const bool ok = runLoaded(m, files, decoder, inName, in, outName, out, error);
    if (kReleaseAfterRun) {
#ifdef PHOTON_COREML
      m.coreml.reset();
#endif
      m.gpu.reset();
      m.cpu.reset();  // before the weights it references
      m.param = QByteArray();
      m.bin = QByteArray();
    }
    return ok;
  }

  // GPU first; a GPU failure or a non-finite output falls back to the CPU
  // for the rest of the session.
  bool runLoaded(ModelNets& m, const char* const files[2], bool decoder,
                 const char* inName, const ncnn::Mat& in, const char* outName,
                 ncnn::Mat& out, QString* error) {
    if (!load(m, files, decoder, error)) return false;
#ifdef PHOTON_COREML
    if (m.coreml && !m.coremlFailed) {
      QString coremlError;
      if (runCoreml(*m.coreml, in, out, &coremlError) && finite(out)) return true;
      log(QStringLiteral("%1 failed on Core ML (%2); using the CPU")
              .arg(QLatin1String(files[0]), coremlError),
          PHOTON_WARNING);
      m.coremlFailed = true;
      m_device = QStringLiteral("CPU");
    }
#endif
    // The GPU only in the foreground (iOS refuses it in the background).
    if (m.gpu && !m.gpuFailed && photon::background::gpuAllowed()) {
      ncnn::Extractor ex = m.gpu->create_extractor();
      ex.input(inName, in);
      if (ex.extract(outName, out) == 0 && finite(out)) return true;
      log(QStringLiteral("%1 failed on the GPU; using the CPU")
              .arg(QLatin1String(files[0])),
          PHOTON_WARNING);
      m.gpuFailed = true;
      m_device = QStringLiteral("CPU");
    }
    ncnn::Extractor ex = m.cpu->create_extractor();
    ex.input(inName, in);
    if (ex.extract(outName, out) != 0 || !finite(out)) {
      if (error)
        *error = QStringLiteral("the model failed (%1)")
                     .arg(QLatin1String(files[0]));
      return false;
    }
    return true;
  }

  std::mutex m_mutex;
  ModelNets m_subject, m_encoder{false}, m_decoder;
  QString m_device;
};

// Planar normalized channels of an RGB888 image: (v / 255 - mean) / std.
void fillPlanes(const QImage& img, ncnn::Mat& m, const float mean[3],
                const float stdv[3]) {
  for (int y = 0; y < img.height(); ++y) {
    const uchar* row = img.constScanLine(y);
    for (int x = 0; x < img.width(); ++x)
      for (int c = 0; c < 3; ++c)
        m.channel(c).row(y)[x] = (row[x * 3 + c] / 255.0f - mean[c]) / stdv[c];
  }
}

bool subjectRaster(const QImage& input, photon::mask::AiRaster& out,
                   QString* error) {
  const SubjectModel& model = subjectModel();
  const int size = model.size;
  const QImage sq = input.scaled(size, size, Qt::IgnoreAspectRatio,
                                 Qt::SmoothTransformation);
  // As rembg feeds it: v / max(v), then (v - mean) / std.
  int peak = 1;
  for (int y = 0; y < sq.height(); ++y) {
    const uchar* row = sq.constScanLine(y);
    for (int x = 0; x < sq.width() * 3; ++x) peak = std::max(peak, int(row[x]));
  }
  ncnn::Mat in(size, size, 3);
  for (int y = 0; y < sq.height(); ++y) {
    const uchar* row = sq.constScanLine(y);
    for (int x = 0; x < sq.width(); ++x)
      for (int c = 0; c < 3; ++c)
        in.channel(c).row(y)[x] =
            (float(row[x * 3 + c]) / peak - model.mean[c]) / model.stdv[c];
  }
  ncnn::Mat prob;
  Engine& e = Engine::instance();
  std::lock_guard<std::mutex> lock(e.mutex());
  QElapsedTimer t;
  t.start();
  if (!e.runSubject(in, prob, error)) return false;
  if (prob.w != size || prob.h != size) {
    if (error) *error = QStringLiteral("unexpected subject model output");
    return false;
  }
  if (model.minMaxOutput) {
    // As rembg reads U2-Net: (d - min) / (max - min).
    float* v = prob.channel(0);
    const auto [lo, hi] = std::minmax_element(v, v + size * size);
    const float lo0 = *lo, range = std::max(1e-6f, *hi - *lo);
    for (int i = 0; i < size * size; ++i) v[i] = (v[i] - lo0) / range;
  }
  log(QStringLiteral("subject mask: %1 ms (%2)")
          .arg(t.elapsed())
          .arg(e.device()));
  out.width = input.width();
  out.height = input.height();
  out.values.resize(size_t(out.width) * out.height);
  const float* p = prob.channel(0);
  for (int y = 0; y < out.height; ++y)
    for (int x = 0; x < out.width; ++x) {
      const float v =
          sampleBilinear(p, size, size,
                         (x + 0.5) * size / out.width - 0.5,
                         (y + 0.5) * size / out.height - 0.5);
      out.values[size_t(y) * out.width + x] =
          quint8(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
    }
  return true;
}

bool objectRaster(const photon::mask::Component& c, const QImage& input,
                  photon::mask::AiRaster& out, QString* error) {
  const int iw = input.width(), ih = input.height();
  const int longEdge = std::max(iw, ih);
  Engine& e = Engine::instance();
  std::lock_guard<std::mutex> lock(e.mutex());
  QElapsedTimer t;
  t.start();
  const QByteArray hash = inputHash(input);
  if (e.embeddingHash != hash || e.embedding.empty()) {
    const int ew = int(std::lround(double(iw) * kSamEncoderSize / longEdge));
    const int eh = int(std::lround(double(ih) * kSamEncoderSize / longEdge));
    const QImage small =
        input.scaled(ew, eh, Qt::IgnoreAspectRatio, Qt::SmoothTransformation);
    ncnn::Mat in(kSamEncoderSize, kSamEncoderSize, 3);
    in.fill(0.0f);  // the padding (bottom, right) is 0 after normalization
    const float mean[3] = {123.675f / 255, 116.28f / 255, 103.53f / 255};
    const float stdv[3] = {58.395f / 255, 57.12f / 255, 57.375f / 255};
    fillPlanes(small, in, mean, stdv);
    ncnn::Mat emb;
    if (!e.runEncoder(in, emb, error)) return false;
    if (emb.c != 256 || emb.w != 64 || emb.h != 64) {
      if (error) *error = QStringLiteral("unexpected object model embedding");
      return false;
    }
    e.embedding = emb.clone();
    e.embeddingHash = hash;
    log(QStringLiteral("object model: image encoded in %1 ms (%2)")
            .arg(t.elapsed())
            .arg(e.device()));
    t.restart();
  }
  // Prompt space: the input scaled to a 1024 long side.
  const double pw = std::floor(double(iw) * kSamPromptSize / longEdge + 0.5);
  const double ph = std::floor(double(ih) * kSamPromptSize / longEdge + 0.5);
  ncnn::Mat coords(2, kSamPoints);
  ncnn::Mat labels(kSamPoints);
  coords.fill(0.0f);
  labels.fill(-1.0f);
  // The newest clicks when there are more than the prompt holds (one slot
  // stays padding, as SAM expects without a box).
  const size_t n = std::min(c.points.size(), size_t(kSamPoints - 1));
  const size_t first = c.points.size() - n;
  for (size_t i = 0; i < n; ++i) {
    const QPointF& p = c.points[first + i];
    coords.row(int(i))[0] = float(p.x() * pw);
    coords.row(int(i))[1] = float(p.y() * ph);
    labels[int(i)] =
        float(first + i < c.labels.size() ? c.labels[first + i] : 1);
  }
  ncnn::Mat masks, iou;
  if (!e.runDecoder(e.embedding, coords, labels, masks, iou, error))
    return false;
  if (masks.w != kSamLowRes || masks.h != kSamLowRes || masks.c < 1 ||
      iou.w < masks.c) {
    if (error) *error = QStringLiteral("unexpected object model output");
    return false;
  }
  int best = 0;
  for (int k = 1; k < masks.c; ++k)
    if (iou[k] > iou[best]) best = k;
  const float* logits = masks.channel(best);
  out.width = iw;
  out.height = ih;
  out.values.resize(size_t(iw) * ih);
  // The low-resolution grid covers the padded 1024 x 1024 prompt space.
  const double scale = double(kSamLowRes) / kSamPromptSize;
  for (int y = 0; y < ih; ++y)
    for (int x = 0; x < iw; ++x) {
      const double gx = (x + 0.5) * pw / iw * scale - 0.5;
      const double gy = (y + 0.5) * ph / ih * scale - 0.5;
      const float l = sampleBilinear(logits, kSamLowRes, kSamLowRes, gx, gy);
      const float v = 1.0f / (1.0f + std::exp(-kSamLogitGain * l));
      out.values[size_t(y) * iw + x] = quint8(std::lround(v * 255.0f));
    }
  log(QStringLiteral("object mask: %1 clicks decoded in %2 ms")
          .arg(n)
          .arg(t.elapsed()));
  return true;
}

#endif  // PHOTON_HAS_AI_DENOISE

constexpr quint32 kRasterMagic = 0x4d414850;  // "PHAM"

}  // namespace

bool modelPresent(Kind kind) {
#ifdef PHOTON_HAS_AI_DENOISE
  return filesPresent(kind);
#else
  Q_UNUSED(kind);
  return false;
#endif
}

QString deviceDescription() {
#ifdef PHOTON_HAS_AI_DENOISE
  return Engine::instance().device();
#else
  return QString();
#endif
}

QImage prepareInput(const quint16* rgb, int width, int height, int channels) {
  if (!rgb || width <= 0 || height <= 0 || channels < 3) return QImage();
  const double scale =
      std::min(1.0, double(kInputLongEdge) / std::max(width, height));
  const int w = std::max(1, int(std::lround(width * scale)));
  const int h = std::max(1, int(std::lround(height * scale)));
  QImage out(w, h, QImage::Format_RGB888);
  std::vector<int> rows(size_t(h), 0);
  std::iota(rows.begin(), rows.end(), 0);
  // Box averages of the stored (sRGB-curve) values: integer sums, a fraction
  // of the cost of averaging in linear light, and no visible difference at
  // the models' scale. Each average then goes Rec.2020 -> sRGB (the models
  // saw sRGB photos).
  QtConcurrent::blockingMap(rows, [&](int y) {
    const int sy0 = int(qint64(y) * height / h);
    const int sy1 = std::max(sy0 + 1, int(qint64(y + 1) * height / h));
    uchar* dst = out.scanLine(y);
    for (int x = 0; x < w; ++x) {
      const int sx0 = int(qint64(x) * width / w);
      const int sx1 = std::max(sx0 + 1, int(qint64(x + 1) * width / w));
      quint64 r = 0, g = 0, b = 0;
      for (int sy = sy0; sy < sy1; ++sy) {
        const quint16* px = rgb + (size_t(sy) * width + sx0) * channels;
        for (int sx = sx0; sx < sx1; ++sx, px += channels) {
          r += px[0];
          g += px[1];
          b += px[2];
        }
      }
      const float inv = 1.0f / (65535.0f * float((sy1 - sy0) * (sx1 - sx0)));
      float v[3] = {photon::colorspace::decodeSrgb(float(r) * inv),
                    photon::colorspace::decodeSrgb(float(g) * inv),
                    photon::colorspace::decodeSrgb(float(b) * inv)};
      photon::colorspace::rec2020ToSrgb(v[0], v[1], v[2]);
      for (int c = 0; c < 3; ++c)
        dst[x * 3 + c] =
            uchar(std::lround(std::clamp(photon::colorspace::encodeSrgb(
                                             std::clamp(v[c], 0.0f, 1.0f)),
                                         0.0f, 1.0f) *
                              255.0f));
    }
  });
  return out;
}

bool computeRaster(const photon::mask::Component& component,
                   const QImage& input, photon::mask::AiRaster& out,
                   QString* error) {
#ifdef PHOTON_HAS_AI_DENOISE
  if (input.isNull() || input.format() != QImage::Format_RGB888) {
    if (error) *error = QStringLiteral("no image for the AI mask");
    return false;
  }
  if (component.type == photon::mask::Component::Subject) {
    if (!filesPresent(Kind::Subject)) {
      if (error) *error = QStringLiteral("the subject model is not installed");
      return false;
    }
    return subjectRaster(input, out, error);
  }
  if (component.type == photon::mask::Component::Object) {
    if (!filesPresent(Kind::Object)) {
      if (error) *error = QStringLiteral("the object model is not installed");
      return false;
    }
    if (std::find(component.labels.begin(), component.labels.end(), 1) ==
        component.labels.end()) {
      if (error) *error = QStringLiteral("click the object first");
      return false;
    }
    return objectRaster(component, input, out, error);
  }
  if (error) *error = QStringLiteral("not an AI component");
  return false;
#else
  Q_UNUSED(component);
  Q_UNUSED(input);
  Q_UNUSED(out);
  if (error) *error = QStringLiteral("AI masks are not part of this build");
  return false;
#endif
}

QByteArray sourceKey(const QString& photoPath, const QJsonObject& state) {
  const QFileInfo fi(photon::photo::filePath(photoPath));  // virtual copies share rasters
  QJsonObject id;
  id[QStringLiteral("path")] = fi.absoluteFilePath();
  id[QStringLiteral("size")] = double(fi.size());
  id[QStringLiteral("mtime")] = double(fi.lastModified().toMSecsSinceEpoch());
  id[QStringLiteral("decode")] = photon::raw::kDevelopDecodeVersion;
  if (!photon::raw::decodeTag(fi.absoluteFilePath()).isEmpty())
    id[QStringLiteral("dngProfile")] = true;
  const bool lens = state.value(QStringLiteral("lensProfileEnabled")).toBool();
  id[QStringLiteral("lens")] = lens;
  if (lens) {
    id[QStringLiteral("distortion")] =
        state.value(QStringLiteral("lensProfileDistortion")).toDouble(50.0);
    id[QStringLiteral("ca")] =
        state.value(QStringLiteral("lensProfileCA")).toDouble(50.0);
  }
  id[QStringLiteral("spots")] = state.value(QStringLiteral("spots")).toArray();
  return QCryptographicHash::hash(
             QJsonDocument(id).toJson(QJsonDocument::Compact),
             QCryptographicHash::Md5)
      .toHex();
}

QString rasterKey(const photon::mask::Component& component,
                  const QByteArray& source) {
  photon::mask::Component prompt = component;
  prompt.aiKey.clear();
  prompt.op =
      photon::mask::Component::Add;  // the op does not change the raster
  const Kind kind = component.type == photon::mask::Component::Subject
                        ? Kind::Subject
                        : Kind::Object;
  QCryptographicHash h(QCryptographicHash::Md5);
  h.addData(QByteArray::number(kAlgorithmVersion));
  h.addData(modelId(kind).toLatin1());
  h.addData(QJsonDocument(photon::mask::componentToJson(prompt))
                .toJson(QJsonDocument::Compact));
  h.addData(source);
  return QString::fromLatin1(h.result().toHex());
}

QString cacheDir(const QString& photoPath) {
  if (photoPath.isEmpty()) return QString();
  return QFileInfo(photoPath).absolutePath() +
         QStringLiteral("/.PhotonData/cache/aimasks");
}

bool saveRaster(const QString& file, const photon::mask::AiRaster& r) {
  if (r.isEmpty()) return false;
  QDir().mkpath(QFileInfo(file).absolutePath());
  QSaveFile f(file);
  if (!f.open(QIODevice::WriteOnly)) return false;
  const quint32 head[4] = {kRasterMagic, quint32(kAlgorithmVersion),
                           quint32(r.width), quint32(r.height)};
  f.write(reinterpret_cast<const char*>(head), sizeof head);
  f.write(reinterpret_cast<const char*>(r.values.data()),
          qint64(r.values.size()));
  return f.commit();
}

bool loadRaster(const QString& file, photon::mask::AiRaster& r) {
  QFile f(file);
  if (!f.open(QIODevice::ReadOnly)) return false;
  quint32 head[4];
  if (f.read(reinterpret_cast<char*>(head), sizeof head) !=
          qint64(sizeof head) ||
      head[0] != kRasterMagic || head[1] != quint32(kAlgorithmVersion) ||
      head[2] == 0 || head[3] == 0 || head[2] > 16384 || head[3] > 16384)
    return false;
  std::vector<quint8> values(size_t(head[2]) * head[3]);
  if (f.read(reinterpret_cast<char*>(values.data()), qint64(values.size())) !=
      qint64(values.size()))
    return false;
  r.width = int(head[2]);
  r.height = int(head[3]);
  r.values = std::move(values);
  return true;
}

bool hasAiComponents(const QJsonArray& masks) {
  for (const QJsonValue& m : masks)
    for (const QJsonValue& c :
         m.toObject().value(QStringLiteral("components")).toArray()) {
      const QString t = c.toObject().value(QStringLiteral("type")).toString();
      if (t == QLatin1String("subject") || t == QLatin1String("object"))
        return true;
    }
  return false;
}

QJsonArray resolveMasks(const QJsonArray& masks, const QByteArray& source,
                        const QString& dir, const QImage& input,
                        QStringList* missing, QString* error) {
  QJsonArray out = masks;
  for (int mi = 0; mi < out.size(); ++mi) {
    QJsonObject mask = out.at(mi).toObject();
    QJsonArray comps = mask.value(QStringLiteral("components")).toArray();
    bool changed = false;
    for (int ci = 0; ci < comps.size(); ++ci) {
      QJsonObject cj = comps.at(ci).toObject();
      const photon::mask::Component c = photon::mask::componentFromJson(cj);
      if (!photon::mask::isAiComponent(c)) continue;
      const QString key = rasterKey(c, source);
      bool ok = photon::mask::aiRaster(key) != nullptr;
      const QString file = dir.isEmpty() ? QString()
                                         : dir + QLatin1Char('/') + key +
                                               QStringLiteral(".mask");
      if (!ok && !file.isEmpty()) {
        auto r = std::make_shared<photon::mask::AiRaster>();
        if (loadRaster(file, *r)) {
          photon::mask::registerAiRaster(key, r);
          ok = true;
        }
      }
      if (!ok && !input.isNull()) {
        auto r = std::make_shared<photon::mask::AiRaster>();
        if (computeRaster(c, input, *r, error)) {
          if (!file.isEmpty() && !saveRaster(file, *r))
            log(QStringLiteral("could not write %1").arg(file), PHOTON_WARNING);
          photon::mask::registerAiRaster(key, r);
          ok = true;
        }
      }
      if (ok) {
        cj[QStringLiteral("aiKey")] = key;
      } else {
        cj.remove(QStringLiteral("aiKey"));
        if (missing) missing->append(QStringLiteral("%1/%2").arg(mi).arg(ci));
      }
      comps.replace(ci, cj);
      changed = true;
    }
    if (changed) {
      mask[QStringLiteral("components")] = comps;
      out.replace(mi, mask);
    }
  }
  return out;
}

}  // namespace photon::ai::segment
