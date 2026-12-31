#include "RawEngine.h"
#include "DeviceMemory.h"

#include <memory>
#include <QPointer>
#include <cstring>

#include <QCoreApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMutexLocker>
#include <QRgba64>
#include <QRgbaFloat>
#include <QTransform>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <numeric>
#include <vector>
#if defined(__AVX2__) || defined(__SSE2__) || defined(_M_X64) || defined(_M_IX86_FP)
#include <immintrin.h>
#endif

#include "../components/ToneLutProvider.h"
#include "../components/ToneMaskProvider.h"
#include "../managers/AppStateManager.h"
#include "../managers/EditStack.h"
#include "../managers/LogManager.h"
#include "../managers/PreviewManager.h"
#include "CrashReporter.h"
#include "Calibration.h"
#include "Denoiser.h"
#include "SceneWhite.h"
#include "ToneMask.h"
#include "AiSegmenter.h"
#include "PhotoId.h"
#include "ColorSpace.h"
#include "RawDecode.h"
#include "ToneMath.h"
#include "DevelopProfile.h"
#include "GpuSearcher.h"
#include "LensFun.h"
#include "WhiteBalance.h"
#include "ImageDecoder.h"

using namespace photon;

// --- Static Math Helpers for Histogram ---
static float smoothstep(float edge0, float edge1, float x) {
  float t = std::clamp((x - edge0) / (edge1 - edge0), 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

static float lerpF(float a, float b, float t) { return a + t * (b - a); }

static float srgb_to_linear_hist(float c) {
  return (c <= 0.04045f) ? (c / 12.92f)
                         : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

static float linear_to_srgb_hist(float c) {
  return (c <= 0.0031308f) ? (c * 12.92f)
                           : (1.055f * std::pow(c, 1.0f / 2.4f) - 0.055f);
}

struct HSV {
  float h, s, v;
};
static HSV rgb_to_hsv_cpp(float r, float g, float b) {
  float max_val = std::max({r, g, b});
  float min_val = std::min({r, g, b});
  float delta = max_val - min_val;
  float h = 0.0f;
  if (delta > 0.0001f) {
    if (max_val == r)
      h = 60.0f * std::fmod(((g - b) / delta), 6.0f);
    else if (max_val == g)
      h = 60.0f * (((b - r) / delta) + 2.0f);
    else
      h = 60.0f * (((r - g) / delta) + 4.0f);
  }
  if (h < 0.0f) h += 360.0f;
  return {h, max_val > 0.0001f ? delta / max_val : 0.0f, max_val};
}

static void hsv_to_rgb_cpp(float h, float s, float v, float& r, float& g,
                           float& b) {
  float c = v * s;
  float x = c * (1.0f - std::abs(std::fmod(h / 60.0f, 2.0f) - 1.0f));
  float m = v - c;
  if (h < 60.0f) {
    r = c;
    g = x;
    b = 0;
  } else if (h < 120.0f) {
    r = x;
    g = c;
    b = 0;
  } else if (h < 180.0f) {
    r = 0;
    g = c;
    b = x;
  } else if (h < 240.0f) {
    r = 0;
    g = x;
    b = c;
  } else if (h < 300.0f) {
    r = x;
    g = 0;
    b = c;
  } else {
    r = c;
    g = 0;
    b = x;
  }
  r += m;
  g += m;
  b += m;
}

static float get_hsl_influence_cpp(float hue, float center, float width) {
  float dist =
      std::min(std::abs(hue - center), 360.0f - std::abs(hue - center));
  float effectiveWidth = std::max(width * 1.25f, 1e-6f);
  float falloff = dist / (effectiveWidth * 0.5f);
  return std::exp(-0.85f * falloff * falloff);
}

static void apply_region_tint_cpp(float& r, float& g, float& b, float hue,
                                  float sat, float lum) {
  float tr, tg, tb;
  hsv_to_rgb_cpp(hue, sat / 100.0f, 1.0f, tr, tg, tb);
  r = lerpF(r, r * tr, sat / 100.0f) * (1.0f + lum / 100.0f);
  g = lerpF(g, g * tg, sat / 100.0f) * (1.0f + lum / 100.0f);
  b = lerpF(b, b * tb, sat / 100.0f) * (1.0f + lum / 100.0f);
}

static float compute_target_luma_hist(float luma, float stops) {
  if (stops == 0.0f) return luma;
  float target = luma * std::pow(2.0f, stops);
  if (target > 1.0f) {
    float over = target - 1.0f;
    target = 1.0f + over / (1.0f + over * 1.25f);
  }
  return std::max(target, 0.0f);
}

static void apply_luma_target_hist(float& r, float& g, float& b, float lumaIn,
                                   float targetLuma) {
  targetLuma = std::max(targetLuma, 0.0f);
  float safeLuma = std::max(lumaIn, 1e-4f);
  float lumaRatio = targetLuma / safeLuma;
  float maxRatio = photon::tone::liftCap(lumaIn);
  float safeRatio = std::clamp(lumaRatio, 0.0f, maxRatio);
  r *= safeRatio;
  g *= safeRatio;
  b *= safeRatio;
}

struct Vec3fHist {
  float r;
  float g;
  float b;
};

static Vec3fHist clamp_vec3_hist(const Vec3fHist& c, float lo, float hi) {
  return {std::clamp(c.r, lo, hi), std::clamp(c.g, lo, hi),
          std::clamp(c.b, lo, hi)};
}

#if defined(__SSE2__) || defined(_M_X64) || defined(_M_IX86_FP)
static inline __m128 load_rgb16_norm_hist_sse(const ushort* p) {
  constexpr float invU16 = 1.0f / 65535.0f;
  return _mm_mul_ps(_mm_set_ps(0.0f, float(p[2]), float(p[1]), float(p[0])),
                    _mm_set1_ps(invU16));
}
#endif

#if defined(__AVX2__)
static inline __m128 load_rgb16_norm_hist_avx2(const ushort* p) {
  alignas(16) uint16_t lanes[8] = {p[0], p[1], p[2], 0, 0, 0, 0, 0};
  const __m128i packed16 =
      _mm_load_si128(reinterpret_cast<const __m128i*>(lanes));
  const __m256i expanded32 = _mm256_cvtepu16_epi32(packed16);
  const __m256 asFloat = _mm256_mul_ps(_mm256_cvtepi32_ps(expanded32),
                                       _mm256_set1_ps(1.0f / 65535.0f));
  return _mm256_castps256_ps128(asFloat);
}
#endif

static Vec3fHist sample_source_linear_bilinear_hist(const ushort* src,
                                                    int width, int height,
                                                    float u, float v) {
  u = std::clamp(u, 0.0f, 1.0f);
  v = std::clamp(v, 0.0f, 1.0f);

  const float xf = u * float(width) - 0.5f;
  const float yf = v * float(height) - 0.5f;
  const int x0 = int(std::floor(xf));
  const int y0 = int(std::floor(yf));
  const int x1 = x0 + 1;
  const int y1 = y0 + 1;
  const float tx = xf - float(x0);
  const float ty = yf - float(y0);

  auto sample_ptr = [src, width, height](int x, int y) {
    x = std::clamp(x, 0, width - 1);
    y = std::clamp(y, 0, height - 1);
    return src + (y * width + x) * 3;
  };

  const ushort* p00 = sample_ptr(x0, y0);
  const ushort* p10 = sample_ptr(x1, y0);
  const ushort* p01 = sample_ptr(x0, y1);
  const ushort* p11 = sample_ptr(x1, y1);

#if defined(__AVX2__)
  const __m128 c00 = load_rgb16_norm_hist_avx2(p00);
  const __m128 c10 = load_rgb16_norm_hist_avx2(p10);
  const __m128 c01 = load_rgb16_norm_hist_avx2(p01);
  const __m128 c11 = load_rgb16_norm_hist_avx2(p11);

  const __m256 cTopBottom0 =
      _mm256_insertf128_ps(_mm256_castps128_ps256(c00), c01, 1);
  const __m256 cTopBottom1 =
      _mm256_insertf128_ps(_mm256_castps128_ps256(c10), c11, 1);
  const __m256 txV = _mm256_set1_ps(tx);
  const __m256 oneMinusTxV = _mm256_set1_ps(1.0f - tx);
  const __m256 horiz =
      _mm256_add_ps(_mm256_mul_ps(cTopBottom0, oneMinusTxV),
                    _mm256_mul_ps(cTopBottom1, txV));

  const __m256 top = _mm256_permute2f128_ps(horiz, horiz, 0x00);
  const __m256 bottom = _mm256_permute2f128_ps(horiz, horiz, 0x11);
  const __m256 out = _mm256_add_ps(_mm256_mul_ps(top, _mm256_set1_ps(1.0f - ty)),
                                   _mm256_mul_ps(bottom, _mm256_set1_ps(ty)));

  alignas(16) float packed[4];
  _mm_store_ps(packed, _mm256_castps256_ps128(out));
  return {srgb_to_linear_hist(packed[0]), srgb_to_linear_hist(packed[1]),
          srgb_to_linear_hist(packed[2])};
#elif defined(__SSE2__) || defined(_M_X64) || defined(_M_IX86_FP)
  const __m128 c00 = load_rgb16_norm_hist_sse(p00);
  const __m128 c10 = load_rgb16_norm_hist_sse(p10);
  const __m128 c01 = load_rgb16_norm_hist_sse(p01);
  const __m128 c11 = load_rgb16_norm_hist_sse(p11);

  const __m128 txV = _mm_set1_ps(tx);
  const __m128 oneMinusTxV = _mm_set1_ps(1.0f - tx);
  const __m128 top =
      _mm_add_ps(_mm_mul_ps(c00, oneMinusTxV), _mm_mul_ps(c10, txV));
  const __m128 bottom =
      _mm_add_ps(_mm_mul_ps(c01, oneMinusTxV), _mm_mul_ps(c11, txV));
  const __m128 out = _mm_add_ps(_mm_mul_ps(top, _mm_set1_ps(1.0f - ty)),
                                _mm_mul_ps(bottom, _mm_set1_ps(ty)));

  alignas(16) float packed[4];
  _mm_store_ps(packed, out);
  return {srgb_to_linear_hist(packed[0]), srgb_to_linear_hist(packed[1]),
          srgb_to_linear_hist(packed[2])};
#else
  constexpr float invU16 = 1.0f / 65535.0f;
  const Vec3fHist c00{p00[0] * invU16, p00[1] * invU16, p00[2] * invU16};
  const Vec3fHist c10{p10[0] * invU16, p10[1] * invU16, p10[2] * invU16};
  const Vec3fHist c01{p01[0] * invU16, p01[1] * invU16, p01[2] * invU16};
  const Vec3fHist c11{p11[0] * invU16, p11[1] * invU16, p11[2] * invU16};

  const float topR = lerpF(c00.r, c10.r, tx);
  const float topG = lerpF(c00.g, c10.g, tx);
  const float topB = lerpF(c00.b, c10.b, tx);
  const float bottomR = lerpF(c01.r, c11.r, tx);
  const float bottomG = lerpF(c01.g, c11.g, tx);
  const float bottomB = lerpF(c01.b, c11.b, tx);
  return {srgb_to_linear_hist(lerpF(topR, bottomR, ty)),
          srgb_to_linear_hist(lerpF(topG, bottomG, ty)),
          srgb_to_linear_hist(lerpF(topB, bottomB, ty))};
#endif
}

static Vec3fHist photon001_gaussian_sigma1_axis_hist(const ushort* src,
                                                     int width, int height,
                                                     float u, float v,
                                                     float axisX,
                                                     float axisY) {
  Vec3fHist blur = sample_source_linear_bilinear_hist(src, width, height, u, v);
  blur.r *= 0.39894347f;
  blur.g *= 0.39894347f;
  blur.b *= 0.39894347f;

  auto tapPair = [&](float offset, float weight) {
    const float du = axisX * offset / float(width);
    const float dv = axisY * offset / float(height);
    Vec3fHist p =
        sample_source_linear_bilinear_hist(src, width, height, u + du, v + dv);
    Vec3fHist n =
        sample_source_linear_bilinear_hist(src, width, height, u - du, v - dv);
    blur.r += (p.r + n.r) * weight;
    blur.g += (p.g + n.g) * weight;
    blur.b += (p.b + n.b) * weight;
  };

  tapPair(1.18242552f, 0.29596257f);
  tapPair(3.02931223f, 0.00456569f);
  return blur;
}

static Vec3fHist photon001_gaussian_sigma35_axis_hist(const ushort* src,
                                                      int width, int height,
                                                      float u, float v,
                                                      float axisX,
                                                      float axisY) {
  Vec3fHist blur = sample_source_linear_bilinear_hist(src, width, height, u, v);
  blur.r *= 0.11398719f;
  blur.g *= 0.11398719f;
  blur.b *= 0.11398719f;

  auto tapPair = [&](float offset, float weight) {
    const float du = axisX * offset / float(width);
    const float dv = axisY * offset / float(height);
    Vec3fHist p =
        sample_source_linear_bilinear_hist(src, width, height, u + du, v + dv);
    Vec3fHist n =
        sample_source_linear_bilinear_hist(src, width, height, u - du, v - dv);
    blur.r += (p.r + n.r) * weight;
    blur.g += (p.g + n.g) * weight;
    blur.b += (p.b + n.b) * weight;
  };

  tapPair(1.46942595f, 0.20624514f);
  tapPair(3.42905340f, 0.13826867f);
  tapPair(5.38960340f, 0.06731104f);
  tapPair(7.35154728f, 0.02378969f);
  tapPair(9.31528835f, 0.00610264f);
  tapPair(11.28114775f, 0.00113588f);
  tapPair(13.24935770f, 0.00015335f);
  return blur;
}

static Vec3fHist photon001_separable_gaussian_hist(const ushort* src, int width,
                                                   int height, float u, float v,
                                                   bool coarse) {
  auto horizontal = [&](float vv) -> Vec3fHist {
    return coarse ? photon001_gaussian_sigma35_axis_hist(src, width, height, u,
                                                         vv, 1.0f, 0.0f)
                  : photon001_gaussian_sigma1_axis_hist(src, width, height, u,
                                                        vv, 1.0f, 0.0f);
  };

  const float centerWeight = coarse ? 0.11398719f : 0.39894347f;
  Vec3fHist blur = horizontal(v);
  blur.r *= centerWeight;
  blur.g *= centerWeight;
  blur.b *= centerWeight;

  auto tapPair = [&](float offset, float weight) {
    const float dv = offset / float(height);
    Vec3fHist p = horizontal(v + dv);
    Vec3fHist n = horizontal(v - dv);
    blur.r += (p.r + n.r) * weight;
    blur.g += (p.g + n.g) * weight;
    blur.b += (p.b + n.b) * weight;
  };

  if (coarse) {
    tapPair(1.46942595f, 0.20624514f);
    tapPair(3.42905340f, 0.13826867f);
    tapPair(5.38960340f, 0.06731104f);
    tapPair(7.35154728f, 0.02378969f);
    tapPair(9.31528835f, 0.00610264f);
    tapPair(11.28114775f, 0.00113588f);
    tapPair(13.24935770f, 0.00015335f);
  } else {
    tapPair(1.18242552f, 0.29596257f);
    tapPair(3.02931223f, 0.00456569f);
  }
  return blur;
}

static Vec3fHist compute_fine_blur_hist(const ushort* src, int width, int height,
                                        float u, float v) {
  return photon001_separable_gaussian_hist(src, width, height, u, v, false);
}

static Vec3fHist compute_coarse_blur_hist(const ushort* src, int width,
                                          int height, float u, float v) {
  return photon001_separable_gaussian_hist(src, width, height, u, v, true);
}

constexpr float PHOTON001_FLARE_LINEAR_HIST = 0.000244140625f;  // 2^-12
constexpr float PHOTON001_FLARE_LOG_HIST = -12.0f;
constexpr float PHOTON001_EPS_HIST = 0.00000190734f;

static Vec3fHist eval_undo_render_curve_hist(const Vec3fHist& col) {
  constexpr float eps = 0.00001f;
  const float fMin = std::min({col.r, col.g, col.b});
  const float fMax = std::max({col.r, col.g, col.b});
  const float tMin = std::pow(fMin, 3.14453125f);
  const float tMax = std::pow(fMax, 3.14453125f);
  const float nMin = std::pow(fMin, 0.8125f) * 0.3828125f * (1.0f - tMin) +
                     (1.0f - std::pow(1.0f - fMin, 0.69140625f)) * tMin;
  const float nMax = std::pow(fMax, 0.8125f) * 0.3828125f * (1.0f - tMax) +
                     (1.0f - std::pow(1.0f - fMax, 0.69140625f)) * tMax;
  const float scale = (nMax - nMin) / (fMax - fMin + eps);
  return {(col.r - fMin) * scale + nMin, (col.g - fMin) * scale + nMin,
          (col.b - fMin) * scale + nMin};
}

static float photon001_working_luma_linear_hist(const Vec3fHist& c) {
  Vec3fHist clamped = clamp_vec3_hist(c, 0.0001f, 0.999f);
  // linear Rec.2020 -> ProPhoto (as ImageDeveloper)
  Vec3fHist prophoto{
      0.83527615f * clamped.r + 0.04872147f * clamped.g +
          0.11602142f * clamped.b,
      0.05413021f * clamped.r + 0.92893104f * clamped.g +
          0.01698558f * clamped.b,
      -0.00239579f * clamped.r + 0.03638952f * clamped.g +
          0.96602152f * clamped.b};
  Vec3fHist unmapped =
      clamp_vec3_hist(eval_undo_render_curve_hist(prophoto), 0.0f, 1.0f);
  return std::max(unmapped.r * 0.30f + unmapped.g * 0.59f + unmapped.b * 0.11f,
                  PHOTON001_EPS_HIST);
}

static float photon001_encode_log_luma_hist(float linearLuma) {
  return std::log2(std::max(linearLuma + PHOTON001_FLARE_LINEAR_HIST,
                            PHOTON001_EPS_HIST));
}

static float photon001_log_luma_hist(const Vec3fHist& c) {
  return photon001_encode_log_luma_hist(photon001_working_luma_linear_hist(c));
}

struct OklabHist {
  float L;
  float a;
  float b;
};

// OKLab of the working space (linear Rec.2020, ColorSpace.h).
static OklabHist linear_rgb_to_oklab_hist(float r, float g, float b) {
  OklabHist lab;
  photon::colorspace::rec2020ToOklab(r, g, b, lab.L, lab.a, lab.b);
  return lab;
}

static void oklab_to_linear_rgb_hist(const OklabHist& lab, float& r, float& g,
                                     float& b) {
  photon::colorspace::oklabToRec2020(lab.L, lab.a, lab.b, r, g, b);
}


static void oklab_to_linear_rgb_gamut_hist(const OklabHist& lab, float& r,
                                            float& g, float& b) {
  oklab_to_linear_rgb_hist(lab, r, g, b);
  const float mn = std::min({r, g, b});
  const float mx = std::max({r, g, b});
  if (mn >= 0.0f && mx <= 1.0f) return;

  float lo = 0.0f;
  float hi = 1.0f;
  for (int i = 0; i < 6; ++i) {
    const float mid = 0.5f * (lo + hi);
    float cr, cg, cb;
    oklab_to_linear_rgb_hist({lab.L, lab.a * mid, lab.b * mid}, cr, cg, cb);
    const float cMn = std::min({cr, cg, cb});
    const float cMx = std::max({cr, cg, cb});
    if (cMn >= 0.0f && cMx <= 1.0f) {
      lo = mid;
    } else {
      hi = mid;
    }
  }
  oklab_to_linear_rgb_hist({lab.L, lab.a * lo, lab.b * lo}, r, g, b);
}

static Vec3fHist apply_photon001_tone_ranges_hist(
    const Vec3fHist& color, const Vec3fHist& blurredFine,
    const Vec3fHist& blurredCoarse, float highlightsAmt, float shadowsAmt,
    float whitesAmt, float blacksAmt, float clarityAmt, float sceneDetailScale,
    float bandScale, const photon::tone::ToneMaskSample& maskSample,
    float exposureEv, float hlCenter) {
  // Same math as the CPU export (ToneMath.h). (The detail here comes from
  // linear-RGB blurs - an estimate; the export and preview blur in log.)
  const float srcGrayLinear = photon001_working_luma_linear_hist(color);
  const float srcGrayLog = photon001_encode_log_luma_hist(srcGrayLinear);
  const float blurFineLog = photon001_log_luma_hist(blurredFine);
  const float blurCoarseLog = photon001_log_luma_hist(blurredCoarse);
  const float actualLog = photon::tone::encodeLogLuma(photon::colorspace::luma(
      std::max(color.r, 0.0f), std::max(color.g, 0.0f), std::max(color.b, 0.0f)));
  const float maxLog =
      std::log2(std::max({color.r, color.g, color.b, 1e-6f}));
  const float bandLog =
      photon::tone::maskLogExposed(maskSample, actualLog, exposureEv);
  const photon::tone::ToneRangeResult r = photon::tone::toneRangeStops(
      srcGrayLog, bandLog, actualLog, maxLog, blurFineLog,
      blurCoarseLog, highlightsAmt, shadowsAmt, whitesAmt, blacksAmt,
      clarityAmt, sceneDetailScale, bandScale, hlCenter);
  const float targetLuma = photon::tone::toneRangeTargetLuma(srcGrayLog, r);
  Vec3fHist out = color;
  apply_luma_target_hist(out.r, out.g, out.b, srcGrayLinear, targetLuma);
  return out;
}

RawEngine::RawEngine(QObject* parent)
    : QObject(parent), m_processor(std::make_unique<LibRaw>()) {
  m_denoiseEnabled = true;
  // Low memory (a 4 GB iPhone allows the app ~2.3 GB): edit a half-size
  // source, like a phone editor's smart preview; exports decode full size.
  m_halfSize = photon::lowMemoryDevice();
  updateProcessingParams();

  // Initialize default tone curve (identity: endpoints only)
  QVariantList defaultPts;
  QVariantMap p0, p1;
  p0["x"] = 0.0;
  p0["y"] = 0.0;
  p1["x"] = 1.0;
  p1["y"] = 1.0;
  defaultPts << p0 << p1;
  m_toneCurveLuma = defaultPts;
  m_toneCurveRed = defaultPts;
  m_toneCurveGreen = defaultPts;
  m_toneCurveBlue = defaultPts;
  rebuildToneLut();

  // Masks follow the displayed frame (a bake, crop mode, another photo).
  connect(this, &RawEngine::imageLoaded, this, &RawEngine::updateMaskFrame);
  connect(&m_guideWatcher,
          &QFutureWatcher<std::shared_ptr<const photon::mask::Guide>>::finished,
          this, [this]() {
            if (m_guidePending) {  // the frame changed meanwhile
              m_guidePending = false;
              m_guideStale = true;
              ensureMaskGuide();
              return;
            }
            m_maskGuide = m_guideWatcher.result();
            m_maskRenderer.setGuide(m_maskGuide);
            requestHistogramUpdate();
          });
  connect(this, &RawEngine::geometryBakedChanged, this,
          &RawEngine::updateMaskFrame);
  // AI masks: a new image (load, bake) settles their source key (lens,
  // spots) and may bring their input: re-resolve (cached rasters attach,
  // missing ones start a job).
  connect(this, &RawEngine::imageLoaded, this, [this]() {
    if (photon::ai::segment::hasAiComponents(m_masks)) masksEdited();
  });
  connect(&m_aiMaskWatcher, &QFutureWatcher<QString>::finished, this, [this]() {
    m_aiMaskBusy = false;
    m_aiMaskError = m_aiMaskWatcher.result();
    // Components still without a raster failed: not retried for this photo.
    QStringList missing;
    const QJsonArray masks = resolvedMasks();
    photon::ai::segment::resolveMasks(masks, aiSourceKey(),
                                      photon::ai::segment::cacheDir(m_source),
                                      QImage(), &missing);
    const QByteArray key = aiSourceKey();
    for (const QString& at : missing) {
      const QStringList ij = at.split(QLatin1Char('/'));
      const QJsonObject c = masks.at(ij.value(0).toInt()).toObject()
                                .value(QStringLiteral("components")).toArray()
                                .at(ij.value(1).toInt()).toObject();
      m_aiMaskFailed.insert(photon::ai::segment::rasterKey(photon::mask::componentFromJson(c), key));
    }
    if (!m_aiMaskError.isEmpty())
      LogManager::instance()->log(
          QStringLiteral("[ RawEngine.cpp ] - AI mask failed: ") + m_aiMaskError, PHOTON_WARNING);
    emit aiMaskStateChanged();
    masksEdited();
    // The library preview develops from the rasters now cached.
    if (m_aiMaskError.isEmpty()) m_previewRefreshTimer.start();
    if (m_aiMaskPending) {
      m_aiMaskPending = false;
      ensureAiMasks();
    }
  });

  // Initialize histogram bins
  for (int i = 0; i < 256; ++i) {
    m_histRed.append(0.0f);
    m_histGreen.append(0.0f);
    m_histBlue.append(0.0f);
    m_histLuma.append(0.0f);
  }

  // Debounce preview refresh: coalesce rapid edits into one preview task
  m_previewRefreshTimer.setSingleShot(true);
  m_previewRefreshTimer.setInterval(2000);
  connect(&m_previewRefreshTimer, &QTimer::timeout, this, [this]() {
    if (!m_source.isEmpty() && photon::PreviewManager::instance()) {
      photon::PreviewManager::instance()->refreshPreview(m_source);
    }
  });

  // Lens settings re-bake the develop source once they settle (a slider
  // drag emits many changes).
  m_lensBakeTimer.setSingleShot(true);
  m_lensBakeTimer.setInterval(250);
  connect(&m_lensBakeTimer, &QTimer::timeout, this, [this]() {
    if (lensBakeKey() != m_bakedLensKey) refreshBake();
  });

  // Edge-aware tone mask for the GPU preview (local tone mapping).
  m_toneMaskTimer.setSingleShot(true);
  m_toneMaskTimer.setInterval(80);
  connect(&m_toneMaskTimer, &QTimer::timeout, this, &RawEngine::updateToneMask);
  connect(&m_toneMaskWatcher, &QFutureWatcher<ToneMaskJob>::finished, this,
          [this]() {
            const ToneMaskJob job = m_toneMaskWatcher.result();
            if (job.generation != m_toneMaskGeneration) {
              scheduleToneMaskUpdate();  // stale: the source changed meanwhile
              return;
            }
            if (job.encoded.isNull()) {
              // The displayed source is created lazily on the first paint:
              // retry a few times.
              if (m_isLoaded && m_toneMaskRetries++ < 10)
                QTimer::singleShot(250, this, [this]() { updateToneMask(); });
              return;
            }
            m_toneMaskRetries = 0;
            if (auto* provider = ToneMaskProvider::instance())
              provider->updateMask(job.encoded);
            m_toneMaskSize = job.encoded.size();
            ++m_toneMaskVersion;
            emit toneMaskChanged();
          });
  for (auto sig : {&RawEngine::imageLoaded, &RawEngine::sourcePixelsChanged,
                   &RawEngine::temperatureKelvinChanged, &RawEngine::tintChanged,
                   &RawEngine::temperatureChanged, &RawEngine::geometryBakedChanged}) {
    connect(this, sig, this, &RawEngine::scheduleToneMaskUpdate);
  }

  // Denoise engine is a global Settings choice.
  connect(::AppStateManager::instance(), &::AppStateManager::denoiseEngineChanged,
          this, &RawEngine::onDenoiseEngineChanged);

  // AI denoise: debounced re-blend of the develop source, and job results.
  m_aiBlendTimer.setSingleShot(true);
  m_aiBlendTimer.setInterval(120);
  connect(&m_aiBlendTimer, &QTimer::timeout, this, [this]() {
    if (!m_isLoaded || m_isBitmap) return;
    if (m_geometryBaked && !m_inCropMode) {
      // The baked buffer derives from the develop source: rebuild it (the
      // blend is applied when the source is re-created).
      reloadWithGeometry();
      return;
    }
    // The blend touches every pixel: in a worker, never next to a running
    // histogram job (it reads the pixels without the lock). Try again
    // shortly when either is busy.
    if (m_aiBlendWatcher.isRunning() || m_histogramUpdatePending) {
      m_aiBlendTimer.start();
      return;
    }
    m_aiBlendRunning = true;
    const int loadId = m_currentLoadId;
    m_aiBlendWatcher.setFuture(QtConcurrent::run([this, loadId]() {
      QMutexLocker locker(&m_processorMutex);
      if (loadId != m_currentLoadId) return;  // another photo by now
      applyAiBlendLocked();
    }));
  });
  connect(&m_aiBlendWatcher, &QFutureWatcher<void>::finished, this, [this]() {
    m_aiBlendRunning = false;
    if (!m_isLoaded) return;
    emit sourcePixelsChanged();
    requestHistogramUpdate();
  });
  connect(&m_aiWatcher, &QFutureWatcher<AiJobResult>::finished, this, [this]() {
    if (m_aiWatcher.future().resultCount() == 0) return;  // the emptied watcher (below)
    AiJobResult r = m_aiWatcher.result();
    // The finished future keeps its result (the full-size product) until the
    // next job: drop it once this handler is done.
    QTimer::singleShot(0, this, [this]() {
      if (!m_aiWatcher.isRunning()) m_aiWatcher.setFuture(QFuture<AiJobResult>());
    });
    if (r.source == m_aiRunningSource) {
      m_aiRunning = false;
      m_aiRunningSource.clear();
    }
    if (r.source != m_source) return;  // photo changed meanwhile
    using photon::ai::Status;
    if (r.status != Status::Aborted) {
      // Anything but success means Classic for this photo.
      m_aiSupport = r.status == Status::Ok ? 1 : 0;
      m_aiSupportSource = r.source;
    }
    switch (r.status) {
      case Status::Ok:
        {
          QMutexLocker locker(&m_processorMutex);
          // Low memory: keep the product at the (half-size) source's size, so
          // the full-size one (~300 MB at 24 MP) is not held while editing;
          // previews of this photo develop at that size too.
          if (photon::lowMemoryDevice() && m_processedImage &&
              m_processedImage->width < r.product->width &&
              m_processedImage->height < r.product->height) {
            r.product = photon::ai::resizedProduct(*r.product, m_processedImage->width,
                                                   m_processedImage->height);
          }
          m_aiProduct = r.product;
          m_aiProductSource = r.source;
        }
        photon::ai::shareProduct(r.source, r.product);
        m_aiTargetAmount = wantsAiDenoise() ? m_denoiseAmount / 100.0f : 0.0f;
        m_aiTargetColor = wantsAiDenoise() ? m_denoiseColor / 100.0f : 0.0f;
        {
          // Short: the panel line is narrow. "AI · Linear · GPU"
          // The device only when the model ran now (a cached result: none).
          const photon::ai::Model model = r.product->model;
          const QString device = photon::ai::deviceDescription(model);
          const QString name = QLatin1String(photon::ai::modelName(model));
          setAiStatus(device.isEmpty()
                          ? QStringLiteral("AI · %1").arg(name)
                          : QStringLiteral("AI · %1 · %2")
                                .arg(name, device.startsWith(QLatin1String("GPU"))
                                               ? QStringLiteral("GPU")
                                               : QStringLiteral("CPU")));
        }
        if (m_hasDenoisedResult) clearDenoisedResult();
        scheduleAiBlend();
        break;
      case Status::Aborted:
        setAiStatus(QString());
        break;
      case Status::Unsupported:
      case Status::NoModel:
      case Status::Failed:
        // Short status (the panel line is narrow); the reason is logged.
        setAiStatus(r.status == Status::Failed
                        ? QStringLiteral("AI failed · Classic")
                        : QStringLiteral("No AI model · Classic"));
        LogManager::instance()->log(
            QString("[ RawEngine.cpp ] - AI denoise not applied: %1")
                .arg(r.message),
            PHOTON_WARNING);
        // Fall back to Classic for this photo.
        if (m_denoiseEnabled && m_denoiseAmount > 0.0f) startAsyncDenoise();
        break;
    }
    emit aiDenoiseStateChanged();
    emit denoisingFinished();
  });

  connect(&m_loadWatcher, &QFutureWatcher<LoadResult>::finished, this,
          [this]() {
            auto res = m_loadWatcher.result();
            if (res.id != m_currentLoadId) return;

            m_isLoading = false;
            emit isLoadingChanged();
            if (res.success) {
              m_isLoaded = true;
              m_hasDenoisedResult = false;

              resolveAsShotWhiteBalance();

              // If the sidecar has geometry or lens correction, bake it now
              if (needsBake() && !m_inCropMode) {
                reloadWithGeometry(true);  // the photo is not shown yet
                return;
              }

              loadCameraLookForSource();
              updateLensShader();
              requestHistogramUpdate();
              updateAiDenoise();
              if (m_denoiseEnabled && m_denoiseAmount > 0.0f) {
                startAsyncDenoise();
              }
              emit imageLoaded();
            }
          });

  connect(&m_geometryLoadWatcher, &QFutureWatcher<LoadResult>::finished, this,
          [this]() {
            auto res = m_geometryLoadWatcher.result();
            if (res.id != m_currentLoadId) return;

            if (m_isLoading) {
              m_isLoading = false;
              emit isLoadingChanged();
            }
            if (res.success) {
              m_isLoaded = true;
              m_hasDenoisedResult = false;
              if (!res.spotSources.empty()) storeSpotSources(res.spotSources);
              // The latest bake: its pixels are the current source key's.
              m_aiMaskInput = res.aiInput;
              m_aiMaskInputKey = m_aiMaskInput.isNull() ? QByteArray() : aiSourceKey();
              if (m_geometryWidth > 0 && m_geometryHeight > 0) {
                m_geometryBaked = true;
              } else {
                m_geometryBaked = false;
              }
              emit geometryBakedChanged();
              updateLensShader();
              requestHistogramUpdate();
              updateAiDenoise();
              if (m_denoiseEnabled && m_denoiseAmount > 0.0f) {
                startAsyncDenoise();
              }
              emit sourcePixelsChanged();
              emit imageLoaded();
            }
          });

  connect(&m_previewWatcher, &QFutureWatcher<QImage>::finished, this, [this]() {
    LogManager::instance()->log(
        QString("[ RawEngine ] - previewWatcher callback START (thread: %1)")
            .arg((quintptr)QThread::currentThread()),
        PHOTON_DEBUG);
    if (m_previewWatcher.isCanceled()) {
      LogManager::instance()->log("[ RawEngine ] - previewWatcher: canceled",
                                  PHOTON_DEBUG);
      return;
    }
    QImage result = m_previewWatcher.result();
    LogManager::instance()->log(
        QString("[ RawEngine ] - previewWatcher: result null=%1, size=%2x%3")
            .arg(result.isNull())
            .arg(result.width())
            .arg(result.height()),
        PHOTON_DEBUG);
    {
      QMutexLocker locker(&m_previewImageMutex);
      m_previewImage = result;
    }
    emit previewImageChanged();
    LogManager::instance()->log("[ RawEngine ] - previewWatcher callback END",
                                PHOTON_DEBUG);
  });

  // Listen for background previews
  if (photon::PreviewManager::instance()) {
    connect(photon::PreviewManager::instance(),
            &photon::PreviewManager::previewReady, this,
            [this](const QString& rawPath, const QString& cachePath) {
              if (rawPath == m_source) {
                m_previewPath = cachePath;
                emit previewPathChanged();

                m_previewWatcher.setFuture(QtConcurrent::run(
                    [path = cachePath]() { return QImage(path); }));
              }
            });
  }
}

RawEngine::~RawEngine() {
  // Disconnect signals first to ensure no callbacks run during destruction
  m_loadWatcher.disconnect();
  m_denoiseWatcher.disconnect();

  m_aiWatcher.disconnect();
  m_aiMaskWatcher.disconnect();
  m_aiBlendTimer.stop();
  m_aiBlendWatcher.disconnect();
  m_aiBlendWatcher.waitForFinished();
  m_toneMaskWatcher.disconnect();
  m_toneMaskTimer.stop();
  m_toneMaskWatcher.waitForFinished();

  m_abortDenoise = true;
  m_abortAi = true;
  m_loadWatcher.waitForFinished();
  m_denoiseWatcher.waitForFinished();
  m_aiWatcher.waitForFinished();
  m_aiMaskWatcher.waitForFinished();  // a model run finishes (seconds at most)
  m_histogramFuture.waitForFinished();
  m_processFuture.waitForFinished();
  m_aiResizeFuture.waitForFinished();

  releaseGpuResources();
  {
    QMutexLocker locker(&m_processorMutex);
    clearProcessedImage();
  }
}

void RawEngine::releaseGpuResources() {
  QMutexLocker locker(&m_processorMutex);
  m_gpuSearcher.reset();
}

void RawEngine::updateProcessingParams() {
  photon::raw::configureDevelopDecode(*m_processor);
  m_processor->imgdata.params.half_size = m_halfSize ? 1 : 0;
}

void RawEngine::setHalfSize(bool half) {
  if (m_halfSize == half) return;
  m_halfSize = half;
  if (m_isBitmap) {
    // Rendered formats are decoded at full resolution; half size only
    // applies to LibRaw processing.
    emit halfSizeChanged();
    return;
  }
  {
    QMutexLocker locker(&m_processorMutex);
    clearProcessedImage();
    updateProcessingParams();
  }
  emit halfSizeChanged();
  if (!m_isLoaded) return;
  if (m_geometryBaked && !m_inCropMode) {
    // The baked buffer was made at the other resolution: bake again from a
    // decode at this one (the current bake stays shown meanwhile).
    reloadWithGeometry();
    return;
  }
  emit imageLoaded();
}

void RawEngine::setSource(const QString& source) {
  LogManager::instance()->log(
      QString("[ RawEngine ] - setSource START: %1").arg(source), PHOTON_INFO);

  // 1. Abort any ongoing denoise tasks
  m_abortDenoise = true;

  if (m_source == source) {
    LogManager::instance()->log(
        "[ RawEngine ] - setSource: same source, skipping", PHOTON_DEBUG);
    return;
  }

  if (m_isLoaded) {
    QMutexLocker locker(&m_processorMutex);
    clearProcessedImage();
  }

  // Clear preview image from previous photo to prevent showing it
  // while the new photo's preview loads
  bool hadPreview = false;
  {
    QMutexLocker locker(&m_previewImageMutex);
    hadPreview = !m_previewImage.isNull();
    if (hadPreview) m_previewImage = QImage();
  }
  if (hadPreview) {
    emit previewImageChanged();
  }

  // 2. Signal abort for any background processing
  m_abortDenoise = true;
  m_abortAi = true;
  m_aiBlendTimer.stop();
  {
    QMutexLocker locker(&m_processorMutex);
    m_aiProduct.reset();
    m_aiProductSource.clear();
  }
  m_aiTargetAmount = 0.0f;
  m_aiTargetColor = 0.0f;
  resetToneMask();
  m_aiSupport = -1;
  m_aiSupportSource.clear();
  m_aiStatus.clear();
  m_aiProgress = 0.0f;
  emit aiDenoiseStateChanged();
  m_currentLoadId++;

  m_source = source;
  const bool hadCameraLook = m_cameraLook.tone.valid || m_cameraLook.unavailable;
  m_cameraLook = photon::cameralook::CameraLook();
  m_cameraLookSource.clear();
  if (hadCameraLook) emit cameraLookAvailableChanged();
  // White balance is resolved per photo once the raw decode completes.
  m_temperatureKelvinLoaded = false;
  m_whiteBalanceResolved = false;
  m_pendingLegacyKelvin = 0.0f;
  m_cameraAsShotKelvin = photon::whitebalance::kNeutralKelvin;
  m_asShotKelvin = 5500.0f;
  m_temperatureKelvin = 5500.0f;
  m_whiteBalanceGains = QVector3D(1.0f, 1.0f, 1.0f);
  emit temperatureKelvinChanged();
  emit asShotKelvinChanged();
  emit whiteBalanceGainsChanged();
  emit sourceChanged();

  // Try to get existing preview immediately
  LogManager::instance()->log("[ RawEngine ] - setSource: getting preview path",
                              PHOTON_DEBUG);
  if (photon::PreviewManager::instance()) {
    m_previewPath =
        photon::PreviewManager::instance()->getPreviewPath(m_source);
    emit previewPathChanged();

    if (!m_previewPath.isEmpty()) {
      LogManager::instance()->log(
          QString("[ RawEngine ] - setSource: starting preview image load: %1")
              .arg(m_previewPath),
          PHOTON_DEBUG);
      m_previewWatcher.setFuture(
          QtConcurrent::run([path = m_previewPath]() { return QImage(path); }));
    }
  }

  m_histogramUpdatePending = false;
  m_metadata.clear();
  m_orientation = 1;
  setExposure(0.0f);
  setContrast(1.0f);
  m_hasDenoisedResult = false;

  // Clear geometry bake state
  m_geometryBaked = false;
  m_geometryBuffer.clear();
  m_geometryWidth = 0;
  m_geometryHeight = 0;
  m_lensBakeInfo = GeometryBakeInfo();
  m_lensBakedWidth = 0;
  m_lensBakedHeight = 0;
  updateLensShader();
  m_inCropMode = false;
  emit geometryBakedChanged();

  // Reset denoising state to prevent spinner showing when switching photos
  if (m_isDenoising) {
    m_isDenoising = false;
    emit isDenoisingChanged();
  }

  // Load sidecar edits
  loadEdits();

  // Start async loading
  LogManager::instance()->log("[ RawEngine ] - setSource: starting async load",
                              PHOTON_DEBUG);
  loadRawFileAsync(source);

  LogManager::instance()->log("[ RawEngine ] - setSource END", PHOTON_INFO);
}

void RawEngine::setViewportSize(const QSize& size) {
  if (m_viewportSize == size) return;
  m_viewportSize = size;
  emit viewportSizeChanged();
}

void RawEngine::setIsPanning(bool panning) {
  if (m_isPanning == panning) return;

  m_isPanning = panning;
  emit isPanningChanged();

  if (m_isPanning) {
    // Immediately drop high-quality result to allow fast movement
    clearDenoisedResult();
  }
}

void RawEngine::setExposure(float ev) {
  if (qFuzzyCompare(m_exposure, ev)) return;
  m_exposure = ev;
  emit exposureChanged();
  emit isDefaultChanged();
}

void RawEngine::setContrast(float val) {
  if (qFuzzyCompare(m_contrast, val)) return;
  m_contrast = val;
  emit contrastChanged();
  emit isDefaultChanged();
}

void RawEngine::setHighlights(float val) {
  if (qFuzzyCompare(m_highlights, val)) return;
  m_highlights = val;
  emit highlightsChanged();
  emit isDefaultChanged();
}

void RawEngine::setShadows(float val) {
  if (qFuzzyCompare(m_shadows, val)) return;
  m_shadows = val;
  emit shadowsChanged();
  emit isDefaultChanged();
}

void RawEngine::setWhites(float val) {
  if (qFuzzyCompare(m_whites, val)) return;
  m_whites = val;
  emit whitesChanged();
  emit isDefaultChanged();
}

void RawEngine::setSceneWhite(float val) {
  if (qFuzzyCompare(m_sceneWhite, val)) return;
  m_sceneWhite = val;
  emit sceneWhiteChanged();
}

void RawEngine::setBlacks(float val) {
  if (qFuzzyCompare(m_blacks, val)) return;
  m_blacks = val;
  emit blacksChanged();
  emit isDefaultChanged();
}

void RawEngine::setAdaptation(float val) {
  if (qFuzzyCompare(m_adaptation, val)) return;
  m_adaptation = val;
  emit adaptationChanged();
  emit isDefaultChanged();
}

void RawEngine::setVibrance(float val) {
  if (qFuzzyCompare(m_vibrance, val)) return;
  m_vibrance = val;
  emit vibranceChanged();
  emit isDefaultChanged();
}

void RawEngine::setSaturation(float val) {
  if (qFuzzyCompare(m_saturation, val)) return;
  m_saturation = val;
  emit saturationChanged();
  emit isDefaultChanged();
}

void RawEngine::setTemperature(float val) {
  if (qFuzzyCompare(m_temperature, val)) return;
  m_temperature = val;
  emit temperatureChanged();
  emit isDefaultChanged();
}

void RawEngine::setTemperatureKelvin(float kelvin) {
  kelvin = std::clamp(kelvin, photon::whitebalance::kMinKelvin,
                         photon::whitebalance::kMaxKelvin);
  if (qFuzzyCompare(m_temperatureKelvin, kelvin)) return;
  m_temperatureKelvin = kelvin;
  recomputeWhiteBalanceGains();
  emit temperatureKelvinChanged();
  emit isDefaultChanged();
}

void RawEngine::setTemperatureKelvinFromState(float kelvin) {
  m_temperatureKelvinLoaded = true;
  m_pendingLegacyKelvin = 0.0f;
  setTemperatureKelvin(kelvin);
}

void RawEngine::setLegacyTemperatureKelvinFromState(float kelvin) {
  // Converted with the state's tint (applyPendingLegacyWhiteBalance, after
  // the whole state is applied) once this photo's as-shot value is known.
  m_temperatureKelvinLoaded = true;
  m_pendingLegacyKelvin = std::clamp(kelvin, photon::whitebalance::kMinKelvin,
                                     photon::whitebalance::kMaxKelvin);
}

void RawEngine::applyPendingLegacyWhiteBalance() {
  if (!m_whiteBalanceResolved || m_pendingLegacyKelvin <= 0.0f) return;
  const photon::whitebalance::AnchoredWhiteBalance converted =
      photon::whitebalance::legacyToAnchored(m_pendingLegacyKelvin, m_tint,
                                             m_asShotKelvin);
  m_pendingLegacyKelvin = 0.0f;
  setTemperatureKelvin(converted.kelvin);
  setTint(converted.tint);
}

void RawEngine::setTemperatureKelvinAsShot() {
  m_temperatureKelvinLoaded = false;
  m_pendingLegacyKelvin = 0.0f;
  setTemperatureKelvin(m_asShotKelvin);
}

void RawEngine::recomputeWhiteBalanceGains() {
  float gains[3] = {1.0f, 1.0f, 1.0f};
  if (!m_isBitmap)
    photon::whitebalance::relativeGains(m_temperatureKelvin, m_asShotKelvin,
                                        gains);
  const QVector3D next(gains[0], gains[1], gains[2]);
  if ((next - m_whiteBalanceGains).lengthSquared() < 1e-10f) return;
  m_whiteBalanceGains = next;
  emit whiteBalanceGainsChanged();
}

void RawEngine::resolveAsShotWhiteBalance() {
  // The anchor is the camera's as-shot temperature (rendered files: 5500 K,
  // their temperature slider is relative), so the slider opens at the value
  // the camera chose and the default rendering is the camera's.
  namespace wb = photon::whitebalance;
  m_asShotKelvin = m_isBitmap ? wb::kNeutralKelvin : m_cameraAsShotKelvin;
  m_whiteBalanceResolved = true;
  if (!m_temperatureKelvinLoaded) {
    // No Kelvin in the edit: as shot, or the oldest relative temperature
    // (each +-100 ~ +-3000 K around the old 5500 K anchor).
    if (qFuzzyIsNull(m_temperature))
      m_temperatureKelvin = m_asShotKelvin;
    else
      m_pendingLegacyKelvin = std::clamp(
          wb::kNeutralKelvin + m_temperature * 30.0f, wb::kMinKelvin,
          wb::kMaxKelvin);
  }
  m_temperatureKelvinLoaded = true;
  if (m_pendingLegacyKelvin > 0.0f && !m_isBitmap) {
    // An older edit, relative to 5500 K: the same rendering, camera-anchored.
    const wb::AnchoredWhiteBalance converted =
        wb::legacyToAnchored(m_pendingLegacyKelvin, m_tint, m_asShotKelvin);
    m_temperatureKelvin = converted.kelvin;
    if (!qFuzzyCompare(m_tint, converted.tint)) {
      m_tint = converted.tint;
      emit tintChanged();
    }
  }
  m_pendingLegacyKelvin = 0.0f;
  m_temperatureKelvin =
      std::clamp(m_temperatureKelvin, wb::kMinKelvin, wb::kMaxKelvin);
  if (!m_isBitmap && !qFuzzyIsNull(m_temperature)) {
    // RAW rendering uses the Kelvin path; retire the legacy relative value.
    m_temperature = 0.0f;
    emit temperatureChanged();
    emit isDefaultChanged();
  }
  recomputeWhiteBalanceGains();
  emit temperatureKelvinChanged();
  emit asShotKelvinChanged();
}

void RawEngine::setTint(float val) {
  if (qFuzzyCompare(m_tint, val)) return;
  m_tint = val;
  emit tintChanged();
  emit isDefaultChanged();
}

void RawEngine::setCalibShadowsTint(float val) {
  if (qFuzzyCompare(m_calibShadowsTint, val)) return;
  m_calibShadowsTint = val;
  refreshCalibrationMatrix();
  emit calibShadowsTintChanged();
  emit isDefaultChanged();
}

void RawEngine::setCalibRedHue(float val) {
  if (qFuzzyCompare(m_calibRedHue, val)) return;
  m_calibRedHue = val;
  refreshCalibrationMatrix();
  emit calibRedHueChanged();
  emit isDefaultChanged();
}

void RawEngine::setCalibRedSat(float val) {
  if (qFuzzyCompare(m_calibRedSat, val)) return;
  m_calibRedSat = val;
  refreshCalibrationMatrix();
  emit calibRedSatChanged();
  emit isDefaultChanged();
}

void RawEngine::setCalibGreenHue(float val) {
  if (qFuzzyCompare(m_calibGreenHue, val)) return;
  m_calibGreenHue = val;
  refreshCalibrationMatrix();
  emit calibGreenHueChanged();
  emit isDefaultChanged();
}

void RawEngine::setCalibGreenSat(float val) {
  if (qFuzzyCompare(m_calibGreenSat, val)) return;
  m_calibGreenSat = val;
  refreshCalibrationMatrix();
  emit calibGreenSatChanged();
  emit isDefaultChanged();
}

void RawEngine::setCalibBlueHue(float val) {
  if (qFuzzyCompare(m_calibBlueHue, val)) return;
  m_calibBlueHue = val;
  refreshCalibrationMatrix();
  emit calibBlueHueChanged();
  emit isDefaultChanged();
}

void RawEngine::setCalibBlueSat(float val) {
  if (qFuzzyCompare(m_calibBlueSat, val)) return;
  m_calibBlueSat = val;
  refreshCalibrationMatrix();
  emit calibBlueSatChanged();
  emit isDefaultChanged();
}

void RawEngine::refreshCalibrationMatrix() {
  photon::calibration::Params params;
  params.shadowsTint = m_calibShadowsTint;
  params.redHue = m_calibRedHue;
  params.redSat = m_calibRedSat;
  params.greenHue = m_calibGreenHue;
  params.greenSat = m_calibGreenSat;
  params.blueHue = m_calibBlueHue;
  params.blueSat = m_calibBlueSat;

  const photon::calibration::Matrix mat =
      photon::calibration::computeMatrix(params);
  m_calibRowR = QVector3D(mat.m[0][0], mat.m[0][1], mat.m[0][2]);
  m_calibRowG = QVector3D(mat.m[1][0], mat.m[1][1], mat.m[1][2]);
  m_calibRowB = QVector3D(mat.m[2][0], mat.m[2][1], mat.m[2][2]);
  emit calibrationMatrixChanged();
}

void RawEngine::setProfile(const QString& profile) {
  const QString normalized = develop::normalizeProfile(profile);
  if (m_profile == normalized) return;
  m_profile = normalized;
  emit profileChanged();
  emit isDefaultChanged();
  rebuildToneLut();
}

void RawEngine::setBwMixRed(float val) {
  if (qFuzzyCompare(m_bwMixRed, val)) return;
  m_bwMixRed = val;
  emit bwMixRedChanged();
  emit isDefaultChanged();
}

void RawEngine::setBwMixOrange(float val) {
  if (qFuzzyCompare(m_bwMixOrange, val)) return;
  m_bwMixOrange = val;
  emit bwMixOrangeChanged();
  emit isDefaultChanged();
}

void RawEngine::setBwMixYellow(float val) {
  if (qFuzzyCompare(m_bwMixYellow, val)) return;
  m_bwMixYellow = val;
  emit bwMixYellowChanged();
  emit isDefaultChanged();
}

void RawEngine::setBwMixGreen(float val) {
  if (qFuzzyCompare(m_bwMixGreen, val)) return;
  m_bwMixGreen = val;
  emit bwMixGreenChanged();
  emit isDefaultChanged();
}

void RawEngine::setBwMixAqua(float val) {
  if (qFuzzyCompare(m_bwMixAqua, val)) return;
  m_bwMixAqua = val;
  emit bwMixAquaChanged();
  emit isDefaultChanged();
}

void RawEngine::setBwMixBlue(float val) {
  if (qFuzzyCompare(m_bwMixBlue, val)) return;
  m_bwMixBlue = val;
  emit bwMixBlueChanged();
  emit isDefaultChanged();
}

void RawEngine::setBwMixPurple(float val) {
  if (qFuzzyCompare(m_bwMixPurple, val)) return;
  m_bwMixPurple = val;
  emit bwMixPurpleChanged();
  emit isDefaultChanged();
}

void RawEngine::setBwMixMagenta(float val) {
  if (qFuzzyCompare(m_bwMixMagenta, val)) return;
  m_bwMixMagenta = val;
  emit bwMixMagentaChanged();
  emit isDefaultChanged();
}

void RawEngine::setGrainAmount(float val) {
  if (qFuzzyCompare(m_grainAmount, val)) return;
  m_grainAmount = val;
  emit grainAmountChanged();
  emit isDefaultChanged();
}

void RawEngine::setGrainSize(float val) {
  if (qFuzzyCompare(m_grainSize, val)) return;
  m_grainSize = val;
  emit grainSizeChanged();
  emit isDefaultChanged();
}

void RawEngine::setGrainRoughness(float val) {
  if (qFuzzyCompare(m_grainRoughness, val)) return;
  m_grainRoughness = val;
  emit grainRoughnessChanged();
  emit isDefaultChanged();
}

void RawEngine::setVignetteAmount(float val) {
  if (qFuzzyCompare(m_vignetteAmount, val)) return;
  m_vignetteAmount = val;
  emit vignetteAmountChanged();
  emit isDefaultChanged();
}

void RawEngine::setVignetteMidpoint(float val) {
  if (qFuzzyCompare(m_vignetteMidpoint, val)) return;
  m_vignetteMidpoint = val;
  emit vignetteMidpointChanged();
  emit isDefaultChanged();
}

void RawEngine::setVignetteRoundness(float val) {
  if (qFuzzyCompare(m_vignetteRoundness, val)) return;
  m_vignetteRoundness = val;
  emit vignetteRoundnessChanged();
  emit isDefaultChanged();
}

void RawEngine::setVignetteFeather(float val) {
  if (qFuzzyCompare(m_vignetteFeather, val)) return;
  m_vignetteFeather = val;
  emit vignetteFeatherChanged();
  emit isDefaultChanged();
}

void RawEngine::setDenoiseAmount(float val) {
  if (qFuzzyCompare(m_denoiseAmount, val)) return;
  m_denoiseAmount = val;
  m_hasDenoisedResult = false;  // Invalidate previous BM3D result
  emit denoiseAmountChanged();
  emit isDefaultChanged();
  // AI: Amount only changes the blend, the model does not run again.
  updateAiDenoise();
}

void RawEngine::setDenoiseSearchWindow(int val) {
  val = std::clamp(val, 9, 39);
  if (m_denoiseSearchWindow == val) return;
  m_denoiseSearchWindow = val;
  m_hasDenoisedResult = false;
  emit denoiseSearchWindowChanged();
  emit isDefaultChanged();
}

void RawEngine::setDenoiseGroupSize(int val) {
  // Snap to nearest power of 2 (4, 8, 16)
  if (val <= 6)
    val = 4;
  else if (val <= 12)
    val = 8;
  else
    val = 16;
  if (m_denoiseGroupSize == val) return;
  m_denoiseGroupSize = val;
  m_hasDenoisedResult = false;
  emit denoiseGroupSizeChanged();
  emit isDefaultChanged();
}

void RawEngine::setDenoiseChromaRadius(int val) {
  val = std::clamp(val, 1, 16);
  if (m_denoiseChromaRadius == val) return;
  m_denoiseChromaRadius = val;
  m_hasDenoisedResult = false;
  emit denoiseChromaRadiusChanged();
  emit isDefaultChanged();
}

void RawEngine::setDenoiseChromaAmount(float val) {
  if (qFuzzyCompare(m_denoiseChromaAmount, val)) return;
  m_denoiseChromaAmount = val;
  m_hasDenoisedResult = false;
  emit denoiseChromaAmountChanged();
  emit isDefaultChanged();
}

void RawEngine::setDenoiseChromaBm3d(float val) {
  if (qFuzzyCompare(m_denoiseChromaBm3d, val)) return;
  m_denoiseChromaBm3d = val;
  m_hasDenoisedResult = false;
  emit denoiseChromaBm3dChanged();
  emit isDefaultChanged();
}

void RawEngine::setCameraLookAmount(float val) {
  val = std::clamp(val, 0.0f, 100.0f);
  if (qFuzzyCompare(m_cameraLookAmount, val)) return;
  m_cameraLookAmount = val;
  // The look is composed into the tone LUT, so changing the amount rebuilds it
  // (the histogram follows on commit, like the other tone-curve controls).
  rebuildToneLut();
  // Opt-in: the fit runs when the amount is raised, not on every photo open.
  if (m_cameraLookAmount > 0.0f && !m_cameraLook.tone.valid &&
      !m_cameraLook.unavailable && !m_cameraLookFitting) {
    startAsyncCameraLookFit();
  }
  emit cameraLookAmountChanged();
  emit isDefaultChanged();
}

void RawEngine::setClarity(float val) {
  if (qFuzzyCompare(m_clarity, val)) return;
  m_clarity = val;
  emit clarityChanged();
  emit isDefaultChanged();
}

void RawEngine::setDehaze(float val) {
  if (qFuzzyCompare(m_dehaze, val)) return;
  m_dehaze = val;
  emit dehazeChanged();
  emit isDefaultChanged();
}

void RawEngine::setStructure(float val) {
  if (qFuzzyCompare(m_structure, val)) return;
  m_structure = val;
  emit structureChanged();
  emit isDefaultChanged();
}

void RawEngine::setCentre(float val) {
  if (qFuzzyCompare(m_centre, val)) return;
  m_centre = val;
  emit centreChanged();
  emit isDefaultChanged();
}

void RawEngine::setSharpness(float val) {
  if (qFuzzyCompare(m_sharpness, val)) return;
  m_sharpness = val;
  emit sharpnessChanged();
  emit isDefaultChanged();
}

void RawEngine::setSharpenMask(float val) {
  if (qFuzzyCompare(m_sharpenMask, val)) return;
  m_sharpenMask = val;
  emit sharpenMaskChanged();
  emit isDefaultChanged();
}

void RawEngine::setMaskFeather(float val) {
  if (qFuzzyCompare(m_maskFeather, val)) return;
  m_maskFeather = val;
  emit maskFeatherChanged();
  emit isDefaultChanged();
}

void RawEngine::setFocusDetect(float val) {
  if (qFuzzyCompare(m_focusDetect, val)) return;
  m_focusDetect = val;
  emit focusDetectChanged();
  emit isDefaultChanged();
}

void RawEngine::setDenoiseEnabled(bool enabled) {
  if (m_denoiseEnabled == enabled) return;
  m_denoiseEnabled = enabled;
  emit denoiseEnabledChanged();
  emit isDefaultChanged();

  if (!m_denoiseEnabled) {
    m_abortDenoise = true;
    if (m_denoiseWatcher.isRunning()) {
      m_denoiseWatcher.waitForFinished();
    }
    m_hasDenoisedResult = false;
    m_isDenoising = false;
    emit isDenoisingChanged();
  } else if (m_isLoaded && m_denoiseAmount > 0.0f) {
    startAsyncDenoise();
  }
  updateAiDenoise();
}

QString RawEngine::denoiseMode() const {
  return ::AppStateManager::instance()->denoiseEngine();
}

void RawEngine::onDenoiseEngineChanged() {
  emit denoiseModeChanged();
  if (m_hasDenoisedResult || m_isDenoising) clearDenoisedResult();
  updateAiDenoise();
  if (m_isLoaded && m_denoiseEnabled && m_denoiseAmount > 0.0f) {
    startAsyncDenoise();  // no-op while AI denoise is active
  }
  emit denoisingFinished();
}

void RawEngine::setDenoiseColor(float val) {
  val = std::clamp(val, 0.0f, 100.0f);
  if (qFuzzyCompare(m_denoiseColor, val)) return;
  m_denoiseColor = val;
  m_hasDenoisedResult = false;  // Classic: chroma strengths changed
  emit denoiseColorChanged();
  emit isDefaultChanged();
  updateAiDenoise();  // AI: re-blend only
}

bool RawEngine::aiDenoiseAvailable() const {
  // Cheap check (no model load on the GUI thread).
  return photon::ai::isCompiledIn() && photon::ai::modelFilesPresent();
}

bool RawEngine::wantsAiDenoise() const {
  return m_denoiseEnabled && (m_denoiseAmount > 0.0f || m_denoiseColor > 0.0f) &&
         denoiseMode() == QLatin1String("ai");
}

bool RawEngine::aiDenoiseActive() const {
  if (!wantsAiDenoise() || m_isBitmap || !aiDenoiseAvailable()) return false;
  // Unknown support counts as active (job pending), so Classic does not start
  // only to be replaced; a failed or unsupported photo falls back to Classic.
  return !(m_aiSupportSource == m_source && m_aiSupport == 0);
}

void RawEngine::setAiStatus(const QString& status) {
  if (m_aiStatus == status) return;
  m_aiStatus = status;
  emit aiDenoiseStateChanged();
}

void RawEngine::updateAiDenoise() {
  if (!m_isLoaded || m_source.isEmpty()) return;

  const bool productReady = m_aiProduct && m_aiProductSource == m_source;
  const bool on = wantsAiDenoise() && !m_isBitmap && productReady;
  const float target = on ? m_denoiseAmount / 100.0f : 0.0f;
  const float targetColor = on ? m_denoiseColor / 100.0f : 0.0f;
  m_aiTargetAmount = target;
  m_aiTargetColor = targetColor;
  const bool blendStale =
      std::abs(target - m_aiAppliedAmount.load()) > 1e-4f ||
      std::abs(targetColor - m_aiAppliedColor.load()) > 1e-4f;

  if (!wantsAiDenoise() || m_isBitmap) {
    // Revert to the plain source if a blend is in place.
    if (blendStale) scheduleAiBlend();
    if (m_isBitmap && denoiseMode() == QLatin1String("ai") && m_denoiseEnabled)
      setAiStatus(QStringLiteral("AI: RAW only · Classic"));
    else if (!m_aiRunning)
      setAiStatus(QString());
    emit aiDenoiseStateChanged();
    return;
  }

  if (productReady) {
    if (blendStale) scheduleAiBlend();
    return;
  }
  if (m_aiSupportSource == m_source && m_aiSupport == 0) return;  // Classic
  if (m_aiRunning && m_aiRunningSource == m_source) return;
  if (m_aiWatcher.isRunning()) {
    // A job for another photo is still unwinding; retry when it ends.
    QTimer::singleShot(200, this, [this]() { updateAiDenoise(); });
    return;
  }

  // Low memory: the full-size decode and the AI job together exceed what iOS
  // allows a 4 GB iPhone (~2.3 GB); start once the photo is loaded.
  if (photon::lowMemoryDevice() && m_isLoading) {
    QTimer::singleShot(200, this, [this]() { updateAiDenoise(); });
    return;
  }

  const QString path = m_source;
  m_abortAi = false;
  m_aiRunning = true;
  m_aiRunningSource = path;
  m_aiProgress = 0.0f;
  setAiStatus(QStringLiteral("Preparing AI denoise..."));
  emit aiDenoiseStateChanged();

  std::atomic<bool>* abortFlag = &m_abortAi;
  QPointer<RawEngine> self(this);
  m_aiWatcher.setFuture(QtConcurrent::run([path, abortFlag, self]() {
    AiJobResult r;
    r.source = path;
    if (!photon::ai::isModelAvailable()) {
      r.status = photon::ai::Status::NoModel;
      r.message = QStringLiteral("AI model not found");
      return r;
    }
    if (!photon::ai::isSupportedRaw(path)) {
      r.status = photon::ai::Status::Unsupported;
      r.support = 0;
      r.message = QStringLiteral("no AI model for this RAW");
      return r;
    }
    r.support = 1;
    auto product = std::make_shared<photon::ai::Product>();
    int lastPercent = -1;
    r.status = photon::ai::obtainProduct(
        path, *product, true, abortFlag,
        [self, path, &lastPercent](float f) {
          const int pct = int(f * 100.0f);
          if (pct == lastPercent || !self) return;
          lastPercent = pct;
          QMetaObject::invokeMethod(
              self.data(),
              [self, path, f]() {
                if (!self || self->m_source != path) return;
                self->m_aiProgress = f;
                self->setAiStatus(QStringLiteral("AI denoise %1%")
                                      .arg(int(f * 100.0f)));
                emit self->aiDenoiseStateChanged();
              },
              Qt::QueuedConnection);
        },
        &r.message);
    if (r.status == photon::ai::Status::Ok) r.product = product;
    return r;
  }));
}

void RawEngine::scheduleAiBlend() { m_aiBlendTimer.start(); }

void RawEngine::applyAiBlendLocked() {
  if (!m_processedImage || m_isBitmap) return;
  if (m_processedImage->colors != 3 || m_processedImage->bits != 16) return;
  const int w = m_processedImage->width;
  const int h = m_processedImage->height;
  const size_t pixels = size_t(w) * size_t(h);
  ushort* data = reinterpret_cast<ushort*>(m_processedImage->data);

  // Called with m_processorMutex held; m_aiProduct is only swapped under it.
  const bool haveProduct = m_aiProduct && m_aiProduct->isValid();
  // Low memory: the product follows the source's size (the full-size one
  // from the cache while zoomed in, the half-size one otherwise).
  if (haveProduct && photon::lowMemoryDevice() &&
      (m_aiProduct->width != w || m_aiProduct->height != h))
    QMetaObject::invokeMethod(this, &RawEngine::matchAiProductSize, Qt::QueuedConnection);
  const float amount = haveProduct ? m_aiTargetAmount.load() : 0.0f;
  const float color =
      (haveProduct && m_aiProduct->hasColor()) ? m_aiTargetColor.load() : 0.0f;
  const bool blended =
      m_aiAppliedAmount.load() > 0.0f || m_aiAppliedColor.load() > 0.0f;
  if (amount <= 0.0f && color <= 0.0f && !blended) return;  // already plain

  // The histogram worker reads the source without the mutex: let it finish
  // before the pixels change, and drop its blur cache.
  if (m_histogramUpdatePending) {
    m_histogramFuture.waitForFinished();
    m_histogramUpdatePending = false;
  }
  m_histFineBlurCache.reset();
  m_histCoarseBlurCache.reset();
  m_histBlurSource = nullptr;
  ++m_histSourceGeneration;  // the pixels change: drop the tone mask
  m_histBlurStep = 0;

  if (m_aiPlain.size() != pixels * 3) {
    if (blended) return;  // the plain pixels are lost
    m_aiPlain.assign(data, data + pixels * 3);
  }
  if (amount > 0.0f || color > 0.0f) {
    // Another size: resampled row by row (a resampled copy is ~300 MB at
    // 24 MP).
    photon::ai::blendDenoisedResampled(m_aiPlain.data(), data, w, h, *m_aiProduct, amount,
                                       color);
  } else {
    std::memcpy(data, m_aiPlain.data(), pixels * 3 * sizeof(ushort));
  }
  m_aiAppliedAmount = amount;
  m_aiAppliedColor = color;
#ifdef Q_OS_IOS
  LogManager::instance()->log(QStringLiteral("[ RawEngine.cpp ] - AI blend applied, app memory %1 MB")
                                  .arg(photon::appFootprint() >> 20),
                              PHOTON_DEBUG);
#endif
}

void RawEngine::matchAiProductSize() {
  QMutexLocker guard(&m_processFutureMutex);
  if (m_aiResizeFuture.isRunning()) return;  // it checks again when done
  const int loadId = m_currentLoadId;
  m_aiResizeFuture = QtConcurrent::run([this, loadId]() {
    QString path;
    std::shared_ptr<photon::ai::Product> product;
    int w = 0, h = 0;
    {
      QMutexLocker locker(&m_processorMutex);
      if (loadId != m_currentLoadId || !m_processedImage || !m_aiProduct) return;
      w = m_processedImage->width;
      h = m_processedImage->height;
      if (m_aiProduct->width == w && m_aiProduct->height == h) return;
      path = m_aiProductSource;
      product = m_aiProduct;
    }
    // Smaller: the full-size one from the cache (the view is zoomed in:
    // the AI result at the export's detail). Bigger: resampled down, the
    // same pixels the blend made from it, a quarter of the memory.
    std::shared_ptr<photon::ai::Product> next;
    if (product->width < w) {
      auto loaded = std::make_shared<photon::ai::Product>();
      QString message;
      if (photon::ai::obtainProduct(path, *loaded, false, nullptr, {}, &message) !=
              photon::ai::Status::Ok ||
          !loaded->isValid()) {
        LogManager::instance()->log(
            QString("[ RawEngine.cpp ] - no cached AI result at full size: %1").arg(message),
            PHOTON_WARNING);
        return;
      }
      next = loaded->width == w && loaded->height == h
                 ? loaded
                 : photon::ai::resizedProduct(*loaded, w, h);
    } else {
      next = photon::ai::resizedProduct(*product, w, h);
    }
    const bool bigger = next->width > product->width;
    {
      QMutexLocker locker(&m_processorMutex);
      if (loadId != m_currentLoadId || m_aiProduct != product) return;
      m_aiProduct = next;
    }
    photon::ai::shareProduct(path, next);
    LogManager::instance()->log(
        QString("[ RawEngine.cpp ] - AI result now %1x%2, app memory %3 MB")
            .arg(next->width)
            .arg(next->height)
            .arg(photon::appFootprint() >> 20),
        PHOTON_DEBUG);
    // A bigger one adds detail: blend again (a smaller one gives the same
    // pixels). The source may have changed size meanwhile: check again.
    QMetaObject::invokeMethod(this, [this, bigger]() {
      if (bigger) scheduleAiBlend();
      matchAiProductSize();
    }, Qt::QueuedConnection);
  });
}

void RawEngine::scheduleToneMaskUpdate() {
  ++m_toneMaskGeneration;
  m_toneMaskTimer.start();
}

void RawEngine::resetToneMask() {
  ++m_toneMaskGeneration;
  m_toneMaskTimer.stop();
  if (auto* provider = ToneMaskProvider::instance())
    provider->updateMask(QImage());
  m_toneMaskSize = QSize(3, 1);
  ++m_toneMaskVersion;
  emit toneMaskChanged();
}

void RawEngine::updateToneMask() {
  if (!m_isLoaded) return;
  if (m_toneMaskWatcher.isRunning()) {
    m_toneMaskTimer.start();  // try again when the running job is done
    return;
  }
  // White-balance multipliers of the preview (RAW: Kelvin gains only).
  const float temp = (m_isBitmap ? m_temperature : 0.0f) / 100.0f;
  const float tint = m_tint / 100.0f;
  const float wb[3] = {
      (1.0f + temp * 0.2f) * (1.0f + tint * 0.25f) * m_whiteBalanceGains.x(),
      (1.0f + temp * 0.05f) * (1.0f - tint * 0.25f) * m_whiteBalanceGains.y(),
      (1.0f - temp * 0.2f) * (1.0f + tint * 0.25f) * m_whiteBalanceGains.z()};
  const int generation = m_toneMaskGeneration;
  m_toneMaskWatcher.setFuture(QtConcurrent::run([this, generation, wb0 = wb[0],
                                                 wb1 = wb[1], wb2 = wb[2]]() {
    ToneMaskJob job;
    job.generation = generation;
    const float wbMul[3] = {wb0, wb1, wb2};
    QMutexLocker locker(&m_processorMutex);
    // The source the viewport displays (see getProcessedImage()).
    if (m_geometryBaked && !m_geometryBuffer.empty() && m_geometryWidth > 0 &&
        m_geometryHeight > 0) {
      job.encoded = photon::tone::encodeToneMask(photon::tone::computeToneMask(
          reinterpret_cast<const ushort*>(m_geometryBuffer.data()),
          m_geometryWidth, m_geometryHeight, 4, wbMul));
    } else {
      int w = 0, h = 0;
      const ushort* rgb = activeRgbSource(w, h);
      if (rgb && w > 0 && h > 0) {
        job.encoded = photon::tone::encodeToneMask(
            photon::tone::computeToneMask(rgb, w, h, 3, wbMul));
      }
    }
    return job;
  }));
}

void RawEngine::startAsyncDenoise(bool final, float zoom,
                                  const QRectF& visibleRoi) {
  if (!m_isLoaded || !m_denoiseEnabled || m_denoiseAmount <= 0.0f) return;
  if (m_denoiseDeferred) return;
  // A margin around the visible part: lens correction and the blur and
  // sharpen taps sample a little outside it (without one the edges of the
  // view read empty pixels).
  constexpr qreal kRoiMargin = 0.04;
  const QRectF roi =
      visibleRoi.isValid() &&
              (visibleRoi.width() < 0.99 || visibleRoi.height() < 0.99)
          ? visibleRoi
                .adjusted(-kRoiMargin, -kRoiMargin, kRoiMargin, kRoiMargin)
                .intersected(QRectF(0, 0, 1, 1))
          : visibleRoi;
  // AI denoise replaces the live BM3D for this photo.
  if (aiDenoiseActive()) return;

  // Check if we are just requesting the same ROI again (e.g. slight mouse
  // jitter)
  if (m_hasDenoisedResult && !m_isDenoising && roi.isValid() &&
      m_denoisedRoi.isValid()) {
    // Use a small tolerance for float comparison
    bool sameRoi = qAbs(roi.x() - m_denoisedRoi.x()) < 0.001 &&
                   qAbs(roi.y() - m_denoisedRoi.y()) < 0.001 &&
                   qAbs(roi.width() - m_denoisedRoi.width()) < 0.001 &&
                   qAbs(roi.height() - m_denoisedRoi.height()) < 0.001;

    if (sameRoi && final) return;  // Already have this result
  }

  // Signal abort to current running task if any
  if (m_denoiseWatcher.isRunning()) {
    m_abortDenoise = true;
    m_denoiseWatcher.waitForFinished();
  }

  // Reset abort flag for the NEW task
  m_abortDenoise = false;

  m_isDenoising = true;
  m_hasDenoisedResult = false;
  m_denoisedRoi = roi;

  // Track current source and geometry generation to ensure we only accept the
  // result if neither changed (a bake/unbake makes the pixels stale).
  m_denoiseWatcher.disconnect();
  QString taskSource = m_source;
  const int taskGeometry = m_geometryGeneration.load();
  connect(&m_denoiseWatcher, &QFutureWatcher<QImage>::finished, this,
          [this, taskSource, taskGeometry]() {
            // Critical check: If source/geometry changed, aborted, or panning,
            // discard.
            if (m_source != taskSource || m_abortDenoise || m_isPanning ||
                taskGeometry != m_geometryGeneration.load()) {
              m_isDenoising = false;
              emit isDenoisingChanged();
              return;
            }

            QImage result = m_denoiseWatcher.result();
            if (!result.isNull()) {
              QMutexLocker locker(&m_processorMutex);
              m_denoisedWidth = result.width();
              m_denoisedHeight = result.height();
              m_denoisedBuffer.resize(result.sizeInBytes());
              std::copy(result.constBits(),
                        result.constBits() + m_denoisedBuffer.size(),
                        m_denoisedBuffer.begin());
              m_hasDenoisedResult = true;
            }
            m_isDenoising = false;
            emit isDenoisingChanged();
            emit denoisingFinished();
          });

  emit isDenoisingChanged();

  QImage img;
  {
    QMutexLocker locker(&m_processorMutex);
    if (m_geometryBaked && !m_geometryBuffer.empty() && m_geometryWidth > 0 &&
        m_geometryHeight > 0) {
      // Denoise the image the viewport actually shows (cropped/rotated), so
      // the result never replaces the baked geometry with the original frame.
      img = QImage(m_geometryBuffer.data(), m_geometryWidth, m_geometryHeight,
                   QImage::Format_RGBA64)
                .copy();
    } else if (m_isBitmap) {
      if (m_customPixels.empty() || m_customWidth <= 0 ||
          m_customHeight <= 0) {
        m_isDenoising = false;
        emit isDenoisingChanged();
        return;
      }
      img = QImage(m_customWidth, m_customHeight, QImage::Format_RGBX64);
      const ushort* src = m_customPixels.data();
      QRgba64* dst = reinterpret_cast<QRgba64*>(img.bits());
      for (int i = 0; i < m_customWidth * m_customHeight; ++i) {
        dst[i] = QRgba64::fromRgba64(src[i * 3], src[i * 3 + 1], src[i * 3 + 2],
                                     65535);
      }
    } else {
      int ret = m_processor->dcraw_process();
      if (ret != LIBRAW_SUCCESS) {
        m_isDenoising = false;
        emit isDenoisingChanged();
        return;
      }
      libraw_processed_image_t* img_data =
          m_processor->dcraw_make_mem_image(&ret);
      m_processor->free_image();  // its working copy (~190 MB at 24 MP)
      photon::raw::applyDngProfile(*m_processor, img_data, photon::photo::filePath(m_source));
      if (!img_data) {
        m_isDenoising = false;
        emit isDenoisingChanged();
        return;
      }

      if (img_data->colors == 3) {
        img = QImage(img_data->width, img_data->height, QImage::Format_RGBX64);
        const ushort* src = reinterpret_cast<const ushort*>(img_data->data);
        QRgba64* dst = reinterpret_cast<QRgba64*>(img.bits());
        for (int i = 0; i < img_data->width * img_data->height; ++i) {
          dst[i] = QRgba64::fromRgba64(src[i * 3], src[i * 3 + 1],
                                       src[i * 3 + 2], 65535);
        }
      } else {
        img = QImage(img_data->data, img_data->width, img_data->height,
                     QImage::Format_RGBA64)
                  .copy();
      }
      LibRaw::dcraw_clear_mem(img_data);
    }
  }

  // --- ROI Logic ---
  int originalWidth = img.width();
  int originalHeight = img.height();

  if (!roi.isEmpty() && roi.isValid() &&
      (roi.width() < 0.99 || roi.height() < 0.99)) {
    int x = (int)(roi.x() * originalWidth);
    int y = (int)(roi.y() * originalHeight);
    int w = (int)(roi.width() * originalWidth);
    int h = (int)(roi.height() * originalHeight);

    // Ensure 8-pixel alignment for BM3D blocks
    x = (x / 8) * 8;
    y = (y / 8) * 8;
    w = ((w + 7) / 8) * 8;
    h = ((h + 7) / 8) * 8;

    x = qBound(0, x, originalWidth - 8);
    y = qBound(0, y, originalHeight - 8);
    w = qBound(8, w, originalWidth - x);
    h = qBound(8, h, originalHeight - y);

    img = img.copy(x, y, w, h);
    m_denoisedRoi = QRectF((qreal)x / originalWidth, (qreal)y / originalHeight,
                           (qreal)w / originalWidth, (qreal)h / originalHeight);
  } else {
    m_denoisedRoi = QRectF(0, 0, 1, 1);
    if (!final && !m_viewportSize.isEmpty()) {
      // Full-image preview: use proxy scaling
      QSize targetSize = img.size();
      // Be more aggressive: 2.0x base multiplier + zoom factor
      float detailMultiplier = std::max(2.0f, zoom * 1.5f);
      QSize proxyLimit = m_viewportSize * detailMultiplier;
      targetSize.scale(proxyLimit, Qt::KeepAspectRatio);
      if (targetSize.width() < img.width()) {
        img = img.scaled(targetSize, Qt::IgnoreAspectRatio,
                         Qt::SmoothTransformation);
      }
    }
  }

  if (m_abortDenoise) {
    m_isDenoising = false;
    emit isDenoisingChanged();
    return;
  }

  float amount = m_denoiseAmount;
  int stride = final ? 4 : 8;  // Faster search for previews

  // The denoiser works at the RAW base exposure (Denoiser.h).
  const float denoiseGain = photon::tone::exposureGain(m_baseExposure);
  std::vector<photon::GpuSearcher::SearchResult> gpuMatches;
  // Check if we can offload to GPU
  // Only offload for full image search (roi not valid) to keep logic simple for
  // now
  if (m_rhi && !roi.isValid()) {
    if (!m_gpuSearcher) {
      m_gpuSearcher = std::make_unique<photon::GpuSearcher>(m_rhi);
    }
    m_gpuSearcher->setWindow(m_window);

    // Luma for the GPU search, as the BM3D luma pass sees it.
    const int w = img.width();
    const int h = img.height();
    const std::vector<float> luma =
        photon::Denoiser::searchLuma(img, denoiseGain);

    // Safety check: run on Render Thread via GpuSearcher's internal sync
    // to avoid RHI frame conflicts
    gpuMatches = m_gpuSearcher->runSearch(luma.data(), w, h, 19);
  }

  bool useSecondPass =
      final || ::AppStateManager::instance()->previewDenoiseFull();
  std::atomic<bool>* abortPtr = &m_abortDenoise;

  photon::DenoiseParams dparams;
  dparams.exposureGain = denoiseGain;
  dparams.searchWindow = m_denoiseSearchWindow;
  dparams.groupSize = m_denoiseGroupSize;
  dparams.chromaRadius = m_denoiseChromaRadius;
  // The Color slider drives both Classic chroma stages.
  dparams.chromaDenoise = m_denoiseColor;
  dparams.chromaBm3d = m_denoiseColor;

  QFuture<QImage> future = QtConcurrent::run(
      [img, amount, abortPtr, useSecondPass, stride, gpuMatches, dparams]() {
        return photon::Denoiser::denoise(img, amount, abortPtr, useSecondPass,
                                         stride, gpuMatches, dparams);
      });
  m_denoiseWatcher.setFuture(future);
  LogManager::instance()->log(QString("[ RawEngine.cpp ] - Started denoise"));
}

void RawEngine::clearDenoisedResult() {
  m_abortDenoise = true;
  if (m_denoiseWatcher.isRunning()) {
    m_denoiseWatcher.waitForFinished();
  }
  QMutexLocker locker(&m_processorMutex);
  m_hasDenoisedResult = false;
  m_denoisedRoi = QRectF(0, 0, 1, 1);
  m_isDenoising = false;
  emit isDenoisingChanged();
  emit denoisingFinished();
}

// HSL Setters
void RawEngine::setHslRedHue(float val) {
  if (!qFuzzyCompare(m_hslRedHue, val)) {
    m_hslRedHue = val;
    emit hslRedHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslRedSaturation(float val) {
  if (!qFuzzyCompare(m_hslRedSaturation, val)) {
    m_hslRedSaturation = val;
    emit hslRedSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslRedLuminance(float val) {
  if (!qFuzzyCompare(m_hslRedLuminance, val)) {
    m_hslRedLuminance = val;
    emit hslRedLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setHslOrangeHue(float val) {
  if (!qFuzzyCompare(m_hslOrangeHue, val)) {
    m_hslOrangeHue = val;
    emit hslOrangeHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslOrangeSaturation(float val) {
  if (!qFuzzyCompare(m_hslOrangeSaturation, val)) {
    m_hslOrangeSaturation = val;
    emit hslOrangeSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslOrangeLuminance(float val) {
  if (!qFuzzyCompare(m_hslOrangeLuminance, val)) {
    m_hslOrangeLuminance = val;
    emit hslOrangeLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setHslYellowHue(float val) {
  if (!qFuzzyCompare(m_hslYellowHue, val)) {
    m_hslYellowHue = val;
    emit hslYellowHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslYellowSaturation(float val) {
  if (!qFuzzyCompare(m_hslYellowSaturation, val)) {
    m_hslYellowSaturation = val;
    emit hslYellowSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslYellowLuminance(float val) {
  if (!qFuzzyCompare(m_hslYellowLuminance, val)) {
    m_hslYellowLuminance = val;
    emit hslYellowLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setHslGreenHue(float val) {
  if (!qFuzzyCompare(m_hslGreenHue, val)) {
    m_hslGreenHue = val;
    emit hslGreenHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslGreenSaturation(float val) {
  if (!qFuzzyCompare(m_hslGreenSaturation, val)) {
    m_hslGreenSaturation = val;
    emit hslGreenSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslGreenLuminance(float val) {
  if (!qFuzzyCompare(m_hslGreenLuminance, val)) {
    m_hslGreenLuminance = val;
    emit hslGreenLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setHslAquaHue(float val) {
  if (!qFuzzyCompare(m_hslAquaHue, val)) {
    m_hslAquaHue = val;
    emit hslAquaHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslAquaSaturation(float val) {
  if (!qFuzzyCompare(m_hslAquaSaturation, val)) {
    m_hslAquaSaturation = val;
    emit hslAquaSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslAquaLuminance(float val) {
  if (!qFuzzyCompare(m_hslAquaLuminance, val)) {
    m_hslAquaLuminance = val;
    emit hslAquaLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setHslBlueHue(float val) {
  if (!qFuzzyCompare(m_hslBlueHue, val)) {
    m_hslBlueHue = val;
    emit hslBlueHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslBlueSaturation(float val) {
  if (!qFuzzyCompare(m_hslBlueSaturation, val)) {
    m_hslBlueSaturation = val;
    emit hslBlueSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslBlueLuminance(float val) {
  if (!qFuzzyCompare(m_hslBlueLuminance, val)) {
    m_hslBlueLuminance = val;
    emit hslBlueLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setHslPurpleHue(float val) {
  if (!qFuzzyCompare(m_hslPurpleHue, val)) {
    m_hslPurpleHue = val;
    emit hslPurpleHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslPurpleSaturation(float val) {
  if (!qFuzzyCompare(m_hslPurpleSaturation, val)) {
    m_hslPurpleSaturation = val;
    emit hslPurpleSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslPurpleLuminance(float val) {
  if (!qFuzzyCompare(m_hslPurpleLuminance, val)) {
    m_hslPurpleLuminance = val;
    emit hslPurpleLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setHslMagentaHue(float val) {
  if (!qFuzzyCompare(m_hslMagentaHue, val)) {
    m_hslMagentaHue = val;
    emit hslMagentaHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslMagentaSaturation(float val) {
  if (!qFuzzyCompare(m_hslMagentaSaturation, val)) {
    m_hslMagentaSaturation = val;
    emit hslMagentaSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setHslMagentaLuminance(float val) {
  if (!qFuzzyCompare(m_hslMagentaLuminance, val)) {
    m_hslMagentaLuminance = val;
    emit hslMagentaLuminanceChanged();
    emit isDefaultChanged();
  }
}

// Color Grading Setters
void RawEngine::setCgShadowsHue(float val) {
  if (!qFuzzyCompare(m_cgShadowsHue, val)) {
    m_cgShadowsHue = val;
    emit cgShadowsHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setCgShadowsSaturation(float val) {
  if (!qFuzzyCompare(m_cgShadowsSaturation, val)) {
    m_cgShadowsSaturation = val;
    emit cgShadowsSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setCgShadowsLuminance(float val) {
  if (!qFuzzyCompare(m_cgShadowsLuminance, val)) {
    m_cgShadowsLuminance = val;
    emit cgShadowsLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setCgMidtonesHue(float val) {
  if (!qFuzzyCompare(m_cgMidtonesHue, val)) {
    m_cgMidtonesHue = val;
    emit cgMidtonesHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setCgMidtonesSaturation(float val) {
  if (!qFuzzyCompare(m_cgMidtonesSaturation, val)) {
    m_cgMidtonesSaturation = val;
    emit cgMidtonesSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setCgMidtonesLuminance(float val) {
  if (!qFuzzyCompare(m_cgMidtonesLuminance, val)) {
    m_cgMidtonesLuminance = val;
    emit cgMidtonesLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setCgHighlightsHue(float val) {
  if (!qFuzzyCompare(m_cgHighlightsHue, val)) {
    m_cgHighlightsHue = val;
    emit cgHighlightsHueChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setCgHighlightsSaturation(float val) {
  if (!qFuzzyCompare(m_cgHighlightsSaturation, val)) {
    m_cgHighlightsSaturation = val;
    emit cgHighlightsSaturationChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setCgHighlightsLuminance(float val) {
  if (!qFuzzyCompare(m_cgHighlightsLuminance, val)) {
    m_cgHighlightsLuminance = val;
    emit cgHighlightsLuminanceChanged();
    emit isDefaultChanged();
  }
}

void RawEngine::setCgBalance(float val) {
  if (!qFuzzyCompare(m_cgBalance, val)) {
    m_cgBalance = val;
    emit cgBalanceChanged();
    emit isDefaultChanged();
  }
}
void RawEngine::setCgBlending(float val) {
  if (!qFuzzyCompare(m_cgBlending, val)) {
    m_cgBlending = val;
    emit cgBlendingChanged();
    emit isDefaultChanged();
  }
}

// --- Tone Curve ---

void RawEngine::setToneCurveMode(const QString& mode) {
  const QString normalized = mode == QLatin1String("parametric")
                                 ? QStringLiteral("parametric")
                                 : QStringLiteral("manual");
  if (m_toneCurveMode == normalized) return;
  m_toneCurveMode = normalized;
  emit toneCurveModeChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveLuma(const QVariantList& pts) {
  m_toneCurveLuma = pts;
  emit toneCurveLumaChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}
void RawEngine::setToneCurveRed(const QVariantList& pts) {
  m_toneCurveRed = pts;
  emit toneCurveRedChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}
void RawEngine::setToneCurveGreen(const QVariantList& pts) {
  m_toneCurveGreen = pts;
  emit toneCurveGreenChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}
void RawEngine::setToneCurveBlue(const QVariantList& pts) {
  m_toneCurveBlue = pts;
  emit toneCurveBlueChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveShadows(float val) {
  if (qFuzzyCompare(m_toneCurveShadows, val)) return;
  m_toneCurveShadows = val;
  emit toneCurveShadowsChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveDarks(float val) {
  if (qFuzzyCompare(m_toneCurveDarks, val)) return;
  m_toneCurveDarks = val;
  emit toneCurveDarksChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveLights(float val) {
  if (qFuzzyCompare(m_toneCurveLights, val)) return;
  m_toneCurveLights = val;
  emit toneCurveLightsChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveHighlights(float val) {
  if (qFuzzyCompare(m_toneCurveHighlights, val)) return;
  m_toneCurveHighlights = val;
  emit toneCurveHighlightsChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveSplitShadows(float val) {
  if (qFuzzyCompare(m_toneCurveSplitShadows, val)) return;
  m_toneCurveSplitShadows = val;
  emit toneCurveSplitShadowsChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveSplitMid(float val) {
  if (qFuzzyCompare(m_toneCurveSplitMid, val)) return;
  m_toneCurveSplitMid = val;
  emit toneCurveSplitMidChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

void RawEngine::setToneCurveSplitHighlights(float val) {
  if (qFuzzyCompare(m_toneCurveSplitHighlights, val)) return;
  m_toneCurveSplitHighlights = val;
  emit toneCurveSplitHighlightsChanged();
  rebuildToneLut();
  emit isDefaultChanged();
}

static std::vector<float> evalParametricToneCurve(
    int lutSize, float shadows, float darks, float lights, float highlights,
    float splitShadows, float splitMid, float splitHighlights) {
  std::vector<float> lut(lutSize);
  const float s1 = splitShadows / 100.0f;
  const float s2 = splitMid / 100.0f;
  const float s3 = splitHighlights / 100.0f;
  const float amounts[4] = {shadows / 100.0f, darks / 100.0f,
                            lights / 100.0f, highlights / 100.0f};
  const float bounds[5] = {0.0f, s1, s2, s3, 1.0f};
  for (int i = 0; i < lutSize; ++i) {
    const float x = float(i) / float(lutSize - 1);
    float d = 0.0f;
    for (int r = 0; r < 4; ++r) {
      const float amt = amounts[r];
      if (amt == 0.0f) continue;
      const float a = bounds[r];
      const float b = bounds[r + 1];
      const float ctr = (a + b) * 0.5f;
      const float half = (b - a) * 0.75f + 0.05f;
      const float tt = std::clamp((x - ctr) / half, -1.0f, 1.0f);
      const float win = 0.5f + 0.5f * std::cos(tt * 3.14159265358979f);
      d += amt * 0.22f * win;
    }
    lut[i] = std::clamp(x + d * 4.0f * x * (1.0f - x), 0.0f, 1.0f);
  }
  for (int i = 1; i < lutSize; ++i) {
    lut[i] = std::max(lut[i], lut[i - 1]);
  }
  return lut;
}

static std::vector<float> composeToneLut(const std::vector<float>& base,
                                         const std::vector<float>& f) {
  const int n = int(base.size());
  std::vector<float> out(n);
  for (int i = 0; i < n; ++i) {
    const float t = std::clamp(base[i], 0.0f, 1.0f) * float(n - 1);
    const int i0 = std::min(int(t), n - 1);
    const int i1 = std::min(i0 + 1, n - 1);
    const float fr = t - float(i0);
    out[i] = f[i0] + (f[i1] - f[i0]) * fr;
  }
  return out;
}

// Crop & Geometry setters
void RawEngine::setCropRect(const QRectF& rect) {
  if (m_cropRect == rect) return;
  m_cropRect = rect;
  emit cropRectChanged();
  emit isDefaultChanged();
}

void RawEngine::setCropAspectRatio(float ratio) {
  if (qFuzzyCompare(m_cropAspectRatio, ratio)) return;
  m_cropAspectRatio = ratio;
  emit cropAspectRatioChanged();
  emit isDefaultChanged();
}

void RawEngine::setStraightenAngle(float angle) {
  if (qFuzzyCompare(m_straightenAngle, angle)) return;
  m_straightenAngle = std::clamp(angle, -45.0f, 45.0f);
  emit straightenAngleChanged();
  emit isDefaultChanged();
}

void RawEngine::setOrientationSteps(int steps) {
  steps = ((steps % 4) + 4) % 4;  // Normalize to 0-3
  if (m_orientationSteps == steps) return;
  m_orientationSteps = steps;
  emit orientationStepsChanged();
  emit isDefaultChanged();
}

void RawEngine::setFlipHorizontal(bool flip) {
  if (m_flipHorizontal == flip) return;
  m_flipHorizontal = flip;
  emit flipHorizontalChanged();
  emit isDefaultChanged();
}

void RawEngine::setFlipVertical(bool flip) {
  if (m_flipVertical == flip) return;
  m_flipVertical = flip;
  emit flipVerticalChanged();
  emit isDefaultChanged();
}

std::vector<float> RawEngine::evalMonotonicSpline(const QVariantList& pts,
                                                  int lutSize) {
  std::vector<float> lut(lutSize);
  int n = pts.size();
  if (n < 2) {
    for (int i = 0; i < lutSize; i++) lut[i] = float(i) / (lutSize - 1);
    return lut;
  }

  // Extract control points
  std::vector<double> xs(n), ys(n);
  for (int i = 0; i < n; i++) {
    auto m = pts[i].toMap();
    xs[i] = m["x"].toDouble();
    ys[i] = m["y"].toDouble();
  }

  // Sort by X and remove duplicates (keep last Y for each X)
  std::vector<int> idx(n);
  std::iota(idx.begin(), idx.end(), 0);
  std::sort(idx.begin(), idx.end(),
            [&](int a, int b) { return xs[a] < xs[b]; });
  std::vector<double> sxs, sys;
  sxs.reserve(n);
  sys.reserve(n);
  for (int i : idx) {
    if (!sxs.empty() && std::abs(xs[i] - sxs.back()) < 1e-12)
      sys.back() = ys[i];  // duplicate X — update Y
    else {
      sxs.push_back(xs[i]);
      sys.push_back(ys[i]);
    }
  }
  xs = std::move(sxs);
  ys = std::move(sys);
  n = static_cast<int>(xs.size());
  if (n < 2) {
    for (int i = 0; i < lutSize; i++) lut[i] = float(i) / (lutSize - 1);
    return lut;
  }

  // Compute slopes between consecutive points
  std::vector<double> delta(n - 1);
  for (int i = 0; i < n - 1; i++) {
    double dx = xs[i + 1] - xs[i];
    delta[i] = dx > 1e-12 ? (ys[i + 1] - ys[i]) / dx : 0.0;
  }

  // Initialize tangents (Catmull-Rom style for interior)
  std::vector<double> m(n, 0.0);
  m[0] = delta[0];
  m[n - 1] = delta[n - 2];
  for (int i = 1; i < n - 1; i++) {
    m[i] = (delta[i - 1] + delta[i]) * 0.5;
  }

  // Fritsch-Carlson monotonicity constraint
  for (int i = 0; i < n - 1; i++) {
    if (std::abs(delta[i]) < 1e-12) {
      m[i] = 0.0;
      m[i + 1] = 0.0;
    } else {
      double alpha = m[i] / delta[i];
      double beta = m[i + 1] / delta[i];
      double r2 = alpha * alpha + beta * beta;
      if (r2 > 9.0) {
        double tau = 3.0 / std::sqrt(r2);
        m[i] = tau * alpha * delta[i];
        m[i + 1] = tau * beta * delta[i];
      }
    }
  }

  // Evaluate spline at each LUT position
  int seg = 0;
  for (int i = 0; i < lutSize; i++) {
    double t_val = double(i) / (lutSize - 1);

    // Clamp outside control point range
    if (t_val <= xs[0]) {
      lut[i] = float(ys[0]);
      continue;
    }
    if (t_val >= xs[n - 1]) {
      lut[i] = float(ys[n - 1]);
      continue;
    }

    // Find segment
    while (seg < n - 2 && t_val > xs[seg + 1]) seg++;

    double dx = xs[seg + 1] - xs[seg];
    double t = (t_val - xs[seg]) / dx;
    double t2 = t * t;
    double t3 = t2 * t;

    // Hermite basis
    double h00 = 2 * t3 - 3 * t2 + 1;
    double h10 = t3 - 2 * t2 + t;
    double h01 = -2 * t3 + 3 * t2;
    double h11 = t3 - t2;

    double val = h00 * ys[seg] + h10 * dx * m[seg] + h01 * ys[seg + 1] +
                 h11 * dx * m[seg + 1];
    lut[i] = float(std::clamp(val, 0.0, 1.0));
  }
  return lut;
}

void RawEngine::rebuildToneLut() {
  constexpr int kToneLutEntries = 65536;
  constexpr int kToneLutSide = 256;
  constexpr int kToneLutRowsPerChannel = kToneLutEntries / kToneLutSide;  // 256
  constexpr int kToneLutChannels = 4;
  constexpr int kToneLutHeight =
      kToneLutRowsPerChannel * kToneLutChannels;  // 1024

  // The parametric region curve and the point curves are mutually exclusive:
  // parametric mode applies only the region curve, manual mode only the point
  // curves (parametric -> master -> RGB composition is used when both were
  // allowed; kept here as a single builder for clarity).
  const bool parametricMode = m_toneCurveMode == QLatin1String("parametric");
  std::vector<float> lutL;
  std::vector<float> lutR;
  std::vector<float> lutG;
  std::vector<float> lutB;
  if (parametricMode) {
    lutL = evalParametricToneCurve(
        kToneLutEntries, m_toneCurveShadows, m_toneCurveDarks,
        m_toneCurveLights, m_toneCurveHighlights, m_toneCurveSplitShadows,
        m_toneCurveSplitMid, m_toneCurveSplitHighlights);
    lutR = evalMonotonicSpline(QVariantList{}, kToneLutEntries);
    lutG = lutR;
    lutB = lutR;
  } else {
    lutL = evalMonotonicSpline(m_toneCurveLuma, kToneLutEntries);
    lutR = evalMonotonicSpline(m_toneCurveRed, kToneLutEntries);
    lutG = evalMonotonicSpline(m_toneCurveGreen, kToneLutEntries);
    lutB = evalMonotonicSpline(m_toneCurveBlue, kToneLutEntries);
  }

  // The fitted camera look runs before the user curves, on luminance: it is
  // composed into the luminance LUT only (the render maps the pixel's min/max
  // through it before the per-channel curves).
  if (cameraLookUsable())
    photon::cameralook::prependToneCurveToLut(
        lutL,
        m_cameraLook.forProfile(m_profile == QLatin1String(develop::kProfileAgx)),
        m_cameraLookAmount / 100.0f);

  // Check if any LUT deviates from identity after quantization to 16-bit.
  // This keeps toneCurveActive stable for near-identity curves while still
  // honoring the full 65536-level LUT precision.
  bool active = false;
  for (int i = 0; i < kToneLutEntries && !active; i++) {
    uint16_t vL =
        uint16_t(std::clamp(lutL[i] * 65535.0f + 0.5f, 0.0f, 65535.0f));
    uint16_t vR =
        uint16_t(std::clamp(lutR[i] * 65535.0f + 0.5f, 0.0f, 65535.0f));
    uint16_t vG =
        uint16_t(std::clamp(lutG[i] * 65535.0f + 0.5f, 0.0f, 65535.0f));
    uint16_t vB =
        uint16_t(std::clamp(lutB[i] * 65535.0f + 0.5f, 0.0f, 65535.0f));
    if (vL != i || vR != i || vG != i || vB != i) active = true;
  }

  // 256×1024 RGBA texture: 4 channel planes (Luma, R, G, B), each a 256×256
  // tile encoding 65536 LUT entries packed as 16-bit in RG (high, low).
  m_toneLutImage =
      QImage(kToneLutSide, kToneLutHeight, QImage::Format_RGBA8888);
  m_toneLutImage.fill(Qt::black);
  const std::vector<float>* luts[4] = {&lutL, &lutR, &lutG, &lutB};
  for (int channel = 0; channel < 4; channel++) {
    for (int i = 0; i < kToneLutEntries; i++) {
      uint16_t v = uint16_t(
          std::clamp((*luts[channel])[i] * 65535.0f + 0.5f, 0.0f, 65535.0f));
      int x = i & 255;
      int y = channel * kToneLutRowsPerChannel + (i >> 8);
      uchar* line = m_toneLutImage.scanLine(y);
      line[x * 4 + 0] = uchar((v >> 8) & 0xFF);  // high byte
      line[x * 4 + 1] = uchar(v & 0xFF);         // low byte
      line[x * 4 + 2] = 0;
      line[x * 4 + 3] = 255;
    }
  }
  m_toneLutL = std::make_shared<std::vector<float>>(lutL);
  m_toneLutR = std::make_shared<std::vector<float>>(lutR);
  m_toneLutG = std::make_shared<std::vector<float>>(lutG);
  m_toneLutB = std::make_shared<std::vector<float>>(lutB);

  m_toneLutVersion++;
  if (auto* provider = ToneLutProvider::instance())
    provider->updateLut(m_toneLutImage);
  emit toneLutVersionChanged();

  if (active != m_toneCurveActive) {
    m_toneCurveActive = active;
    emit toneCurveActiveChanged();
  }
}

bool RawEngine::cameraLookUsable() const {
  // AgX has its own curve, fitted on AgX's output (AgX is a tone map of its
  // own); the normal and black & white profiles share the scene curve (for
  // black & white it becomes the tone curve of the converted image).
  return m_cameraLookAmount > 0.0f &&
         m_cameraLook.forProfile(m_profile == QLatin1String(develop::kProfileAgx)).valid;
}

void RawEngine::loadCameraLookForSource() {
  if (m_cameraLookSource == m_source) return;
  m_cameraLook = photon::cameralook::CameraLook();
  m_cameraLookSource = m_source;
  if (m_source.isEmpty() || m_isBitmap) return;

  photon::cameralook::CameraLook cached =
      photon::cameralook::loadCameraLook(m_source);
  if (cached.unavailable) {
    m_cameraLook = cached;
    emit cameraLookAvailableChanged();
    return;
  }
  if (cached.tone.valid) {
    m_cameraLook = cached;
    emit cameraLookAvailableChanged();
    rebuildToneLut();
    return;
  }
  // Opt-in: only fit when this photo already uses the look.
  if (m_cameraLookAmount > 0.0f) startAsyncCameraLookFit();
}

void RawEngine::startAsyncCameraLookFit() {
  const int loadId = m_currentLoadId.load();
  const QString source = m_source;
  if (source.isEmpty() || m_cameraLookFitting) return;
  if (ImageDecoder::isBitmap(photon::photo::filePath(source))) return;
  m_cameraLookFitting = true;

  m_cameraLookWatcher.disconnect();
  connect(&m_cameraLookWatcher,
          &QFutureWatcher<photon::cameralook::CameraLook>::finished, this,
          [this, loadId]() {
            m_cameraLookFitting = false;
            if (loadId != m_currentLoadId.load()) return;
            const photon::cameralook::CameraLook look =
                m_cameraLookWatcher.result();
            if (!look.tone.valid && !look.unavailable) return;

            m_cameraLook = look;
            photon::cameralook::saveCameraLook(m_source, look);
            emit cameraLookAvailableChanged();
            if (look.unavailable) return;
            LogManager::instance()->log(
                QString("[ RawEngine ] - camera look ready for %1")
                    .arg(m_source),
                PHOTON_DEBUG);
            rebuildToneLut();
            requestHistogramUpdate();
          });
  m_cameraLookWatcher.setFuture(
      QtConcurrent::run([source]() {
        return photon::cameralook::fitCameraLook(source);
      }));
}

void RawEngine::ensureHistogramBlurCache(const ushort* src, int width,
                                         int height, int step,
                                         int sampleCount) {
  if (m_histBlurSource == static_cast<const void*>(src) &&
      m_histBlurStep == step && m_histFineBlurCache &&
      int(m_histFineBlurCache->size()) == sampleCount * 3 &&
      m_histCoarseBlurCache &&
      int(m_histCoarseBlurCache->size()) == sampleCount * 3) {
    return;
  }

  auto fine = std::make_shared<std::vector<float>>(size_t(sampleCount) * 3);
  auto coarse = std::make_shared<std::vector<float>>(size_t(sampleCount) * 3);

  std::vector<int> samples(sampleCount);
  std::iota(samples.begin(), samples.end(), 0);
  QtConcurrent::blockingMap(samples, [&](int k) {
    const int i = k * step;
    const int x = i % width;
    const int y = i / width;
    const float u = (float(x) + 0.5f) / float(width);
    const float v = (float(y) + 0.5f) / float(height);
    const Vec3fHist blurFine =
        compute_fine_blur_hist(src, width, height, u, v);
    const Vec3fHist blurCoarse =
        compute_coarse_blur_hist(src, width, height, u, v);
    const size_t base = size_t(k) * 3;
    (*fine)[base + 0] = blurFine.r;
    (*fine)[base + 1] = blurFine.g;
    (*fine)[base + 2] = blurFine.b;
    (*coarse)[base + 0] = blurCoarse.r;
    (*coarse)[base + 1] = blurCoarse.g;
    (*coarse)[base + 2] = blurCoarse.b;
  });

  m_histFineBlurCache = fine;
  m_histCoarseBlurCache = coarse;
  m_histBlurSource = static_cast<const void*>(src);
  m_histBlurStep = step;
}

void RawEngine::requestHistogramUpdate() {
  if (!m_isLoaded) return;

  // Busy (a histogram job, or an AI blend changing the pixels): run once it
  // is done.
  if (m_histogramUpdatePending || m_aiBlendRunning) {
    m_histogramNeedsUpdate = true;
    return;
  }

  QMutexLocker locker(&m_processorMutex);

  // Capture image data pointer and dimensions
  int imageWidth = 0;
  int imageHeight = 0;
  const ushort* src = activeRgbSource(imageWidth, imageHeight);
  int totalPixels = imageWidth * imageHeight;

  if (!src || totalPixels <= 0) return;
  // Capture current edit parameters for the computation
  float exp = m_exposure + m_baseExposure;
  float con = m_contrast;
  float high = m_highlights;
  float shad = m_shadows;
  float whites = m_whites;
  float sceneWhite = m_sceneWhite;
  float blacks = m_blacks;
  float clarity = m_clarity;
  // RAW photos render white balance from the Kelvin gains, not the legacy
  // relative temperature (bitmaps keep the relative slider).
  float temp = (m_isBitmap ? m_temperature : 0.0f) / 100.0f;
  float tint = m_tint / 100.0f;
  const float wbGainR = m_whiteBalanceGains.x();
  const float wbGainG = m_whiteBalanceGains.y();
  const float wbGainB = m_whiteBalanceGains.z();

  const bool toneCurveActive = m_toneCurveActive;
  const auto toneLutL = m_toneLutL;
  const auto toneLutR = m_toneLutR;
  const auto toneLutG = m_toneLutG;
  const auto toneLutB = m_toneLutB;

  photon::calibration::Params calibParams;
  calibParams.shadowsTint = m_calibShadowsTint;
  calibParams.redHue = m_calibRedHue;
  calibParams.redSat = m_calibRedSat;
  calibParams.greenHue = m_calibGreenHue;
  calibParams.greenSat = m_calibGreenSat;
  calibParams.blueHue = m_calibBlueHue;
  calibParams.blueSat = m_calibBlueSat;

  // Capture HSL parameters (24 floats)
  std::vector<float> hsl_h = {m_hslRedHue,    m_hslOrangeHue, m_hslYellowHue,
                              m_hslGreenHue,  m_hslAquaHue,   m_hslBlueHue,
                              m_hslPurpleHue, m_hslMagentaHue};
  std::vector<float> hsl_s = {m_hslRedSaturation,    m_hslOrangeSaturation,
                              m_hslYellowSaturation, m_hslGreenSaturation,
                              m_hslAquaSaturation,   m_hslBlueSaturation,
                              m_hslPurpleSaturation, m_hslMagentaSaturation};
  std::vector<float> hsl_l = {m_hslRedLuminance,    m_hslOrangeLuminance,
                              m_hslYellowLuminance, m_hslGreenLuminance,
                              m_hslAquaLuminance,   m_hslBlueLuminance,
                              m_hslPurpleLuminance, m_hslMagentaLuminance};

  // Capture Color Grading parameters (11 floats)
  float cgSH = m_cgShadowsHue;
  float cgSS = m_cgShadowsSaturation;
  float cgSL = m_cgShadowsLuminance;
  float cgMH = m_cgMidtonesHue;
  float cgMS = m_cgMidtonesSaturation;
  float cgML = m_cgMidtonesLuminance;
  float cgHH = m_cgHighlightsHue;
  float cgHS = m_cgHighlightsSaturation;
  float cgHL = m_cgHighlightsLuminance;
  float cgBal = m_cgBalance / 100.0f;
  float cgBlen = m_cgBlending / 100.0f;

  const int step = std::max(1, totalPixels / 131072);
  const int sampleCount = (totalPixels + step - 1) / step;
  ensureHistogramBlurCache(src, imageWidth, imageHeight, step, sampleCount);
  const auto histFineCache = m_histFineBlurCache;
  const auto histCoarseCache = m_histCoarseBlurCache;
  if (!histFineCache || !histCoarseCache) return;

  m_histogramUpdatePending = true;
  m_histogramNeedsUpdate = false;

  const float statsDetail = m_sceneDetailScale;
  const float hlCenter = photon::tone::highlightsCenter(sceneWhite, exp);
  const float toneBandScale = photon::tone::bandSafetyScale(
      high / 100.0f, shad / 100.0f, whites / 100.0f, blacks / 100.0f,
      hlCenter);
  // Edge-aware tone mask of the histogram source (same as the export). It
  // reads every pixel, so a new one is computed in the worker below (not
  // here, on the UI thread) and kept for the next requests.
  std::shared_ptr<const photon::tone::ToneMask> histToneMask;
  // Brush masks: the histogram source is the unbaked source, the frame the
  // strokes are stored in.
  std::vector<photon::mask::Mask> masks;
  // shortcut: the histogram reads the source without spot removal (spots are
  // small; their effect on the distribution is negligible), upgrade by reading
  // the baked buffer if large Fill spots make it visibly differ.
  if (!m_masks.isEmpty()) masks = photon::mask::parseMasks(resolvedMasks());
  bool maskTone = false;
  for (int c : photon::mask::activeChannels(masks))
    maskTone = maskTone || (c >= photon::mask::Highlights &&
                            c <= photon::mask::Clarity);
  const bool needToneMask = high != 0.0f || shad != 0.0f || whites != 0.0f ||
                            blacks != 0.0f ||
                            clarity != 0.0f ||  // (Clarity uses it too)
                            maskTone;
  const std::array<float, 3> maskWb = {
      (1.0f + temp * 0.2f) * (1.0f + tint * 0.25f) * wbGainR,
      (1.0f + temp * 0.05f) * (1.0f - tint * 0.25f) * wbGainG,
      (1.0f - temp * 0.2f) * (1.0f + tint * 0.25f) * wbGainB};
  const quint64 maskGeneration = m_histSourceGeneration;
  bool computeToneMask = false;
  if (needToneMask) {
    if (m_histToneMask && m_histToneMaskGeneration == maskGeneration &&
        m_histToneMaskSource == static_cast<const void*>(src) &&
        m_histToneMaskWb == maskWb)
      histToneMask = m_histToneMask;
    else
      computeToneMask = true;
  }
  const int profileIndex = develop::profileToIndex(m_profile);
  std::vector<float> bw_mix = {m_bwMixRed,    m_bwMixOrange, m_bwMixYellow,
                               m_bwMixGreen,  m_bwMixAqua,   m_bwMixBlue,
                               m_bwMixPurple, m_bwMixMagenta};
  m_histogramFuture = QtConcurrent::run([this, src, imageWidth, imageHeight, masks,
                                         totalPixels, step, histFineCache,
                                         histCoarseCache, exp, con, high, shad,
                                         whites, sceneWhite, blacks, clarity,
                                         temp, tint, wbGainR, wbGainG, wbGainB,
                                         hsl_h, hsl_s, hsl_l, cgSH,
                                         cgSS, cgSL, cgMH, cgMS, cgML, cgHH,
                                         cgHS, cgHL, cgBal, cgBlen, statsDetail,
                                         toneBandScale, hlCenter,
                                         histToneMask, computeToneMask, maskWb,
                                         maskGeneration, profileIndex,
                                         bw_mix, calibParams, toneCurveActive,
                                         toneLutL, toneLutR, toneLutG,
                                         toneLutB]() {
    std::shared_ptr<const photon::tone::ToneMask> toneMask = histToneMask;
    if (computeToneMask) {
      toneMask = std::make_shared<photon::tone::ToneMask>(
          photon::tone::computeToneMask(src, imageWidth, imageHeight, 3,
                                        maskWb.data()));
    }

    // Local deltas at the histogram's resolution (bilinear per sample).
    photon::mask::Field maskField;
    if (!photon::mask::activeChannels(masks).empty()) {
      const photon::mask::FrameMap map = photon::mask::frameMap(
          QSize(imageWidth, imageHeight), QJsonObject(), false);
      const double scale =
          std::min(1.0, 512.0 / std::max(imageWidth, imageHeight));
      const photon::mask::Grid grid{
          QRectF(0, 0, 1, 1), std::max(1, int(std::lround(imageWidth * scale))),
          std::max(1, int(std::lround(imageHeight * scale)))};
      // shortcut: the histogram's guide is its own source at 1024 px (the
      // preview's is 3072); edge-aware and range edges differ slightly in
      // the histogram only. Upgrade: share the preview guide when unbaked.
      photon::mask::Guide guide;
      if (photon::mask::needsGuide(masks))
        guide = photon::mask::makeGuide(src, imageWidth, imageHeight, 3, 1024);
      maskField = photon::mask::composite(masks, map, grid, -1, nullptr,
                                          guide.isEmpty() ? nullptr : &guide);
    }

    std::vector<uint32_t> r_bins(256, 0);
    std::vector<uint32_t> g_bins(256, 0);
    std::vector<uint32_t> b_bins(256, 0);
    std::vector<uint32_t> l_bins(256, 0);

    float r_wb = (1.0f + temp * 0.2f) * (1.0f + tint * 0.25f) * wbGainR;
    float g_wb = (1.0f + temp * 0.05f) * (1.0f - tint * 0.25f) * wbGainG;
    float b_wb = (1.0f - temp * 0.2f) * (1.0f + tint * 0.25f) * wbGainB;
    float exp_mult = std::pow(2.0f, exp > 0.0f ? exp * 0.85f : exp);

    const photon::calibration::Matrix calibMat =
        photon::calibration::computeMatrix(calibParams);
    const float calibTint = calibParams.shadowsTint / 100.0f;

    // HSL centers and widths matching shader
    float centers[8] = {358.0f, 25.0f,  60.0f,  115.0f,
                        180.0f, 225.0f, 280.0f, 330.0f};
    float widths[8] = {35.0f, 45.0f, 40.0f, 90.0f, 60.0f, 60.0f, 55.0f, 50.0f};

    int k = 0;
    for (int i = 0; i < totalPixels; i += step, ++k) {
      float r = srgb_to_linear_hist(src[i * 3] / 65535.0f);
      float g = srgb_to_linear_hist(src[i * 3 + 1] / 65535.0f);
      float b = srgb_to_linear_hist(src[i * 3 + 2] / 65535.0f);

      const size_t base = size_t(k) * 3;
      Vec3fHist blurredFine{(*histFineCache)[base], (*histFineCache)[base + 1],
                            (*histFineCache)[base + 2]};
      Vec3fHist blurredCoarse{(*histCoarseCache)[base],
                              (*histCoarseCache)[base + 1],
                              (*histCoarseCache)[base + 2]};

      // Local adjustments (brush masks) at this pixel.
      float local[photon::mask::kChannelCount] = {};
      if (!maskField.isEmpty())
        maskField.sample((float(i % imageWidth) + 0.5f) / float(imageWidth),
                         (float(i / imageWidth) + 0.5f) / float(imageHeight),
                         local);
      const float pxExp = exp + local[photon::mask::Exposure];
      const float pxExpMult =
          local[photon::mask::Exposure] != 0.0f
              ? std::pow(2.0f, pxExp > 0.0f ? pxExp * 0.85f : pxExp)
              : exp_mult;
      const float pxRWb = r_wb * std::exp(local[photon::mask::WbR]);
      const float pxGWb = g_wb * std::exp(local[photon::mask::WbG]);
      const float pxBWb = b_wb * std::exp(local[photon::mask::WbB]);
      const float pxCon = con + local[photon::mask::Contrast];

      // 1. WB & Exposure
      r *= pxRWb * pxExpMult;
      g *= pxGWb * pxExpMult;
      b *= pxBWb * pxExpMult;

      Vec3fHist color{r, g, b};

      if (pxExp > 0.0f) {
        const float l_tone = photon::colorspace::luma(
            std::max(0.0f, color.r), std::max(0.0f, color.g),
            std::max(0.0f, color.b));
        const float target =
            photon::tone::exposureLuma(l_tone / pxExpMult, pxExp);
        if (target < l_tone) {
          apply_luma_target_hist(color.r, color.g, color.b, l_tone, target);
          const float s = photon::tone::exposureDesaturation(l_tone, target);
          color.r += (target - color.r) * s;
          color.g += (target - color.g) * s;
          color.b += (target - color.b) * s;
        }
      }

      Vec3fHist blurredFineTone{blurredFine.r * pxRWb * pxExpMult,
                                blurredFine.g * pxGWb * pxExpMult,
                                blurredFine.b * pxBWb * pxExpMult};
      Vec3fHist blurredCoarseTone{blurredCoarse.r * pxRWb * pxExpMult,
                                  blurredCoarse.g * pxGWb * pxExpMult,
                                  blurredCoarse.b * pxBWb * pxExpMult};
      photon::tone::ToneMaskSample maskSample;
      if (toneMask) {
        maskSample = toneMask->sample(
            (float(i % imageWidth) + 0.5f) / float(imageWidth),
            (float(i / imageWidth) + 0.5f) / float(imageHeight));
      }
      auto mixed = [&](float global, photon::mask::Channel c) {
        return std::clamp(global + local[c], -100.0f, 100.0f) / 100.0f;
      };
      color = apply_photon001_tone_ranges_hist(
          color, blurredFineTone, blurredCoarseTone,
          mixed(high, photon::mask::Highlights),
          mixed(shad, photon::mask::Shadows), mixed(whites, photon::mask::Whites),
          mixed(blacks, photon::mask::Blacks),
          mixed(clarity, photon::mask::Clarity),
          statsDetail, toneBandScale, maskSample, pxExp, hlCenter);
      r = color.r;
      g = color.g;
      b = color.b;

      photon::calibration::applyMatrix(calibMat, r, g, b);
      photon::calibration::applyShadowsTint(r, g, b, calibTint);

      // 2. Contrast (perceptual S-curve on luma; 1.0 = identity)
      r = std::max(0.0f, r);
      g = std::max(0.0f, g);
      b = std::max(0.0f, b);
      if (std::abs(pxCon - 1.0f) > 0.001f) {
        const float lumaC = photon::colorspace::luma(r, g, b);
        const float target = photon::tone::contrastLuma(lumaC, pxCon);
        apply_luma_target_hist(r, g, b, lumaC, target);
      }

      const bool blackAndWhite = (profileIndex == 2);
      if (blackAndWhite) {
        HSV bwHsv = rgb_to_hsv_cpp(r, g, b);
        float mixDelta = 0.0f;
        for (int b_idx = 0; b_idx < 8; b_idx++) {
          float influence =
              get_hsl_influence_cpp(bwHsv.h, centers[b_idx], widths[b_idx]);
          mixDelta += (bw_mix[b_idx] / 100.0f) * influence;
        }
        mixDelta *= smoothstep(0.04f, 0.22f, bwHsv.s);
        const float gray =
            photon::colorspace::luma(std::max(0.0f, r), std::max(0.0f, g),
                                     std::max(0.0f, b)) *
            std::exp2(mixDelta);
        r = std::max(0.0f, gray);
        g = r;
        b = r;
      }

      // 5. HSL PANEL
      HSV hsv = rgb_to_hsv_cpp(r, g, b);
      float hue_shift = 0.0f;
      float sat_mult = 0.0f;
      float lum_adj = 0.0f;
      float influence_sum = 0.0f;
      for (int b_idx = 0; b_idx < 8; b_idx++) {
        float influence =
            get_hsl_influence_cpp(hsv.h, centers[b_idx], widths[b_idx]);
        influence_sum += influence;
        hue_shift += (hsl_h[b_idx] / 100.0f) * 0.1f * 360.0f * influence;
        sat_mult += (hsl_s[b_idx] / 100.0f) * influence;
        lum_adj += (hsl_l[b_idx] / 100.0f) * influence;
      }
      float norm = std::max(1.0f, influence_sum);
      hue_shift /= norm;
      sat_mult /= norm;
      lum_adj /= norm;
      float chromaProtect = smoothstep(0.04f, 0.22f, hsv.s);
      hue_shift *= chromaProtect;
      sat_mult = lerpF(sat_mult * 0.35f, sat_mult, chromaProtect);
      lum_adj *= lerpF(0.4f, 1.0f, chromaProtect);
      if (!blackAndWhite && (std::abs(hue_shift) > 1e-5f ||
                             std::abs(sat_mult) > 1e-5f ||
                             std::abs(lum_adj) > 1e-5f)) {
        OklabHist lab = linear_rgb_to_oklab_hist(std::max(0.0f, r),
                                                  std::max(0.0f, g),
                                                  std::max(0.0f, b));
        const float hueOk =
            std::atan2(lab.b, lab.a) + hue_shift * 0.01745329252f;
        const float srcL = lab.L;
        float chroma = std::sqrt(lab.a * lab.a + lab.b * lab.b);
        chroma = std::max(
            chroma * (1.0f + std::clamp(sat_mult, -0.85f, 1.25f)), 0.0f);
        const float lumStops =
            std::clamp(lum_adj, -0.75f, 0.75f) * 0.70f / 3.0f;
        const float targetL =
            std::clamp(compute_target_luma_hist(srcL, lumStops), 0.0f, 1.0f);
        const float lumRatio =
            (srcL > 1e-4f) ? std::clamp(targetL / srcL, 0.0f, 4.0f) : 1.0f;
        chroma *= lumRatio;
        lab.L = targetL;
        lab.a = chroma * std::cos(hueOk);
        lab.b = chroma * std::sin(hueOk);
        oklab_to_linear_rgb_gamut_hist(lab, r, g, b);
        r = std::max(0.0f, r);
        g = std::max(0.0f, g);
        b = std::max(0.0f, b);
      }

      // 6. COLOR GRADING (OKLab perceptual hue/chroma/lightness)
      float l_cg = photon::colorspace::luma(r, g, b);
      float s_end = 0.4f + cgBal * 0.3f;
      float h_start = 0.6f + cgBal * 0.3f;
      float w_s =
          1.0f - smoothstep(s_end - cgBlen * 0.4f, s_end + cgBlen * 0.4f, l_cg);
      float w_h =
          smoothstep(h_start - cgBlen * 0.4f, h_start + cgBlen * 0.4f, l_cg);
      float w_m = 1.0f - w_s - w_h;

      if (!blackAndWhite &&
          (cgSS != 0.0f || cgMS != 0.0f || cgHS != 0.0f || cgSL != 0.0f ||
           cgML != 0.0f || cgHL != 0.0f)) {
        auto tintOk = [](const OklabHist& lab, float hueDeg, float s, float l) {
          float hueOk = std::atan2(lab.b, lab.a);
          const float targetH = hueDeg * 0.01745329252f;
          float dH = targetH - hueOk;
          dH = std::fmod(dH + 3.14159265359f, 6.28318530718f) -
               3.14159265359f;
          const float amount = std::clamp(s / 100.0f, 0.0f, 1.0f);
          hueOk += dH * amount;
          float chroma = std::sqrt(lab.a * lab.a + lab.b * lab.b);
          chroma *= 1.0f + amount * 0.15f;
          OklabHist out;
          out.L =
              std::clamp(lab.L * (1.0f + (l / 100.0f) * 0.25f), 0.0f, 1.0f);
          out.a = chroma * std::cos(hueOk);
          out.b = chroma * std::sin(hueOk);
          return out;
        };
        const OklabHist base = linear_rgb_to_oklab_hist(r, g, b);
        const OklabHist ts = tintOk(base, cgSH, cgSS, cgSL);
        const OklabHist tm = tintOk(base, cgMH, cgMS, cgML);
        const OklabHist th = tintOk(base, cgHH, cgHS, cgHL);
        const OklabHist mixed{ts.L * w_s + tm.L * w_m + th.L * w_h,
                              ts.a * w_s + tm.a * w_m + th.a * w_h,
                              ts.b * w_s + tm.b * w_m + th.b * w_h};
        oklab_to_linear_rgb_gamut_hist(mixed, r, g, b);
        r = std::max(0.0f, r);
        g = std::max(0.0f, g);
        b = std::max(0.0f, b);
      }

      // Working space -> display sRGB (gamut-mapped), display-encoded values
      // (matches the rendered preview), then the tone curve in the same
      // domain as the GPU/CPU paths.
      photon::colorspace::toOutput(r, g, b, false, false);
      float sr = std::clamp(linear_to_srgb_hist(std::max(0.0f, r)), 0.0f, 1.0f);
      float sg = std::clamp(linear_to_srgb_hist(std::max(0.0f, g)), 0.0f, 1.0f);
      float sb = std::clamp(linear_to_srgb_hist(std::max(0.0f, b)), 0.0f, 1.0f);

      if (toneCurveActive && toneLutL && toneLutR && toneLutG && toneLutB) {
        constexpr int kEntries = 65536;
        constexpr float kMaxIndex = float(kEntries - 1);
        const float fMin = std::min({sr, sg, sb});
        const float fMax = std::max({sr, sg, sb});
        const int idxMin =
            std::clamp(int(fMin * kMaxIndex + 0.5f), 0, kEntries - 1);
        const int idxMax =
            std::clamp(int(fMax * kMaxIndex + 0.5f), 0, kEntries - 1);
        const float nMin = (*toneLutL)[idxMin];
        const float nMax = (*toneLutL)[idxMax];
        const float scale = (nMax - nMin) / (fMax - fMin + 0.00001f);
        float cr = std::clamp((sr - fMin) * scale + nMin, 0.0f, 1.0f);
        float cg = std::clamp((sg - fMin) * scale + nMin, 0.0f, 1.0f);
        float cb = std::clamp((sb - fMin) * scale + nMin, 0.0f, 1.0f);
        auto sampleLut = [](const std::vector<float>& lut, float v) {
          const int idx =
              std::clamp(int(v * kMaxIndex + 0.5f), 0, kEntries - 1);
          return lut[idx];
        };
        sr = sampleLut(*toneLutR, cr);
        sg = sampleLut(*toneLutG, cg);
        sb = sampleLut(*toneLutB, cb);
      }

      uint8_t r8 = static_cast<uint8_t>(std::clamp(sr * 255.0f, 0.0f, 255.0f));
      uint8_t g8 = static_cast<uint8_t>(std::clamp(sg * 255.0f, 0.0f, 255.0f));
      uint8_t b8 = static_cast<uint8_t>(std::clamp(sb * 255.0f, 0.0f, 255.0f));
      uint8_t l8 =
          static_cast<uint8_t>(0.2126f * r8 + 0.7152f * g8 + 0.0722f * b8);
      r_bins[r8]++;
      g_bins[g8]++;
      b_bins[b8]++;
      l_bins[l8]++;
    }

    // Percentile-based normalization: skip bins 0 and 255 (clipped pixels)
    // and use the 99th percentile to prevent dominant spikes from compressing
    // the rest of the histogram
    std::vector<uint32_t> allBins;
    allBins.reserve(254 * 4);
    for (int i = 1; i < 255; ++i) {
      allBins.push_back(r_bins[i]);
      allBins.push_back(g_bins[i]);
      allBins.push_back(b_bins[i]);
      allBins.push_back(l_bins[i]);
    }
    std::sort(allBins.begin(), allBins.end());
    size_t p99_idx = std::min(allBins.size() - 1,
                              static_cast<size_t>(allBins.size() * 0.99));
    uint32_t max_val =
        allBins.empty() ? 1 : std::max(allBins[p99_idx], uint32_t(1));

    QMetaObject::invokeMethod(
        this,
        [this, r_bins, g_bins, b_bins, l_bins, max_val, computeToneMask,
         toneMask, maskWb, maskGeneration, src]() {
          // Keep a newly computed mask while the source is still the one it
          // was made from.
          if (computeToneMask && maskGeneration == m_histSourceGeneration) {
            m_histToneMask = toneMask;
            m_histToneMaskGeneration = maskGeneration;
            m_histToneMaskSource = static_cast<const void*>(src);
            m_histToneMaskWb = maskWb;
          }
          float inv_max = 1.0f / max_val;

          QVariantList newRed, newGreen, newBlue, newLuma;
          newRed.reserve(256);
          newGreen.reserve(256);
          newBlue.reserve(256);
          newLuma.reserve(256);

          for (int i = 0; i < 256; ++i) {
            newRed.append(std::min(r_bins[i] * inv_max, 1.0f));
            newGreen.append(std::min(g_bins[i] * inv_max, 1.0f));
            newBlue.append(std::min(b_bins[i] * inv_max, 1.0f));
            newLuma.append(std::min(l_bins[i] * inv_max, 1.0f));
          }

          m_histRed = newRed;
          m_histGreen = newGreen;
          m_histBlue = newBlue;
          m_histLuma = newLuma;

          m_histogramUpdatePending = false;
          emit histogramChanged();

          // If a new request came in during processing, run it now
          if (m_histogramNeedsUpdate) {
            requestHistogramUpdate();
          }
        },
        Qt::QueuedConnection);
  });
}

void RawEngine::clearProcessedImage() {
  // Wait for any in-flight histogram task that references
  // m_processedImage->data
  if (m_histogramUpdatePending) {
    m_histogramFuture.waitForFinished();
    m_histogramUpdatePending = false;
  }
  m_histFineBlurCache.reset();
  m_histCoarseBlurCache.reset();
  m_histBlurSource = nullptr;
  ++m_histSourceGeneration;  // the pixels change: drop the tone mask
  m_histBlurStep = 0;
  if (m_processedImage) {
    LibRaw::dcraw_clear_mem(m_processedImage);
    m_processedImage = nullptr;
  }
  m_aiPlain.clear();
  m_aiPlain.shrink_to_fit();
  m_aiAppliedColor = 0.0f;
  m_aiAppliedAmount = 0.0f;
  m_customPixels.clear();
  m_customWidth = 0;
  m_customHeight = 0;
}

static constexpr float LUMA_R = 0.2126f;
static constexpr float LUMA_G = 0.7152f;
static constexpr float LUMA_B = 0.0722f;
static float srgb_to_linear(float c) {
  return (c <= 0.04045f) ? (c / 12.92f) : std::pow((c + 0.055f) / 1.055f, 2.4f);
}

float RawEngine::computeSceneWhite(const ushort* rgb, int width, int height,
                                   int channels, float percentile) {
  return photon::computeSceneWhite(rgb, width, height, channels, percentile);
}

void RawEngine::computeSceneStats(const ushort* rgb, int width, int height,
                                  int channels) {
  if (!rgb || width <= 0 || height <= 0 || channels <= 0) return;

  const size_t pixelCount = size_t(width) * size_t(height);
  const size_t step = 16;
  const bool monochrome = channels < 3;
  const int stride = channels;

  const float toneMid =
      photon001_encode_log_luma_hist(std::max(m_sceneWhite * 0.18f, 1e-4f));

  double sum = 0.0;
  double sumSq = 0.0;
  float minLog = std::numeric_limits<float>::max();
  float maxLog = std::numeric_limits<float>::lowest();
  size_t sampled = 0;
  size_t highlightSamples = 0;

  for (size_t i = 0; i < pixelCount; i += step) {
    float r = rgb[i * stride] / 65535.0f;
    float g = monochrome ? r : rgb[i * stride + 1] / 65535.0f;
    float b = monochrome ? r : rgb[i * stride + 2] / 65535.0f;

    Vec3fHist linear{srgb_to_linear_hist(r), srgb_to_linear_hist(g),
                     srgb_to_linear_hist(b)};
    const float logL = photon001_log_luma_hist(linear);

    sum += logL;
    sumSq += double(logL) * double(logL);
    minLog = std::min(minLog, logL);
    maxLog = std::max(maxLog, logL);
    if (logL > toneMid + 2.5f) ++highlightSamples;
    ++sampled;
  }

  if (sampled == 0) return;

  const double mean = sum / double(sampled);
  const float stdDev =
      float(std::sqrt(std::max(sumSq / double(sampled) - mean * mean, 0.0)));
  const float rangeStops = std::clamp(maxLog - minLog, 0.0f, 20.0f);
  const float highlightFrac = float(highlightSamples) / float(sampled);

  m_sceneDetailScale = std::clamp(0.85f + stdDev * 0.35f, 0.85f, 1.25f);
  m_sceneHighlightPin = std::clamp(highlightFrac * 3.0f, 0.0f, 1.0f);
  m_sceneCompression = std::clamp(rangeStops / 12.0f, 0.5f, 1.2f);
  emit sceneStatsChanged();
}

void RawEngine::loadRawFileAsync(const QString& path) {
  CrashReporter::setBreadcrumb(QString("load %1").arg(path));
  // Not loaded from now on, before the worker takes m_processorMutex for the
  // whole decode: the render thread then shows the embedded preview instead
  // of waiting on the lock (getProcessedImage checks this first).
  m_isLoaded = false;
  m_isLoading = true;
  emit isLoadingChanged();

  const bool isBitmap = ImageDecoder::isBitmap(photon::photo::filePath(path));
  const bool bitmapChanged = (m_isBitmap != isBitmap);
  m_isBitmap = isBitmap;
  if (bitmapChanged) emit isBitmapSourceChanged();

  int loadId = m_currentLoadId;
  QFuture<LoadResult> future =
      QtConcurrent::run([this, path, loadId, isBitmap]() {
        QMutexLocker locker(&m_processorMutex);
        if (loadId != m_currentLoadId) return LoadResult{false, loadId};

        if (isBitmap) {
          bool ok = loadBitmapFileSync(path, loadId);
          if (!ok || loadId != m_currentLoadId) return LoadResult{false, loadId};
          m_baseExposure = 0.0f;  // rendered files: no RAW base exposure
          setSceneWhite(computeSceneWhite(m_customPixels.data(), m_customWidth,
                                          m_customHeight, 3));
          computeSceneStats(m_customPixels.data(), m_customWidth,
                            m_customHeight, 3);
          return LoadResult{ok, loadId};
        }

        bool ok = loadRawFileSync(path, loadId);
        if (!ok || loadId != m_currentLoadId) return LoadResult{false, loadId};
        CrashReporter::setBreadcrumb(QString("postprocess %1").arg(path));
        m_processor->dcraw_process();
        libraw_processed_image_t* img = m_processor->dcraw_make_mem_image();
        m_processor->free_image();  // its working copy (~190 MB at 24 MP)
        const bool rendered =
            photon::raw::applyDngProfile(*m_processor, img, photon::photo::filePath(path));
        if (img) {
          const ushort* rgb = reinterpret_cast<const ushort*>(img->data);
          m_baseExposure = rendered ? 0.0f
                                    : photon::raw::baseExposure(rgb, img->width,
                                                                img->height, img->colors);
          setSceneWhite(
              computeSceneWhite(rgb, img->width, img->height, img->colors));
          computeSceneStats(rgb, img->width, img->height, img->colors);
          // Kept as the displayed source: the first paint would decode it
          // again (seconds, on the render thread).
          m_processedImage = img;
          img = nullptr;
          applyAiBlendLocked();
          QMetaObject::invokeMethod(this, &RawEngine::requestHistogramUpdate,
                                    Qt::QueuedConnection);
          QMetaObject::invokeMethod(this, &RawEngine::updateMaskFrame,
                                    Qt::QueuedConnection);
        }
        return LoadResult{ok, loadId};
      });
  m_loadWatcher.setFuture(future);
}

bool RawEngine::loadBitmapFileSync(const QString& path, int loadId) {
  CrashReporter::setBreadcrumb(QString("decode bitmap %1").arg(path));
  m_isLoaded = false;
  clearProcessedImage();

  photon::BitmapImage decoded =
      photon::ImageDecoder::decode(photon::photo::filePath(path), true);
  if (decoded.pixels.empty() || decoded.width <= 0 || decoded.height <= 0) {
    emit errorOccurred(QString("Failed to decode image: %1").arg(path));
    return false;
  }

  if (loadId != m_currentLoadId) return false;

  m_customPixels = std::move(decoded.pixels);
  m_customWidth = decoded.width;
  m_customHeight = decoded.height;
  CrashReporter::setBreadcrumb(
      QString("decoded bitmap %1 (%2x%3)")
          .arg(path)
          .arg(m_customWidth)
          .arg(m_customHeight));

  const QVariantMap meta = decoded.metadata;
  const int orient = decoded.orientation;
  QMetaObject::invokeMethod(
      this,
      [this, meta, orient, loadId]() {
        if (loadId != m_currentLoadId) return;
        m_metadata = meta;
        m_orientation = orient;
        emit metadataChanged();
        emit orientationChanged();
      },
      Qt::QueuedConnection);

  return true;
}

const ushort* RawEngine::activeRgbSource(int& width, int& height) const {
  if (m_isBitmap && !m_customPixels.empty()) {
    width = m_customWidth;
    height = m_customHeight;
    return m_customPixels.data();
  }
  if (m_processedImage) {
    width = m_processedImage->width;
    height = m_processedImage->height;
    return reinterpret_cast<const ushort*>(m_processedImage->data);
  }
  return nullptr;
}

bool RawEngine::loadRawFileSync(const QString& path, int loadId) {
  m_isLoaded = false;
  clearProcessedImage();

  int ret = photon::raw::openFile(*m_processor, photon::photo::filePath(path), m_rawBuffer);
  if (ret != LIBRAW_SUCCESS) {
    emit errorOccurred(
        QString("Failed to open file: %1").arg(LibRaw::strerror(ret)));
    return false;
  }
  m_cameraAsShotKelvin = photon::raw::asShotKelvin(*m_processor);

  if (loadId != m_currentLoadId) return false;

  ret = photon::raw::unpack(*m_processor, m_rawBuffer);
  if (ret != LIBRAW_SUCCESS) {
    emit errorOccurred(
        QString("Failed to unpack: %1").arg(LibRaw::strerror(ret)));
    return false;
  }

  if (loadId != m_currentLoadId) return false;

  // Extract EXIF Metadata
  QVariantMap meta;
  meta["make"] =
      QString::fromLocal8Bit(m_processor->imgdata.idata.make).trimmed();
  meta["model"] =
      QString::fromLocal8Bit(m_processor->imgdata.idata.model).trimmed();
  meta["iso"] = (int)m_processor->imgdata.other.iso_speed;

  float shutter = m_processor->imgdata.other.shutter;
  if (shutter > 0) {
    if (shutter < 1.0f)
      meta["exposureTime"] = QString("1/%1 s").arg(qRound(1.0f / shutter));
    else
      meta["exposureTime"] = QString("%1 s").arg(shutter, 0, 'f', 1);
  } else {
    meta["exposureTime"] = "-";
  }

  meta["aperture"] =
      m_processor->imgdata.other.aperture > 0
          ? QString("f/%1").arg(m_processor->imgdata.other.aperture, 0, 'f', 1)
          : "-";
  meta["focalLength"] =
      m_processor->imgdata.other.focal_len > 0
          ? QString("%1mm").arg(m_processor->imgdata.other.focal_len, 0, 'f', 1)
          : "-";
  meta["focalMm"] = double(m_processor->imgdata.other.focal_len);
  meta["apertureF"] = double(m_processor->imgdata.other.aperture);

  QString lens = QString::fromUtf8(m_processor->imgdata.lens.Lens).trimmed();
  meta["lensModel"] = lens.isEmpty() ? "Unknown Lens" : lens;

  QString artist =
      QString::fromUtf8(m_processor->imgdata.other.artist).trimmed();
  meta["artist"] = artist.isEmpty() ? "-" : artist;

  QDateTime dt =
      QDateTime::fromSecsSinceEpoch(m_processor->imgdata.other.timestamp);
  meta["timestamp"] = dt.isValid() ? dt.toString("yyyy-MM-dd HH:mm:ss") : "-";

  resolveLensProfile();

  // Map LibRaw flip to EXIF orientation tag
  int flip = m_processor->imgdata.sizes.flip;
  int orient = 1;
  if (flip == 3)
    orient = 3;
  else if (flip == 5)
    orient = 8;
  else if (flip == 6)
    orient = 6;

  if (orient == 6 || orient == 8) {
    meta["width"] = (int)m_processor->imgdata.sizes.iheight;
    meta["height"] = (int)m_processor->imgdata.sizes.iwidth;
  } else {
    meta["width"] = (int)m_processor->imgdata.sizes.iwidth;
    meta["height"] = (int)m_processor->imgdata.sizes.iheight;
  }

  QMetaObject::invokeMethod(
      this,
      [this, meta, orient, loadId]() {
        if (loadId != m_currentLoadId) return;
        m_metadata = meta;
        m_orientation = orient;
        emit metadataChanged();
        emit orientationChanged();
      },
      Qt::QueuedConnection);

  return true;
}

static QImage rotateImage(const QImage& img, int orient) {
  if (orient <= 1) return img;
  QTransform trans;
  if (orient == 3)
    trans.rotate(180);
  else if (orient == 6)
    trans.rotate(90);
  else if (orient == 8)
    trans.rotate(270);
  else if (orient == 2)
    trans.scale(-1, 1);
  else if (orient == 4)
    trans.scale(1, -1);
  return img.transformed(trans);
}

QImage RawEngine::getThumbnail() {
  if (!m_isLoaded) return QImage();

  if (m_isBitmap) {
    return ImageDecoder::extractThumbnail(photon::photo::filePath(m_source));
  }

  int ret = m_processor->unpack_thumb();
  if (ret != LIBRAW_SUCCESS) return QImage();

  libraw_processed_image_t* thumb = m_processor->dcraw_make_mem_thumb(&ret);
  if (!thumb) return QImage();

  QImage img;
  if (thumb->type == LIBRAW_IMAGE_JPEG) {
    img.loadFromData(thumb->data, thumb->data_size, "JPEG");
  } else if (thumb->type == LIBRAW_IMAGE_BITMAP) {
    img =
        QImage(thumb->data, thumb->width, thumb->height, QImage::Format_RGB888)
            .copy();
  }

  LibRaw::dcraw_clear_mem(thumb);
  return rotateImage(img, m_orientation);
}

QImage RawEngine::extractThumbnail(const QString& id) {
  const QString path = photon::photo::filePath(id);
  if (ImageDecoder::isBitmap(path)) {
    return ImageDecoder::extractThumbnail(path);
  }

  // LibRaw is ~770 KB: on the heap, not on a worker thread's stack (~1 MB on Android).
  const auto processorOwner = std::make_unique<LibRaw>();
  LibRaw& processor = *processorOwner;
  int ret = processor.open_file(path.toLocal8Bit().data());
  if (ret != LIBRAW_SUCCESS) return QImage();

  ret = processor.unpack_thumb();
  if (ret != LIBRAW_SUCCESS) return QImage();

  // Extract orientation for rotation
  int flip = processor.imgdata.sizes.flip;
  int orient = 1;
  if (flip == 3)
    orient = 3;
  else if (flip == 5)
    orient = 8;
  else if (flip == 6)
    orient = 6;

  libraw_processed_image_t* thumb = processor.dcraw_make_mem_thumb(&ret);
  if (!thumb) return QImage();

  QImage img;
  if (thumb->type == LIBRAW_IMAGE_JPEG) {
    img.loadFromData(thumb->data, thumb->data_size, "JPEG");
  } else if (thumb->type == LIBRAW_IMAGE_BITMAP) {
    img =
        QImage(thumb->data, thumb->width, thumb->height, QImage::Format_RGB888)
            .copy();
  }

  LibRaw::dcraw_clear_mem(thumb);
  return rotateImage(img, orient);
}

namespace {
// 16-bit RGB (channels 3, opaque) or RGBA (channels 4) to an RGBA16FPx4
// image: v / 65535 as half floats, bit-identical to QRgbaFloat16::fromRgba64.
// `rect` of a 16-bit buffer (`channels` 3: interleaved RGB, 4: RGBA64) as
// half floats, box-averaged over `step` x `step` blocks, row-parallel
// through a lookup table (~50 ms at 42 MP, where a per-pixel QRgbaFloat16
// conversion took ~1.5 s and copy + convertToFormat ~0.5 s).
QImage halfFloatRegion(const ushort* src, int w, int channels, const QRect& rect, int step) {
  static const std::array<quint16, 65536> lut = [] {
    std::array<quint16, 65536> table{};
    for (int v = 0; v < 65536; ++v) {
      const qfloat16 f(float(v) / 65535.0f);
      std::memcpy(&table[size_t(v)], &f, sizeof(quint16));
    }
    return table;
  }();
  const quint16 opaque = lut[65535];
  const int ow = (rect.width() + step - 1) / step;
  const int oh = (rect.height() + step - 1) / step;
  QImage image(ow, oh, QImage::Format_RGBA16FPx4);
  if (image.isNull()) return image;
  std::vector<int> rows(oh);
  std::iota(rows.begin(), rows.end(), 0);
  QtConcurrent::blockingMap(rows, [&](int oy) {
    auto* out = reinterpret_cast<quint16*>(image.scanLine(oy));
    const int y0 = rect.y() + oy * step;
    const int y1 = std::min(rect.y() + rect.height(), y0 + step);
    for (int ox = 0; ox < ow; ++ox, out += 4) {
      const int x0 = rect.x() + ox * step;
      const int x1 = std::min(rect.x() + rect.width(), x0 + step);
      uint32_t acc[4] = {0, 0, 0, 0};
      for (int y = y0; y < y1; ++y) {
        const ushort* in = src + (size_t(y) * size_t(w) + size_t(x0)) * size_t(channels);
        for (int x = x0; x < x1; ++x, in += channels) {
          acc[0] += in[0];
          acc[1] += in[1];
          acc[2] += in[2];
          acc[3] += channels == 4 ? in[3] : 65535;
        }
      }
      const uint32_t n = uint32_t(y1 - y0) * uint32_t(x1 - x0);
      out[0] = lut[(acc[0] + n / 2) / n];
      out[1] = lut[(acc[1] + n / 2) / n];
      out[2] = lut[(acc[2] + n / 2) / n];
      out[3] = channels == 4 ? lut[(acc[3] + n / 2) / n] : opaque;
    }
  });
  return image;
}
}  // namespace

RawEngine::DisplaySource RawEngine::displaySourceLocked(bool withDenoised, bool mayDecode) {
  DisplaySource s;
  // If geometry is baked, use the transformed buffer
  if (m_geometryBaked && !m_geometryBuffer.empty()) {
    if (withDenoised && !m_isPanning && m_denoiseEnabled && m_hasDenoisedResult &&
        m_denoiseAmount > 0.0f && !m_denoisedBuffer.empty()) {
      return {reinterpret_cast<const ushort*>(m_denoisedBuffer.data()), m_denoisedWidth,
              m_denoisedHeight, 4, m_denoisedRoi, false, true};
    }
    if (m_geometryWidth <= 0 || m_geometryHeight <= 0) return s;
    return {reinterpret_cast<const ushort*>(m_geometryBuffer.data()), m_geometryWidth,
            m_geometryHeight, 4};
  }

  // If panning, always show the noisy developed image (or a proxy)
  if (withDenoised && !m_isPanning && m_denoiseEnabled && m_hasDenoisedResult &&
      m_denoiseAmount > 0.0f && !m_denoisedBuffer.empty()) {
    return {reinterpret_cast<const ushort*>(m_denoisedBuffer.data()), m_denoisedWidth,
            m_denoisedHeight, 4, m_denoisedRoi, false, true};
  }

  if (m_isBitmap) {
    if (m_customPixels.empty() || m_customWidth <= 0 || m_customHeight <= 0) return s;
    return {m_customPixels.data(), m_customWidth, m_customHeight, 3};
  }

  if (!m_processedImage) {
    if (!mayDecode) {
      s.pending = true;
      return s;
    }
    if (!ensureProcessedImageLocked()) return s;
  }
  const int width = m_processedImage->width;
  const int height = m_processedImage->height;
  if (width <= 0 || height <= 0) return s;
  return {reinterpret_cast<const ushort*>(m_processedImage->data), width, height,
          m_processedImage->colors == 3 ? 3 : 4};
}

QImage RawEngine::getProcessedImage(QImage::Format format, bool* busy,
                                    QRectF* roi) {
  CrashReporter::setBreadcrumb(QStringLiteral("getProcessedImage"));
  if (roi) *roi = QRectF(0, 0, 1, 1);
  // Checked before the lock: a decode or geometry bake holds it for long.
  if (!m_isLoaded) return QImage();
  std::unique_lock<QMutex> locker(m_processorMutex, std::defer_lock);
  if (busy) {
    *busy = !locker.try_lock();
    if (*busy) return QImage();
  } else {
    locker.lock();
  }

  if (!m_isLoaded) return QImage();

  // The render thread (busy set) never decodes: a worker does, and the
  // viewport keeps its texture and asks again next frame.
  const DisplaySource s = displaySourceLocked(true, !busy);
  if (s.pending) {
    locker.unlock();
    requestProcessedImage();
    *busy = true;
    return QImage();
  }
  if (!s.data) return QImage();
  if (roi) *roi = s.roi;

  // A deep copy in the asked format.
  if (format == QImage::Format_RGBA16FPx4)
    return halfFloatRegion(s.data, s.width, s.channels, QRect(0, 0, s.width, s.height), 1);
  if (s.channels == 4) {
    const QImage view(reinterpret_cast<const uchar*>(s.data), s.width, s.height,
                      QImage::Format_RGBA64);
    return format == QImage::Format_Invalid || format == view.format()
               ? view.copy()
               : view.convertToFormat(format);
  }
  QImage image(s.width, s.height, QImage::Format_RGBX64);
  auto* dst = reinterpret_cast<QRgba64*>(image.bits());
  const size_t count = size_t(s.width) * size_t(s.height);
  for (size_t i = 0; i < count; ++i)
    dst[i] = QRgba64::fromRgba64(s.data[i * 3], s.data[i * 3 + 1], s.data[i * 3 + 2], 65535);
  return format == QImage::Format_Invalid || format == QImage::Format_RGBX64
             ? image
             : image.convertToFormat(format);
}

QImage RawEngine::displayTexture(const QRectF& region, int minLongEdge, DisplayLayer layer,
                                 bool* busy, QRectF* roi, QSize* sourceSize) {
  CrashReporter::setBreadcrumb(QStringLiteral("displayTexture"));
  *busy = false;
  *roi = QRectF(0, 0, 1, 1);
  if (!m_isLoaded) return QImage();
  std::unique_lock<QMutex> locker(m_processorMutex, std::try_to_lock);
  if (!locker.owns_lock()) {
    *busy = true;
    return QImage();
  }
  if (!m_isLoaded) return QImage();
  const DisplaySource s = displaySourceLocked(layer != DisplayLayer::Source, false);
  if (layer == DisplayLayer::Denoised && !s.denoised) return QImage();
  if (s.pending) {
    locker.unlock();
    requestProcessedImage();
    *busy = true;
    return QImage();
  }
  if (!s.data) return QImage();
  // A partial denoise result is returned whole, with its region.
  const bool partial = s.roi != QRectF(0, 0, 1, 1);
  if (sourceSize && !s.denoised) *sourceSize = QSize(s.width, s.height);
  QRect rect(0, 0, s.width, s.height);
  if (!partial && !region.isEmpty()) {
    const int x0 = std::clamp(int(std::floor(region.left() * s.width)), 0, s.width - 1);
    const int y0 = std::clamp(int(std::floor(region.top() * s.height)), 0, s.height - 1);
    const int x1 = std::clamp(int(std::ceil(region.right() * s.width)), x0 + 1, s.width);
    const int y1 = std::clamp(int(std::ceil(region.bottom() * s.height)), y0 + 1, s.height);
    rect = QRect(x0, y0, x1 - x0, y1 - y0);
  }
  // A whole step, so that the long edge stays at least minLongEdge.
  const int longEdge = std::max(rect.width(), rect.height());
  const int step = minLongEdge > 0 ? std::max(1, longEdge / minLongEdge) : 1;
  *roi = partial ? s.roi
                 : QRectF(double(rect.x()) / s.width, double(rect.y()) / s.height,
                          double(rect.width()) / s.width, double(rect.height()) / s.height);
  return halfFloatRegion(s.data, s.width, s.channels, rect, step);
}

bool RawEngine::ensureProcessedImageLocked() {
  if (m_processedImage) return true;
  if (m_isBitmap || !m_isLoaded) return false;
  int ret = m_processor->dcraw_process();
  if (ret != LIBRAW_SUCCESS) return false;
  m_processedImage = m_processor->dcraw_make_mem_image(&ret);
  m_processor->free_image();  // its working copy (~190 MB at 24 MP)
  if (!m_processedImage) return false;
  photon::raw::applyDngProfile(*m_processor, m_processedImage, photon::photo::filePath(m_source));
  applyAiBlendLocked();
  // The histogram reads this image, and the brush masks' frame is its size:
  // requests made before it existed are made again.
  QMetaObject::invokeMethod(this, &RawEngine::requestHistogramUpdate, Qt::QueuedConnection);
  QMetaObject::invokeMethod(this, &RawEngine::updateMaskFrame, Qt::QueuedConnection);
  return true;
}

void RawEngine::requestProcessedImage() {
  QMutexLocker guard(&m_processFutureMutex);
  if (m_processFuture.isRunning()) return;
  m_processFuture = QtConcurrent::run([this]() {
    QMutexLocker locker(&m_processorMutex);
    if (!ensureProcessedImageLocked()) return;
    LogManager::instance()->log(
        QStringLiteral("[ RawEngine ] - processed image built off the render thread"),
        PHOTON_DEBUG);
  });
}

bool RawEngine::sampleSourceLinear(const QRectF& rect, float linear[3]) const {
  if (!m_isLoaded) return false;
  std::unique_lock<QMutex> locker(m_processorMutex, std::try_to_lock);
  if (!locker.owns_lock() || !m_isLoaded) return false;

  // The displayed source: the baked buffer (RGBA64) or the develop source.
  const ushort* data = nullptr;
  int w = 0, h = 0, channels = 3;
  if (m_geometryBaked && !m_geometryBuffer.empty() && m_geometryWidth > 0 &&
      m_geometryHeight > 0) {
    data = reinterpret_cast<const ushort*>(m_geometryBuffer.data());
    w = m_geometryWidth;
    h = m_geometryHeight;
    channels = 4;
  } else {
    data = activeRgbSource(w, h);
  }
  if (!data || w <= 0 || h <= 0) return false;

  const QRectF area = rect.intersected(QRectF(0, 0, 1, 1));
  if (area.isEmpty()) return false;
  const int x0 = std::clamp(int(std::floor(area.left() * w)), 0, w - 1);
  const int y0 = std::clamp(int(std::floor(area.top() * h)), 0, h - 1);
  const int x1 = std::clamp(int(std::ceil(area.right() * w)), x0 + 1, w);
  const int y1 = std::clamp(int(std::ceil(area.bottom() * h)), y0 + 1, h);
  // At most ~64 x 64 samples (zoomed out, 10 screen pixels span many).
  const int step = std::max(1, std::max(x1 - x0, y1 - y0) / 64);

  std::vector<ushort> r, g, b;
  for (int y = y0; y < y1; y += step) {
    const ushort* row = data + size_t(y) * size_t(w) * size_t(channels);
    for (int x = x0; x < x1; x += step) {
      const ushort* p = row + size_t(x) * size_t(channels);
      r.push_back(p[0]);
      g.push_back(p[1]);
      b.push_back(p[2]);
    }
  }
  if (r.empty()) return false;
  const auto median = [](std::vector<ushort>& v) {
    std::nth_element(v.begin(), v.begin() + v.size() / 2, v.end());
    return v[v.size() / 2];
  };
  // Sources keep the sRGB curve (Rec.2020 primaries): decode to linear.
  const auto decode = [](ushort v) {
    const float c = float(v) / 65535.0f;
    return c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
  };
  linear[0] = decode(median(r));
  linear[1] = decode(median(g));
  linear[2] = decode(median(b));
  return true;
}

QImage RawEngine::previewImage() const {
  QMutexLocker locker(&m_previewImageMutex);
  return m_previewImage;
}

static QJsonObject stateToJson(const RawEngine* e) {
  QJsonObject obj;
  obj["exposure"] = e->exposure();
  obj["contrast"] = e->contrast();
  obj["highlights"] = e->highlights();
  obj["shadows"] = e->shadows();
  obj["whites"] = e->whites();
  obj["blacks"] = e->blacks();
  obj["adaptation"] = e->adaptation();
  obj["vibrance"] = e->vibrance();
  obj["saturation"] = e->saturation();
  obj["temperature"] = e->temperature();
  // Camera-anchored (see photon::raw::kWhiteBalanceKelvinKey).
  obj[photon::raw::kWhiteBalanceKelvinKey] = e->temperatureKelvin();
  obj["tint"] = e->tint();
  obj["calibShadowsTint"] = e->calibShadowsTint();
  obj["calibRedHue"] = e->calibRedHue();
  obj["calibRedSat"] = e->calibRedSat();
  obj["calibGreenHue"] = e->calibGreenHue();
  obj["calibGreenSat"] = e->calibGreenSat();
  obj["calibBlueHue"] = e->calibBlueHue();
  obj["calibBlueSat"] = e->calibBlueSat();
  obj["profile"] = e->profile();
  obj["bwMixRed"] = e->bwMixRed();
  obj["bwMixOrange"] = e->bwMixOrange();
  obj["bwMixYellow"] = e->bwMixYellow();
  obj["bwMixGreen"] = e->bwMixGreen();
  obj["bwMixAqua"] = e->bwMixAqua();
  obj["bwMixBlue"] = e->bwMixBlue();
  obj["bwMixPurple"] = e->bwMixPurple();
  obj["bwMixMagenta"] = e->bwMixMagenta();
  obj["grainAmount"] = e->grainAmount();
  obj["grainSize"] = e->grainSize();
  obj["grainRoughness"] = e->grainRoughness();
  obj["vignetteAmount"] = e->vignetteAmount();
  obj["vignetteMidpoint"] = e->vignetteMidpoint();
  obj["vignetteRoundness"] = e->vignetteRoundness();
  obj["vignetteFeather"] = e->vignetteFeather();
  obj["denoiseAmount"] = e->denoiseAmount();
  obj["denoiseEnabled"] = e->denoiseEnabled();
  obj["denoiseSearchWindow"] = e->denoiseSearchWindow();
  obj["denoiseGroupSize"] = e->denoiseGroupSize();
  obj["denoiseChromaRadius"] = e->denoiseChromaRadius();
  obj["denoiseChromaAmount"] = e->denoiseChromaAmount();
  obj["denoiseChromaBm3d"] = e->denoiseChromaBm3d();
  obj["denoiseColor"] = e->denoiseColor();
  obj["clarity"] = e->clarity();
  obj["dehaze"] = e->dehaze();
  obj["structure"] = e->structure();
  obj["centre"] = e->centre();
  obj["sharpness"] = e->sharpness();
  obj["sharpenMask"] = e->sharpenMask();
  obj["maskFeather"] = e->maskFeather();
  obj["focusDetect"] = e->focusDetect();
  obj["cameraLookAmount"] = e->cameraLookAmount();

  obj["hslRedHue"] = e->hslRedHue();
  obj["hslRedSaturation"] = e->hslRedSaturation();
  obj["hslRedLuminance"] = e->hslRedLuminance();
  obj["hslOrangeHue"] = e->hslOrangeHue();
  obj["hslOrangeSaturation"] = e->hslOrangeSaturation();
  obj["hslOrangeLuminance"] = e->hslOrangeLuminance();
  obj["hslYellowHue"] = e->hslYellowHue();
  obj["hslYellowSaturation"] = e->hslYellowSaturation();
  obj["hslYellowLuminance"] = e->hslYellowLuminance();
  obj["hslGreenHue"] = e->hslGreenHue();
  obj["hslGreenSaturation"] = e->hslGreenSaturation();
  obj["hslGreenLuminance"] = e->hslGreenLuminance();
  obj["hslAquaHue"] = e->hslAquaHue();
  obj["hslAquaSaturation"] = e->hslAquaSaturation();
  obj["hslAquaLuminance"] = e->hslAquaLuminance();
  obj["hslBlueHue"] = e->hslBlueHue();
  obj["hslBlueSaturation"] = e->hslBlueSaturation();
  obj["hslBlueLuminance"] = e->hslBlueLuminance();
  obj["hslPurpleHue"] = e->hslPurpleHue();
  obj["hslPurpleSaturation"] = e->hslPurpleSaturation();
  obj["hslPurpleLuminance"] = e->hslPurpleLuminance();
  obj["hslMagentaHue"] = e->hslMagentaHue();
  obj["hslMagentaSaturation"] = e->hslMagentaSaturation();
  obj["hslMagentaLuminance"] = e->hslMagentaLuminance();

  obj["cgShadowsHue"] = e->cgShadowsHue();
  obj["cgShadowsSaturation"] = e->cgShadowsSaturation();
  obj["cgShadowsLuminance"] = e->cgShadowsLuminance();
  obj["cgMidtonesHue"] = e->cgMidtonesHue();
  obj["cgMidtonesSaturation"] = e->cgMidtonesSaturation();
  obj["cgMidtonesLuminance"] = e->cgMidtonesLuminance();
  obj["cgHighlightsHue"] = e->cgHighlightsHue();
  obj["cgHighlightsSaturation"] = e->cgHighlightsSaturation();
  obj["cgHighlightsLuminance"] = e->cgHighlightsLuminance();
  obj["cgBalance"] = e->cgBalance();
  obj["cgBlending"] = e->cgBlending();

  // Tone Curve (serialize control points as JSON arrays)
  auto pointsToArray = [](const QVariantList& pts) {
    QJsonArray arr;
    for (const auto& p : pts) {
      auto m = p.toMap();
      QJsonObject pt;
      pt["x"] = m["x"].toDouble();
      pt["y"] = m["y"].toDouble();
      arr.append(pt);
    }
    return arr;
  };
  obj["processVersion"] = e->processVersion();
  obj["lensProfileEnabled"] = e->lensProfileEnabled();
  obj["lensProfileDistortion"] = e->lensProfileDistortion();
  obj["lensProfileVignetting"] = e->lensProfileVignetting();
  obj["lensProfileCA"] = e->lensProfileCA();
  obj["lensProfileMaker"] = e->lensProfileMaker();
  obj["lensProfileLens"] = e->lensProfileLens();
  obj["toneCurveMode"] = e->toneCurveMode();
  obj["toneCurveLuma"] = pointsToArray(e->toneCurveLuma());
  obj["toneCurveRed"] = pointsToArray(e->toneCurveRed());
  obj["toneCurveGreen"] = pointsToArray(e->toneCurveGreen());
  obj["toneCurveBlue"] = pointsToArray(e->toneCurveBlue());
  obj["toneCurveShadows"] = e->toneCurveShadows();
  obj["toneCurveDarks"] = e->toneCurveDarks();
  obj["toneCurveLights"] = e->toneCurveLights();
  obj["toneCurveHighlights"] = e->toneCurveHighlights();
  obj["toneCurveSplitShadows"] = e->toneCurveSplitShadows();
  obj["toneCurveSplitMid"] = e->toneCurveSplitMid();
  obj["toneCurveSplitHighlights"] = e->toneCurveSplitHighlights();

  // Crop & Geometry
  QJsonObject cropObj;
  cropObj["x"] = e->cropRect().x();
  cropObj["y"] = e->cropRect().y();
  cropObj["w"] = e->cropRect().width();
  cropObj["h"] = e->cropRect().height();
  obj["cropRect"] = cropObj;
  obj["cropAspectRatio"] = e->cropAspectRatio();
  obj["straightenAngle"] = e->straightenAngle();
  obj["orientationSteps"] = e->orientationSteps();
  obj["flipHorizontal"] = e->flipHorizontal();
  obj["flipVertical"] = e->flipVertical();

  // Brush masks, strokes by id (only when there are masks, so states of
  // photos without masks stay as they were).
  if (!e->masksState().isEmpty()) obj["masks"] = e->masksState();
  if (!e->spotsState().isEmpty()) obj["spots"] = e->spotsState();

  return obj;
}

QStringList RawEngine::settingKeys() {
  static const QStringList keys = [] {
    RawEngine defaults;
    return stateToJson(&defaults).keys();
  }();
  return keys;
}

static void applyJsonToState(RawEngine* e, const QJsonObject& obj) {
  // Use setters to trigger signals
  if (obj.contains("exposure")) e->setExposure(obj["exposure"].toDouble());
  if (obj.contains("contrast")) e->setContrast(obj["contrast"].toDouble());
  if (obj.contains("highlights"))
    e->setHighlights(obj["highlights"].toDouble());
  if (obj.contains("shadows")) e->setShadows(obj["shadows"].toDouble());
  if (obj.contains("whites")) e->setWhites(obj["whites"].toDouble());
  if (obj.contains("blacks")) e->setBlacks(obj["blacks"].toDouble());
  if (obj.contains("adaptation"))
    e->setAdaptation(obj["adaptation"].toDouble());
  if (obj.contains("vibrance")) e->setVibrance(obj["vibrance"].toDouble());
  if (obj.contains("saturation"))
    e->setSaturation(obj["saturation"].toDouble());
  if (obj.contains("temperature"))
    e->setTemperature(obj["temperature"].toDouble());
  if (obj.contains(photon::raw::kWhiteBalanceKelvinKey))
    e->setTemperatureKelvinFromState(
        obj[photon::raw::kWhiteBalanceKelvinKey].toDouble());
  else if (obj.contains(photon::raw::kLegacyKelvinKey))
    e->setLegacyTemperatureKelvinFromState(
        obj[photon::raw::kLegacyKelvinKey].toDouble());
  if (obj.contains("tint")) e->setTint(obj["tint"].toDouble());
  e->applyPendingLegacyWhiteBalance();  // needs the tint above
  if (obj.contains("calibShadowsTint"))
    e->setCalibShadowsTint(obj["calibShadowsTint"].toDouble());
  if (obj.contains("calibRedHue"))
    e->setCalibRedHue(obj["calibRedHue"].toDouble());
  if (obj.contains("calibRedSat"))
    e->setCalibRedSat(obj["calibRedSat"].toDouble());
  if (obj.contains("calibGreenHue"))
    e->setCalibGreenHue(obj["calibGreenHue"].toDouble());
  if (obj.contains("calibGreenSat"))
    e->setCalibGreenSat(obj["calibGreenSat"].toDouble());
  if (obj.contains("calibBlueHue"))
    e->setCalibBlueHue(obj["calibBlueHue"].toDouble());
  if (obj.contains("calibBlueSat"))
    e->setCalibBlueSat(obj["calibBlueSat"].toDouble());
  if (obj.contains("profile")) {
    e->setProfile(obj["profile"].toString());
  } else if (obj.contains("tonemappingEnabled")) {
    e->setProfile(develop::legacyTonemappingToProfile(
        obj["tonemappingEnabled"].toBool()));
  }
  if (obj.contains("bwMixRed")) e->setBwMixRed(obj["bwMixRed"].toDouble());
  if (obj.contains("bwMixOrange"))
    e->setBwMixOrange(obj["bwMixOrange"].toDouble());
  if (obj.contains("bwMixYellow"))
    e->setBwMixYellow(obj["bwMixYellow"].toDouble());
  if (obj.contains("bwMixGreen"))
    e->setBwMixGreen(obj["bwMixGreen"].toDouble());
  if (obj.contains("bwMixAqua")) e->setBwMixAqua(obj["bwMixAqua"].toDouble());
  if (obj.contains("bwMixBlue")) e->setBwMixBlue(obj["bwMixBlue"].toDouble());
  if (obj.contains("bwMixPurple"))
    e->setBwMixPurple(obj["bwMixPurple"].toDouble());
  if (obj.contains("bwMixMagenta"))
    e->setBwMixMagenta(obj["bwMixMagenta"].toDouble());
  if (obj.contains("grainAmount"))
    e->setGrainAmount(obj["grainAmount"].toDouble());
  if (obj.contains("grainSize")) e->setGrainSize(obj["grainSize"].toDouble());
  if (obj.contains("grainRoughness"))
    e->setGrainRoughness(obj["grainRoughness"].toDouble());
  if (obj.contains("vignetteAmount"))
    e->setVignetteAmount(obj["vignetteAmount"].toDouble());
  if (obj.contains("vignetteMidpoint"))
    e->setVignetteMidpoint(obj["vignetteMidpoint"].toDouble());
  if (obj.contains("vignetteRoundness"))
    e->setVignetteRoundness(obj["vignetteRoundness"].toDouble());
  if (obj.contains("vignetteFeather"))
    e->setVignetteFeather(obj["vignetteFeather"].toDouble());
  if (obj.contains("denoiseAmount"))
    e->setDenoiseAmount(obj["denoiseAmount"].toDouble());
  if (obj.contains("denoiseEnabled"))
    e->setDenoiseEnabled(obj["denoiseEnabled"].toBool());
  if (obj.contains("denoiseSearchWindow"))
    e->setDenoiseSearchWindow(obj["denoiseSearchWindow"].toInt());
  if (obj.contains("denoiseGroupSize"))
    e->setDenoiseGroupSize(obj["denoiseGroupSize"].toInt());
  if (obj.contains("denoiseChromaRadius"))
    e->setDenoiseChromaRadius(obj["denoiseChromaRadius"].toInt());
  if (obj.contains("denoiseChromaAmount"))
    e->setDenoiseChromaAmount(obj["denoiseChromaAmount"].toDouble());
  if (obj.contains("denoiseChromaBm3d"))
    e->setDenoiseChromaBm3d(obj["denoiseChromaBm3d"].toDouble());
  // Colour noise reduction; older edits carry the Classic chroma amount.
  // (The engine is a global Settings choice: a legacy "denoiseMode" key is
  // ignored.)
  if (obj.contains("denoiseColor"))
    e->setDenoiseColor(obj["denoiseColor"].toDouble());
  else if (obj.contains("denoiseChromaAmount"))
    e->setDenoiseColor(obj["denoiseChromaAmount"].toDouble());
  if (obj.contains("clarity")) e->setClarity(obj["clarity"].toDouble());
  if (obj.contains("dehaze")) e->setDehaze(obj["dehaze"].toDouble());
  if (obj.contains("structure")) e->setStructure(obj["structure"].toDouble());
  if (obj.contains("centre")) e->setCentre(obj["centre"].toDouble());
  if (obj.contains("sharpness")) e->setSharpness(obj["sharpness"].toDouble());
  if (obj.contains("sharpenMask"))
    e->setSharpenMask(obj["sharpenMask"].toDouble());
  if (obj.contains("maskFeather"))
    e->setMaskFeather(obj["maskFeather"].toDouble());
  if (obj.contains("focusDetect"))
    e->setFocusDetect(obj["focusDetect"].toDouble());
  if (obj.contains("cameraLookAmount"))
    e->setCameraLookAmount(obj["cameraLookAmount"].toDouble());

  if (obj.contains("hslRedHue")) e->setHslRedHue(obj["hslRedHue"].toDouble());
  if (obj.contains("hslRedSaturation"))
    e->setHslRedSaturation(obj["hslRedSaturation"].toDouble());
  if (obj.contains("hslRedLuminance"))
    e->setHslRedLuminance(obj["hslRedLuminance"].toDouble());
  if (obj.contains("hslOrangeHue"))
    e->setHslOrangeHue(obj["hslOrangeHue"].toDouble());
  if (obj.contains("hslOrangeSaturation"))
    e->setHslOrangeSaturation(obj["hslOrangeSaturation"].toDouble());
  if (obj.contains("hslOrangeLuminance"))
    e->setHslOrangeLuminance(obj["hslOrangeLuminance"].toDouble());
  if (obj.contains("hslYellowHue"))
    e->setHslYellowHue(obj["hslYellowHue"].toDouble());
  if (obj.contains("hslYellowSaturation"))
    e->setHslYellowSaturation(obj["hslYellowSaturation"].toDouble());
  if (obj.contains("hslYellowLuminance"))
    e->setHslYellowLuminance(obj["hslYellowLuminance"].toDouble());
  if (obj.contains("hslGreenHue"))
    e->setHslGreenHue(obj["hslGreenHue"].toDouble());
  if (obj.contains("hslGreenSaturation"))
    e->setHslGreenSaturation(obj["hslGreenSaturation"].toDouble());
  if (obj.contains("hslGreenLuminance"))
    e->setHslGreenLuminance(obj["hslGreenLuminance"].toDouble());
  if (obj.contains("hslAquaHue"))
    e->setHslAquaHue(obj["hslAquaHue"].toDouble());
  if (obj.contains("hslAquaSaturation"))
    e->setHslAquaSaturation(obj["hslAquaSaturation"].toDouble());
  if (obj.contains("hslAquaLuminance"))
    e->setHslAquaLuminance(obj["hslAquaLuminance"].toDouble());
  if (obj.contains("hslBlueHue"))
    e->setHslBlueHue(obj["hslBlueHue"].toDouble());
  if (obj.contains("hslBlueSaturation"))
    e->setHslBlueSaturation(obj["hslBlueSaturation"].toDouble());
  if (obj.contains("hslBlueLuminance"))
    e->setHslBlueLuminance(obj["hslBlueLuminance"].toDouble());
  if (obj.contains("hslPurpleHue"))
    e->setHslPurpleHue(obj["hslPurpleHue"].toDouble());
  if (obj.contains("hslPurpleSaturation"))
    e->setHslPurpleSaturation(obj["hslPurpleSaturation"].toDouble());
  if (obj.contains("hslPurpleLuminance"))
    e->setHslPurpleLuminance(obj["hslPurpleLuminance"].toDouble());
  if (obj.contains("hslMagentaHue"))
    e->setHslMagentaHue(obj["hslMagentaHue"].toDouble());
  if (obj.contains("hslMagentaSaturation"))
    e->setHslMagentaSaturation(obj["hslMagentaSaturation"].toDouble());
  if (obj.contains("hslMagentaLuminance"))
    e->setHslMagentaLuminance(obj["hslMagentaLuminance"].toDouble());

  if (obj.contains("cgShadowsHue"))
    e->setCgShadowsHue(obj["cgShadowsHue"].toDouble());
  if (obj.contains("cgShadowsSaturation"))
    e->setCgShadowsSaturation(obj["cgShadowsSaturation"].toDouble());
  if (obj.contains("cgShadowsLuminance"))
    e->setCgShadowsLuminance(obj["cgShadowsLuminance"].toDouble());
  if (obj.contains("cgMidtonesHue"))
    e->setCgMidtonesHue(obj["cgMidtonesHue"].toDouble());
  if (obj.contains("cgMidtonesSaturation"))
    e->setCgMidtonesSaturation(obj["cgMidtonesSaturation"].toDouble());
  if (obj.contains("cgMidtonesLuminance"))
    e->setCgMidtonesLuminance(obj["cgMidtonesLuminance"].toDouble());
  if (obj.contains("cgHighlightsHue"))
    e->setCgHighlightsHue(obj["cgHighlightsHue"].toDouble());
  if (obj.contains("cgHighlightsSaturation"))
    e->setCgHighlightsSaturation(obj["cgHighlightsSaturation"].toDouble());
  if (obj.contains("cgHighlightsLuminance"))
    e->setCgHighlightsLuminance(obj["cgHighlightsLuminance"].toDouble());
  if (obj.contains("cgBalance")) e->setCgBalance(obj["cgBalance"].toDouble());
  if (obj.contains("cgBlending"))
    e->setCgBlending(obj["cgBlending"].toDouble());

  // Tone Curve
  auto arrayToPoints = [](const QJsonArray& arr) {
    QVariantList pts;
    for (const auto& v : arr) {
      auto pt = v.toObject();
      QVariantMap m;
      m["x"] = pt["x"].toDouble();
      m["y"] = pt["y"].toDouble();
      pts << m;
    }
    return pts;
  };
  if (obj.contains("lensProfileEnabled"))
    e->setLensProfileEnabled(obj["lensProfileEnabled"].toBool());
  if (obj.contains("lensProfileDistortion"))
    e->setLensProfileDistortion(obj["lensProfileDistortion"].toDouble());
  if (obj.contains("lensProfileVignetting"))
    e->setLensProfileVignetting(obj["lensProfileVignetting"].toDouble());
  if (obj.contains("lensProfileCA"))
    e->setLensProfileCA(obj["lensProfileCA"].toDouble());
  if (obj.contains("lensProfileMaker"))
    e->setLensProfileMaker(obj["lensProfileMaker"].toString());
  if (obj.contains("lensProfileLens"))
    e->setLensProfileLens(obj["lensProfileLens"].toString());
  if (obj.contains("processVersion"))
    e->setProcessVersion(obj["processVersion"].toInt(1));
  if (obj.contains("toneCurveMode"))
    e->setToneCurveMode(obj["toneCurveMode"].toString());
  if (obj.contains("toneCurveLuma"))
    e->setToneCurveLuma(arrayToPoints(obj["toneCurveLuma"].toArray()));
  if (obj.contains("toneCurveRed"))
    e->setToneCurveRed(arrayToPoints(obj["toneCurveRed"].toArray()));
  if (obj.contains("toneCurveGreen"))
    e->setToneCurveGreen(arrayToPoints(obj["toneCurveGreen"].toArray()));
  if (obj.contains("toneCurveBlue"))
    e->setToneCurveBlue(arrayToPoints(obj["toneCurveBlue"].toArray()));
  if (obj.contains("toneCurveShadows"))
    e->setToneCurveShadows(obj["toneCurveShadows"].toDouble());
  if (obj.contains("toneCurveDarks"))
    e->setToneCurveDarks(obj["toneCurveDarks"].toDouble());
  if (obj.contains("toneCurveLights"))
    e->setToneCurveLights(obj["toneCurveLights"].toDouble());
  if (obj.contains("toneCurveHighlights"))
    e->setToneCurveHighlights(obj["toneCurveHighlights"].toDouble());
  if (obj.contains("toneCurveSplitShadows"))
    e->setToneCurveSplitShadows(obj["toneCurveSplitShadows"].toDouble());
  if (obj.contains("toneCurveSplitMid"))
    e->setToneCurveSplitMid(obj["toneCurveSplitMid"].toDouble());
  if (obj.contains("toneCurveSplitHighlights"))
    e->setToneCurveSplitHighlights(obj["toneCurveSplitHighlights"].toDouble());

  // Crop & Geometry
  if (obj.contains("cropRect")) {
    auto c = obj["cropRect"].toObject();
    e->setCropRect(QRectF(c["x"].toDouble(), c["y"].toDouble(),
                          c["w"].toDouble(1.0), c["h"].toDouble(1.0)));
  }
  if (obj.contains("cropAspectRatio"))
    e->setCropAspectRatio(obj["cropAspectRatio"].toDouble(-1.0));
  if (obj.contains("straightenAngle"))
    e->setStraightenAngle(obj["straightenAngle"].toDouble());
  if (obj.contains("orientationSteps"))
    e->setOrientationSteps(obj["orientationSteps"].toInt());
  if (obj.contains("flipHorizontal"))
    e->setFlipHorizontal(obj["flipHorizontal"].toBool());
  if (obj.contains("flipVertical"))
    e->setFlipVertical(obj["flipVertical"].toBool());

  if (obj.contains("masks")) e->setMasksFromJson(obj["masks"].toArray());
  if (obj.contains("spots")) e->setSpotsFromJson(obj["spots"].toArray());
}

static void resetToDefaults(RawEngine* e) {
  e->setExposure(0.0f);
  e->setContrast(1.0f);
  e->setHighlights(0.0f);
  e->setShadows(0.0f);
  e->setWhites(0.0f);
  e->setBlacks(0.0f);
  e->setAdaptation(9.0f);
  e->setVibrance(0.0f);
  e->setSaturation(0.0f);
  e->setTemperature(0.0f);
  e->setTemperatureKelvinAsShot();
  e->setTint(0.0f);
  e->setCalibShadowsTint(0.0f);
  e->setCalibRedHue(0.0f);
  e->setCalibRedSat(0.0f);
  e->setCalibGreenHue(0.0f);
  e->setCalibGreenSat(0.0f);
  e->setCalibBlueHue(0.0f);
  e->setCalibBlueSat(0.0f);
  e->setProfile(QString::fromLatin1(develop::kProfileNormal));
  e->setBwMixRed(0.0f);
  e->setBwMixOrange(0.0f);
  e->setBwMixYellow(0.0f);
  e->setBwMixGreen(0.0f);
  e->setBwMixAqua(0.0f);
  e->setBwMixBlue(0.0f);
  e->setBwMixPurple(0.0f);
  e->setBwMixMagenta(0.0f);
  e->setGrainAmount(0.0f);
  e->setGrainSize(1.0f);
  e->setGrainRoughness(0.5f);
  e->setVignetteAmount(0.0f);
  e->setVignetteMidpoint(50.0f);
  e->setVignetteRoundness(0.0f);
  e->setVignetteFeather(50.0f);
  e->setDenoiseAmount(0.0f);
  e->setDenoiseEnabled(false);
  e->setDenoiseSearchWindow(19);
  e->setDenoiseGroupSize(16);
  e->setDenoiseChromaRadius(4);
  e->setDenoiseChromaAmount(50.0f);
  e->setDenoiseChromaBm3d(50.0f);
  e->setDenoiseColor(50.0f);
  e->setClarity(0.0f);
  e->setDehaze(0.0f);
  e->setStructure(0.0f);
  e->setCentre(0.0f);
  e->setCameraLookAmount(0.0f);
  e->setSharpness(0.0f);
  e->setSharpenMask(0.0f);
  e->setMaskFeather(0.0f);
  e->setFocusDetect(0.0f);

  e->setHslRedHue(0.0f);
  e->setHslRedSaturation(0.0f);
  e->setHslRedLuminance(0.0f);
  e->setHslOrangeHue(0.0f);
  e->setHslOrangeSaturation(0.0f);
  e->setHslOrangeLuminance(0.0f);
  e->setHslYellowHue(0.0f);
  e->setHslYellowSaturation(0.0f);
  e->setHslYellowLuminance(0.0f);
  e->setHslGreenHue(0.0f);
  e->setHslGreenSaturation(0.0f);
  e->setHslGreenLuminance(0.0f);
  e->setHslAquaHue(0.0f);
  e->setHslAquaSaturation(0.0f);
  e->setHslAquaLuminance(0.0f);
  e->setHslBlueHue(0.0f);
  e->setHslBlueSaturation(0.0f);
  e->setHslBlueLuminance(0.0f);
  e->setHslPurpleHue(0.0f);
  e->setHslPurpleSaturation(0.0f);
  e->setHslPurpleLuminance(0.0f);
  e->setHslMagentaHue(0.0f);
  e->setHslMagentaSaturation(0.0f);
  e->setHslMagentaLuminance(0.0f);

  e->setCgShadowsHue(0.0f);
  e->setCgShadowsSaturation(0.0f);
  e->setCgShadowsLuminance(0.0f);
  e->setCgMidtonesHue(0.0f);
  e->setCgMidtonesSaturation(0.0f);
  e->setCgMidtonesLuminance(0.0f);
  e->setCgHighlightsHue(0.0f);
  e->setCgHighlightsSaturation(0.0f);
  e->setCgHighlightsLuminance(0.0f);
  e->setCgBalance(0.0f);
  e->setCgBlending(50.0f);

  // Reset tone curves to identity
  QVariantList defaultPts;
  QVariantMap p0, p1;
  p0["x"] = 0.0;
  p0["y"] = 0.0;
  p1["x"] = 1.0;
  p1["y"] = 1.0;
  defaultPts << p0 << p1;
  e->setLensProfileEnabled(false);
  e->setLensProfileDistortion(50.0f);
  e->setLensProfileVignetting(50.0f);
  e->setLensProfileCA(50.0f);
  e->setLensProfileMaker(QString());
  e->setLensProfileLens(QString());
  e->setProcessVersion(RawEngine::kCurrentProcessVersion);
  e->setToneCurveMode("manual");
  e->setToneCurveLuma(defaultPts);
  e->setToneCurveShadows(0.0f);
  e->setToneCurveDarks(0.0f);
  e->setToneCurveLights(0.0f);
  e->setToneCurveHighlights(0.0f);
  e->setToneCurveSplitShadows(25.0f);
  e->setToneCurveSplitMid(50.0f);
  e->setToneCurveSplitHighlights(75.0f);
  e->setToneCurveRed(defaultPts);
  e->setToneCurveGreen(defaultPts);
  e->setToneCurveBlue(defaultPts);

  // Reset crop & geometry
  e->setCropRect(QRectF(0, 0, 1, 1));
  e->setCropAspectRatio(-1.0f);
  e->setStraightenAngle(0.0f);
  e->setOrientationSteps(0);
  e->setFlipHorizontal(false);
  e->setFlipVertical(false);

  e->setMasksFromJson(QJsonArray());
  e->setSpotsFromJson(QJsonArray());
}

QVariantMap RawEngine::currentSettings() const {
  // Masks carry their strokes inline (another photo has its own pool); the
  // copy dialog leaves them unselected by default.
  QJsonObject state = stateToJson(this);
  if (!m_masks.isEmpty()) state[QStringLiteral("masks")] = resolvedMasks();
  return state.toVariantMap();
}

void RawEngine::loadEdits() {
  if (m_source.isEmpty()) return;

  m_editStack.clear();
  m_strokePool.clear();
  m_nextStrokeId = 1;
  {
    // Another photo: its spot guide comes with its first bake.
    QMutexLocker g(&m_spotGuideMutex);
    m_spotGuide.reset();
    m_spotGuideSize = QSize();
  }
  m_aiMaskInput = QImage();
  m_aiMaskInputKey.clear();
  m_aiMaskFailed.clear();
  if (!m_aiMaskError.isEmpty()) {
    m_aiMaskError.clear();
    emit aiMaskStateChanged();
  }

  const photon::editstack::Loaded sidecar = photon::editstack::load(m_source);
  if (sidecar.status == photon::editstack::LoadStatus::Unreadable) {
    AppStateManager::reportError(
        QStringLiteral("The edits of %1 could not be read; changes to this "
                       "photo may not be saved.")
            .arg(QFileInfo(m_source).fileName()));
    return;
  }
  // Missing, damaged (moved aside by load()) or empty: start from defaults.
  const QJsonArray& arr = sidecar.entries;
  {
    const QJsonObject pool = photon::editstack::strokePool(arr);
    for (auto it = pool.begin(); it != pool.end(); ++it) {
      if (!it.value().isObject()) continue;
      m_strokePool.insert(it.key(), it.value().toObject());
      bool ok = false;
      const int n = it.key().mid(1).toInt(&ok);
      if (ok) m_nextStrokeId = std::max(m_nextStrokeId, n + 1);
    }
  }
  if (arr.isEmpty()) {
    resetToDefaults(this);
    m_editIndex = -1;
    commitEdit();  // This will create the initial state and set index to 0
    return;
  }

  int savedIndex = -1;
  for (const auto& val : arr) {
    const QJsonObject entry = val.toObject();
    if (entry.contains(QStringLiteral("__index"))) {
      savedIndex = entry.value(QStringLiteral("__index")).toInt(-1);
      continue;
    }
    m_editStack.append(entry.toVariantMap());
  }
  if (m_editStack.isEmpty()) {
    resetToDefaults(this);
    m_editIndex = -1;
    commitEdit();
    return;
  }
  m_editIndex = (savedIndex >= 0 && savedIndex < int(m_editStack.size()))
                    ? savedIndex
                    : int(m_editStack.size()) - 1;

  // Ensure a clean slate before applying loaded edits to avoid inheriting state
  // from previous photo
  resetToDefaults(this);

  // Apply the current history state - this will trigger signals and update UI
  QJsonObject lastState =
      QJsonObject::fromVariantMap(m_editStack[m_editIndex].toMap());
  LogManager::instance()->log(
      QString(
          "[ RawEngine ] - Loading edits: denoiseEnabled=%1, denoiseAmount=%2")
          .arg(lastState["denoiseEnabled"].toBool())
          .arg(lastState["denoiseAmount"].toDouble()),
      PHOTON_DEBUG);
  applyJsonToState(this, lastState);

  emit editStackChanged();
  emit canUndoChanged();
  emit canRedoChanged();
  requestHistogramUpdate();
}


static QString historyLabelForKey(const QString& key) {
  struct Exact {
    const char* key;
    const char* label;
  };
  static const Exact exact[] = {
      {"exposure", "Exposure"},      {"contrast", "Contrast"},
      {"highlights", "Highlights"},  {"shadows", "Shadows"},
      {"whites", "Whites"},          {"blacks", "Blacks"},
      {"temperature", "White Balance"}, {"tint", "White Balance"},
      {"temperatureKelvin", "White Balance"},
      {"whiteBalanceKelvin", "White Balance"},
      {"vibrance", "Presence"},      {"saturation", "Presence"},
      {"profile", "Profile"},        {"adaptation", "Adaptation"},
      {"clarity", "Clarity"},        {"dehaze", "Dehaze"},
      {"structure", "Structure"},    {"centre", "Centre"},
      {"cameraLookAmount", "Camera Look"},
      {"sharpness", "Sharpening"},   {"sharpenMask", "Sharpen Masking"},
      {"maskFeather", "Sharpen Feather"}, {"focusDetect", "Focus Detect"},
      {"grainAmount", "Grain Amount"}, {"grainSize", "Grain Size"},
      {"grainRoughness", "Grain Roughness"},
      {"vignetteAmount", "Vignette Amount"},
      {"vignetteMidpoint", "Vignette Midpoint"},
      {"vignetteRoundness", "Vignette Roundness"},
      {"vignetteFeather", "Vignette Feather"},
      {"processVersion", "Process Version"},
  };
  for (const auto& e : exact) {
    if (key == QLatin1String(e.key)) return QString::fromLatin1(e.label);
  }

  static const char* bands[] = {"Red",    "Orange", "Yellow", "Green",
                                "Aqua",   "Blue",   "Purple", "Magenta"};
  if (key.startsWith(QLatin1String("hsl"))) {
    const QString rest = key.mid(3);
    for (const char* band : bands) {
      const QString bandName = QString::fromLatin1(band);
      if (rest.startsWith(bandName)) {
        const QString channel = rest.mid(bandName.size());
        return QStringLiteral("HSL ") + channel + QStringLiteral(" (") +
               bandName + QStringLiteral(")");
      }
    }
    return QStringLiteral("Color Mixer");
  }

  static const char* regions[] = {"Shadows", "Midtones", "Highlights"};
  if (key.startsWith(QLatin1String("cg"))) {
    const QString rest = key.mid(2);
    for (const char* region : regions) {
      const QString regionName = QString::fromLatin1(region);
      if (rest.startsWith(regionName)) {
        const QString channel = rest.mid(regionName.size());
        return QStringLiteral("Grading ") + channel + QStringLiteral(" (") +
               regionName + QStringLiteral(")");
      }
    }
    return QStringLiteral("Grading ") + rest;
  }

  if (key.startsWith(QLatin1String("calib"))) {
    QString rest = key.mid(5);
    if (rest == QLatin1String("ShadowsTint"))
      return QStringLiteral("Calibration Shadows Tint");
    for (const char* band : bands) {
      const QString bandName = QString::fromLatin1(band);
      if (rest.startsWith(bandName)) {
        return QStringLiteral("Calibration ") + bandName +
               rest.mid(bandName.size());
      }
    }
    return QStringLiteral("Calibration");
  }

  if (key.startsWith(QLatin1String("bwMix"))) {
    return QStringLiteral("B&W Mix (") + key.mid(5) + QStringLiteral(")");
  }

  if (key.startsWith(QLatin1String("toneCurve"))) {
    const QString rest = key.mid(9);
    if (rest == QLatin1String("Luma") || rest == QLatin1String("Red") ||
        rest == QLatin1String("Green") || rest == QLatin1String("Blue"))
      return QStringLiteral("Tone Curve Points");
    if (rest.startsWith(QLatin1String("Split")))
      return QStringLiteral("Parametric Splits");
    if (rest == QLatin1String("Mode")) return QStringLiteral("Curve Mode");
    return QStringLiteral("Parametric ") + rest;
  }

  if (key.startsWith(QLatin1String("denoise"))) return QStringLiteral("Denoise");
  if (key.startsWith(QLatin1String("lens")))
    return QStringLiteral("Lens Correction");
  if (key.startsWith(QLatin1String("crop")) ||
      key.startsWith(QLatin1String("straighten")) ||
      key.startsWith(QLatin1String("orientation")) ||
      key.startsWith(QLatin1String("flip")))
    return QStringLiteral("Geometry");

  if (key.startsWith(QLatin1String("scene"))) return QString();
  return QStringLiteral("Edit");
}

static QString historyDeltaText(const QString& key, double delta) {
  if (std::abs(delta) < 1e-9) return QString();
  const bool negative = delta < 0.0;
  const double magnitude = std::abs(delta);
  QString number;
  if (key == QLatin1String("contrast")) {
    number = QString::number(magnitude * 200.0, 'f', 0);
  } else if (key == QLatin1String("exposure")) {
    number = QString::number(magnitude, 'f', 2);
  } else if (key == QLatin1String("grainSize") ||
             key == QLatin1String("grainRoughness")) {
    number = QString::number(magnitude, 'f', 2);
  } else {
    number = QString::number(magnitude, 'f', 0);
  }
  return (negative ? QStringLiteral("-") : QStringLiteral("+")) + number;
}

struct HistoryStepInfo {
  QString label;
  QString delta;
};

static HistoryStepInfo historyStepForDiff(const QJsonObject& prev,
                                          const QJsonObject& next) {
  HistoryStepInfo info;
  QStringList labels;
  bool deltaSet = false;
  for (auto it = next.begin(); it != next.end(); ++it) {
    const QString key = it.key();
    if (key.startsWith(QLatin1String("__"))) continue;
    if (prev.value(key) == it.value()) continue;
    const QString label = historyLabelForKey(key);
    if (!deltaSet && it.value().isDouble() && prev.value(key).isDouble()) {
      const QString delta = historyDeltaText(
          key, it.value().toDouble() - prev.value(key).toDouble());
      if (!delta.isEmpty()) {
        info.delta = delta;
        deltaSet = true;
      }
    }
    if (label.isEmpty() || labels.contains(label)) continue;
    labels << label;
    if (labels.size() >= 3) break;
  }
  info.label = labels.isEmpty() ? QStringLiteral("Edit")
                                : labels.join(QStringLiteral(", "));
  return info;
}

void RawEngine::setLensProfileEnabled(bool enabled) {
  if (m_lensProfileEnabled == enabled) return;
  m_lensProfileEnabled = enabled;
  if (enabled) resolveLensProfile();
  updateLensShader();
  emit lensProfileEnabledChanged();
  emit isDefaultChanged();
}

void RawEngine::setLensProfileDistortion(float amount) {
  amount = std::clamp(amount, 0.0f, 100.0f);
  if (qFuzzyCompare(m_lensProfileDistortion, amount)) return;
  m_lensProfileDistortion = amount;
  updateLensShader();
  emit lensProfileDistortionChanged();
  emit isDefaultChanged();
}

void RawEngine::setLensProfileVignetting(float amount) {
  amount = std::clamp(amount, 0.0f, 100.0f);
  if (qFuzzyCompare(m_lensProfileVignetting, amount)) return;
  m_lensProfileVignetting = amount;
  updateLensShader();
  emit lensProfileVignettingChanged();
  emit isDefaultChanged();
}

void RawEngine::setLensProfileCA(float amount) {
  amount = std::clamp(amount, 0.0f, 100.0f);
  if (qFuzzyCompare(m_lensProfileCA, amount)) return;
  m_lensProfileCA = amount;
  updateLensShader();
  emit lensProfileCAChanged();
  emit isDefaultChanged();
}

QStringList RawEngine::lensProfileMakers() {
  photon::lensfun::Database::instance().ensureLoaded();
  return photon::lensfun::Database::instance().makers();
}

QString RawEngine::lensProfileEffectiveLens() const {
  if (!m_lensProfileLens.isEmpty()) return m_lensProfileLens;
  return m_lensProfileResolved.valid ? m_lensProfileResolved.lensName
                                     : QString();
}

QString RawEngine::lensProfileEffectiveMaker() const {
  if (!m_lensProfileMaker.isEmpty()) return m_lensProfileMaker;
  const QString lens = lensProfileEffectiveLens();
  if (lens.isEmpty()) return QString();
  return photon::lensfun::Database::instance().makerForLens(lens);
}

QStringList RawEngine::lensProfileLenses() {
  photon::lensfun::Database::instance().ensureLoaded();
  QString maker = lensProfileEffectiveMaker();
  if (maker.isEmpty()) maker = m_metadata.value("make").toString();
  return photon::lensfun::Database::instance().lensesForMaker(maker);
}

void RawEngine::setLensProfileMaker(const QString& maker) {
  if (m_lensProfileMaker == maker) return;
  m_lensProfileMaker = maker;
  // Drop a lens selection that does not belong to the new brand.
  if (!m_lensProfileLens.isEmpty() &&
      !photon::lensfun::Database::instance().lensesForMaker(maker).contains(
          m_lensProfileLens)) {
    m_lensProfileLens.clear();
    emit lensProfileLensChanged();
  }
  emit lensProfileMakerChanged();
  emit lensProfileLensesChanged();
  resolveLensProfile();
  emit isDefaultChanged();
}

void RawEngine::setLensProfileLens(const QString& lens) {
  if (m_lensProfileLens == lens) return;
  m_lensProfileLens = lens;
  emit lensProfileLensChanged();
  resolveLensProfile();
  emit isDefaultChanged();
}

void RawEngine::autoDetectLensProfile() {
  const bool hadManual =
      !m_lensProfileMaker.isEmpty() || !m_lensProfileLens.isEmpty();
  m_lensProfileMaker.clear();
  m_lensProfileLens.clear();
  emit lensProfileMakerChanged();
  emit lensProfileLensChanged();
  emit lensProfileLensesChanged();
  resolveLensProfile();
  if (hadManual) emit isDefaultChanged();
}

void RawEngine::resolveLensProfile() {
  QString name = m_lensProfileLens;
  if (name.isEmpty()) name = m_metadata.value("lensModel").toString();
  m_lensProfileResolved = photon::lensfun::Profile();
  if (!name.isEmpty()) {
    photon::lensfun::Database::instance().ensureLoaded();
    QString maker = m_lensProfileMaker;
    if (maker.isEmpty()) maker = m_metadata.value("make").toString();
    m_lensProfileResolved = photon::lensfun::Database::instance().match(
        maker, m_metadata.value("model").toString(), name,
        float(m_metadata.value("focalMm").toDouble()),
        float(m_metadata.value("apertureF").toDouble()));
  }
  const QString resolved =
      m_lensProfileResolved.valid ? m_lensProfileResolved.lensName : QString();
  if (resolved != m_lensProfileName) {
    m_lensProfileName = resolved;
    emit lensProfileNameChanged();
  }
  emit lensProfileEffectiveChanged();
  emit lensProfileLensesChanged();
  updateLensShader();
}

void RawEngine::updateLensShader() {
  const photon::lensfun::Profile& p = m_lensProfileResolved;
  const bool hasDistortion = p.valid && !p.distortionModel.isEmpty();
  const bool hasTca = p.valid && p.hasTca;
  const bool hasVignetting = p.valid && p.hasVignetting;
  // Outside crop mode the correction is baked into the develop source
  // (exact at any zoom); the shader corrects live only the unbaked image of
  // crop mode.
  const bool active = m_inCropMode && m_lensProfileEnabled &&
                      (hasDistortion || hasTca || hasVignetting);
  if (!m_inCropMode && m_isLoaded && lensBakeKey() != m_bakedLensKey)
    m_lensBakeTimer.start();

  int origW = 0;
  int origH = 0;
  if (m_isBitmap) {
    origW = m_customWidth;
    origH = m_customHeight;
  } else if (m_processedImage) {
    origW = m_processedImage->width;
    origH = m_processedImage->height;
  }
  if (origW <= 0 || origH <= 0) {
    origW = m_geometryWidth;
    origH = m_geometryHeight;
  }
  const int bakedW = m_lensBakedWidth > 0 ? m_lensBakedWidth : origW;
  const int bakedH = m_lensBakedHeight > 0 ? m_lensBakedHeight : origH;
  float centerX = 0.0f;
  float centerY = 0.0f;
  if (m_lensBakeInfo.preCropW > 0 && m_lensBakeInfo.preCropH > 0) {
    centerX = (m_lensBakeInfo.preCropW - 1) * 0.5f - m_lensBakeInfo.cropLeft;
    centerY = (m_lensBakeInfo.preCropH - 1) * 0.5f - m_lensBakeInfo.cropTop;
  } else {
    centerX = (bakedW - 1) * 0.5f;
    centerY = (bakedH - 1) * 0.5f;
  }

  const float halfShort =
      std::max(std::min(origW, origH) * 0.5f, 1.0f);
  const float halfDiag =
      std::max(std::hypot(float(origW), float(origH)) * 0.5f, 1.0f);
  const float distAmount =
      std::clamp(m_lensProfileDistortion, 0.0f, 100.0f) / 100.0f;
  float zoom = 1.0f;
  if (active && hasDistortion) {
    const float dx = float(origW) * 0.5f;
    const float dy = float(origH) * 0.5f;
    const float samples[5] = {1.0f, dx / halfShort, dy / halfShort,
                              std::hypot(dx, dy) / halfShort, 0.0f};
    for (const float r : samples) {
      float model = 1.0f;
      const float k0 = p.distortionK[0];
      const float k1 = p.distortionK[1];
      const float k2 = p.distortionK[2];
      if (p.distortionModel == QLatin1String("poly3")) {
        model = 1.0f + k0 * r * r;
      } else if (p.distortionModel == QLatin1String("poly5")) {
        const float r2 = r * r;
        model = 1.0f + k0 * r2 + k1 * r2 * r2;
      } else if (p.distortionModel == QLatin1String("ptlens")) {
        model = 1.0f + k2 * r + k1 * r * r + k0 * r * r * r;
      }
      zoom = std::max(zoom, 1.0f + (model - 1.0f) * distAmount);
    }
  }

  int distModel = 0;
  if (hasDistortion) {
    distModel = p.distortionModel == QLatin1String("poly3")   ? 1
                : p.distortionModel == QLatin1String("poly5") ? 2
                                                              : 3;
  }
  int tcaModel = 0;
  if (hasTca) tcaModel = p.tcaModel == QLatin1String("poly3") ? 2 : 1;

  QVariantMap map;
  map["active"] = active;
  map["centerX"] = double(centerX);
  map["centerY"] = double(centerY);
  map["halfShort"] = double(halfShort);
  map["halfDiag"] = double(halfDiag);
  map["zoom"] = double(zoom);
  map["amountDist"] = double(distAmount);
  map["amountCa"] = double(std::clamp(m_lensProfileCA, 0.0f, 100.0f) / 100.0f);
  map["amountVig"] =
      double(std::clamp(m_lensProfileVignetting, 0.0f, 100.0f) / 100.0f);
  map["distModel"] = distModel;
  map["distK0"] = double(p.distortionK[0]);
  map["distK1"] = double(p.distortionK[1]);
  map["distK2"] = double(p.distortionK[2]);
  map["tcaModel"] = tcaModel;
  map["tcaVR"] = double(p.tcaR[0]);
  map["tcaCR"] = double(p.tcaR[1]);
  map["tcaBR"] = double(p.tcaR[2]);
  map["tcaVB"] = double(p.tcaB[0]);
  map["tcaCB"] = double(p.tcaB[1]);
  map["tcaBB"] = double(p.tcaB[2]);
  map["vigActive"] = hasVignetting;
  map["vigK0"] = double(p.vignetting[0]);
  map["vigK1"] = double(p.vignetting[1]);
  map["vigK2"] = double(p.vignetting[2]);

  if (map != m_lensShader) {
    m_lensShader = map;
    emit lensShaderChanged();
  }
}

void RawEngine::setProcessVersion(int version) {
  if (version < 1) version = 1;
  if (m_processVersion == version) return;
  m_processVersion = version;
  emit processVersionChanged();
}

QVariantList RawEngine::historySteps() const {
  const int count = int(m_editStack.size());

  // Derive labels/deltas for legacy steps that predate the metadata.
  std::vector<QString> labels(count);
  std::vector<QString> deltas(count);
  for (int i = 0; i < count; ++i) {
    const QJsonObject state =
        QJsonObject::fromVariantMap(m_editStack[i].toMap());
    QString label = state.value(QStringLiteral("__step")).toString();
    QString delta = state.value(QStringLiteral("__delta")).toString();
    if (label.isEmpty()) {
      if (i == 0) {
        label = QStringLiteral("Open");
      } else {
        QJsonObject prev =
            QJsonObject::fromVariantMap(m_editStack[i - 1].toMap());
        prev.remove(QStringLiteral("__step"));
        prev.remove(QStringLiteral("__delta"));
        const HistoryStepInfo info = historyStepForDiff(prev, state);
        label = info.label;
        delta = info.delta;
      }
    }
    labels[i] = label;
    deltas[i] = delta;
  }

  QVariantList out;
  for (int i = count - 1; i >= 0; --i) {
    QVariantMap entry;
    entry["index"] = i;
    entry["label"] = labels[i];
    entry["delta"] = deltas[i];
    entry["current"] = (i == m_editIndex);
    entry["future"] = (i > m_editIndex);
    out.append(entry);
  }
  // Persistent virtual step: the untouched original state.
  QVariantMap original;
  original["index"] = -1;
  original["label"] = QStringLiteral("Original");
  original["delta"] = QString();
  original["current"] = false;
  original["future"] = false;
  out.append(original);
  return out;
}

void RawEngine::applyHistoryIndex(int index) {
  if (index < 0 || index >= int(m_editStack.size()) || index == m_editIndex)
    return;
  m_editIndex = index;
  const QJsonObject state =
      QJsonObject::fromVariantMap(m_editStack[m_editIndex].toMap());
  applyJsonToState(this, state);
  // History states are complete: no "masks" means no masks.
  if (!state.contains(QStringLiteral("masks"))) setMasksFromJson(QJsonArray());
  if (!state.contains(QStringLiteral("spots"))) setSpotsFromJson(QJsonArray());
  emit canUndoChanged();
  emit canRedoChanged();
  emit historyChanged();
  emit isDefaultChanged();
  requestHistogramUpdate();
  persistEditStack();

  m_lensBakeTimer.stop();
  refreshBake();

  m_previewRefreshTimer.start();
}

void RawEngine::jumpToHistory(int index) {
  if (index < 0) {
    resetToOriginal();
    return;
  }
  applyHistoryIndex(index);
}

void RawEngine::clearHistory() {
  if (m_editStack.isEmpty()) return;
  QVariant state = m_editStack[m_editIndex];
  QJsonObject obj = QJsonObject::fromVariantMap(state.toMap());
  obj["__step"] = QStringLiteral("Current");
  obj.remove(QStringLiteral("__delta"));
  m_editStack.clear();
  m_editStack.append(obj.toVariantMap());
  m_editIndex = 0;
  emit editStackChanged();
  emit canUndoChanged();
  emit canRedoChanged();
  emit historyChanged();
  persistEditStack();
}

void RawEngine::persistEditStack() {
  if (m_source.isEmpty()) return;

  // Preserve a legacy rating stored in the sidecar (older builds wrote it
  // into the last entry). Ratings now live in .PhotonData/ratings, but this
  // keeps existing ratings alive when the edit stack is rewritten.
  int legacyRating = -1;
  {
    const QJsonArray old = photon::editstack::load(m_source).entries;
    if (!old.isEmpty()) {
      const QJsonObject last = old.last().toObject();
      if (last.contains(QStringLiteral("rating"))) {
        legacyRating = last.value(QStringLiteral("rating")).toInt(-1);
      } else {
        const int index = last.value(QStringLiteral("__index")).toInt(-1);
        if (index >= 0 && index < old.size() - 1) {
          const QJsonObject state = old[index].toObject();
          if (state.contains(QStringLiteral("rating")))
            legacyRating = state.value(QStringLiteral("rating")).toInt(-1);
        }
      }
    }
  }

  QJsonArray arr;
  for (const auto& v : m_editStack) {
    QJsonObject obj = QJsonObject::fromVariantMap(v.toMap());
    obj.remove(QStringLiteral("__index"));
    arr.append(obj);
  }
  QJsonObject marker;
  marker["__index"] = m_editIndex;
  if (legacyRating >= 0) marker["rating"] = legacyRating;
  // The strokes some state still refers to (the rest are dropped).
  QJsonObject pool;
  for (const QJsonValue& state : std::as_const(arr)) {
    const QJsonArray masks = state.toObject().value(QStringLiteral("masks")).toArray();
    for (const QJsonValue& mask : masks) {
      for (const QJsonValue& id :
           mask.toObject().value(QStringLiteral("strokes")).toArray()) {
        const auto it = m_strokePool.constFind(id.toString());
        if (it != m_strokePool.cend()) pool.insert(it.key(), it.value());
      }
    }
  }
  if (!pool.isEmpty()) marker["__strokes"] = pool;
  arr.append(marker);

  photon::editstack::save(m_source, arr);
}

void RawEngine::commitEdit() {
  if (m_source.isEmpty()) return;

  QJsonObject newState = stateToJson(this);

  // If we were in the middle of undo history, truncate the future
  if (m_editIndex < (int)m_editStack.size() - 1) {
    while (m_editStack.size() > m_editIndex + 1) {
      m_editStack.removeLast();
    }
  }

  QString label = m_pendingStepLabel;
  QString delta;
  m_pendingStepLabel.clear();

  // Check if it's actually different from the last one in the stack
  if (!m_editStack.isEmpty()) {
    QJsonObject lastState =
        QJsonObject::fromVariantMap(m_editStack.last().toMap());
    lastState.remove(QStringLiteral("__step"));
    lastState.remove(QStringLiteral("__delta"));
    if (newState == lastState) return;
    if (label.isEmpty()) {
      const HistoryStepInfo info = historyStepForDiff(lastState, newState);
      label = info.label;
      delta = info.delta;
    }
  } else if (label.isEmpty()) {
    label = QStringLiteral("Open");
  }

  newState["__step"] = label;
  if (!delta.isEmpty()) newState["__delta"] = delta;
  m_editStack.append(newState.toVariantMap());

  // Keep the history bounded (oldest steps are dropped).
  while (m_editStack.size() > kHistoryLimit) {
    m_editStack.removeFirst();
  }
  m_editIndex = m_editStack.size() - 1;

  emit editStackChanged();
  emit canUndoChanged();
  emit canRedoChanged();
  emit historyChanged();

  persistEditStack();

  // Debounced preview refresh — avoids piling up heavy tasks on rapid edits
  m_previewRefreshTimer.start();

  requestHistogramUpdate();
}

void RawEngine::undo() {
  if (!canUndo()) return;
  applyHistoryIndex(m_editIndex - 1);
}

void RawEngine::redo() {
  if (!canRedo()) return;
  applyHistoryIndex(m_editIndex + 1);
}

void RawEngine::applySettings(const QVariantMap& settings) {
  m_pendingStepLabel = QStringLiteral("Preset");
  applyJsonToState(this, QJsonObject::fromVariantMap(settings));
  commitEdit();
}

void RawEngine::resetToOriginal() {
  resetToDefaults(this);

  // Clear geometry bake since all geometry is now default
  if (m_geometryBaked) {
    m_abortDenoise = true;
    m_geometryGeneration++;
    m_hasDenoisedResult = false;
    m_geometryBaked = false;
    m_geometryBuffer.clear();
    m_geometryWidth = 0;
    m_geometryHeight = 0;
    m_lensBakeInfo = GeometryBakeInfo();
    m_lensBakedWidth = 0;
    m_lensBakedHeight = 0;
    updateLensShader();
    emit geometryBakedChanged();
  }

  // Reset appends a "Reset" step at the end of the history without
  // discarding any existing entries (only Clear History removes steps).
  QJsonObject state = stateToJson(this);
  bool duplicate = false;
  if (!m_editStack.isEmpty()) {
    QJsonObject last = QJsonObject::fromVariantMap(m_editStack.last().toMap());
    last.remove(QStringLiteral("__step"));
    last.remove(QStringLiteral("__delta"));
    duplicate = (state == last);
  }
  if (!duplicate) {
    state["__step"] = QStringLiteral("Reset");
    m_editStack.append(state.toVariantMap());
    while (m_editStack.size() > kHistoryLimit) {
      m_editStack.removeFirst();
    }
    emit editStackChanged();
    emit historyChanged();
  }
  m_editIndex = int(m_editStack.size()) - 1;
  persistEditStack();
  emit canUndoChanged();
  emit canRedoChanged();
  emit isDefaultChanged();

  // Force re-process to show clean original
  {
    QMutexLocker locker(&m_processorMutex);
    if (!m_isBitmap) {
      clearProcessedImage();
      updateProcessingParams();
    }
  }
  emit imageLoaded();
}

bool RawEngine::isDefault() const {
  if (!m_masks.isEmpty()) return false;
  if (!m_spots.isEmpty()) return false;
  if (!qFuzzyIsNull(m_exposure)) return false;
  if (!qFuzzyCompare(m_contrast, 1.0f)) return false;
  if (!qFuzzyIsNull(m_highlights)) return false;
  if (!qFuzzyIsNull(m_shadows)) return false;
  if (!qFuzzyIsNull(m_whites)) return false;
  if (!qFuzzyIsNull(m_blacks)) return false;
  if (!qFuzzyCompare(m_adaptation, 9.0f)) return false;
  if (!qFuzzyIsNull(m_vibrance)) return false;
  if (!qFuzzyIsNull(m_saturation)) return false;
  if (!qFuzzyIsNull(m_temperature)) return false;
  if (!qFuzzyCompare(m_temperatureKelvin, m_asShotKelvin)) return false;
  if (!qFuzzyIsNull(m_tint)) return false;
  if (!qFuzzyIsNull(m_calibShadowsTint)) return false;
  if (!qFuzzyIsNull(m_calibRedHue)) return false;
  if (!qFuzzyIsNull(m_calibRedSat)) return false;
  if (!qFuzzyIsNull(m_calibGreenHue)) return false;
  if (!qFuzzyIsNull(m_calibGreenSat)) return false;
  if (!qFuzzyIsNull(m_calibBlueHue)) return false;
  if (!qFuzzyIsNull(m_calibBlueSat)) return false;
  if (m_profile != QLatin1String(develop::kProfileNormal)) return false;
  if (!qFuzzyIsNull(m_bwMixRed) || !qFuzzyIsNull(m_bwMixOrange) ||
      !qFuzzyIsNull(m_bwMixYellow) || !qFuzzyIsNull(m_bwMixGreen) ||
      !qFuzzyIsNull(m_bwMixAqua) || !qFuzzyIsNull(m_bwMixBlue) ||
      !qFuzzyIsNull(m_bwMixPurple) || !qFuzzyIsNull(m_bwMixMagenta))
    return false;
  if (!qFuzzyIsNull(m_grainAmount)) return false;
  if (!qFuzzyIsNull(m_vignetteAmount)) return false;
  if (!qFuzzyCompare(m_vignetteMidpoint, 50.0f)) return false;
  if (!qFuzzyIsNull(m_vignetteRoundness)) return false;
  if (!qFuzzyCompare(m_vignetteFeather, 50.0f)) return false;
  if (!qFuzzyIsNull(m_denoiseAmount)) return false;
  if (m_denoiseEnabled) return false;
  if (m_denoiseSearchWindow != 19) return false;
  if (m_denoiseGroupSize != 16) return false;
  if (m_denoiseChromaRadius != 4) return false;
  if (!qFuzzyCompare(m_denoiseChromaAmount, 50.0f)) return false;
  if (!qFuzzyCompare(m_denoiseChromaBm3d, 50.0f)) return false;
  if (!qFuzzyIsNull(m_clarity)) return false;
  if (!qFuzzyIsNull(m_dehaze)) return false;
  if (!qFuzzyIsNull(m_structure)) return false;
  if (!qFuzzyIsNull(m_centre)) return false;
  if (!qFuzzyIsNull(m_cameraLookAmount)) return false;
  if (!qFuzzyIsNull(m_sharpness)) return false;
  if (!qFuzzyIsNull(m_sharpenMask)) return false;
  if (!qFuzzyIsNull(m_maskFeather)) return false;
  if (!qFuzzyIsNull(m_focusDetect)) return false;

  // HSL checks
  if (!qFuzzyIsNull(m_hslRedHue) || !qFuzzyIsNull(m_hslRedSaturation) ||
      !qFuzzyIsNull(m_hslRedLuminance))
    return false;
  if (!qFuzzyIsNull(m_hslOrangeHue) || !qFuzzyIsNull(m_hslOrangeSaturation) ||
      !qFuzzyIsNull(m_hslOrangeLuminance))
    return false;
  if (!qFuzzyIsNull(m_hslYellowHue) || !qFuzzyIsNull(m_hslYellowSaturation) ||
      !qFuzzyIsNull(m_hslYellowLuminance))
    return false;
  if (!qFuzzyIsNull(m_hslGreenHue) || !qFuzzyIsNull(m_hslGreenSaturation) ||
      !qFuzzyIsNull(m_hslGreenLuminance))
    return false;
  if (!qFuzzyIsNull(m_hslAquaHue) || !qFuzzyIsNull(m_hslAquaSaturation) ||
      !qFuzzyIsNull(m_hslAquaLuminance))
    return false;
  if (!qFuzzyIsNull(m_hslBlueHue) || !qFuzzyIsNull(m_hslBlueSaturation) ||
      !qFuzzyIsNull(m_hslBlueLuminance))
    return false;
  if (!qFuzzyIsNull(m_hslPurpleHue) || !qFuzzyIsNull(m_hslPurpleSaturation) ||
      !qFuzzyIsNull(m_hslPurpleLuminance))
    return false;
  if (!qFuzzyIsNull(m_hslMagentaHue) || !qFuzzyIsNull(m_hslMagentaSaturation) ||
      !qFuzzyIsNull(m_hslMagentaLuminance))
    return false;

  // Color Grading checks
  if (!qFuzzyIsNull(m_cgShadowsHue) || !qFuzzyIsNull(m_cgShadowsSaturation) ||
      !qFuzzyIsNull(m_cgShadowsLuminance))
    return false;
  if (!qFuzzyIsNull(m_cgMidtonesHue) || !qFuzzyIsNull(m_cgMidtonesSaturation) ||
      !qFuzzyIsNull(m_cgMidtonesLuminance))
    return false;
  if (!qFuzzyIsNull(m_cgHighlightsHue) ||
      !qFuzzyIsNull(m_cgHighlightsSaturation) ||
      !qFuzzyIsNull(m_cgHighlightsLuminance))
    return false;
  if (!qFuzzyIsNull(m_cgBalance)) return false;
  if (!qFuzzyCompare(m_cgBlending, 50.0f)) return false;

  // Tone curve check (non-default = more than 2 points or non-identity
  // endpoints)
  auto isIdentityCurve = [](const QVariantList& pts) {
    if (pts.size() != 2) return false;
    auto p0 = pts[0].toMap();
    auto p1 = pts[1].toMap();
    return qFuzzyIsNull(p0["x"].toDouble()) &&
           qFuzzyIsNull(p0["y"].toDouble()) &&
           qFuzzyCompare(p1["x"].toDouble(), 1.0) &&
           qFuzzyCompare(p1["y"].toDouble(), 1.0);
  };
  if (m_lensProfileEnabled) return false;
  if (!qFuzzyCompare(m_lensProfileDistortion, 50.0f)) return false;
  if (!qFuzzyCompare(m_lensProfileVignetting, 50.0f)) return false;
  if (!qFuzzyCompare(m_lensProfileCA, 50.0f)) return false;
  if (!m_lensProfileMaker.isEmpty() || !m_lensProfileLens.isEmpty())
    return false;
  if (m_toneCurveMode != QLatin1String("manual")) return false;
  if (!isIdentityCurve(m_toneCurveLuma)) return false;
  if (!isIdentityCurve(m_toneCurveRed)) return false;
  if (!isIdentityCurve(m_toneCurveGreen)) return false;
  if (!isIdentityCurve(m_toneCurveBlue)) return false;
  if (!qFuzzyIsNull(m_toneCurveShadows)) return false;
  if (!qFuzzyIsNull(m_toneCurveDarks)) return false;
  if (!qFuzzyIsNull(m_toneCurveLights)) return false;
  if (!qFuzzyIsNull(m_toneCurveHighlights)) return false;
  if (!qFuzzyCompare(m_toneCurveSplitShadows, 25.0f)) return false;
  if (!qFuzzyCompare(m_toneCurveSplitMid, 50.0f)) return false;
  if (!qFuzzyCompare(m_toneCurveSplitHighlights, 75.0f)) return false;

  // Crop & geometry checks
  if (m_cropRect != QRectF(0, 0, 1, 1)) return false;
  if (!qFuzzyCompare(m_cropAspectRatio, -1.0f)) return false;
  if (!qFuzzyIsNull(m_straightenAngle)) return false;
  if (m_orientationSteps != 0) return false;
  if (m_flipHorizontal) return false;
  if (m_flipVertical) return false;

  return true;
}

bool RawEngine::hasNonDefaultGeometry() const {
  if (m_orientationSteps != 0) return true;
  if (m_flipHorizontal) return true;
  if (m_flipVertical) return true;
  if (std::abs(m_straightenAngle) > 0.01f) return true;
  if (m_cropRect != QRectF(0, 0, 1, 1)) return true;
  return false;
}

QImage RawEngine::applyGeometryTransforms(const QImage& input, int orientSteps,
                                          bool flipH, bool flipV,
                                          double straighten,
                                          const QRectF& cropRect,
                                          GeometryBakeInfo* bakeInfo) {
  const int inputW = input.width();
  const int inputH = input.height();
  QImage output = input;

  // 1. Orientation steps (90° CW rotations)
  orientSteps = ((orientSteps % 4) + 4) % 4;
  if (orientSteps > 0) {
    QTransform rot;
    rot.rotate(orientSteps * 90.0);
    output = output.transformed(rot, Qt::SmoothTransformation);
  }

  // 2. Flip
  if (flipH && flipV) {
    output = output.transformed(QTransform().scale(-1, -1),
                                Qt::SmoothTransformation);
  } else if (flipH) {
    output =
        output.transformed(QTransform().scale(-1, 1), Qt::SmoothTransformation);
  } else if (flipV) {
    output =
        output.transformed(QTransform().scale(1, -1), Qt::SmoothTransformation);
  }

  // 3. Straighten (fine rotation)
  if (std::abs(straighten) > 0.01) {
    QTransform rot;
    rot.rotate(straighten);
    output = output.transformed(rot, Qt::SmoothTransformation);
  }

  // 4. Crop rect (normalized 0–1)
  double cx = cropRect.x(), cy = cropRect.y();
  double cw = cropRect.width(), ch = cropRect.height();
  const int preCropW = output.width();
  const int preCropH = output.height();
  int cropLeft = 0;
  int cropTop = 0;
  int cropRight = preCropW;
  int cropBottom = preCropH;
  if (cx > 0.001 || cy > 0.001 || cw < 0.999 || ch < 0.999) {
    double x0 = std::clamp(cx, 0.0, 1.0);
    double y0 = std::clamp(cy, 0.0, 1.0);
    double x1 = std::clamp(cx + cw, 0.0, 1.0);
    double y1 = std::clamp(cy + ch, 0.0, 1.0);
    if (x1 > x0 && y1 > y0) {
      cropLeft = static_cast<int>(std::floor(x0 * preCropW));
      cropTop = static_cast<int>(std::floor(y0 * preCropH));
      cropRight = static_cast<int>(std::ceil(x1 * preCropW));
      cropBottom = static_cast<int>(std::ceil(y1 * preCropH));

      cropLeft = std::clamp(cropLeft, 0, std::max(0, preCropW - 1));
      cropTop = std::clamp(cropTop, 0, std::max(0, preCropH - 1));
      cropRight = std::clamp(cropRight, cropLeft + 1, preCropW);
      cropBottom = std::clamp(cropBottom, cropTop + 1, preCropH);

      int pw = cropRight - cropLeft;
      int ph = cropBottom - cropTop;
      if (pw > 0 && ph > 0) output = output.copy(cropLeft, cropTop, pw, ph);
    }
  }

  if (bakeInfo) {
    bakeInfo->preCropW = preCropW;
    bakeInfo->preCropH = preCropH;
    bakeInfo->cropLeft = cropLeft;
    bakeInfo->cropTop = cropTop;
  }

  LogManager::instance()->log(
      QString("[ RawEngine.cpp ] - cropDebug applyGeometry in=%1x%2 orient=%3 "
              "flipH=%4 flipV=%5 straighten=%6 cropN=(%7,%8,%9,%10) "
              "preCrop=%11x%12 cropPx=[%13,%14 -> %15,%16] out=%17x%18")
          .arg(inputW)
          .arg(inputH)
          .arg(orientSteps)
          .arg(flipH)
          .arg(flipV)
          .arg(straighten, 0, 'f', 3)
          .arg(cropRect.x(), 0, 'f', 4)
          .arg(cropRect.y(), 0, 'f', 4)
          .arg(cropRect.width(), 0, 'f', 4)
          .arg(cropRect.height(), 0, 'f', 4)
          .arg(preCropW)
          .arg(preCropH)
          .arg(cropLeft)
          .arg(cropTop)
          .arg(cropRight)
          .arg(cropBottom)
          .arg(output.width())
          .arg(output.height()),
      PHOTON_DEBUG);

  return output;
}

void RawEngine::reloadWithGeometry(bool showLoading) {
  if (m_source.isEmpty() || !m_isLoaded) return;

  CrashReporter::setBreadcrumb(QString("geometry bake %1").arg(m_source));
  LogManager::instance()->log(
      "[ RawEngine.cpp ] - reloadWithGeometry: re-decoding with geometry bake",
      PHOTON_DEBUG);

  // The denoise source changes with the bake: drop any running/stale result.
  m_abortDenoise = true;
  m_geometryGeneration++;
  m_inCropMode = false;
  if (showLoading) {
    m_isLoading = true;
    emit isLoadingChanged();
  }

  QString path = m_source;
  int loadId = ++m_currentLoadId;
  int orientSteps = m_orientationSteps;
  bool flipH = m_flipHorizontal;
  bool flipV = m_flipVertical;
  double straighten = m_straightenAngle;
  QRectF crop = m_cropRect;
  // Lens correction is baked first (export order: lens, then geometry).
  const bool lensActive = lensCorrectionActive();
  const bool hasGeom = needsBake();
  const photon::lensfun::Profile lensProfile = m_lensProfileResolved;
  const float lensDist = m_lensProfileDistortion;
  const float lensCa = m_lensProfileCA;
  const float lensVig = m_lensProfileVignetting;
  m_bakedLensKey = lensBakeKey();
  const QJsonArray spotsJson = m_spots;
  const QString lensKey = m_bakedLensKey;
  QFuture<LoadResult> future = QtConcurrent::run([this, path, loadId,
                                                  orientSteps, flipH, flipV,
                                                  straighten, crop, hasGeom,
                                                  lensActive, lensProfile,
                                                  lensDist, lensCa, lensVig,
                                                  spotsJson, lensKey]() {
    QMutexLocker locker(&m_processorMutex);
    if (loadId != m_currentLoadId) return LoadResult{false, loadId};

    QImage srcImg;
    if (m_isBitmap) {
      if (m_customPixels.empty() || m_customWidth <= 0 ||
          m_customHeight <= 0) {
        return LoadResult{false, loadId};
      }
      if (!hasGeom) {
        m_geometryBuffer.clear();
        m_geometryWidth = 0;
        m_geometryHeight = 0;
        return LoadResult{true, loadId};
      }
      srcImg = QImage(m_customWidth, m_customHeight, QImage::Format_RGBX64);
      const ushort* src = m_customPixels.data();
      QRgba64* dst = reinterpret_cast<QRgba64*>(srcImg.bits());
      for (int i = 0; i < m_customWidth * m_customHeight; ++i) {
        dst[i] = QRgba64::fromRgba64(src[i * 3], src[i * 3 + 1], src[i * 3 + 2],
                                     65535);
      }
    } else {
      // The decoded image is reused while it is current (a lens or geometry
      // change does not change the decode); re-decode only when it was
      // dropped (crop mode, processing changes).
      if (!m_processedImage) {
        bool ok = loadRawFileSync(path, loadId);
        if (!ok || loadId != m_currentLoadId) return LoadResult{false, loadId};
      } else {
        // The reused image gets the current AI blend (a no-op when it is
        // already applied; the AI timer re-bakes to apply a new one).
        applyAiBlendLocked();
      }

      if (!hasGeom) {
        m_geometryBuffer.clear();
        m_geometryWidth = 0;
        m_geometryHeight = 0;
        return LoadResult{true, loadId};
      }

      // Get processed image from LibRaw
      if (!ensureProcessedImageLocked()) return LoadResult{false, loadId};

      int w = m_processedImage->width;
      int h = m_processedImage->height;
      int colors = m_processedImage->colors;

      // Convert LibRaw buffer to QImage (row-parallel: 42 MP is ~340 MB)
      if (colors == 3) {
        srcImg = QImage(w, h, QImage::Format_RGBX64);
        const ushort* src =
            reinterpret_cast<const ushort*>(m_processedImage->data);
        std::vector<int> rows(h);
        std::iota(rows.begin(), rows.end(), 0);
        QtConcurrent::blockingMap(rows, [&](int y) {
          QRgba64* dst = reinterpret_cast<QRgba64*>(srcImg.scanLine(y));
          const ushort* in = src + size_t(y) * size_t(w) * 3;
          for (int x = 0; x < w; ++x)
            dst[x] = QRgba64::fromRgba64(in[x * 3], in[x * 3 + 1],
                                         in[x * 3 + 2], 65535);
        });
      } else {
        srcImg = QImage(reinterpret_cast<const uchar*>(m_processedImage->data),
                        w, h, QImage::Format_RGBA64)
                     .copy();
      }
    }

    // Lens correction on the CPU, as the export does (16-bit, vignetting in
    // linear light), before the geometry: exact at any zoom, where the
    // shader's screen-space correction had no pixels beyond the view.
    if (lensActive) {
      srcImg = photon::lensfun::applyProfile(srcImg, lensProfile, lensDist,
                                             lensCa, lensVig);
      if (srcImg.format() != QImage::Format_RGBX64 &&
          srcImg.format() != QImage::Format_RGBA64)
        srcImg = srcImg.convertToFormat(QImage::Format_RGBX64);
      if (loadId != m_currentLoadId) return LoadResult{false, loadId};
    }

    // Spot removal on the lens-corrected source (the export does the same).
    std::vector<std::pair<QString, QPointF>> spotSources;
    if (!spotsJson.isEmpty()) {
      std::vector<photon::spot::Spot> spots = photon::spot::parseSpots(spotsJson);
      const bool guideStale = [&] {
        QMutexLocker g(&m_spotGuideMutex);
        return !m_spotGuide || m_spotGuideSize != srcImg.size();
      }();
      photon::mask::Guide guide;
      for (int i : photon::spot::resolveSources(srcImg, spots,
                                                guideStale ? &guide : nullptr))
        spotSources.emplace_back(spots[size_t(i)].id, spots[size_t(i)].offset);
      if (guideStale && !guide.isEmpty()) {
        QMutexLocker g(&m_spotGuideMutex);
        m_spotGuide = std::make_shared<const photon::mask::Guide>(std::move(guide));
        m_spotGuideSize = srcImg.size();
      }
      // Fill patches by the pixels they read (fillKey): in memory, then in
      // the folder's .PhotonData (the export reads the same files).
      const QString fillDir = photon::spot::fillCacheDir(path);
      std::vector<std::shared_ptr<const photon::spot::FillPatch>> keep;
      auto fill = [&](const photon::spot::Spot& spot) -> const photon::spot::FillPatch* {
        const QByteArray key = photon::spot::fillKey(srcImg, spot);
        auto it = m_fillCache.constFind(key);
        if (it == m_fillCache.cend())
          it = m_fillCache.insert(key, std::make_shared<const photon::spot::FillPatch>(
                                           photon::spot::synthesizeCached(srcImg, spot, fillDir, key)));
        keep.push_back(it.value());
        return it.value().get();
      };
      photon::spot::apply(srcImg, spots, fill);
      while (m_fillCache.size() > 64) m_fillCache.erase(m_fillCache.begin());
      if (loadId != m_currentLoadId) return LoadResult{false, loadId};
    }

    // The AI masks read this source (lens-corrected, spots healed).
    QImage aiInput;
    if (lensActive || !spotsJson.isEmpty())
      aiInput = photon::ai::segment::prepareInput(
          reinterpret_cast<const quint16*>(srcImg.constBits()), srcImg.width(),
          srcImg.height(), 4);

    m_bakeSourceSize = srcImg.size();
    GeometryBakeInfo bakeInfo;
    QImage transformed = applyGeometryTransforms(srcImg, orientSteps, flipH,
                                                 flipV, straighten, crop,
                                                 &bakeInfo);
    m_lensBakeInfo = bakeInfo;
    m_lensBakedWidth = transformed.width();
    m_lensBakedHeight = transformed.height();

    // Convert back to RGBA64 buffer for getProcessedImage. RGBX64 has the
    // same layout with an opaque alpha: relabel it instead of a full pass.
    if (transformed.format() == QImage::Format_RGBX64)
      transformed.reinterpretAsFormat(QImage::Format_RGBA64);
    else
      transformed = transformed.convertToFormat(QImage::Format_RGBA64);
    int tw = transformed.width();
    int th = transformed.height();
    size_t bufSize = static_cast<size_t>(tw) * th * 8;
    m_geometryBuffer.resize(bufSize);
    memcpy(m_geometryBuffer.data(), transformed.constBits(), bufSize);
    m_geometryWidth = tw;
    m_geometryHeight = th;

    return LoadResult{true, loadId, std::move(spotSources), std::move(aiInput)};
  });

  m_geometryLoadWatcher.setFuture(future);
}

void RawEngine::enterCropMode() {
  if (m_source.isEmpty() || !m_isLoaded) return;

  LogManager::instance()->log(
      "[ RawEngine.cpp ] - enterCropMode: showing original for crop editing",
      PHOTON_DEBUG);

  m_inCropMode = true;
  m_abortDenoise = true;
  m_geometryGeneration++;

  // Unbake geometry so user sees original image with QML visual transforms
  if (m_geometryBaked) {
    m_geometryBaked = false;
    m_geometryBuffer.clear();
    m_geometryWidth = 0;
    m_geometryHeight = 0;
    m_lensBakeInfo = GeometryBakeInfo();
    m_lensBakedWidth = 0;
    m_lensBakedHeight = 0;
    m_bakedLensKey.clear();
    emit geometryBakedChanged();
  }
  m_lensBakeTimer.stop();
  updateLensShader();  // crop mode: the shader corrects the unbaked image

  // Clear denoised result (will be re-run on original)
  m_hasDenoisedResult = false;
  emit denoisingFinished();

  // Force re-process from LibRaw (clear cached processed image).
  // Rendered formats keep their decoded buffer as the source of truth.
  if (!m_isBitmap) {
    QMutexLocker locker(&m_processorMutex);
    clearProcessedImage();
    updateProcessingParams();
  }

  // Emit imageLoaded to trigger viewport refresh with original dimensions
  emit imageLoaded();
}

void RawEngine::exitCropMode() {
  LogManager::instance()->log(
      "[ RawEngine.cpp ] - exitCropMode: re-baking geometry", PHOTON_DEBUG);

  m_inCropMode = false;
  m_geometryGeneration++;

  if (needsBake()) {
    reloadWithGeometry();
  } else {
    m_geometryBaked = false;
    m_geometryBuffer.clear();
    m_bakedLensKey.clear();
    updateLensShader();
    emit geometryBakedChanged();
    emit imageLoaded();
  }
}

QString RawEngine::lensBakeKey() const {
  if (!lensCorrectionActive()) return QString();
  return QStringLiteral("%1|%2|%3|%4")
      .arg(m_lensProfileResolved.lensName)
      .arg(double(m_lensProfileDistortion))
      .arg(double(m_lensProfileCA))
      .arg(double(m_lensProfileVignetting));
}

bool RawEngine::lensCorrectionActive() const {
  const photon::lensfun::Profile& p = m_lensProfileResolved;
  if (!m_lensProfileEnabled || !p.valid) return false;
  // The amounts applyProfile acts on (it skips a correction at <= 0.5).
  return (!p.distortionModel.isEmpty() && m_lensProfileDistortion > 0.5f) ||
         (p.hasTca && m_lensProfileCA > 0.5f) ||
         (p.hasVignetting && m_lensProfileVignetting > 0.5f);
}

void RawEngine::refreshBake() {
  if (!m_isLoaded || m_inCropMode) return;
  if (needsBake())
    reloadWithGeometry();
  else if (m_geometryBaked)
    unbakeGeometry();
}

void RawEngine::unbakeGeometry() {
  // Back to the unbaked image: any denoise result is now in the wrong space.
  m_abortDenoise = true;
  m_geometryGeneration++;
  m_hasDenoisedResult = false;
  m_geometryBaked = false;
  {
    QMutexLocker locker(&m_processorMutex);
    m_geometryBuffer.clear();
    m_geometryWidth = 0;
    m_geometryHeight = 0;
  }
  m_lensBakeInfo = GeometryBakeInfo();
  m_lensBakedWidth = 0;
  m_lensBakedHeight = 0;
  m_bakedLensKey.clear();
  updateLensShader();
  emit geometryBakedChanged();
  emit sourcePixelsChanged();
  emit imageLoaded();
  if (m_denoiseEnabled && m_denoiseAmount > 0.0f) startAsyncDenoise();
}

// --- Brush masks -------------------------------------------------------------

namespace {

QString maskAdjustLabel(const QString& key) {
  if (key.isEmpty()) return QStringLiteral("Adjust");
  return key.left(1).toUpper() + key.mid(1);  // "highlights" -> "Highlights"
}

bool isMaskAdjustKey(const QString& key) {
  for (const auto& [k, field] : photon::mask::Adjust::keys())
    if (key == k) return true;
  return false;
}

}  // namespace

QString RawEngine::nextStrokeId() {
  QString id;
  do {
    id = QStringLiteral("s%1").arg(m_nextStrokeId++);
  } while (m_strokePool.contains(id));
  return id;
}

QJsonObject RawEngine::newMaskObject() const {
  // The first free "Mask N" name and "mN" id.
  QSet<QString> names, ids;
  for (const QJsonValue& v : m_masks) {
    names.insert(v.toObject().value(QStringLiteral("name")).toString());
    ids.insert(v.toObject().value(QStringLiteral("id")).toString());
  }
  int number = int(m_masks.size()) + 1;
  while (names.contains(QStringLiteral("Mask %1").arg(number))) ++number;
  int idNumber = 1;
  while (ids.contains(QStringLiteral("m%1").arg(idNumber))) ++idNumber;
  QJsonObject mask;
  mask[QStringLiteral("id")] = QStringLiteral("m%1").arg(idNumber);
  mask[QStringLiteral("name")] = QStringLiteral("Mask %1").arg(number);
  mask[QStringLiteral("visible")] = true;
  mask[QStringLiteral("invert")] = false;
  mask[QStringLiteral("strokes")] = QJsonArray();
  mask[QStringLiteral("adjust")] = photon::mask::adjustToJson({});
  return mask;
}

QString RawEngine::maskStepLabel(int index, const QString& what) const {
  const QString name =
      m_masks.at(index).toObject().value(QStringLiteral("name")).toString();
  return name + QStringLiteral(": ") + what;
}

void RawEngine::setMasksFromJson(const QJsonArray& masks) {
  if (m_strokeMask >= 0) {
    m_strokeMask = -1;
    m_maskRenderer.endStroke();
  }
  // Inline strokes (a pasted or preset state) go into the pool.
  QJsonArray out;
  for (const QJsonValue& v : masks) {
    QJsonObject mask = v.toObject();
    QJsonArray ids;
    for (const QJsonValue& s : mask.value(QStringLiteral("strokes")).toArray()) {
      if (s.isObject()) {
        const QString id = nextStrokeId();
        m_strokePool.insert(id, s.toObject());
        ids.append(id);
      } else if (m_strokePool.contains(s.toString())) {
        ids.append(s);
      }
    }
    mask[QStringLiteral("strokes")] = ids;
    out.append(mask);
  }
  if (out == m_masks) return;
  m_masks = out;
  if (m_selectedMask >= int(m_masks.size()))
    m_selectedMask = int(m_masks.size()) - 1;
  if (m_selectedMask < 0 && !m_masks.isEmpty()) m_selectedMask = 0;
  emit selectedMaskChanged();
  masksEdited();
}

QJsonArray RawEngine::resolvedMasks() const {
  QJsonObject pool;
  for (auto it = m_strokePool.cbegin(); it != m_strokePool.cend(); ++it)
    pool.insert(it.key(), it.value());
  QJsonObject state;
  state[QStringLiteral("masks")] = m_masks;
  const QJsonArray masks = photon::editstack::resolveStrokes(state, pool)
                               .value(QStringLiteral("masks"))
                               .toArray();
  // AI components: their rasters from memory or the disk cache (cheap).
  if (!photon::ai::segment::hasAiComponents(masks)) return masks;
  return photon::ai::segment::resolveMasks(masks, aiSourceKey(),
                                           photon::ai::segment::cacheDir(m_source));
}

QByteArray RawEngine::aiSourceKey() const {
  QJsonObject state;
  state[QStringLiteral("lensProfileEnabled")] = m_lensProfileEnabled;
  state[QStringLiteral("lensProfileDistortion")] = double(m_lensProfileDistortion);
  state[QStringLiteral("lensProfileCA")] = double(m_lensProfileCA);
  state[QStringLiteral("spots")] = m_spots;
  return photon::ai::segment::sourceKey(m_source, state);
}

bool RawEngine::aiMasksAvailable() const {
  return photon::ai::segment::modelPresent(photon::ai::segment::Kind::Subject) ||
         photon::ai::segment::modelPresent(photon::ai::segment::Kind::Object);
}

// Runs the models for AI components without a raster (one job at a time),
// once the displayed source is settled (no load or bake running).
void RawEngine::ensureAiMasks() {
  if (m_source.isEmpty() || !m_isLoaded || m_masks.isEmpty()) return;
  QJsonObject pool;
  for (auto it = m_strokePool.cbegin(); it != m_strokePool.cend(); ++it)
    pool.insert(it.key(), it.value());
  QJsonObject state;
  state[QStringLiteral("masks")] = m_masks;
  const QJsonArray masks = photon::editstack::resolveStrokes(state, pool)
                               .value(QStringLiteral("masks"))
                               .toArray();
  if (!photon::ai::segment::hasAiComponents(masks)) return;
  if (m_aiMaskWatcher.isRunning()) {
    m_aiMaskPending = true;
    return;
  }
  if (m_geometryLoadWatcher.isRunning() || m_isLoading) return;  // imageLoaded retries
  const QByteArray key = aiSourceKey();
  const QString dir = photon::ai::segment::cacheDir(m_source);
  QStringList missing;
  photon::ai::segment::resolveMasks(masks, key, dir, QImage(), &missing);
  // The missing ones, less what failed already and Object parts without a
  // click, as one mask for the job.
  QJsonArray comps;
  for (const QString& at : missing) {
    const QStringList ij = at.split(QLatin1Char('/'));
    const QJsonObject cj = masks.at(ij.value(0).toInt()).toObject()
                               .value(QStringLiteral("components")).toArray()
                               .at(ij.value(1).toInt()).toObject();
    const photon::mask::Component c = photon::mask::componentFromJson(cj);
    const bool hasClick = std::find(c.labels.begin(), c.labels.end(), 1) != c.labels.end();
    if (m_aiMaskFailed.contains(photon::ai::segment::rasterKey(c, key)) ||
        (c.type == photon::mask::Component::Object && !hasClick))
      continue;
    comps.append(cj);
  }
  if (comps.isEmpty()) return;
  const QJsonArray todo{QJsonObject{{QStringLiteral("components"), comps}}};
  // The model input: the last bake's (lens or spots change the pixels), or
  // the decoded source when nothing does; otherwise the bake brings it.
  QImage input;
  if (!m_aiMaskInput.isNull() && m_aiMaskInputKey == key) {
    input = m_aiMaskInput;
  } else if (lensCorrectionActive() || !m_spots.isEmpty()) {
    return;
  }
  m_aiMaskBusy = true;
  m_aiMaskError.clear();
  emit aiMaskStateChanged();
  m_aiMaskWatcher.setFuture(QtConcurrent::run([this, todo, key, dir, input]() -> QString {
    QImage in = input;
    if (in.isNull()) {
      QMutexLocker locker(&m_processorMutex);
      int w = 0, h = 0;
      const ushort* src = activeRgbSource(w, h);
      if (!src && !m_isBitmap && m_isLoaded) {
        // Dropped since the load (the load keeps only its statistics, crop
        // mode drops it): decode again for the model only. Half size is
        // plenty for its 1024 px input, and the decode is freed at once
        // (a full one kept 1.3 GB on a phone). Failing here would mark the
        // part failed for good.
        m_processor->imgdata.params.half_size = 1;
        int ret = m_processor->dcraw_process();
        libraw_processed_image_t* img =
            ret == LIBRAW_SUCCESS ? m_processor->dcraw_make_mem_image(&ret) : nullptr;
        photon::raw::ensureHalfSize(*m_processor, img);
        photon::raw::applyDngProfile(*m_processor, img, photon::photo::filePath(m_source));
        m_processor->free_image();
        updateProcessingParams();
        if (!img) return QStringLiteral("the photo is not loaded");
        in = photon::ai::segment::prepareInput(reinterpret_cast<const ushort*>(img->data),
                                               img->width, img->height, 3);
        LibRaw::dcraw_clear_mem(img);
      } else {
        if (!src) return QStringLiteral("the photo is not loaded");
        in = photon::ai::segment::prepareInput(src, w, h, 3);
      }
    }
    QString error;
    photon::ai::segment::resolveMasks(todo, key, dir, in, nullptr, &error);
    return error;
  }));
}

void RawEngine::masksEdited(bool histogram) {
  m_maskRenderer.setMasks(photon::mask::parseMasks(resolvedMasks()));
  m_maskRenderer.setOverlayMask(m_maskOverlay ? m_selectedMask : -1);
  emit masksChanged();
  if (histogram) requestHistogramUpdate();
  ensureMaskGuide();
  ensureAiMasks();
}

void RawEngine::ensureMaskGuide() {
  // parseMasks reads the flags and components (stroke ids are skipped).
  if (!photon::mask::needsGuide(photon::mask::parseMasks(m_masks))) return;
  if (!m_guideStale && m_maskGuide) return;
  if (m_guideWatcher.isRunning()) {
    m_guidePending = true;
    return;
  }
  m_guideStale = false;
  m_guideWatcher.setFuture(QtConcurrent::run(
      [this]() -> std::shared_ptr<const photon::mask::Guide> {
        QMutexLocker locker(&m_processorMutex);
        // The displayed frame (see updateMaskFrame / getProcessedImage).
        if (m_geometryBaked && !m_geometryBuffer.empty() &&
            m_geometryWidth > 0 && m_geometryHeight > 0) {
          return std::make_shared<const photon::mask::Guide>(
              photon::mask::makeGuide(
                  reinterpret_cast<const quint16*>(m_geometryBuffer.data()),
                  m_geometryWidth, m_geometryHeight, 4));
        }
        int w = 0, h = 0;
        const ushort* src = activeRgbSource(w, h);
        if (!src) return nullptr;
        return std::make_shared<const photon::mask::Guide>(
            photon::mask::makeGuide(src, w, h, 3));
      }));
}

void RawEngine::editMask(int index,
                         const std::function<void(QJsonObject&)>& change,
                         const QString& stepLabel) {
  if (index < 0 || index >= int(m_masks.size())) return;
  QJsonObject mask = m_masks.at(index).toObject();
  change(mask);
  m_masks.replace(index, mask);
  masksEdited();
  if (!stepLabel.isEmpty()) {
    m_pendingStepLabel = maskStepLabel(index, stepLabel);
    commitEdit();
  }
}

void RawEngine::setMaskEdgeAware(int index, bool on) {
  if (index < 0 || index >= int(m_masks.size())) return;
  if (m_masks.at(index).toObject().value(QStringLiteral("edgeAware")).toBool() == on)
    return;
  editMask(index, [on](QJsonObject& m) { m[QStringLiteral("edgeAware")] = on; },
           on ? QStringLiteral("Edge-aware on") : QStringLiteral("Edge-aware off"));
}

namespace {
QString componentLabel(const QString& type) {
  if (type == QLatin1String("radial")) return QStringLiteral("Radial gradient");
  if (type == QLatin1String("color")) return QStringLiteral("Color range");
  if (type == QLatin1String("luma")) return QStringLiteral("Luminance range");
  if (type == QLatin1String("subject")) return QStringLiteral("Subject");
  if (type == QLatin1String("object")) return QStringLiteral("Object");
  return QStringLiteral("Linear gradient");
}
}  // namespace

int RawEngine::addMaskComponent(int index, const QString& type) {
  if (m_source.isEmpty()) return -1;
  if (index < 0 || index >= int(m_masks.size())) {
    m_masks.append(newMaskObject());
    index = int(m_masks.size()) - 1;
    m_selectedMask = index;
    emit selectedMaskChanged();
  }
  const photon::mask::FrameMap& map = m_maskRenderer.frame();
  photon::mask::Component c;
  c.type = type == QLatin1String("radial")  ? photon::mask::Component::Radial
           : type == QLatin1String("color") ? photon::mask::Component::ColorRange
           : type == QLatin1String("luma")  ? photon::mask::Component::LumaRange
           : type == QLatin1String("subject") ? photon::mask::Component::Subject
           : type == QLatin1String("object")  ? photon::mask::Component::Object
                                            : photon::mask::Component::Linear;
  // Defaults placed on the visible frame (stored in source coordinates).
  if (!map.frameSize.isEmpty()) {
    c.p0 = map.toSource(QPointF(0.5, 0.35));
    c.p1 = map.toSource(QPointF(0.5, 0.65));
    c.center = map.toSource(QPointF(0.5, 0.5));
  }
  const QVariantMap g = sampleMaskGuide(QPointF(0.5, 0.5));
  if (!g.isEmpty()) {
    c.a = g.value(QStringLiteral("a")).toFloat();
    c.b = g.value(QStringLiteral("b")).toFloat();
    const float l = g.value(QStringLiteral("logLuma")).toFloat();
    c.lo = l - 1.0f;
    c.hi = l + 1.0f;
  }
  int added = -1;
  editMask(index, [&](QJsonObject& m) {
    QJsonArray comps = m.value(QStringLiteral("components")).toArray();
    comps.append(photon::mask::componentToJson(c));
    added = int(comps.size()) - 1;
    m[QStringLiteral("components")] = comps;
  }, componentLabel(type));
  return added;
}

bool RawEngine::addMaskObjectPoint(int index, int component,
                                   const QPointF& framePoint, bool positive) {
  if (index < 0 || index >= int(m_masks.size())) return false;
  QJsonArray comps =
      m_masks.at(index).toObject().value(QStringLiteral("components")).toArray();
  if (component < 0 || component >= comps.size()) return false;
  photon::mask::Component c = photon::mask::componentFromJson(comps.at(component).toObject());
  if (c.type != photon::mask::Component::Object) return false;
  const photon::mask::FrameMap& map = m_maskRenderer.frame();
  if (map.frameSize.isEmpty()) return false;
  const QPointF p = map.toSource(framePoint);
  if (p.x() < 0.0 || p.y() < 0.0 || p.x() > 1.0 || p.y() > 1.0) return false;
  c.points.push_back(p);
  c.labels.push_back(positive ? 1 : 0);
  comps.replace(component, photon::mask::componentToJson(c));
  editMask(index, [&](QJsonObject& m) { m[QStringLiteral("components")] = comps; },
           positive ? QStringLiteral("Object click") : QStringLiteral("Object exclusion"));
  return true;
}

void RawEngine::setMaskComponent(int index, int component,
                                 const QVariantMap& values) {
  if (index < 0 || index >= int(m_masks.size())) return;
  QJsonArray comps =
      m_masks.at(index).toObject().value(QStringLiteral("components")).toArray();
  if (component < 0 || component >= comps.size()) return;
  QJsonObject c = comps.at(component).toObject();
  for (auto it = values.cbegin(); it != values.cend(); ++it) {
    if (it.key() == QLatin1String("type")) continue;
    c[it.key()] = QJsonValue::fromVariant(it.value());
  }
  // Normalized through the model (clamps, drops unknown keys).
  c = photon::mask::componentToJson(photon::mask::componentFromJson(c));
  comps.replace(component, c);
  editMask(index, [&](QJsonObject& m) {
    m[QStringLiteral("components")] = comps;
  }, QString());
}

void RawEngine::commitMaskComponent(int index, int component) {
  if (index < 0 || index >= int(m_masks.size())) return;
  const QJsonArray comps =
      m_masks.at(index).toObject().value(QStringLiteral("components")).toArray();
  if (component < 0 || component >= comps.size()) return;
  m_pendingStepLabel = maskStepLabel(
      index, componentLabel(comps.at(component).toObject().value(QStringLiteral("type")).toString()));
  commitEdit();
}

void RawEngine::removeMaskComponent(int index, int component) {
  if (index < 0 || index >= int(m_masks.size())) return;
  QJsonArray comps =
      m_masks.at(index).toObject().value(QStringLiteral("components")).toArray();
  if (component < 0 || component >= comps.size()) return;
  const QString label =
      componentLabel(comps.at(component).toObject().value(QStringLiteral("type")).toString()) +
      QStringLiteral(" removed");
  comps.removeAt(component);
  editMask(index, [&](QJsonObject& m) {
    m[QStringLiteral("components")] = comps;
  }, label);
}

QVariantMap RawEngine::sampleMaskGuide(const QPointF& framePoint) const {
  QVariantMap out;
  if (!m_maskGuide || m_maskGuide->isEmpty()) return out;
  float g[3];
  m_maskGuide->sample(framePoint.x(), framePoint.y(), g);
  out[QStringLiteral("logLuma")] = g[0];
  out[QStringLiteral("a")] = g[1];
  out[QStringLiteral("b")] = g[2];
  return out;
}

void RawEngine::updateMaskFrame() {
  int w = 0;
  int h = 0;
  {
    // Busy: a load holds the source (and may be freeing it); its imageLoaded
    // runs this again.
    std::unique_lock<QMutex> locker(m_processorMutex, std::try_to_lock);
    if (locker.owns_lock() && activeRgbSource(w, h) && w > 0 && h > 0)
      m_maskSourceSize = QSize(w, h);
  }
  // The baked frame: geometry applied to the bake's source; otherwise the
  // source itself (no geometry, or crop mode showing the unbaked image).
  if (m_geometryBaked && !m_bakeSourceSize.isEmpty()) {
    QJsonObject g;
    g[QStringLiteral("orientationSteps")] = m_orientationSteps;
    g[QStringLiteral("flipHorizontal")] = m_flipHorizontal;
    g[QStringLiteral("flipVertical")] = m_flipVertical;
    g[QStringLiteral("straightenAngle")] = m_straightenAngle;
    g[QStringLiteral("cropRect")] = QJsonObject{
        {QStringLiteral("x"), m_cropRect.x()},
        {QStringLiteral("y"), m_cropRect.y()},
        {QStringLiteral("w"), m_cropRect.width()},
        {QStringLiteral("h"), m_cropRect.height()}};
    m_maskRenderer.setFrame(photon::mask::frameMap(m_bakeSourceSize, g));
    m_guideStale = true;
  } else if (!m_maskSourceSize.isEmpty()) {
    m_guideStale = true;
    m_maskRenderer.setFrame(
        photon::mask::frameMap(m_maskSourceSize, QJsonObject(), false));
  } else {
    return;
  }
  emit maskFrameChanged();
  if (m_guideWatcher.isRunning()) m_guidePending = true;
  ensureMaskGuide();
}

QVariantList RawEngine::masks() const {
  QVariantList out;
  for (const QJsonValue& v : m_masks) {
    const QJsonObject m = v.toObject();
    QVariantMap row;
    row[QStringLiteral("id")] = m.value(QStringLiteral("id")).toString();
    row[QStringLiteral("name")] = m.value(QStringLiteral("name")).toString();
    row[QStringLiteral("visible")] =
        m.value(QStringLiteral("visible")).toBool(true);
    row[QStringLiteral("invert")] =
        m.value(QStringLiteral("invert")).toBool(false);
    row[QStringLiteral("strokes")] =
        m.value(QStringLiteral("strokes")).toArray().size();
    row[QStringLiteral("edgeAware")] =
        m.value(QStringLiteral("edgeAware")).toBool(false);
    QVariantList components;
    for (const QJsonValue& c : m.value(QStringLiteral("components")).toArray())
      components.append(photon::mask::componentToJson(
                            photon::mask::componentFromJson(c.toObject()))
                            .toVariantMap());
    row[QStringLiteral("components")] = components;
    row[QStringLiteral("adjust")] = photon::mask::adjustToJson(
        photon::mask::adjustFromJson(m.value(QStringLiteral("adjust")).toObject()))
                                        .toVariantMap();
    out.append(row);
  }
  return out;
}

void RawEngine::setSelectedMask(int index) {
  if (index < -1 || index >= int(m_masks.size())) return;
  if (index == m_selectedMask) return;
  m_selectedMask = index;
  emit selectedMaskChanged();
  m_maskRenderer.setOverlayMask(m_maskOverlay ? m_selectedMask : -1);
}

void RawEngine::setMaskOverlay(bool shown) {
  if (shown == m_maskOverlay) return;
  m_maskOverlay = shown;
  m_maskRenderer.setOverlayMask(m_maskOverlay ? m_selectedMask : -1);
}

int RawEngine::addMask() {
  if (m_source.isEmpty()) return -1;
  m_masks.append(newMaskObject());
  m_selectedMask = int(m_masks.size()) - 1;
  emit selectedMaskChanged();
  masksEdited(false);
  m_pendingStepLabel = maskStepLabel(m_selectedMask, QStringLiteral("New"));
  commitEdit();
  return m_selectedMask;
}

void RawEngine::deleteMask(int index) {
  if (index < 0 || index >= int(m_masks.size())) return;
  const QString label = maskStepLabel(index, QStringLiteral("Delete"));
  m_masks.removeAt(index);
  if (m_selectedMask >= int(m_masks.size()))
    m_selectedMask = int(m_masks.size()) - 1;
  emit selectedMaskChanged();
  masksEdited();
  m_pendingStepLabel = label;
  commitEdit();
}

bool RawEngine::removeLastMaskStroke(int index) {
  if (index < 0 || index >= int(m_masks.size()) || m_strokeMask >= 0) return false;
  QJsonObject mask = m_masks.at(index).toObject();
  QJsonArray strokes = mask.value(QStringLiteral("strokes")).toArray();
  if (strokes.isEmpty()) return false;
  strokes.removeLast();  // the pool entry stays: history steps still use it
  mask[QStringLiteral("strokes")] = strokes;
  m_masks.replace(index, mask);
  masksEdited();
  m_pendingStepLabel = maskStepLabel(index, QStringLiteral("Remove stroke"));
  commitEdit();
  return true;
}

int RawEngine::duplicateMask(int index) {
  if (index < 0 || index >= int(m_masks.size())) return -1;
  const QJsonObject original = m_masks.at(index).toObject();
  QJsonObject copy = newMaskObject();  // a free id
  const QString id = copy.value(QStringLiteral("id")).toString();
  copy = original;
  copy[QStringLiteral("id")] = id;
  copy[QStringLiteral("name")] =
      original.value(QStringLiteral("name")).toString() + QStringLiteral(" copy");
  m_masks.insert(index + 1, copy);  // strokes are shared pool ids (immutable)
  m_selectedMask = index + 1;
  emit selectedMaskChanged();
  masksEdited();
  m_pendingStepLabel = maskStepLabel(index + 1, QStringLiteral("Duplicate"));
  commitEdit();
  return m_selectedMask;
}

void RawEngine::renameMask(int index, const QString& name) {
  const QString trimmed = name.trimmed();
  if (index < 0 || index >= int(m_masks.size()) || trimmed.isEmpty()) return;
  QJsonObject mask = m_masks.at(index).toObject();
  if (mask.value(QStringLiteral("name")).toString() == trimmed) return;
  mask[QStringLiteral("name")] = trimmed;
  m_masks.replace(index, mask);
  emit masksChanged();
  m_pendingStepLabel = maskStepLabel(index, QStringLiteral("Rename"));
  commitEdit();
}

void RawEngine::setMaskVisible(int index, bool visible) {
  if (index < 0 || index >= int(m_masks.size())) return;
  QJsonObject mask = m_masks.at(index).toObject();
  if (mask.value(QStringLiteral("visible")).toBool(true) == visible) return;
  mask[QStringLiteral("visible")] = visible;
  m_masks.replace(index, mask);
  masksEdited();
  m_pendingStepLabel =
      maskStepLabel(index, visible ? QStringLiteral("Show") : QStringLiteral("Hide"));
  commitEdit();
}

void RawEngine::setMaskInvert(int index, bool invert) {
  if (index < 0 || index >= int(m_masks.size())) return;
  QJsonObject mask = m_masks.at(index).toObject();
  if (mask.value(QStringLiteral("invert")).toBool(false) == invert) return;
  mask[QStringLiteral("invert")] = invert;
  m_masks.replace(index, mask);
  masksEdited();
  m_pendingStepLabel = maskStepLabel(index, QStringLiteral("Invert"));
  commitEdit();
}

void RawEngine::setMaskAdjust(int index, const QString& key, double value) {
  if (index < 0 || index >= int(m_masks.size()) || !isMaskAdjustKey(key))
    return;
  QJsonObject mask = m_masks.at(index).toObject();
  QJsonObject adjust = mask.value(QStringLiteral("adjust")).toObject();
  if (adjust.value(key).toDouble() == value) return;
  adjust[key] = value;
  mask[QStringLiteral("adjust")] = adjust;
  m_masks.replace(index, mask);
  masksEdited();
}

void RawEngine::commitMaskAdjust(int index, const QString& key) {
  if (index < 0 || index >= int(m_masks.size())) return;
  m_pendingStepLabel = maskStepLabel(index, maskAdjustLabel(key));
  commitEdit();
}

void RawEngine::resetMaskAdjust(int index) {
  if (index < 0 || index >= int(m_masks.size())) return;
  QJsonObject mask = m_masks.at(index).toObject();
  mask[QStringLiteral("adjust")] = photon::mask::adjustToJson({});
  m_masks.replace(index, mask);
  masksEdited();
  m_pendingStepLabel = maskStepLabel(index, QStringLiteral("Reset"));
  commitEdit();
}

double RawEngine::maskRadiusInFrame(double radius) const {
  const photon::mask::FrameMap& map =
      const_cast<RawEngine*>(this)->m_maskRenderer.frame();
  if (map.frameSize.width() <= 0.0) return 0.0;
  return map.radiusPixels(float(radius)) / map.frameSize.width();
}

bool RawEngine::beginMaskStroke(const QPointF& framePoint, float radius,
                                float feather, float flow, bool erase,
                                float pressure) {
  if (m_source.isEmpty() || !m_isLoaded) return false;
  if (m_maskRenderer.frame().frameSize.isEmpty()) return false;
  if (m_selectedMask < 0 || m_selectedMask >= int(m_masks.size())) {
    if (erase) return false;  // nothing to erase from
    // The first stroke creates the mask (one history step with the stroke).
    m_masks.append(newMaskObject());
    m_selectedMask = int(m_masks.size()) - 1;
    emit selectedMaskChanged();
    masksEdited(false);
  }
  m_stroke = photon::mask::Stroke{};
  m_stroke.erase = erase;
  m_stroke.radius = std::max(radius, 1e-4f);
  m_stroke.feather = std::clamp(feather, 0.0f, 1.0f);
  m_stroke.flow = std::clamp(flow, 0.0f, 1.0f);
  m_strokeMask = m_selectedMask;
  m_maskRenderer.setOverlayMask(m_selectedMask);
  m_maskRenderer.beginStroke(m_strokeMask, m_stroke);
  addMaskStrokePoint(framePoint, pressure);
  return true;
}

void RawEngine::addMaskStrokePoint(const QPointF& framePoint, float pressure) {
  pressure = std::clamp(pressure, 0.0f, 1.0f);
  if (m_strokeMask < 0) return;
  const QPointF p = m_maskRenderer.frame().toSource(framePoint);
  if (!m_stroke.points.empty()) {
    // Skip points closer than a tenth of the radius (source pixels).
    const QSizeF s = m_maskRenderer.frame().sourceSize;
    const QPointF& last = m_stroke.points.back();
    const double dx = (p.x() - last.x()) * s.width();
    const double dy = (p.y() - last.y()) * s.height();
    const double minStep =
        0.1 * m_maskRenderer.frame().radiusPixels(m_stroke.radius);
    if (dx * dx + dy * dy < minStep * minStep) return;
  }
  m_stroke.points.push_back(p);
  m_stroke.pressure.push_back(pressure);
  m_maskRenderer.addStrokePoint(p, pressure);
}

void RawEngine::endMaskStroke() {
  if (m_strokeMask < 0) return;
  const int index = m_strokeMask;
  m_strokeMask = -1;
  m_maskRenderer.endStroke();
  if (index >= int(m_masks.size()) || m_stroke.points.empty()) {
    masksEdited();
    return;
  }
  // Simplify in source pixels (normalized x and y have different scales).
  const QSizeF s = m_maskRenderer.frame().sourceSize;
  std::vector<QPointF> px;
  px.reserve(m_stroke.points.size());
  for (const QPointF& p : m_stroke.points)
    px.emplace_back(p.x() * s.width(), p.y() * s.height());
  std::vector<size_t> kept = photon::mask::simplifyIndices(
      px, 0.05 * m_maskRenderer.frame().radiusPixels(m_stroke.radius));
  // Pressure is kept only if the stroke used it (a mouse sends 1), with the
  // points where it changes by more than 0.05.
  bool usedPressure = false;
  float minPressure = 1.0f;
  for (float p : m_stroke.pressure) {
    usedPressure = usedPressure || p < 0.999f;
    minPressure = std::min(minPressure, p);
  }
  LogManager::instance()->log(
      QString("[ RawEngine.cpp ] - endMaskStroke: %1 points, min pressure %2")
          .arg(m_stroke.points.size())
          .arg(minPressure, 0, 'f', 3),
      PHOTON_DEBUG);
  if (usedPressure) {
    std::vector<bool> keep(m_stroke.points.size(), false);
    for (size_t i : kept) keep[i] = true;
    float last = m_stroke.pressure.front();
    for (size_t i = 1; i < m_stroke.pressure.size(); ++i) {
      if (std::abs(m_stroke.pressure[i] - last) > 0.05f) {
        keep[i] = true;
        last = m_stroke.pressure[i];
      }
    }
    kept.clear();
    for (size_t i = 0; i < keep.size(); ++i)
      if (keep[i]) kept.push_back(i);
  }
  std::vector<QPointF> points;
  std::vector<float> pressure;
  for (size_t i : kept) {
    points.push_back(m_stroke.points[i]);
    if (usedPressure) pressure.push_back(m_stroke.pressure[i]);
  }
  m_stroke.points = std::move(points);
  m_stroke.pressure = std::move(pressure);

  const QString id = nextStrokeId();
  m_strokePool.insert(id, photon::mask::strokeToJson(m_stroke));
  QJsonObject mask = m_masks.at(index).toObject();
  QJsonArray strokes = mask.value(QStringLiteral("strokes")).toArray();
  strokes.append(id);
  mask[QStringLiteral("strokes")] = strokes;
  m_masks.replace(index, mask);
  masksEdited();
  m_pendingStepLabel = maskStepLabel(
      index, m_stroke.erase ? QStringLiteral("Erase") : QStringLiteral("Brush"));
  commitEdit();
}

// --- Spot removal ---------------------------------------------------------------

QVariantList RawEngine::spots() const {
  QVariantList out;
  for (const QJsonValue& v : m_spots) out.append(v.toObject().toVariantMap());
  return out;
}

void RawEngine::setSelectedSpot(int index) {
  if (index < -1 || index >= int(m_spots.size())) index = -1;
  if (index == m_selectedSpot) return;
  m_selectedSpot = index;
  emit selectedSpotChanged();
}

QString RawEngine::nextSpotId() const {
  QSet<QString> ids;
  for (const QJsonValue& v : m_spots) ids.insert(v.toObject().value(QStringLiteral("id")).toString());
  int n = 1;
  while (ids.contains(QStringLiteral("p%1").arg(n))) ++n;
  return QStringLiteral("p%1").arg(n);
}

void RawEngine::setSpotsFromJson(const QJsonArray& spots) {
  // Normalized through the model (pasted or older states).
  QJsonArray out;
  for (const photon::spot::Spot& sp : photon::spot::parseSpots(spots))
    out.append(photon::spot::spotToJson(sp));
  if (out == m_spots) return;
  const bool bakeChange = m_spots.isEmpty() != out.isEmpty() || out != m_spots;
  m_spots = out;
  if (m_selectedSpot >= int(m_spots.size())) {
    m_selectedSpot = int(m_spots.size()) - 1;
    emit selectedSpotChanged();
  }
  emit spotsChanged();
  if (bakeChange) refreshBake();
}

void RawEngine::spotsEdited(const QString& stepLabel) {
  emit spotsChanged();
  refreshBake();
  if (!stepLabel.isEmpty()) {
    m_pendingStepLabel = stepLabel;
    commitEdit();
  }
}

int RawEngine::addSpot(const QVariantList& points, double radius, const QString& mode,
                      double feather, double opacity) {
  if (points.isEmpty() || points.size() % 2 != 0) return -1;
  photon::spot::Spot sp;
  sp.id = nextSpotId();
  sp.mode = mode == QLatin1String("clone")  ? photon::spot::Spot::Clone
            : mode == QLatin1String("fill") ? photon::spot::Spot::Fill
                                            : photon::spot::Spot::Heal;
  sp.radius = float(std::clamp(radius, 1e-4, 0.5));
  sp.feather = float(std::clamp(feather, 0.0, 1.0));
  sp.opacity = float(std::clamp(opacity, 0.0, 1.0));
  for (qsizetype i = 0; i + 1 < points.size(); i += 2)
    sp.points.emplace_back(std::clamp(points[i].toDouble(), 0.0, 1.0),
                           std::clamp(points[i + 1].toDouble(), 0.0, 1.0));
  // A painted spot keeps every few points (the target is a stroke).
  if (sp.points.size() > 2) {
    std::vector<QPointF> kept = {sp.points.front()};
    for (size_t i = 1; i + 1 < sp.points.size(); ++i)
      if (std::hypot(sp.points[i].x() - kept.back().x(),
                     sp.points[i].y() - kept.back().y()) > sp.radius * 0.25)
        kept.push_back(sp.points[i]);
    kept.push_back(sp.points.back());
    sp.points = kept;
  }
  m_spots.append(photon::spot::spotToJson(sp));
  m_selectedSpot = int(m_spots.size()) - 1;
  emit selectedSpotChanged();
  spotsEdited(QStringLiteral("Spot removal: add"));
  LogManager::instance()->log(
      QStringLiteral("[ RawEngine.cpp ] - addSpot: %1 (%2, %3 points)")
          .arg(sp.id, mode)
          .arg(sp.points.size()),
      PHOTON_DEBUG);
  return m_selectedSpot;
}

void RawEngine::storeSpotSources(const std::vector<std::pair<QString, QPointF>>& sources) {
  auto patch = [&](QJsonArray& arr) {
    bool changed = false;
    for (qsizetype i = 0; i < arr.size(); ++i) {
      QJsonObject o = arr[i].toObject();
      if (o.contains(QStringLiteral("dx"))) continue;
      for (const auto& [id, off] : sources)
        if (o.value(QStringLiteral("id")).toString() == id) {
          photon::spot::Spot sp = photon::spot::spotFromJson(o);
          sp.offset = off;
          sp.hasSource = true;
          arr.replace(i, photon::spot::spotToJson(sp));
          changed = true;
        }
    }
    return changed;
  };
  if (!patch(m_spots)) return;
  if (m_editIndex >= 0 && m_editIndex < int(m_editStack.size())) {
    QVariantMap state = m_editStack[m_editIndex].toMap();
    QJsonArray arr = QJsonArray::fromVariantList(state.value(QStringLiteral("spots")).toList());
    if (patch(arr)) {
      state[QStringLiteral("spots")] = arr.toVariantList();
      m_editStack[m_editIndex] = state;
      persistEditStack();
    }
  }
  emit spotsChanged();
}

void RawEngine::moveSpot(int index, double dx, double dy, bool commit) {
  if (index < 0 || index >= int(m_spots.size())) return;
  photon::spot::Spot sp = photon::spot::spotFromJson(m_spots[index].toObject());
  if (dx != 0.0 || dy != 0.0) {
    for (QPointF& p : sp.points) p += QPointF(dx, dy);
    // A moved target with an automatic source searches again.
    if (sp.autoSource) sp.hasSource = false;
    m_spots.replace(index, photon::spot::spotToJson(sp));
    emit spotsChanged();
  }
  if (commit) spotsEdited(QStringLiteral("Spot removal: move"));
}

void RawEngine::setSpotSource(int index, double sx, double sy, bool commit) {
  if (index < 0 || index >= int(m_spots.size())) return;
  photon::spot::Spot sp = photon::spot::spotFromJson(m_spots[index].toObject());
  if (!sp.points.empty() && sx >= 0.0) {
    sp.offset = QPointF(sx, sy) - sp.points.front();
    sp.hasSource = true;
    sp.autoSource = false;
    m_spots.replace(index, photon::spot::spotToJson(sp));
    emit spotsChanged();
  }
  if (commit) spotsEdited(QStringLiteral("Spot removal: source"));
}

void RawEngine::setSpotParam(int index, const QString& key, double value, bool commit) {
  if (index < 0 || index >= int(m_spots.size())) return;
  photon::spot::Spot sp = photon::spot::spotFromJson(m_spots[index].toObject());
  if (key == QLatin1String("radius")) sp.radius = float(std::clamp(value, 1e-4, 0.5));
  else if (key == QLatin1String("feather")) sp.feather = float(std::clamp(value, 0.0, 1.0));
  else if (key == QLatin1String("opacity")) sp.opacity = float(std::clamp(value, 0.0, 1.0));
  else return;
  m_spots.replace(index, photon::spot::spotToJson(sp));
  emit spotsChanged();
  if (commit) spotsEdited(QStringLiteral("Spot removal: ") + key);
}

void RawEngine::setSpotMode(int index, const QString& mode) {
  if (index < 0 || index >= int(m_spots.size())) return;
  QJsonObject o = m_spots[index].toObject();
  photon::spot::Spot sp = photon::spot::spotFromJson(o);
  sp.mode = mode == QLatin1String("clone")  ? photon::spot::Spot::Clone
            : mode == QLatin1String("fill") ? photon::spot::Spot::Fill
                                            : photon::spot::Spot::Heal;
  m_spots.replace(index, photon::spot::spotToJson(sp));
  spotsEdited(QStringLiteral("Spot removal: ") + mode);
}

void RawEngine::nextSpotSource(int index) {
  if (index < 0 || index >= int(m_spots.size())) return;
  std::shared_ptr<const photon::mask::Guide> guide;
  QSize size;
  {
    QMutexLocker g(&m_spotGuideMutex);
    guide = m_spotGuide;
    size = m_spotGuideSize;
  }
  if (!guide) return;
  const std::vector<photon::spot::Spot> all = photon::spot::parseSpots(m_spots);
  photon::spot::Spot sp = photon::spot::spotFromJson(m_spots[index].toObject());
  std::vector<photon::spot::Spot> others;
  for (const photon::spot::Spot& o : all)
    if (o.id != sp.id) others.push_back(o);
  const std::vector<QPointF> found = photon::spot::findSources(*guide, size, sp, others, 8);
  if (found.empty()) return;
  // The candidate after the current one (the nearest to it, then the next).
  size_t current = 0;
  double best = 1e30;
  for (size_t i = 0; i < found.size(); ++i) {
    const double d = std::hypot(found[i].x() - sp.offset.x(), found[i].y() - sp.offset.y());
    if (d < best) {
      best = d;
      current = i;
    }
  }
  sp.offset = found[(current + 1) % found.size()];
  sp.hasSource = true;
  sp.autoSource = true;
  m_spots.replace(index, photon::spot::spotToJson(sp));
  spotsEdited(QStringLiteral("Spot removal: next source"));
}

void RawEngine::removeSpot(int index) {
  if (index < 0 || index >= int(m_spots.size())) return;
  m_spots.removeAt(index);
  if (m_selectedSpot >= int(m_spots.size())) m_selectedSpot = int(m_spots.size()) - 1;
  emit selectedSpotChanged();
  spotsEdited(QStringLiteral("Spot removal: delete"));
}

void RawEngine::clearSpots() {
  if (m_spots.isEmpty()) return;
  m_spots = QJsonArray();
  m_selectedSpot = -1;
  emit selectedSpotChanged();
  spotsEdited(QStringLiteral("Spot removal: clear"));
}
