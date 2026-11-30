#pragma once

#include <algorithm>
#include <cmath>

// Kelvin white balance for RAW photos. The camera's as-shot white balance
// stays the neutral starting point: slider temperatures are converted to
// multipliers relative to it, so the default rendering (and every legacy edit
// near 0) is unchanged. Pure math (no Qt) for unit tests.
namespace photon {
namespace whitebalance {

// RAW temperature slider range (Reference-like).
constexpr float kMinKelvin = 2000.0f;
constexpr float kMaxKelvin = 50000.0f;

// Planckian locus (CIE 1931) approximation, Kang et al. 2002. The published
// fit covers 1667-25000 K; its high-temperature branch is a cubic in 1/T that
// converges to the locus limit (x -> 0.2404), so it extends smoothly to
// 50000 K (the remaining change above 25000 K is small).
inline void planckianXy(float kelvin, float& outX, float& outY) {
  const float t = std::clamp(kelvin, 1667.0f, kMaxKelvin);
  const float t2 = t * t;
  const float t3 = t2 * t;
  float x;
  if (t <= 4000.0f) {
    x = -0.2661239e9f / t3 - 0.2343589e6f / t2 + 0.8776956e3f / t + 0.179910f;
  } else {
    x = -3.0258469e9f / t3 + 2.1070379e6f / t2 + 0.2226347e3f / t + 0.240390f;
  }
  float y;
  if (t <= 2222.0f) {
    y = -1.1063814f * x * x * x - 1.34811020f * x * x + 2.18555832f * x -
        0.20219683f;
  } else if (t <= 4000.0f) {
    y = -0.9549476f * x * x * x - 1.37418593f * x * x + 2.09137015f * x -
        0.16748867f;
  } else {
    y = 3.0817580f * x * x * x - 5.87338670f * x * x + 3.75112997f * x -
        0.37001483f;
  }
  outX = x;
  outY = std::max(y, 1e-4f);
}

// Linear sRGB of a blackbody radiator at `kelvin`, normalised to green = 1.
inline void planckianLinearRgb(float kelvin, float rgb[3]) {
  float x = 0.0f;
  float y = 1.0f;
  planckianXy(kelvin, x, y);
  const float X = x / y;
  const float Y = 1.0f;
  const float Z = (1.0f - x - y) / y;
  const float r = 3.2404542f * X - 1.5371385f * Y - 0.4985314f * Z;
  const float g = -0.9692660f * X + 1.8760108f * Y + 0.0415560f * Z;
  const float b = 0.0556434f * X - 0.2040259f * Y + 1.0572252f * Z;
  const float gg = std::max(g, 1e-4f);
  rgb[0] = std::max(r / gg, 1e-4f);
  rgb[1] = 1.0f;
  rgb[2] = std::max(b / gg, 1e-4f);
}

// White-balance multipliers (green = 1) that neutralize a scene lit at
// `targetKelvin`, relative to the camera's as-shot `referenceKelvin`.
// Higher target temperatures render warmer, like the Reference slider.
inline void relativeGains(float targetKelvin, float referenceKelvin,
                          float gains[3]) {
  float target[3];
  float reference[3];
  planckianLinearRgb(std::clamp(targetKelvin, kMinKelvin, kMaxKelvin), target);
  planckianLinearRgb(std::clamp(referenceKelvin, kMinKelvin, kMaxKelvin),
                     reference);
  gains[0] = reference[0] / target[0];
  gains[1] = 1.0f;
  gains[2] = reference[2] / target[2];
}

// The anchor is the camera's as-shot temperature (asShotKelvinFromXy of the
// as-shot white, photon::raw::asShotKelvin), so the slider opens at the
// temperature the camera chose and the default rendering is the camera's.
// 5500 K is the fallback when a file has no usable white-balance data, the
// anchor for rendered files, and the anchor older edits were saved against
// (the "temperatureKelvin" key; see legacyToAnchored).
constexpr float kNeutralKelvin = 5500.0f;


// The develop pipeline's white balance (RawViewport.frag apply_white_balance
// × wbGain, ImageDeveloper, the histogram): linear working RGB times
//   temperature (rendered files only, t = slider / 100):
//     (1 + 0.2 t, 1 + 0.05 t, 1 - 0.2 t)
//   tint (n = slider / 100): (1 + 0.25 n, 1 - 0.25 n, 1 + 0.25 n)
//   Kelvin gains (RAW only): relativeGains(kelvin, reference).
inline void tintMultipliers(float tint, float out[3]) {
  const float n = tint / 100.0f;
  out[0] = 1.0f + n * 0.25f;
  out[1] = 1.0f - n * 0.25f;
  out[2] = 1.0f + n * 0.25f;
}

inline void temperatureMultipliers(float temperature, float out[3]) {
  const float t = temperature / 100.0f;
  out[0] = 1.0f + t * 0.2f;
  out[1] = 1.0f + t * 0.05f;
  out[2] = 1.0f - t * 0.2f;
}

// White-balance picker: the slider values that make `linear` (the picked
// colour in linear working RGB, before white balance) neutral. RAW photos
// solve Kelvin + tint, rendered files the relative temperature + tint.
// Values are rounded like the sliders (10 K, whole steps) and clamped to
// their ranges; `clamped` tells when the colour could not be fully
// neutralized within them.
struct NeutralResult {
  bool valid = false;
  bool clamped = false;
  float kelvin = kNeutralKelvin;  // RAW
  float temperature = 0.0f;       // rendered files, -100..100
  float tint = 0.0f;              // -100..100
};

inline NeutralResult solveNeutral(const float linear[3], bool kelvinMode,
                                  float referenceKelvin) {
  NeutralResult result;
  constexpr float kMinValue = 1e-5f;
  if (!(linear[0] > kMinValue && linear[1] > kMinValue &&
        linear[2] > kMinValue))
    return result;

  // For a given temperature, the tint that best balances red and blue
  // against green has a closed form in log space: with
  //   lr = log(R/G), lb = log(B/G) after the temperature, and
  //   s  = log((1 + n/4) / (1 - n/4)) (the tint's effect on R/G and B/G),
  // minimizing (lr + s)^2 + (lb + s)^2 gives s = -(lr + lb) / 2, n = 4 tanh(s/2).
  const auto evaluate = [&](const float mul[3], float& tintOut) {
    const float lr = std::log((linear[0] * mul[0]) / (linear[1] * mul[1]));
    const float lb = std::log((linear[2] * mul[2]) / (linear[1] * mul[1]));
    const float s = -(lr + lb) * 0.5f;
    const float n = std::clamp(4.0f * std::tanh(s * 0.5f), -1.0f, 1.0f);
    const float sn = std::log((1.0f + 0.25f * n) / (1.0f - 0.25f * n));
    tintOut = n * 100.0f;
    return (lr + sn) * (lr + sn) + (lb + sn) * (lb + sn);
  };

  float bestErr = 1e30f, bestTint = 0.0f, bestParam = 0.0f;
  const auto scan = [&](float lo, float hi, int steps, bool logScale) {
    for (int i = 0; i <= steps; ++i) {
      const float f = float(i) / float(steps);
      const float p = logScale ? lo * std::pow(hi / lo, f) : lo + (hi - lo) * f;
      float mul[3];
      if (kelvinMode) {
        relativeGains(p, referenceKelvin, mul);
      } else {
        temperatureMultipliers(p, mul);
      }
      float tint = 0.0f;
      const float err = evaluate(mul, tint);
      if (err < bestErr) {
        bestErr = err;
        bestTint = tint;
        bestParam = p;
      }
    }
  };

  if (kelvinMode) {
    scan(kMinKelvin, kMaxKelvin, 2000, true);
    // Refine around the best coarse step (~0.16 % apart).
    const float step = std::pow(kMaxKelvin / kMinKelvin, 1.0f / 2000.0f);
    scan(std::max(kMinKelvin, bestParam / step),
         std::min(kMaxKelvin, bestParam * step), 200, true);
    result.kelvin = std::clamp(std::round(bestParam / 10.0f) * 10.0f,
                               kMinKelvin, kMaxKelvin);
  } else {
    scan(-100.0f, 100.0f, 2000, false);
    result.temperature = std::clamp(std::round(bestParam), -100.0f, 100.0f);
  }
  result.tint = std::clamp(std::round(bestTint), -100.0f, 100.0f);
  // Unbalanced beyond ~1 % per channel ratio: a slider hit its end.
  result.clamped = bestErr > 1e-4f;
  result.valid = true;
  return result;
}

// CIE 1960 UCS (u, v) of an xy chromaticity.
inline void xyToUv(float x, float y, float& u, float& v) {
  const float d = -2.0f * x + 12.0f * y + 3.0f;
  u = 4.0f * x / d;
  v = 6.0f * y / d;
}

// Correlated colour temperature of an xy white: the closest point of the
// Planckian locus in CIE 1960 uv (the CCT definition), within the slider
// range. `duv` (optional) gets the distance from the locus.
inline float kelvinFromXy(float x, float y, float* duv = nullptr) {
  float u = 0.0f, v = 0.0f;
  xyToUv(x, y, u, v);
  float best = kNeutralKelvin, bestD = 1e30f;
  const auto scan = [&](float lo, float hi, int steps) {
    for (int i = 0; i <= steps; ++i) {
      const float k = lo * std::pow(hi / lo, float(i) / float(steps));
      float px = 0.0f, py = 0.0f, pu = 0.0f, pv = 0.0f;
      planckianXy(k, px, py);
      xyToUv(px, py, pu, pv);
      const float d = (pu - u) * (pu - u) + (pv - v) * (pv - v);
      if (d < bestD) {
        bestD = d;
        best = k;
      }
    }
  };
  scan(kMinKelvin, kMaxKelvin, 2000);
  const float step = std::pow(kMaxKelvin / kMinKelvin, 1.0f / 2000.0f);
  scan(std::max(kMinKelvin, best / step), std::min(kMaxKelvin, best * step),
       200);
  if (duv) *duv = std::sqrt(bestD);
  return best;
}

// Older edits stored the slider temperature relative to the fixed 5500 K
// anchor. The camera-anchored temperature and tint that render the same:
// temperature alone cannot (the blackbody curve is not shift-invariant), so
// the tint takes up the rest, exactly unless a slider reaches its end.
struct AnchoredWhiteBalance {
  float kelvin = kNeutralKelvin;
  float tint = 0.0f;
};

inline AnchoredWhiteBalance legacyToAnchored(float legacyKelvin,
                                             float legacyTint,
                                             float anchorKelvin) {
  float legacy[3], tm[3];
  relativeGains(legacyKelvin, kNeutralKelvin, legacy);
  tintMultipliers(legacyTint, tm);
  // The legacy multipliers' colour (log R/G, log B/G).
  const float tr = std::log((legacy[0] * tm[0]) / (legacy[1] * tm[1]));
  const float tb = std::log((legacy[2] * tm[2]) / (legacy[1] * tm[1]));
  AnchoredWhiteBalance best;
  float bestErr = 1e30f;
  const auto scan = [&](float lo, float hi, int steps) {
    for (int i = 0; i <= steps; ++i) {
      const float k = lo * std::pow(hi / lo, float(i) / float(steps));
      float g[3];
      relativeGains(k, anchorKelvin, g);
      const float dr = tr - std::log(g[0] / g[1]);
      const float db = tb - std::log(g[2] / g[1]);
      // The tint adds s = log((1 + n/4) / (1 - n/4)) to both ratios.
      const float s = (dr + db) * 0.5f;
      const float n = std::clamp(4.0f * std::tanh(s * 0.5f), -1.0f, 1.0f);
      const float sn = std::log((1.0f + 0.25f * n) / (1.0f - 0.25f * n));
      const float err = (dr - sn) * (dr - sn) + (db - sn) * (db - sn);
      if (err < bestErr) {
        bestErr = err;
        best.kelvin = k;
        best.tint = n * 100.0f;
      }
    }
  };
  scan(kMinKelvin, kMaxKelvin, 2000);
  const float step = std::pow(kMaxKelvin / kMinKelvin, 1.0f / 2000.0f);
  scan(std::max(kMinKelvin, best.kelvin / step),
       std::min(kMaxKelvin, best.kelvin * step), 200);
  best.kelvin = std::clamp(std::round(best.kelvin / 10.0f) * 10.0f, kMinKelvin,
                           kMaxKelvin);
  best.tint = std::clamp(std::round(best.tint), -100.0f, 100.0f);
  return best;
}

}  // namespace whitebalance
}  // namespace photon
