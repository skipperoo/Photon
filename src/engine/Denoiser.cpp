#include "Denoiser.h"
#include "ColorSpace.h"
#include "DenoiseChroma.h"
#include "GpuChromaFilter.h"
#include "../managers/LogManager.h"

#include "Simd.h"

#include <QElapsedTimer>
#include <QRgba64>
#include <QtConcurrent>
#include <cmath>
#include <numeric>


#ifdef _WIN32
static int photon_popcount(unsigned int n) {
    int count = 0;
    while (n) { n &= (n - 1); count++; }
    return count;
}
#else
#define photon_popcount __builtin_popcount
#endif

namespace photon {

QImage Denoiser::denoise(
    const QImage& input, float intensity, std::atomic<bool>* abort, bool step2,
    int stride, const std::vector<GpuSearcher::SearchResult>& gpuMatches,
    const DenoiseParams& params) {
  return denoiseCpu(input, intensity, abort, step2, stride, gpuMatches, params);
}

Denoiser::DctTables::DctTables() {
  const float PI = 3.14159265358979323846f;
  for (int k = 0; k < 8; ++k) {
    for (int n = 0; n < 8; ++n) {
      float c = k * PI / 8.0f;
      float val = std::cos((n + 0.5f) * c);
      float scale = (k == 0) ? 0.35355339f : 0.5f;
      dct_coeff[k * 8 + n] = val * scale;
    }
  }
  for (int n = 0; n < 8; ++n) {
    for (int k = 0; k < 8; ++k) {
      float theta = (PI / 8.0f) * (n + 0.5f) * k;
      float scale = (k == 0) ? 0.35355339f : 0.5f;
      idct_coeff[n * 8 + k] = scale * std::cos(theta);
    }
  }
  for (int y = 0; y < 8; ++y) {
    for (int x = 0; x < 8; ++x) {
      float wx = std::sin(PI * x / 7.0f);
      float wy = std::sin(PI * y / 7.0f);
      kaiser[y * 8 + x] = wx * wy;
    }
  }
}

Denoiser::AtomicAccumulator::AtomicAccumulator(size_t size) : data(size) {
  for (size_t i = 0; i < size; ++i) {
    data[i].store(0);
  }
}

void Denoiser::AtomicAccumulator::add(size_t index, float value) {
  if (index < data.size()) {
    int64_t fixed = static_cast<int64_t>(value * FIXED_POINT_SCALE);
    data[index].fetch_add(fixed, std::memory_order_relaxed);
  }
}

std::vector<float> Denoiser::AtomicAccumulator::toVector() const {
  std::vector<float> res(data.size());
  for (size_t i = 0; i < data.size(); ++i) {
    res[i] = static_cast<float>(data[i].load(std::memory_order_relaxed)) /
             FIXED_POINT_SCALE;
  }
  return res;
}

QImage Denoiser::denoiseCpu(
    const QImage& input, float intensity, std::atomic<bool>* abort, bool step2,
    int stride, const std::vector<GpuSearcher::SearchResult>& gpuMatches,
    const DenoiseParams& dparams) {
  if (input.isNull() || intensity <= 0.0f) return input;
  if (abort && abort->load()) return input;

  int width = input.width();
  int height = input.height();
  int size = width * height;

  // RGB planes in the denoise domain.
  std::vector<float> r_ch, g_ch, b_ch;
  toDomain(input, dparams.exposureGain, r_ch, g_ch, b_ch);

  if (abort && abort->load()) return input;

  // Convert RGB → YCbCr
  std::vector<float> y_ch(size), cb_ch(size), cr_ch(size);
  rgb_to_ycbcr(r_ch, g_ch, b_ch, y_ch, cb_ch, cr_ch);

  if (abort && abort->load()) return input;

  // BM3D on Y channel only, at the image's measured noise.
  const float lumaNoise = estimateNoiseSigma(y_ch, width, height);
  Bm3dParams params =
      Bm3dParams::forSigma(sigmaForAmount(lumaNoise, intensity));
  DctTables tables;

  // Progress: every BM3D pass (luma, then chroma when on; each one or two
  // steps) is an equal share.
  const bool chromaBm3d = dparams.chromaBm3d > 0.1f;
  const int stepsPerCall = step2 ? 2 : 1;
  DenoisePassProgress progress;
  progress.report = dparams.progress ? &dparams.progress : nullptr;
  progress.passes = stepsPerCall * (chromaBm3d ? 2 : 1);

  std::vector<std::vector<float>> y_input = {y_ch};
  auto y_denoised = bm3d_process_joint(y_input, width, height, params, tables,
                                        abort, step2, stride, gpuMatches,
                                        dparams.searchWindow, dparams.groupSize,
                                        nullptr, progress);
  if (abort && abort->load()) return input;

  const std::vector<float>& y_clean = y_denoised[0];

  // BM3D on Cb/Cr using Y_clean as block-matching guide (reduced sigma)
  std::vector<float> cb_bm3d = cb_ch;
  std::vector<float> cr_bm3d = cr_ch;
  float chromaNoise = 0.0f;
  if (chromaBm3d) {
    chromaNoise = 0.5f * (estimateNoiseSigma(cb_ch, width, height) +
                          estimateNoiseSigma(cr_ch, width, height));
    const Bm3dParams chromaParams =
        Bm3dParams::forSigma(sigmaForAmount(chromaNoise, dparams.chromaBm3d));

    std::vector<std::vector<float>> cbcr_input = {cb_ch, cr_ch};
    auto cbcr_denoised = bm3d_process_joint(
        cbcr_input, width, height, chromaParams, tables,
        abort, step2, stride, gpuMatches,
        dparams.searchWindow, dparams.groupSize, &y_clean,
        DenoisePassProgress{progress.report, stepsPerCall, progress.passes});
    if (abort && abort->load()) return input;

    cb_bm3d = std::move(cbcr_denoised[0]);
    cr_bm3d = std::move(cbcr_denoised[1]);
  }

  // Multi-scale guided filter on Cb and Cr using denoised Y as guide
  // Try GPU path first, fall back to CPU
  std::vector<float> cb_denoised(size), cr_denoised(size);
  bool gpuOk = GpuChromaFilter::run(y_clean.data(), cb_bm3d.data(),
                                     cb_denoised.data(), width, height,
                                     dparams.chromaRadius, dparams.chromaDenoise);
  if (gpuOk) {
    gpuOk = GpuChromaFilter::run(y_clean.data(), cr_bm3d.data(),
                                  cr_denoised.data(), width, height,
                                  dparams.chromaRadius, dparams.chromaDenoise);
  }
  if (!gpuOk) {
    multiscale_guided_filter(y_clean.data(), cb_bm3d.data(), cb_denoised.data(),
                              width, height, dparams.chromaRadius,
                              dparams.chromaDenoise);
    if (abort && abort->load()) return input;
    multiscale_guided_filter(y_clean.data(), cr_bm3d.data(), cr_denoised.data(),
                              width, height, dparams.chromaRadius,
                              dparams.chromaDenoise);
  }
  if (abort && abort->load()) return input;

  LogManager::instance()->log(
      QString("[ Denoiser.cpp ] - classic %1x%2: noise luma %3 chroma %4, "
              "amount %5 (sigma %6), colour %7")
          .arg(width)
          .arg(height)
          .arg(lumaNoise, 0, 'f', 2)
          .arg(chromaNoise, 0, 'f', 2)
          .arg(intensity, 0, 'f', 0)
          .arg(params.sigma, 0, 'f', 2)
          .arg(dparams.chromaBm3d, 0, 'f', 0),
      PHOTON_DEBUG);

  // Convert YCbCr → RGB, back to the 16-bit source encoding.
  std::vector<float> r_out(size), g_out(size), b_out(size);
  ycbcr_to_rgb(y_clean, cb_denoised, cr_denoised, r_out, g_out, b_out);
  return fromDomain(r_out, g_out, b_out, width, height, dparams.exposureGain);
}

void Denoiser::toDomain(const QImage& input, float exposureGain,
                        std::vector<float>& r, std::vector<float>& g,
                        std::vector<float>& b) {
  const QImage src = (input.format() == QImage::Format_RGBX64 ||
                      input.format() == QImage::Format_RGBA64)
                         ? input
                         : input.convertToFormat(QImage::Format_RGBX64);
  const int width = src.width();
  const int height = src.height();
  const size_t size = size_t(width) * size_t(height);
  r.resize(size);
  g.resize(size);
  b.resize(size);
  const float gain = exposureGain > 0.0f ? exposureGain : 1.0f;
  std::vector<float> lut(65536);
  for (int v = 0; v < 65536; ++v) {
    lut[v] = 255.0f * colorspace::encodeSrgb(
                          colorspace::decodeSrgb(v / 65535.0f) * gain);
  }
  std::vector<int> rows(height);
  std::iota(rows.begin(), rows.end(), 0);
  QtConcurrent::blockingMap(rows, [&](int y) {
    const QRgba64* line = reinterpret_cast<const QRgba64*>(src.constScanLine(y));
    const size_t base = size_t(y) * width;
    for (int x = 0; x < width; ++x) {
      r[base + x] = lut[line[x].red()];
      g[base + x] = lut[line[x].green()];
      b[base + x] = lut[line[x].blue()];
    }
  });
}

QImage Denoiser::fromDomain(const std::vector<float>& r,
                            const std::vector<float>& g,
                            const std::vector<float>& b, int width, int height,
                            float exposureGain) {
  const float invGain = 1.0f / (exposureGain > 0.0f ? exposureGain : 1.0f);
  auto toSource = [invGain](float d) {
    const float e = colorspace::encodeSrgb(
        colorspace::decodeSrgb(d / 255.0f) * invGain);
    return ushort(std::clamp(e * 65535.0f + 0.5f, 0.0f, 65535.0f));
  };
  QImage output(width, height, QImage::Format_RGBX64);
  std::vector<int> rows(height);
  std::iota(rows.begin(), rows.end(), 0);
  QtConcurrent::blockingMap(rows, [&](int y) {
    QRgba64* line = reinterpret_cast<QRgba64*>(output.scanLine(y));
    const size_t base = size_t(y) * width;
    for (int x = 0; x < width; ++x) {
      const size_t i = base + x;
      line[x] = QRgba64::fromRgba64(toSource(r[i]), toSource(g[i]),
                                    toSource(b[i]), 65535);
    }
  });
  return output;
}

float Denoiser::estimateNoiseSigma(const std::vector<float>& plane, int width,
                                   int height) {
  const int bw = width / 2, bh = height / 2;
  if (bw < 1 || bh < 1 || plane.size() < size_t(width) * height) return 0.0f;
  std::vector<float> hh(size_t(bw) * bh);
  for (int y = 0; y < bh; ++y) {
    const float* r0 = &plane[size_t(2 * y) * width];
    const float* r1 = r0 + width;
    for (int x = 0; x < bw; ++x) {
      hh[size_t(y) * bw + x] =
          0.5f * std::abs(r0[2 * x] - r0[2 * x + 1] - r1[2 * x] + r1[2 * x + 1]);
    }
  }
  auto mid = hh.begin() + hh.size() / 2;
  std::nth_element(hh.begin(), mid, hh.end());
  return *mid / 0.6745f;
}

std::vector<float> Denoiser::searchLuma(const QImage& input,
                                        float exposureGain) {
  std::vector<float> r, g, b;
  toDomain(input, exposureGain, r, g, b);
  for (size_t i = 0; i < r.size(); ++i)
    r[i] = colorspace::luma(r[i], g[i], b[i]);
  return r;
}

QImage Denoiser::denoiseChroma(QImage input, float strength,
                               std::atomic<bool>* abort, float exposureGain) {
  if (input.isNull()) return QImage();
  QImage src = (input.format() == QImage::Format_RGBX64 ||
                      input.format() == QImage::Format_RGBA64)
                         ? input
                         : input.convertToFormat(QImage::Format_RGBX64);
  const int width = src.width();
  const int height = src.height();
  const int size = width * height;
  strength = std::clamp(strength, 0.0f, 1.0f);
  if (strength <= 0.0f || width < 64 || height < 64) return src.copy();

  // Chroma BM3D runs at 1/kChromaScale resolution, at the chroma noise
  // measured on those reduced planes (strength 1 = Color 100 = twice it,
  // like the Classic sliders).
  constexpr int kChromaScale = 4;
  constexpr int kGuidedScale = 2;
  constexpr int kChromaStride = 8;
  constexpr bool kChromaStep2 = true;

  // Full-size float planes are ~100 MB each at 24 MP: three at most, each
  // freed when no longer read, the input as soon as it is converted (a
  // caller that moves it in frees it here); iOS ends the app at ~2.3 GB.
  std::vector<float> y_ch, cb_ch, cr_ch;
  toDomain(src, exposureGain, y_ch, cb_ch, cr_ch);
  src = QImage();
  input = QImage();
  rgb_to_ycbcr(y_ch, cb_ch, cr_ch, y_ch, cb_ch, cr_ch);  // in place
  if (abort && abort->load()) return QImage();

  // Colour noise is coarse, so the pass works on reduced planes: chroma BM3D
  // at 1/kChromaScale and the guided filter at 1/kGuidedScale (like 4:2:0
  // colour), then a bilinear upsample. The guided filter snaps colour to the
  // (AI-clean) luma edges of the same resolution.
  QElapsedTimer timer;
  timer.start();
  auto downsample = [](const std::vector<float>& full, int fw, int fh, int f,
                       int& ow, int& oh) {
    ow = (fw + f - 1) / f;
    oh = (fh + f - 1) / f;
    std::vector<float> small(static_cast<size_t>(ow) * oh);
    std::vector<int> rows(oh);
    std::iota(rows.begin(), rows.end(), 0);
    QtConcurrent::blockingMap(rows, [&, f, fw, fh, ow](int y) {
      for (int x = 0; x < ow; ++x) {
        float acc = 0.0f;
        int n = 0;
        for (int dy = 0; dy < f; ++dy) {
          const int yy = std::min(y * f + dy, fh - 1);
          for (int dx = 0; dx < f; ++dx) {
            const int xx = std::min(x * f + dx, fw - 1);
            acc += full[static_cast<size_t>(yy) * fw + xx];
            ++n;
          }
        }
        small[static_cast<size_t>(y) * ow + x] = acc / float(n);
      }
    });
    return small;
  };
  auto upsample = [](const std::vector<float>& small, int sw, int sh,
                     int dw, int dh) {
    std::vector<float> full(static_cast<size_t>(dw) * dh);
    const float sx = float(sw) / float(dw);
    const float sy = float(sh) / float(dh);
    std::vector<int> rows(dh);
    std::iota(rows.begin(), rows.end(), 0);
    QtConcurrent::blockingMap(rows, [&, sw, sh, dw, sx, sy](int y) {
      const float fy = std::clamp((y + 0.5f) * sy - 0.5f, 0.0f, float(sh - 1));
      const int y0 = int(fy);
      const int y1 = std::min(y0 + 1, sh - 1);
      const float ty = fy - y0;
      for (int x = 0; x < dw; ++x) {
        const float fx =
            std::clamp((x + 0.5f) * sx - 0.5f, 0.0f, float(sw - 1));
        const int x0 = int(fx);
        const int x1 = std::min(x0 + 1, sw - 1);
        const float tx = fx - x0;
        const float a = small[static_cast<size_t>(y0) * sw + x0];
        const float b = small[static_cast<size_t>(y0) * sw + x1];
        const float c = small[static_cast<size_t>(y1) * sw + x0];
        const float d = small[static_cast<size_t>(y1) * sw + x1];
        full[static_cast<size_t>(y) * dw + x] =
            (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * ty;
      }
    });
    return full;
  };

  // 1. Chroma BM3D (block matching guided by luma).
  int qw = 0, qh = 0;
  const std::vector<float> y_q = downsample(y_ch, width, height, kChromaScale, qw, qh);
  std::vector<std::vector<float>> cbcr_q = {
      downsample(cb_ch, width, height, kChromaScale, qw, qh),
      downsample(cr_ch, width, height, kChromaScale, qw, qh)};
  std::vector<float>().swap(cb_ch);
  std::vector<float>().swap(cr_ch);
  const float chromaNoise = 0.5f * (estimateNoiseSigma(cbcr_q[0], qw, qh) +
                                    estimateNoiseSigma(cbcr_q[1], qw, qh));
  const Bm3dParams chromaParams =
      Bm3dParams::forSigma(sigmaForAmount(chromaNoise, 100.0f * strength));
  DctTables tables;
  auto cbcr_clean = bm3d_process_joint(
      cbcr_q, qw, qh, chromaParams, tables, abort, kChromaStep2,
      kChromaStride, {}, SEARCH_WINDOW, MAX_GROUP_SIZE, &y_q);
  if (abort && abort->load()) return QImage();
  const qint64 bm3dMs = timer.restart();

  // 2. Multi-scale guided filter at 1/kGuidedScale, guided by the luma.
  int gw = 0, gh = 0;
  const std::vector<float> y_g = downsample(y_ch, width, height, kGuidedScale, gw, gh);
  const std::vector<float> cb_g = upsample(cbcr_clean[0], qw, qh, gw, gh);
  const std::vector<float> cr_g = upsample(cbcr_clean[1], qw, qh, gw, gh);
  constexpr int kChromaRadius = 4;
  const float guided = 100.0f * strength;
  std::vector<float> cb_go(static_cast<size_t>(gw) * gh);
  std::vector<float> cr_go(static_cast<size_t>(gw) * gh);
  bool gpuOk = GpuChromaFilter::run(y_g.data(), cb_g.data(), cb_go.data(), gw,
                                    gh, kChromaRadius, guided);
  if (gpuOk) {
    gpuOk = GpuChromaFilter::run(y_g.data(), cr_g.data(), cr_go.data(), gw, gh,
                                 kChromaRadius, guided);
  }
  if (!gpuOk) {
    multiscale_guided_filter(y_g.data(), cb_g.data(), cb_go.data(), gw, gh,
                             kChromaRadius, guided);
    if (abort && abort->load()) return QImage();
    multiscale_guided_filter(y_g.data(), cr_g.data(), cr_go.data(), gw, gh,
                             kChromaRadius, guided);
  }
  if (abort && abort->load()) return QImage();
  std::vector<float> cb_out = upsample(cb_go, gw, gh, width, height);
  std::vector<float> cr_out = upsample(cr_go, gw, gh, width, height);

  LogManager::instance()->log(
      QString("[ Denoiser.cpp ] - colour pass %1x%2: BM3D (1/%3, chroma "
              "noise %8) %4 ms, guided filter (1/%7) %5 ms (%6)")
          .arg(width)
          .arg(height)
          .arg(kChromaScale)
          .arg(bm3dMs)
          .arg(timer.elapsed())
          .arg(gpuOk ? "GPU" : "CPU")
          .arg(kGuidedScale)
          .arg(chromaNoise, 0, 'f', 2),
      PHOTON_INFO);

  ycbcr_to_rgb(y_ch, cb_out, cr_out, y_ch, cb_out, cr_out);  // in place: R, G, B
  return fromDomain(y_ch, cb_out, cr_out, width, height, exposureGain);
}

QImage denoiseChromaOnly(QImage input, float strength,
                         std::atomic<bool>* abort, float exposureGain) {
  return Denoiser::denoiseChroma(std::move(input), strength, abort, exposureGain);
}

std::vector<std::vector<float>> Denoiser::bm3d_process_joint(
    const std::vector<std::vector<float>>& noisy_channels, int width,
    int height, const Bm3dParams& params, const DctTables& tables,
    std::atomic<bool>* abort, bool step2, int stride,
    const std::vector<GpuSearcher::SearchResult>& gpuMatches,
    int searchWindow, int maxGroupSize,
    const std::vector<float>* lumaOverride, DenoisePassProgress progress) {
  // Step 1: Basic Estimate
  auto basic_estimate =
      run_bm3d_step_joint(noisy_channels, noisy_channels, width, height, params,
                          true, tables, abort, stride, gpuMatches,
                          searchWindow, maxGroupSize, lumaOverride, progress);
  if (abort && abort->load()) return noisy_channels;

  if (!step2) return basic_estimate;

  // Step 2: Final Estimate (Wiener)
  ++progress.first;
  return run_bm3d_step_joint(noisy_channels, basic_estimate, width, height,
                             params, false, tables, abort, stride, gpuMatches,
                             searchWindow, maxGroupSize, lumaOverride,
                             progress);
}

std::vector<std::vector<float>> Denoiser::run_bm3d_step_joint(
    const std::vector<std::vector<float>>& noisy,
    const std::vector<std::vector<float>>& guide, int width, int height,
    const Bm3dParams& params, bool is_step_1, const DctTables& tables,
    std::atomic<bool>* abort, int stride,
    const std::vector<GpuSearcher::SearchResult>& gpuMatches,
    int searchWindow, int maxGroupSize,
    const std::vector<float>* lumaOverride, DenoisePassProgress progress) {
  int count = width * height;
  int num_channels = static_cast<int>(noisy.size());
  std::vector<std::shared_ptr<AtomicAccumulator>> numerators(num_channels);
  std::vector<std::shared_ptr<AtomicAccumulator>> denominators(num_channels);
  for (int i = 0; i < num_channels; ++i) {
    numerators[i] = std::make_shared<AtomicAccumulator>(count);
    denominators[i] = std::make_shared<AtomicAccumulator>(count);
  }

  // For block matching: use lumaOverride if provided, else compute from guide
  std::vector<float> luma_buffer;
  if (lumaOverride) {
    luma_buffer = *lumaOverride;
  } else if (num_channels == 1) {
    luma_buffer = guide[0];
  } else {
    luma_buffer.resize(count);
    // Luma of the working space (Rec.2020), like rgb_to_ycbcr's Y.
    const float wr = colorspace::kLumaR;
    const float wg = colorspace::kLumaG;
    const float wb = colorspace::kLumaB;
    __m256 v_wr = _mm256_set1_ps(wr);
    __m256 v_wg = _mm256_set1_ps(wg);
    __m256 v_wb = _mm256_set1_ps(wb);

    int i = 0;
    for (; i <= count - 8; i += 8) {
      __m256 r = _mm256_loadu_ps(&guide[0][i]);
      __m256 g = _mm256_loadu_ps(&guide[1][i]);
      __m256 b = _mm256_loadu_ps(&guide[2][i]);
      __m256 luma = _mm256_fmadd_ps(
          r, v_wr, _mm256_fmadd_ps(g, v_wg, _mm256_mul_ps(b, v_wb)));
      _mm256_storeu_ps(&luma_buffer[i], luma);
    }
    for (; i < count; ++i) {
      luma_buffer[i] = wr * guide[0][i] + wg * guide[1][i] + wb * guide[2][i];
    }
  }
  std::vector<std::vector<float>> search_channels = {luma_buffer};

  std::vector<std::pair<int, int>> ref_patches;
  for (int y = 0; y <= height - BLOCK_SIZE; y += stride) {
    for (int x = 0; x <= width - BLOCK_SIZE; x += stride) {
      ref_patches.push_back({x, y});
    }
  }

  std::atomic<int> patchesDone{0};
  const int patchCount = int(ref_patches.size());
  const int reportEvery = std::max(1, patchCount / 200);
  auto reportPatch = [&]() {
    if (!progress.report) return;
    const int done = patchesDone.fetch_add(1) + 1;
    if (done % reportEvery == 0 || done == patchCount)
      (*progress.report)((float(progress.first) + float(done) / patchCount) /
                         float(progress.passes));
  };

  QtConcurrent::blockingMap(ref_patches, [&](const std::pair<int, int>& patch) {
    if (abort && abort->load()) return;
    struct Reported {
      decltype(reportPatch)& fn;
      ~Reported() { fn(); }
    } reported{reportPatch};

    int rx = patch.first;
    int ry = patch.second;

    const GpuSearcher::SearchResult* gpuMatch = nullptr;
    if (!gpuMatches.empty()) {
      gpuMatch = &gpuMatches[ry * width + rx];
    }

    std::pair<int, int> group_locs_buf[MAX_GROUP_SIZE];
    int group_size =
        block_matching_joint(search_channels, width, height, rx, ry, is_step_1,
                             params, group_locs_buf, gpuMatch,
                             searchWindow, maxGroupSize);

    for (int ch = 0; ch < num_channels; ++ch) {
      const auto& guide_ch = guide[ch];
      const auto& noisy_ch = noisy[ch];

      std::vector<float> guide_stack(group_size * BLOCK_AREA);
      for (int i = 0; i < group_size; ++i) {
        extract_patch(guide_ch.data(), width, group_locs_buf[i].first,
                      group_locs_buf[i].second, &guide_stack[i * BLOCK_AREA]);
      }

      std::vector<float> noisy_stack;
      if (is_step_1) {
        noisy_stack = guide_stack;
      } else {
        noisy_stack.resize(group_size * BLOCK_AREA);
        for (int i = 0; i < group_size; ++i) {
          extract_patch(noisy_ch.data(), width, group_locs_buf[i].first,
                        group_locs_buf[i].second, &noisy_stack[i * BLOCK_AREA]);
        }
      }

      transform_3d(guide_stack.data(), group_size, tables);
      if (!is_step_1) {
        transform_3d(noisy_stack.data(), group_size, tables);
      }

      float weight = 1.0f;
      if (is_step_1) {
        float threshold = params.hard_th_lambda * params.sigma;
        __m256 v_thresh = _mm256_set1_ps(threshold);
        __m256 v_neg_thresh = _mm256_set1_ps(-threshold);
        int nonzero = 0;
        nonzero++;  // DC component

        for (size_t i = 8; i < guide_stack.size(); i += 8) {
          __m256 v_val = _mm256_loadu_ps(&guide_stack[i]);
          __m256 v_gt = _mm256_cmp_ps(v_val, v_thresh, _CMP_GE_OQ);
          __m256 v_lt = _mm256_cmp_ps(v_val, v_neg_thresh, _CMP_LE_OQ);
          __m256 v_mask = _mm256_or_ps(v_gt, v_lt);
          __m256 v_res = _mm256_and_ps(v_val, v_mask);
          _mm256_storeu_ps(&guide_stack[i], v_res);
          int mask = _mm256_movemask_ps(v_mask);
          nonzero += photon_popcount(mask);
        }
        for (size_t i = 1; i < 8; ++i) {
          if (std::abs(guide_stack[i]) >= threshold)
            nonzero++;
          else
            guide_stack[i] = 0.0f;
        }
        weight = (nonzero > 0) ? (1.0f / nonzero) : 1.0f;
        noisy_stack = guide_stack;
      } else {
        float sum_sq = 0.0f;
        float s2 = params.sigma * params.sigma;
        __m256 v_s2 = _mm256_set1_ps(s2);
        __m256 v_eps = _mm256_set1_ps(1e-5f);
        __m256 v_sum_sq = _mm256_setzero_ps();
        sum_sq += 1.0f;  // DC component

        for (size_t i = 8; i < noisy_stack.size(); i += 8) {
          __m256 v_guide = _mm256_loadu_ps(&guide_stack[i]);
          __m256 v_noisy = _mm256_loadu_ps(&noisy_stack[i]);
          __m256 v_energy = _mm256_mul_ps(v_guide, v_guide);
          __m256 v_denom = _mm256_add_ps(_mm256_add_ps(v_energy, v_s2), v_eps);
          __m256 v_coef = _mm256_div_ps(v_energy, v_denom);
          v_noisy = _mm256_mul_ps(v_noisy, v_coef);
          _mm256_storeu_ps(&noisy_stack[i], v_noisy);
          v_sum_sq = _mm256_add_ps(v_sum_sq, _mm256_mul_ps(v_coef, v_coef));
        }
        __m128 vlow = _mm256_castps256_ps128(v_sum_sq);
        __m128 vhigh = _mm256_extractf128_ps(v_sum_sq, 1);
        vlow = _mm_add_ps(vlow, vhigh);
        __m128 shuf = _mm_movehdup_ps(vlow);
        __m128 sums = _mm_add_ps(vlow, shuf);
        shuf = _mm_movehl_ps(shuf, sums);
        sums = _mm_add_ss(sums, shuf);
        sum_sq += _mm_cvtss_f32(sums);

        for (size_t i = 1; i < 8; ++i) {
          float energy = guide_stack[i] * guide_stack[i];
          float coef = energy / (energy + s2 + 1e-5f);
          noisy_stack[i] *= coef;
          sum_sq += coef * coef;
        }
        weight = (sum_sq > 0.0f) ? (1.0f / sum_sq) : 1.0f;
      }

      inverse_transform_3d(noisy_stack.data(), group_size, tables);

      for (int k = 0; k < group_size; ++k) {
        int lx = group_locs_buf[k].first;
        int ly = group_locs_buf[k].second;
        int patch_offset = k * BLOCK_AREA;
        for (int dy = 0; dy < BLOCK_SIZE; ++dy) {
          int row_global = (ly + dy) * width + lx;
          int row_patch = dy * BLOCK_SIZE;
          for (int dx = 0; dx < BLOCK_SIZE; ++dx) {
            int idx = row_global + dx;
            float val = noisy_stack[patch_offset + row_patch + dx];
            float w_val = tables.kaiser[row_patch + dx] * weight;
            numerators[ch]->add(idx, val * w_val);
            denominators[ch]->add(idx, w_val);
          }
        }
      }
    }
  });

  std::vector<std::vector<float>> results(num_channels);
  for (int ch = 0; ch < num_channels; ++ch) {
    results[ch] = numerators[ch]->toVector();
    auto dens = denominators[ch]->toVector();
    for (int i = 0; i < count; ++i) {
      if (dens[i] > 1e-6f) {
        results[ch][i] /= dens[i];
      } else {
        results[ch][i] = noisy[ch][i];
      }
    }
  }
  return results;
}

int Denoiser::block_matching_joint(
    const std::vector<std::vector<float>>& channels, int w, int h, int rx,
    int ry, bool is_step_1, const Bm3dParams& params,
    std::pair<int, int>* out_buf, const GpuSearcher::SearchResult* gpuMatch,
    int searchWindow, int maxGroupSize) {
  struct Match {
    float dist;
    int x, y;
  };

  const float* luma = channels[0].data();
  float threshold = is_step_1 ? params.max_dist_hard : params.max_dist_wiener;

  float ref_patch[64];
  extract_patch(luma, w, rx, ry, ref_patch);

  std::vector<Match> candidates;
  candidates.reserve(searchWindow * searchWindow);

  // Seed with GPU match if available
  if (gpuMatch) {
    int mx = rx + gpuMatch->x;
    int my = ry + gpuMatch->y;
    if (mx >= 0 && mx <= w - BLOCK_SIZE && my >= 0 && my <= h - BLOCK_SIZE) {
      // Re-verify the distance for an 8x8 block instead of 1x1
      float dist = compute_ssd_flat(luma, w, mx, my, ref_patch, threshold);
      if (dist < threshold) {
        candidates.push_back({dist, mx, my});
      }
    }
  }

  int half_sw = searchWindow / 2;
  int sx_start = std::max(0, rx - half_sw);
  int sx_end = std::min(w - BLOCK_SIZE, rx + half_sw);
  int sy_start = std::max(0, ry - half_sw);
  int sy_end = std::min(h - BLOCK_SIZE, ry + half_sw);

  for (int y = sy_start; y <= sy_end; ++y) {
    for (int x = sx_start; x <= sx_end; ++x) {
      if (gpuMatch && x == rx + gpuMatch->x && y == ry + gpuMatch->y) continue;

      float dist = compute_ssd_flat(luma, w, x, y, ref_patch, threshold);
      if (dist < threshold) {
        candidates.push_back({dist, x, y});
      }
    }
  }

  std::sort(candidates.begin(), candidates.end(),
            [](const Match& a, const Match& b) { return a.dist < b.dist; });

  int limit = std::min((int)candidates.size(), maxGroupSize);
  int p2_limit = 1;
  while (p2_limit * 2 <= limit) p2_limit *= 2;

  for (int i = 0; i < p2_limit; ++i) {
    out_buf[i] = {candidates[i].x, candidates[i].y};
  }
  return p2_limit;
}

float Denoiser::compute_ssd_flat(const float* img, int w, int x, int y,
                                 const float* ref_patch, float stop_thr) {
  __m256 sum = _mm256_setzero_ps();
  float stop_val = stop_thr * 64.0f;

  for (int dy = 0; dy < 8; ++dy) {
    int img_base = (y + dy) * w + x;
    int ref_base = dy * 8;
    __m256 v_img = _mm256_loadu_ps(img + img_base);
    __m256 v_ref = _mm256_loadu_ps(ref_patch + ref_base);
    __m256 diff = _mm256_sub_ps(v_img, v_ref);
    sum = _mm256_fmadd_ps(diff, diff, sum);

    if (dy % 2 == 1) {
      __m128 vlow = _mm256_castps256_ps128(sum);
      __m128 vhigh = _mm256_extractf128_ps(sum, 1);
      __m128 vsum = _mm_add_ps(vlow, vhigh);
      __m128 shuf = _mm_movehdup_ps(vsum);
      vsum = _mm_add_ps(vsum, shuf);
      shuf = _mm_movehl_ps(shuf, vsum);
      vsum = _mm_add_ss(vsum, shuf);
      if (_mm_cvtss_f32(vsum) > stop_val) return 1000000.0f;
    }
  }
  __m128 vlow = _mm256_castps256_ps128(sum);
  __m128 vhigh = _mm256_extractf128_ps(sum, 1);
  vlow = _mm_add_ps(vlow, vhigh);
  __m128 shuf = _mm_movehdup_ps(vlow);
  __m128 sums = _mm_add_ps(vlow, shuf);
  shuf = _mm_movehl_ps(shuf, sums);
  sums = _mm_add_ss(sums, shuf);
  return _mm_cvtss_f32(sums) / 64.0f;
}

void Denoiser::extract_patch(const float* img, int w, int x, int y,
                             float* out) {
  if (x + 8 <= w) {
    for (int dy = 0; dy < 8; ++dy) {
      __m256 v_row = _mm256_loadu_ps(img + (y + dy) * w + x);
      _mm256_storeu_ps(out + dy * 8, v_row);
    }
  } else {
    for (int dy = 0; dy < 8; ++dy) {
      int remaining = w - x;
      std::copy(img + (y + dy) * w + x, img + (y + dy) * w + x + remaining,
                out + dy * 8);
      for (int dx = remaining; dx < 8; ++dx)
        out[dy * 8 + dx] = out[dy * 8 + remaining - 1];
    }
  }
}

void Denoiser::dct_1d_8(float* x, const float* coeffs) {
  float tmp[8];
  std::copy(x, x + 8, tmp);
  __m256 v_tmp = _mm256_loadu_ps(tmp);
  for (int k = 0; k < 8; ++k) {
    __m256 v_coeffs = _mm256_loadu_ps(coeffs + k * 8);
    __m256 v_prod = _mm256_mul_ps(v_tmp, v_coeffs);
    __m128 vlow = _mm256_castps256_ps128(v_prod);
    __m128 vhigh = _mm256_extractf128_ps(v_prod, 1);
    vlow = _mm_add_ps(vlow, vhigh);
    __m128 shuf = _mm_movehdup_ps(vlow);
    __m128 sums = _mm_add_ps(vlow, shuf);
    shuf = _mm_movehl_ps(shuf, sums);
    sums = _mm_add_ss(sums, shuf);
    x[k] = _mm_cvtss_f32(sums);
  }
}

void Denoiser::idct_1d_8(float* x, const float* coeffs) {
  float tmp[8];
  std::copy(x, x + 8, tmp);
  for (int n = 0; n < 8; ++n) {
    __m256 v_tmp = _mm256_loadu_ps(tmp);
    __m256 v_coeffs = _mm256_loadu_ps(coeffs + n * 8);
    __m256 v_prod = _mm256_mul_ps(v_tmp, v_coeffs);
    __m128 vlow = _mm256_castps256_ps128(v_prod);
    __m128 vhigh = _mm256_extractf128_ps(v_prod, 1);
    vlow = _mm_add_ps(vlow, vhigh);
    __m128 shuf = _mm_movehdup_ps(vlow);
    __m128 sums = _mm_add_ps(vlow, shuf);
    shuf = _mm_movehl_ps(shuf, sums);
    sums = _mm_add_ss(sums, shuf);
    x[n] = _mm_cvtss_f32(sums);
  }
}

void Denoiser::transpose_8x8(float* b) {
  for (int y = 0; y < 8; ++y) {
    for (int x = y + 1; x < 8; ++x) std::swap(b[y * 8 + x], b[x * 8 + y]);
  }
}

void Denoiser::dct_2d_8x8(float* block, const float* coeffs) {
  for (int i = 0; i < 8; ++i) dct_1d_8(block + i * 8, coeffs);
  transpose_8x8(block);
  for (int i = 0; i < 8; ++i) dct_1d_8(block + i * 8, coeffs);
  transpose_8x8(block);
}

void Denoiser::idct_2d_8x8(float* block, const float* coeffs) {
  transpose_8x8(block);
  for (int i = 0; i < 8; ++i) idct_1d_8(block + i * 8, coeffs);
  transpose_8x8(block);
  for (int i = 0; i < 8; ++i) idct_1d_8(block + i * 8, coeffs);
}

void Denoiser::walsh_hadamard_1d(float* data, int n) {
  if (n == 16) {
    float a0 = data[0] + data[1];
    float a1 = data[0] - data[1];
    float a2 = data[2] + data[3];
    float a3 = data[2] - data[3];
    float a4 = data[4] + data[5];
    float a5 = data[4] - data[5];
    float a6 = data[6] + data[7];
    float a7 = data[6] - data[7];
    float a8 = data[8] + data[9];
    float a9 = data[8] - data[9];
    float a10 = data[10] + data[11];
    float a11 = data[10] - data[11];
    float a12 = data[12] + data[13];
    float a13 = data[12] - data[13];
    float a14 = data[14] + data[15];
    float a15 = data[14] - data[15];
    float b0 = a0 + a2;
    float b1 = a1 + a3;
    float b2 = a0 - a2;
    float b3 = a1 - a3;
    float b4 = a4 + a6;
    float b5 = a5 + a7;
    float b6 = a4 - a6;
    float b7 = a5 - a7;
    float b8 = a8 + a10;
    float b9 = a9 + a11;
    float b10 = a8 - a10;
    float b11 = a9 - a11;
    float b12 = a12 + a14;
    float b13 = a13 + a15;
    float b14 = a12 - a14;
    float b15 = a13 - a15;
    float c0 = b0 + b4;
    float c1 = b1 + b5;
    float c2 = b2 + b6;
    float c3 = b3 + b7;
    float c4 = b0 - b4;
    float c5 = b1 - b5;
    float c6 = b2 - b6;
    float c7 = b3 - b7;
    float c8 = b8 + b12;
    float c9 = b9 + b13;
    float c10 = b10 + b14;
    float c11 = b11 + b15;
    float c12 = b8 - b12;
    float c13 = b9 - b13;
    float c14 = b10 - b14;
    float c15 = b11 - b15;
    float d0 = c0 + c8;
    float d1 = c1 + c9;
    float d2 = c2 + c10;
    float d3 = c3 + c11;
    float d4 = c4 + c12;
    float d5 = c5 + c13;
    float d6 = c6 + c14;
    float d7 = c7 + c15;
    float d8 = c0 - c8;
    float d9 = c1 - c9;
    float d10 = c2 - c10;
    float d11 = c3 - c11;
    float d12 = c4 - c12;
    float d13 = c5 - c13;
    float d14 = c6 - c14;
    float d15 = c7 - c15;
    const float s = 0.25f;
    data[0] = d0 * s;
    data[1] = d1 * s;
    data[2] = d2 * s;
    data[3] = d3 * s;
    data[4] = d4 * s;
    data[5] = d5 * s;
    data[6] = d6 * s;
    data[7] = d7 * s;
    data[8] = d8 * s;
    data[9] = d9 * s;
    data[10] = d10 * s;
    data[11] = d11 * s;
    data[12] = d12 * s;
    data[13] = d13 * s;
    data[14] = d14 * s;
    data[15] = d15 * s;
    return;
  }
  int h = 1;
  while (h < n) {
    for (int i = 0; i < n; i += h * 2) {
      for (int j = i; j < i + h; ++j) {
        float x = data[j];
        float y = data[j + h];
        data[j] = x + y;
        data[j + h] = x - y;
      }
    }
    h *= 2;
  }
  float scale = 1.0f / std::sqrt((float)n);
  for (int i = 0; i < n; ++i) data[i] *= scale;
}

void Denoiser::transform_3d(float* stack, int group_size,
                            const DctTables& tables) {
  for (int i = 0; i < group_size; ++i)
    dct_2d_8x8(stack + i * 64, tables.dct_coeff);

  if (group_size == 16) {
    for (int i = 0; i < 64; i += 8) {
      __m256 v[16];
      for (int k = 0; k < 16; ++k) v[k] = _mm256_loadu_ps(&stack[k * 64 + i]);

      // 4 stages of WHT
      // Stage 1
      for (int k = 0; k < 16; k += 2) {
        __m256 a = v[k];
        __m256 b = v[k + 1];
        v[k] = _mm256_add_ps(a, b);
        v[k + 1] = _mm256_sub_ps(a, b);
      }
      // Stage 2
      for (int k = 0; k < 16; k += 4) {
        for (int j = 0; j < 2; ++j) {
          __m256 a = v[k + j];
          __m256 b = v[k + j + 2];
          v[k + j] = _mm256_add_ps(a, b);
          v[k + j + 2] = _mm256_sub_ps(a, b);
        }
      }
      // Stage 3
      for (int k = 0; k < 16; k += 8) {
        for (int j = 0; j < 4; ++j) {
          __m256 a = v[k + j];
          __m256 b = v[k + j + 4];
          v[k + j] = _mm256_add_ps(a, b);
          v[k + j + 4] = _mm256_sub_ps(a, b);
        }
      }
      // Stage 4
      for (int j = 0; j < 8; ++j) {
        __m256 a = v[j];
        __m256 b = v[j + 8];
        v[j] = _mm256_add_ps(a, b);
        v[j + 8] = _mm256_sub_ps(a, b);
      }

      __m256 v_scale = _mm256_set1_ps(0.25f);
      for (int k = 0; k < 16; ++k)
        _mm256_storeu_ps(&stack[k * 64 + i], _mm256_mul_ps(v[k], v_scale));
    }
  } else {
    for (int i = 0; i < 64; ++i) {
      float col[MAX_GROUP_SIZE];
      for (int k = 0; k < group_size; ++k) col[k] = stack[k * 64 + i];
      walsh_hadamard_1d(col, group_size);
      for (int k = 0; k < group_size; ++k) stack[k * 64 + i] = col[k];
    }
  }
}

void Denoiser::inverse_transform_3d(float* stack, int group_size,
                                    const DctTables& tables) {
  if (group_size == 16) {
    for (int i = 0; i < 64; i += 8) {
      __m256 v[16];
      for (int k = 0; k < 16; ++k) v[k] = _mm256_loadu_ps(&stack[k * 64 + i]);

      // Stage 1
      for (int k = 0; k < 16; k += 2) {
        __m256 a = v[k];
        __m256 b = v[k + 1];
        v[k] = _mm256_add_ps(a, b);
        v[k + 1] = _mm256_sub_ps(a, b);
      }
      // Stage 2
      for (int k = 0; k < 16; k += 4) {
        for (int j = 0; j < 2; ++j) {
          __m256 a = v[k + j];
          __m256 b = v[k + j + 2];
          v[k + j] = _mm256_add_ps(a, b);
          v[k + j + 2] = _mm256_sub_ps(a, b);
        }
      }
      // Stage 3
      for (int k = 0; k < 16; k += 8) {
        for (int j = 0; j < 4; ++j) {
          __m256 a = v[k + j];
          __m256 b = v[k + j + 4];
          v[k + j] = _mm256_add_ps(a, b);
          v[k + j + 4] = _mm256_sub_ps(a, b);
        }
      }
      // Stage 4
      for (int j = 0; j < 8; ++j) {
        __m256 a = v[j];
        __m256 b = v[j + 8];
        v[j] = _mm256_add_ps(a, b);
        v[j + 8] = _mm256_sub_ps(a, b);
      }

      __m256 v_scale = _mm256_set1_ps(0.25f);
      for (int k = 0; k < 16; ++k)
        _mm256_storeu_ps(&stack[k * 64 + i], _mm256_mul_ps(v[k], v_scale));
    }
  } else {
    for (int i = 0; i < 64; ++i) {
      float col[MAX_GROUP_SIZE];
      for (int k = 0; k < group_size; ++k) col[k] = stack[k * 64 + i];
      walsh_hadamard_1d(col, group_size);
      for (int k = 0; k < group_size; ++k) stack[k * 64 + i] = col[k];
    }
  }
  for (int i = 0; i < group_size; ++i)
    idct_2d_8x8(stack + i * 64, tables.idct_coeff);
}

// --- RGB <-> Y'CbCr of the working space (BT.2020 non-constant luminance:
// the Rec.2020 luma weights of photon::colorspace on the encoded values) ---

namespace {
constexpr float kKr = colorspace::kLumaR;
constexpr float kKg = colorspace::kLumaG;
constexpr float kKb = colorspace::kLumaB;
// Cb = (B' - Y') / (2 (1 - Kb)), Cr = (R' - Y') / (2 (1 - Kr)), offset 128.
constexpr float kCbR = -kKr / (2.0f * (1.0f - kKb));
constexpr float kCbG = -kKg / (2.0f * (1.0f - kKb));
constexpr float kCbB = 0.5f;
constexpr float kCrR = 0.5f;
constexpr float kCrG = -kKg / (2.0f * (1.0f - kKr));
constexpr float kCrB = -kKb / (2.0f * (1.0f - kKr));
constexpr float kRCr = 2.0f * (1.0f - kKr);
constexpr float kBCb = 2.0f * (1.0f - kKb);
constexpr float kGCb = -2.0f * kKb * (1.0f - kKb) / kKg;
constexpr float kGCr = -2.0f * kKr * (1.0f - kKr) / kKg;
}  // namespace

void Denoiser::rgb_to_ycbcr(const std::vector<float>& r,
                              const std::vector<float>& g,
                              const std::vector<float>& b,
                              std::vector<float>& y, std::vector<float>& cb,
                              std::vector<float>& cr) {
  int size = static_cast<int>(r.size());
  y.resize(size);
  cb.resize(size);
  cr.resize(size);

  __m256 v_yr = _mm256_set1_ps(kKr);
  __m256 v_yg = _mm256_set1_ps(kKg);
  __m256 v_yb = _mm256_set1_ps(kKb);
  __m256 v_cbr = _mm256_set1_ps(kCbR);
  __m256 v_cbg = _mm256_set1_ps(kCbG);
  __m256 v_cbb = _mm256_set1_ps(kCbB);
  __m256 v_crr = _mm256_set1_ps(kCrR);
  __m256 v_crg = _mm256_set1_ps(kCrG);
  __m256 v_crb = _mm256_set1_ps(kCrB);
  __m256 v_128 = _mm256_set1_ps(128.0f);

  int i = 0;
  for (; i <= size - 8; i += 8) {
    __m256 vr = _mm256_loadu_ps(&r[i]);
    __m256 vg = _mm256_loadu_ps(&g[i]);
    __m256 vb = _mm256_loadu_ps(&b[i]);

    __m256 vy = _mm256_fmadd_ps(vr, v_yr, _mm256_fmadd_ps(vg, v_yg, _mm256_mul_ps(vb, v_yb)));
    __m256 vcb = _mm256_add_ps(v_128, _mm256_fmadd_ps(vr, v_cbr, _mm256_fmadd_ps(vg, v_cbg, _mm256_mul_ps(vb, v_cbb))));
    __m256 vcr = _mm256_add_ps(v_128, _mm256_fmadd_ps(vr, v_crr, _mm256_fmadd_ps(vg, v_crg, _mm256_mul_ps(vb, v_crb))));

    _mm256_storeu_ps(&y[i], vy);
    _mm256_storeu_ps(&cb[i], vcb);
    _mm256_storeu_ps(&cr[i], vcr);
  }
  for (; i < size; ++i) {
    // Read all inputs first: the outputs may be the inputs (in place).
    const float vr = r[i], vg = g[i], vb = b[i];
    y[i] = kKr * vr + kKg * vg + kKb * vb;
    cb[i] = 128.0f + (kCbR * vr + kCbG * vg + kCbB * vb);
    cr[i] = 128.0f + (kCrR * vr + kCrG * vg + kCrB * vb);
  }
}

void Denoiser::ycbcr_to_rgb(const std::vector<float>& y,
                              const std::vector<float>& cb,
                              const std::vector<float>& cr,
                              std::vector<float>& r, std::vector<float>& g,
                              std::vector<float>& b) {
  int size = static_cast<int>(y.size());
  r.resize(size);
  g.resize(size);
  b.resize(size);

  __m256 v_128 = _mm256_set1_ps(128.0f);
  __m256 v_cr_r = _mm256_set1_ps(kRCr);
  __m256 v_cb_g = _mm256_set1_ps(kGCb);
  __m256 v_cr_g = _mm256_set1_ps(kGCr);
  __m256 v_cb_b = _mm256_set1_ps(kBCb);

  int i = 0;
  for (; i <= size - 8; i += 8) {
    __m256 vy = _mm256_loadu_ps(&y[i]);
    __m256 vcb = _mm256_sub_ps(_mm256_loadu_ps(&cb[i]), v_128);
    __m256 vcr = _mm256_sub_ps(_mm256_loadu_ps(&cr[i]), v_128);

    __m256 vr = _mm256_fmadd_ps(vcr, v_cr_r, vy);
    __m256 vg = _mm256_fmadd_ps(vcb, v_cb_g, _mm256_fmadd_ps(vcr, v_cr_g, vy));
    __m256 vb_val = _mm256_fmadd_ps(vcb, v_cb_b, vy);

    _mm256_storeu_ps(&r[i], vr);
    _mm256_storeu_ps(&g[i], vg);
    _mm256_storeu_ps(&b[i], vb_val);
  }
  for (; i < size; ++i) {
    // Read all inputs first: the outputs may be the inputs (in place).
    const float vy = y[i];
    const float cb_off = cb[i] - 128.0f;
    const float cr_off = cr[i] - 128.0f;
    r[i] = vy + kRCr * cr_off;
    g[i] = vy + kGCb * cb_off + kGCr * cr_off;
    b[i] = vy + kBCb * cb_off;
  }
}

// --- Separable Box Filter (O(1) per pixel via running sums) ---

void Denoiser::box_filter(const float* src, float* dst, int width, int height,
                           int radius) {
  int size = width * height;
  std::vector<float> tmp(size);

  // Horizontal pass: running sum along each row (rows in parallel)
  std::vector<int> rowIdx(height);
  std::iota(rowIdx.begin(), rowIdx.end(), 0);
  QtConcurrent::blockingMap(rowIdx, [&](int y) {
    const float* row_in = src + y * width;
    float* row_out = tmp.data() + y * width;

    float sum = 0.0f;
    // Initialize window for first pixel
    for (int x = 0; x <= radius && x < width; ++x) {
      sum += row_in[x];
    }
    row_out[0] = sum / static_cast<float>(std::min(radius + 1, width));

    for (int x = 1; x < width; ++x) {
      int add_col = x + radius;
      int rem_col = x - radius - 1;
      if (add_col < width) sum += row_in[add_col];
      if (rem_col >= 0) sum -= row_in[rem_col];
      int left = std::max(0, x - radius);
      int right = std::min(width - 1, x + radius);
      row_out[x] = sum / static_cast<float>(right - left + 1);
    }
  });

  // Vertical pass: running sum along each column
  // Process 8 columns at a time with AVX2 (column blocks in parallel)
  std::vector<int> colBlocks(width / 8);
  std::iota(colBlocks.begin(), colBlocks.end(), 0);
  QtConcurrent::blockingMap(colBlocks, [&](int block) {
    const int x = block * 8;
    __m256 v_sum = _mm256_setzero_ps();
    // Initialize window for first row
    for (int y = 0; y <= radius && y < height; ++y) {
      v_sum = _mm256_add_ps(v_sum, _mm256_loadu_ps(&tmp[y * width + x]));
    }
    float denom0 = 1.0f / static_cast<float>(std::min(radius + 1, height));
    _mm256_storeu_ps(&dst[x], _mm256_mul_ps(v_sum, _mm256_set1_ps(denom0)));

    for (int y = 1; y < height; ++y) {
      int add_row = y + radius;
      int rem_row = y - radius - 1;
      if (add_row < height) {
        v_sum = _mm256_add_ps(v_sum, _mm256_loadu_ps(&tmp[add_row * width + x]));
      }
      if (rem_row >= 0) {
        v_sum = _mm256_sub_ps(v_sum, _mm256_loadu_ps(&tmp[rem_row * width + x]));
      }
      int top = std::max(0, y - radius);
      int bottom = std::min(height - 1, y + radius);
      float inv_count = 1.0f / static_cast<float>(bottom - top + 1);
      _mm256_storeu_ps(&dst[y * width + x], _mm256_mul_ps(v_sum, _mm256_set1_ps(inv_count)));
    }
  });
  int x = (width / 8) * 8;
  // Scalar tail for remaining columns
  for (; x < width; ++x) {
    float sum = 0.0f;
    for (int y = 0; y <= radius && y < height; ++y) {
      sum += tmp[y * width + x];
    }
    dst[x] = sum / static_cast<float>(std::min(radius + 1, height));

    for (int y = 1; y < height; ++y) {
      int add_row = y + radius;
      int rem_row = y - radius - 1;
      if (add_row < height) sum += tmp[add_row * width + x];
      if (rem_row >= 0) sum -= tmp[rem_row * width + x];
      int top = std::max(0, y - radius);
      int bottom = std::min(height - 1, y + radius);
      dst[y * width + x] = sum / static_cast<float>(bottom - top + 1);
    }
  }
}

// --- Guided Filter ---

void Denoiser::guided_filter(const float* guide, const float* input,
                              float* output, int width, int height, int radius,
                              float eps) {
  int size = width * height;

  std::vector<float> mean_I(size), mean_p(size);
  std::vector<float> mean_II(size), mean_Ip(size);
  std::vector<float> II(size), Ip(size);

  // Compute I*I and I*p element-wise with SIMD
  __m256 v_eps = _mm256_set1_ps(eps);
  int i = 0;
  for (; i <= size - 8; i += 8) {
    __m256 vI = _mm256_loadu_ps(&guide[i]);
    __m256 vp = _mm256_loadu_ps(&input[i]);
    _mm256_storeu_ps(&II[i], _mm256_mul_ps(vI, vI));
    _mm256_storeu_ps(&Ip[i], _mm256_mul_ps(vI, vp));
  }
  for (; i < size; ++i) {
    II[i] = guide[i] * guide[i];
    Ip[i] = guide[i] * input[i];
  }

  // Box filter all inputs
  box_filter(guide, mean_I.data(), width, height, radius);
  box_filter(input, mean_p.data(), width, height, radius);
  box_filter(II.data(), mean_II.data(), width, height, radius);
  box_filter(Ip.data(), mean_Ip.data(), width, height, radius);

  // Compute a and b coefficients with SIMD
  std::vector<float> a(size), b(size);
  i = 0;
  for (; i <= size - 8; i += 8) {
    __m256 v_mI = _mm256_loadu_ps(&mean_I[i]);
    __m256 v_mp = _mm256_loadu_ps(&mean_p[i]);
    __m256 v_mII = _mm256_loadu_ps(&mean_II[i]);
    __m256 v_mIp = _mm256_loadu_ps(&mean_Ip[i]);

    // var_I = mean_II - mean_I^2
    __m256 v_var = _mm256_sub_ps(v_mII, _mm256_mul_ps(v_mI, v_mI));
    // cov_Ip = mean_Ip - mean_I * mean_p
    __m256 v_cov = _mm256_sub_ps(v_mIp, _mm256_mul_ps(v_mI, v_mp));
    // a = cov / (var + eps)
    __m256 v_a = _mm256_div_ps(v_cov, _mm256_add_ps(v_var, v_eps));
    // b = mean_p - a * mean_I
    __m256 v_b = _mm256_sub_ps(v_mp, _mm256_mul_ps(v_a, v_mI));

    _mm256_storeu_ps(&a[i], v_a);
    _mm256_storeu_ps(&b[i], v_b);
  }
  for (; i < size; ++i) {
    float var_I = mean_II[i] - mean_I[i] * mean_I[i];
    float cov_Ip = mean_Ip[i] - mean_I[i] * mean_p[i];
    a[i] = cov_Ip / (var_I + eps);
    b[i] = mean_p[i] - a[i] * mean_I[i];
  }

  // Box filter a and b
  std::vector<float> mean_a(size), mean_b(size);
  box_filter(a.data(), mean_a.data(), width, height, radius);
  box_filter(b.data(), mean_b.data(), width, height, radius);

  // Output: q = mean_a * guide + mean_b
  i = 0;
  for (; i <= size - 8; i += 8) {
    __m256 vI = _mm256_loadu_ps(&guide[i]);
    __m256 v_ma = _mm256_loadu_ps(&mean_a[i]);
    __m256 v_mb = _mm256_loadu_ps(&mean_b[i]);
    __m256 vq = _mm256_fmadd_ps(v_ma, vI, v_mb);
    _mm256_storeu_ps(&output[i], vq);
  }
  for (; i < size; ++i) {
    output[i] = mean_a[i] * guide[i] + mean_b[i];
  }
}

// --- Multi-Scale Guided Filter ---

void Denoiser::multiscale_guided_filter(const float* guide, const float* input,
                                         float* output, int width, int height,
                                         int baseRadius, float chromaStrength) {
  int size = width * height;
  // Scale chromaStrength from 0-100 to an epsilon multiplier
  float epsScale = std::clamp(chromaStrength, 0.0f, 100.0f) / 50.0f;

  int r1 = std::max(1, baseRadius / 2);
  int r2 = baseRadius;
  int r3 = baseRadius * 2;

  // Epsilons tuned for [0-255] Cb/Cr range (typical noise variance ~10-60)
  // Scale 1: Fine detail — preserve edges, smooth small speckle
  std::vector<float> pass1(size);
  guided_filter(guide, input, pass1.data(), width, height, r1, 1.0f * epsScale);

  // Scale 2: Medium blotches
  std::vector<float> pass2(size);
  guided_filter(guide, pass1.data(), pass2.data(), width, height, r2, 4.0f * epsScale);

  // Scale 3: Coarse blotches
  guided_filter(guide, pass2.data(), output, width, height, r3, 10.0f * epsScale);
}

}  // namespace photon
