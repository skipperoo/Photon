#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(binding = 1) uniform sampler2D source;
layout(binding = 2) uniform sampler2D toneLUT;
layout(binding = 3) uniform sampler2D photon001Delta;
layout(binding = 4) uniform sampler2D colorBlurFine;
layout(binding = 5) uniform sampler2D colorBlurCoarse;
layout(binding = 6) uniform sampler2D maskBase;
layout(binding = 7) uniform sampler2D maskDetail;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float exposure;
    float contrast;
    float highlights;
    float shadows;
    float whites;
    float sceneWhite;
    float blacks;
    float adaptation;
    float vibrance;
    float saturation;
    float temperature;
    float tint;
    vec3 wbGain;
    float profileIndex;
    float bwMixRed;
    float bwMixOrange;
    float bwMixYellow;
    float bwMixGreen;
    float bwMixAqua;
    float bwMixBlue;
    float bwMixPurple;
    float bwMixMagenta;
    float grainAmount;
    float grainSize;
    float grainRoughness;
    float vignetteAmount;
    float vignetteMidpoint;
    float vignetteRoundness;
    float vignetteFeather;
    vec4 imageRect; 
    vec2 viewportSize;
    vec4 backgroundColor;
    vec2 sourceSize;
    float isPreview;
    float clarity;
    float dehaze;
    float structure;
    float centre;
    float sharpness;
    
    // HSL Panel (24 floats)
    float hslRedHue; float hslRedSaturation; float hslRedLuminance;
    float hslOrangeHue; float hslOrangeSaturation; float hslOrangeLuminance;
    float hslYellowHue; float hslYellowSaturation; float hslYellowLuminance;
    float hslGreenHue; float hslGreenSaturation; float hslGreenLuminance;
    float hslAquaHue; float hslAquaSaturation; float hslAquaLuminance;
    float hslBlueHue; float hslBlueSaturation; float hslBlueLuminance;
    float hslPurpleHue; float hslPurpleSaturation; float hslPurpleLuminance;
    float hslMagentaHue; float hslMagentaSaturation; float hslMagentaLuminance;

    // Color Grading (11 floats)
    float cgShadowsHue; float cgShadowsSaturation; float cgShadowsLuminance;
    float cgMidtonesHue; float cgMidtonesSaturation; float cgMidtonesLuminance;
    float cgHighlightsHue; float cgHighlightsSaturation; float cgHighlightsLuminance;
    float cgBalance; float cgBlending;

    // Sharpening Mask
    float sharpenMask;
    float maskFeather;
    float focusDetect;
    float showSharpenMask;

    // Tone Curve
    float toneCurveActive;

    // Before/After bypass
    float showOriginal;
    float baseExposure;  // RAW base exposure (photon::raw::baseExposure)

    // Calibration (host-computed matrix rows + normalized shadows tint)
    vec3 calibRowR;
    vec3 calibRowG;
    vec3 calibRowB;
    float calibShadowsTint;

    // Before/after compare (0 = off, 1 = split wipe, 2 = side-by-side)
    float compareMode;
    float splitPos;

    // Lens profile correction (real-time, baked-image space)
    float lensActive;
    vec2 lensCenter;
    float lensHalfShort;
    float lensHalfDiag;
    float lensZoom;
    float lensAmountDist;
    float lensAmountCa;
    float lensAmountVig;
    float lensDistModel;
    float lensDistK0;
    float lensDistK1;
    float lensDistK2;
    float lensTcaModel;
    float lensTcaVR;
    float lensTcaCR;
    float lensTcaBR;
    float lensTcaVB;
    float lensTcaCB;
    float lensTcaBB;
    float lensVigActive;
    float lensVigK0;
    float lensVigK1;
    float lensVigK2;
    // Brush masks (MaskTexture levels 0 = whole frame, 1 = detail)
    float maskActive;
    float maskDetailActive;
    float maskPlanes;
    float maskDetailPlanes;
    vec2 maskGridSize;      // cells of one plane
    vec2 maskDetailGridSize;
    vec4 maskBaseRoi;
    vec4 maskDetailRoi;
    vec4 maskSlotsA;        // texture slot of mask channels 0-3 (-1: none)
    vec4 maskSlotsB;        // channels 4-7
    vec4 maskSlotsC;        // channels 8-11
    vec4 maskSlotsD;        // channels 12-15
    vec4 maskDetailSlotsA;
    vec4 maskDetailSlotsB;
    vec4 maskDetailSlotsC;
    vec4 maskDetailSlotsD;
    float maskOverlay;      // show the overlay channel
    vec4 maskOverlayColor;
    float visualizeSpots;   // Retouch: the high-pass view that shows dust
} ubuf;

// Brush masks: local slider deltas (photon::mask::Field, MaskTexture). Each
// level is an RGBA16F atlas of `planes` side by side covering `roi` (frame
// coordinates); a channel's slot is its index in the stored channels.
float mask_plane(sampler2D tex, vec4 roi, float planes, vec2 grid, vec2 uv, float slot) {
    vec2 size = vec2(max(grid.x, 1.0) * max(planes, 1.0), max(grid.y, 1.0));
    float w = max(grid.x, 1.0);
    vec2 g = (uv - roi.xy) / max(roi.zw, vec2(1e-6));
    float plane = floor(slot / 4.0);
    float x = clamp(g.x * w, 0.5, w - 0.5) + plane * w;
    float y = clamp(g.y * size.y, 0.5, size.y - 0.5);
    vec4 t = texture(tex, vec2(x, y) / size);
    float c = slot - plane * 4.0;
    return c < 0.5 ? t.x : (c < 1.5 ? t.y : (c < 2.5 ? t.z : t.w));
}

float mask_slot(vec4 a, vec4 b, vec4 c, vec4 d, int channel) {
    if (channel < 4) return a[channel];
    if (channel < 8) return b[channel - 4];
    if (channel < 12) return c[channel - 8];
    return d[channel - 12];
}

// The local delta of `channel` (photon::mask::Channel: 0 Exposure,
// 1 Contrast, 2 Saturation, 3-5 white-balance log gains, 6 Highlights,
// 7 Shadows, 8 Whites, 9 Blacks, 10 Clarity, 11 Dehaze, 12 Sharpness,
// 13 Overlay) at frame
// coordinates uv: the detail level where it covers uv, else the whole frame.
float mask_value(vec2 uv, int channel) {
    if (ubuf.maskActive < 0.5) return 0.0;
    if (ubuf.maskDetailActive > 0.5) {
        vec4 r = ubuf.maskDetailRoi;
        if (uv.x >= r.x && uv.y >= r.y && uv.x <= r.x + r.z && uv.y <= r.y + r.w) {
            float s = mask_slot(ubuf.maskDetailSlotsA, ubuf.maskDetailSlotsB, ubuf.maskDetailSlotsC, ubuf.maskDetailSlotsD, channel);
            return s < 0.0 ? 0.0 : mask_plane(maskDetail, r, ubuf.maskDetailPlanes, ubuf.maskDetailGridSize, uv, s);
        }
    }
    float s = mask_slot(ubuf.maskSlotsA, ubuf.maskSlotsB, ubuf.maskSlotsC, ubuf.maskSlotsD, channel);
    return s < 0.0 ? 0.0 : mask_plane(maskBase, ubuf.maskBaseRoi, ubuf.maskPlanes, ubuf.maskGridSize, uv, s);
}

vec3 mask_wb_gain(vec2 uv) {
    return exp(vec3(mask_value(uv, 3), mask_value(uv, 4), mask_value(uv, 5)));
}

// Working space: linear Rec.2020 (photon::colorspace, ColorSpace.h).
const vec3 LUMA_COEFF = vec3(0.2627002, 0.6779981, 0.0593017);
// Linear Rec.2020 -> linear sRGB, column-major.
const mat3 REC2020_TO_SRGB = mat3(1.6604910, -0.1245505, -0.0181508,
                                  -0.5876411, 1.1328999, -0.1005789,
                                  -0.0728499, -0.0083494, 1.1187297);

float get_luma(vec3 c) {
    return dot(c, LUMA_COEFF);
}

// photon::colorspace::toOutput (display sRGB): luminance-preserving gamut
// mapping of colours outside sRGB towards grey.
vec3 rec2020_to_srgb_gamut(vec3 c) {
    float y = dot(c, LUMA_COEFF);
    vec3 s = REC2020_TO_SRGB * c;
    float mn = min(s.r, min(s.g, s.b));
    if (mn < 0.0) {
        if (y <= 0.0) return vec3(0.0);
        s = vec3(y) + (s - vec3(y)) * (y / (y - mn));
    }
    return s;
}

// --- OKLab / OKLCh perceptual color space ---
// (OKLab of the working space: Ottosson's M1 composed with Rec.2020 -> sRGB)
vec3 linear_rgb_to_oklab(vec3 c) {
    vec3 lms = vec3(
        dot(c, vec3(0.6167558, 0.3601984, 0.0230458)),
        dot(c, vec3(0.2651331, 0.6358394, 0.0990276)),
        dot(c, vec3(0.1001026, 0.2039065, 0.6959908)));
    vec3 lms3 = sign(lms) * pow(abs(lms), vec3(1.0 / 3.0));
    return vec3(
        dot(lms3, vec3(0.2104542553, 0.7936177850, -0.0040720468)),
        dot(lms3, vec3(1.9779984951, -2.4285922050, 0.4505937099)),
        dot(lms3, vec3(0.0259040371, 0.7827717662, -0.8086757660)));
}

vec3 oklab_to_linear_rgb(vec3 lab) {
    vec3 lms = vec3(
        lab.x + 0.3963377774 * lab.y + 0.2158037573 * lab.z,
        lab.x - 0.1055613458 * lab.y - 0.0638541728 * lab.z,
        lab.x - 0.0894841775 * lab.y - 1.2914855480 * lab.z);
    vec3 lms3 = lms * lms * lms;
    return vec3(
        dot(lms3, vec3(2.1399067, -1.2463895, 0.1064828)),
        dot(lms3, vec3(-0.8847359, 2.1632310, -0.2784951)),
        dot(lms3, vec3(-0.0485738, -0.4545031, 1.5030769)));
}

// Convert OKLab to linear sRGB, reducing chroma along the hue ray when the
// lightness/hue combination falls outside the sRGB gamut. Prevents clipping
// banding and halos in shadow/highlight tones.
vec3 oklab_to_linear_rgb_gamut(vec3 lab) {
    vec3 rgb = oklab_to_linear_rgb(lab);
    float mn = min(rgb.r, min(rgb.g, rgb.b));
    float mx = max(rgb.r, max(rgb.g, rgb.b));
    if (mn >= 0.0 && mx <= 1.0) return rgb;

    float lo = 0.0;
    float hi = 1.0;
    for (int i = 0; i < 6; ++i) {
        float mid = 0.5 * (lo + hi);
        vec3 c = oklab_to_linear_rgb(vec3(lab.x, lab.y * mid, lab.z * mid));
        float cMn = min(c.r, min(c.g, c.b));
        float cMx = max(c.r, max(c.g, c.b));
        if (cMn >= 0.0 && cMx <= 1.0) lo = mid; else hi = mid;
    }
    return oklab_to_linear_rgb(vec3(lab.x, lab.y * lo, lab.z * lo));
}

vec3 srgb_to_linear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

vec3 linear_to_srgb(vec3 c) {
    vec3 c_clamped = clamp(c, 0.0, 1.0);
    return mix(c_clamped * 12.92, 1.055 * pow(c_clamped, vec3(1.0 / 2.4)) - 0.055, step(vec3(0.0031308), c_clamped));
}

// --- Scharr Edge Detection for Sharpening Mask ---
// Returns edge strength [0,1] at a single point.
float compute_edge_mask_raw(sampler2D tex, vec2 uv, vec2 texelSize, float maskAmount) {
    // Sample 3x3 neighborhood luminance
    float tl = get_luma(srgb_to_linear(texture(tex, uv + vec2(-1.0, -1.0) * texelSize).rgb));
    float tc = get_luma(srgb_to_linear(texture(tex, uv + vec2( 0.0, -1.0) * texelSize).rgb));
    float tr = get_luma(srgb_to_linear(texture(tex, uv + vec2( 1.0, -1.0) * texelSize).rgb));
    float ml = get_luma(srgb_to_linear(texture(tex, uv + vec2(-1.0,  0.0) * texelSize).rgb));
    float mr = get_luma(srgb_to_linear(texture(tex, uv + vec2( 1.0,  0.0) * texelSize).rgb));
    float bl = get_luma(srgb_to_linear(texture(tex, uv + vec2(-1.0,  1.0) * texelSize).rgb));
    float bc = get_luma(srgb_to_linear(texture(tex, uv + vec2( 0.0,  1.0) * texelSize).rgb));
    float br = get_luma(srgb_to_linear(texture(tex, uv + vec2( 1.0,  1.0) * texelSize).rgb));

    // Scharr operator (better rotational symmetry than Sobel)
    float gx = -3.0*tl + 3.0*tr - 10.0*ml + 10.0*mr - 3.0*bl + 3.0*br;
    float gy = -3.0*tl - 10.0*tc - 3.0*tr + 3.0*bl + 10.0*bc + 3.0*br;
    float gradient = sqrt(gx*gx + gy*gy);

    // Threshold scales with maskAmount: higher = tighter mask
    float threshold = maskAmount / 100.0 * 0.3;
    float gain = 4.0 + maskAmount / 100.0 * 12.0;
    float mask = clamp((gradient - threshold) * gain, 0.0, 1.0);

    // Smooth the mask slightly to avoid aliasing at mask boundaries
    return mask * mask * (3.0 - 2.0 * mask);
}

// Feathered edge mask: averages mask at center + 4 cardinal neighbors
float compute_edge_mask(sampler2D tex, vec2 uv, vec2 texelSize, float maskAmount, float feather) {
    if (maskAmount <= 0.0) return 1.0;

    float center = compute_edge_mask_raw(tex, uv, texelSize, maskAmount);
    if (feather <= 0.0) return center;

    // Sample at 4 cardinal offsets scaled by feather amount (1–6 texels)
    float r = 1.0 + feather / 100.0 * 5.0;
    float n = compute_edge_mask_raw(tex, uv + vec2(0.0, -r) * texelSize, texelSize, maskAmount);
    float s = compute_edge_mask_raw(tex, uv + vec2(0.0,  r) * texelSize, texelSize, maskAmount);
    float w = compute_edge_mask_raw(tex, uv + vec2(-r, 0.0) * texelSize, texelSize, maskAmount);
    float e = compute_edge_mask_raw(tex, uv + vec2( r, 0.0) * texelSize, texelSize, maskAmount);

    // Weighted average: center 40%, neighbors 15% each
    return center * 0.4 + (n + s + w + e) * 0.15;
}

// Focus detection via local luminance variance over a wide area.
// In-focus regions have high variance; bokeh/OOF regions have low variance.
float compute_focus_gate(sampler2D tex, vec2 uv, vec2 texelSize, float focusAmount) {
    if (focusAmount <= 0.0) return 1.0;

    // Sample luminance at 13 points in a wide sparse pattern (~12 texel radius)
    float r = 12.0;
    float sum = 0.0;
    float sumSq = 0.0;
    float L;

    // Center
    L = get_luma(srgb_to_linear(texture(tex, uv).rgb));
    sum += L; sumSq += L * L;
    // Cardinal directions at full radius
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2( r, 0.0) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(-r, 0.0) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(0.0,  r) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(0.0, -r) * texelSize).rgb));
    sum += L; sumSq += L * L;
    // Diagonals at 0.7 * radius
    float d = r * 0.7;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2( d,  d) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(-d, -d) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2( d, -d) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(-d,  d) * texelSize).rgb));
    sum += L; sumSq += L * L;
    // Inner ring at half radius for mid-frequency detail
    float h = r * 0.5;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2( h, 0.0) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(-h, 0.0) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(0.0,  h) * texelSize).rgb));
    sum += L; sumSq += L * L;
    L = get_luma(srgb_to_linear(texture(tex, uv + vec2(0.0, -h) * texelSize).rgb));
    sum += L; sumSq += L * L;

    // Variance = E[X^2] - E[X]^2
    float mean = sum / 13.0;
    float variance = max(sumSq / 13.0 - mean * mean, 0.0);
    // Standard deviation as focus measure
    float stddev = sqrt(variance);

    float t = focusAmount / 100.0;
    float strength = t * t;
    // Threshold: higher focusAmount demands higher local variance to pass
    float threshold = 0.005 + strength * 0.04;
    float gain = 6.0 + strength * 20.0;
    float gate = clamp((stddev - threshold) * gain, 0.0, 1.0);
    gate = gate * gate * (3.0 - 2.0 * gate);
    return mix(1.0, gate, strength);
}

vec3 apply_white_balance(vec3 color, float temp, float tnt) {
    vec3 temp_mult = vec3(1.0 + temp * 0.2, 1.0 + temp * 0.05, 1.0 - temp * 0.2);
    vec3 tint_mult = vec3(1.0 + tnt * 0.25, 1.0 - tnt * 0.25, 1.0 + tnt * 0.25);
    return color * temp_mult * tint_mult;
}

// --- Local Contrast, Clarity, Dehaze & Centre (Ported from RapidRAW) ---

vec3 apply_local_contrast(vec3 color_linear, vec3 blurred_linear, float amount, int mode) {
    if (amount == 0.0) return color_linear;

    // Doubling the action for Sharpening, Clarity and Structure
    float effective_amount = amount * 2.0;
    if (mode == 0) effective_amount = amount * 10.0; // 5x stronger sharpening

    float center_luma = get_luma(color_linear);
    float shadow_protection = smoothstep(0.0, 0.05, center_luma);
    float highlight_protection = 1.0 - smoothstep(0.85, 1.0, center_luma);
    float midtone_mask = shadow_protection * highlight_protection;
    
    if (midtone_mask < 0.001) return color_linear;

    float blurred_luma = get_luma(blurred_linear);
    float safe_center_luma = max(center_luma, 0.0001);
    float safe_blurred_luma = max(blurred_luma, 0.0001);

    vec3 final_color;
    if (effective_amount < 0.0) {
        vec3 blurred_projected = color_linear * (safe_blurred_luma / safe_center_luma);
        float blur_amt = -effective_amount;
        if (mode == 0) blur_amt *= 0.5; // Sharpening mode
        final_color = mix(color_linear, blurred_projected, blur_amt);
    } else {
        float log_ratio = log2(safe_center_luma / safe_blurred_luma);
        float adj_amount = effective_amount;
        if (mode == 0) { // Sharpening mode
            float edge_dampener = 1.0 - pow(clamp(abs(log_ratio) / 3.0, 0.0, 1.0), 0.5);
            adj_amount = effective_amount * edge_dampener;
        }
        final_color = color_linear * exp2(log_ratio * adj_amount);
    }
    
    return mix(color_linear, final_color, midtone_mask);
}

vec3 apply_dehaze(vec3 color, float amount) {
    if (amount == 0.0) return color;
    
    // Halving the effect again (total 0.25 of original)
    float effective_amount = amount * 0.25;
    
    vec3 atmospheric_light = vec3(0.95, 0.97, 1.0);
    if (effective_amount > 0.0) {
        float dark_channel = min(color.r, min(color.g, color.b));
        float t = 1.0 - effective_amount * (1.0 - dark_channel);
        vec3 recovered = (color - atmospheric_light) / max(t, 0.1) + atmospheric_light;
        vec3 result = mix(color, recovered, effective_amount);
        result = 0.5 + (result - 0.5) * (1.0 + effective_amount * 0.15);
        float luma = get_luma(result);
        return mix(vec3(luma), result, 1.0 + effective_amount * 0.1);
    } else {
        return mix(color, atmospheric_light, abs(effective_amount) * 0.7);
    }
}

vec3 apply_centre_effects(vec3 color, float amount, vec2 imgCoord) {
    if (amount == 0.0) return color;
    
    // Halving the effect
    float effective_amount = amount * 0.5;
    
    vec2 uv_centered = (imgCoord - 0.5) * 2.0;
    float d = length(uv_centered) * 0.5; // Simple circle for now
    float centre_mask = 1.0 - smoothstep(0.1, 0.7, d);

    // 1. Radial Exposure & Color
    float exposure_boost = centre_mask * (effective_amount / 100.0) * 0.5;
    color *= pow(2.0, exposure_boost);
    
    float vibrance_boost = centre_mask * (effective_amount / 100.0) * 0.4;
    float gray = get_luma(color);
    color = mix(vec3(gray), color, 1.0 + vibrance_boost);

    return color;
}

// --- HSL Core Math ---
vec3 rgb_to_hsv(vec3 c) {
    vec4 K = vec4(0.0, -1.0 / 3.0, 2.0 / 3.0, -1.0);
    vec4 p = mix(vec4(c.bg, K.wz), vec4(c.gb, K.xy), step(c.b, c.g));
    vec4 q = mix(vec4(p.xyw, c.r), vec4(c.r, p.yzx), step(p.x, c.r));
    float d = q.x - min(q.w, q.y);
    float e = 1.0e-10;
    return vec3(abs(q.z + (q.w - q.y) / (6.0 * d + e)), d / (q.x + e), q.x);
}

vec3 hsv_to_rgb(vec3 c) {
    vec4 K = vec4(1.0, 2.0 / 3.0, 1.0 / 3.0, 3.0);
    vec3 p = abs(fract(c.xxx + K.xyz) * 6.0 - K.www);
    return c.z * mix(K.xxx, clamp(p - K.xxx, 0.0, 1.0), c.y);
}

float get_hsl_influence(float hue, float center, float width) {
    float dist = min(abs(hue - center), 1.0 - abs(hue - center));
    float effectiveWidth = max(width * 1.25, 1e-6);
    float falloff = dist / (effectiveWidth * 0.5);
    return exp(-0.85 * falloff * falloff);
}

float compute_target_luma(float luma, float stops) {
    if (stops == 0.0) return luma;
    float target = luma * pow(2.0, stops);
    
    // Symmetrical soft-clipping for HSL to prevent "blowing out"
    // while maintaining a more linear response than the specialized shoulder function.
    if (target > 1.0) {
        float over = target - 1.0;
        target = 1.0 + over / (1.0 + over * 1.25);
    }
    return max(target, 0.0);
}

vec3 apply_luma_target(vec3 color, float lumaIn, float targetLuma) {
    targetLuma      = max(targetLuma, 0.0);
    float safeLuma  = max(lumaIn, 1e-4);
    float lumaRatio = targetLuma / safeLuma;

    // --- Noise Floor Protection ---
    // Cap the lift ratio in deep blacks to prevent noise/posterization.
    // 1.0x cap at pure black, scaling up to 10.0x at 0.002 luma (Reference lifts deep shadows).
    // (mirrors photon::tone::liftCap)
    float maxRatio = 1.0 + 9.0 * smoothstep(0.0, 0.002, lumaIn);
    float safeRatio = clamp(lumaRatio, 0.0, maxRatio);

    // --- Pure Multiplicative Adjustment ---
    // Scaling R, G, and B equally preserves Hue and Saturation
    return color * safeRatio;
}

const float PHOTON001_FLARE_LINEAR = 0.000244140625; // 2^-12
const float PHOTON001_EPS = 0.00000190734;

const mat3 RGB_TO_PROPHOTO = mat3(
    // linear Rec.2020 -> ProPhoto (ImageDeveloper.cpp), column-major
    0.83527615, 0.05413021, -0.00239579,
    0.04872147, 0.92893104, 0.03638952,
    0.11602142, 0.01698558, 0.96602152
);

const vec3 WORKING_LUMA_WEIGHTS = vec3(0.30, 0.59, 0.11);

vec3 eval_undo_render_curve(vec3 col) {
    vec2 fMinMax;
    vec2 nMinMax;
    const float eps = 0.00001;

    fMinMax.x = min(min(col.r, col.g), col.b);
    fMinMax.y = max(max(col.r, col.g), col.b);

    vec2 t = pow(fMinMax, vec2(3.14453125));
    nMinMax = pow(fMinMax, vec2(0.8125)) * 0.3828125 * (1.0 - t)
            + (1.0 - pow(1.0 - fMinMax, vec2(0.69140625))) * t;

    fMinMax.y = (nMinMax.y - nMinMax.x) / (fMinMax.y - fMinMax.x + eps);
    return (col - fMinMax.x) * fMinMax.y + nMinMax.x;
}

float photon001_working_luma_linear(vec3 c) {
    vec3 prophoto = RGB_TO_PROPHOTO * clamp(c, 0.0001, 0.999);
    vec3 unmapped = clamp(eval_undo_render_curve(prophoto), 0.0, 1.0);
    return max(dot(unmapped, WORKING_LUMA_WEIGHTS), PHOTON001_EPS);
}

float photon001_encode_log_luma(float linearLuma) {
    return log2(max(linearLuma + PHOTON001_FLARE_LINEAR, PHOTON001_EPS));
}

float photon001_decode_log_luma(float logLuma) {
    return max(exp2(logLuma) - PHOTON001_FLARE_LINEAR, PHOTON001_EPS);
}

// photon::tone::toneRangeTargetLuma: lifts already roll off towards white in
// the delta pass, so no extra shoulder here.
vec3 apply_photon001_delta_stops(vec3 color, float deltaStops, float whitesStops) {
    float srcGrayLinear = photon001_working_luma_linear(color);
    float srcGrayLog = photon001_encode_log_luma(srcGrayLinear);

    float recoveryStops = deltaStops - whitesStops;
    float targetLuma = photon001_decode_log_luma(srcGrayLog + recoveryStops);
    targetLuma *= exp2(whitesStops);
    return apply_luma_target(color, srcGrayLinear, targetLuma);
}

vec3 apply_calibration(vec3 color) {
    color = max(vec3(dot(ubuf.calibRowR, color),
                     dot(ubuf.calibRowG, color),
                     dot(ubuf.calibRowB, color)), vec3(0.0));
    if (abs(ubuf.calibShadowsTint) > 0.0001) {
        float y0 = max(get_luma(color), 1e-7);
        float x = clamp((log2(y0 / 0.18) + 5.0) / 4.5, 0.0, 1.0);
        float w = 1.0 - x * x * (3.0 - 2.0 * x);
        color.g *= max(1.0 - 0.3 * ubuf.calibShadowsTint * w, 0.0);
        float y1 = max(get_luma(color), 1e-9);
        color *= y0 / y1;
    }
    return color;
}

float sample_tone_lut_channel(float value, int channel) {
    int idx = int(clamp(floor(clamp(value, 0.0, 1.0) * 65535.0 + 0.5), 0.0, 65535.0));
    int x = idx & 255;
    int y = channel * 256 + (idx >> 8);
    vec2 uv = vec2((float(x) + 0.5) / 256.0, (float(y) + 0.5) / 1024.0);
    vec4 packed = texture(toneLUT, uv);
    float hi = floor(packed.r * 255.0 + 0.5);
    float lo = floor(packed.g * 255.0 + 0.5);
    return (hi * 256.0 + lo) / 65535.0;
}

// --- Color Grading Math (OKLab perceptual hue/chroma/lightness) ---
vec3 apply_region_tint_oklab(vec3 lab, float hueDeg, float sat, float lum) {
    float hueOk = atan(lab.z, lab.y);
    float targetH = radians(hueDeg);
    float dH = targetH - hueOk;
    dH = mod(dH + 3.14159265359, 6.28318530718) - 3.14159265359;
    float amount = clamp(sat / 100.0, 0.0, 1.0);
    hueOk += dH * amount;
    float chroma = length(lab.yz);
    chroma *= 1.0 + amount * 0.15;
    float lightness =
        clamp(lab.x * (1.0 + (lum / 100.0) * 0.25), 0.0, 1.0);
    return vec3(lightness, chroma * cos(hueOk), chroma * sin(hueOk));
}

vec3 color_grade(vec3 color, float luma) {
    float balance = ubuf.cgBalance / 100.0; // -1 to 1
    float blending = ubuf.cgBlending / 100.0; // 0 to 1
    
    float base_shadow_crossover = 0.1;
    float base_highlight_crossover = 0.5;
    float balance_range = 0.5;
    
    float shadow_crossover = base_shadow_crossover + max(0.0, -balance) * balance_range;
    float highlight_crossover = base_highlight_crossover - max(0.0, balance) * balance_range;
    float feather = 0.2 * blending;
    
    float final_shadow_crossover = min(shadow_crossover, highlight_crossover - 0.01);
    
    float shadow_mask = 1.0 - smoothstep(final_shadow_crossover - feather, final_shadow_crossover + feather, luma);
    float highlight_mask = smoothstep(highlight_crossover - feather, highlight_crossover + feather, luma);
    float midtone_mask = max(0.0, 1.0 - shadow_mask - highlight_mask);
    
    if (ubuf.cgShadowsSaturation == 0.0 && ubuf.cgMidtonesSaturation == 0.0 &&
        ubuf.cgHighlightsSaturation == 0.0 && ubuf.cgShadowsLuminance == 0.0 &&
        ubuf.cgMidtonesLuminance == 0.0 && ubuf.cgHighlightsLuminance == 0.0) {
        return color;
    }

    vec3 lab = linear_rgb_to_oklab(max(color, 0.0));
    vec3 lab_s = apply_region_tint_oklab(lab, ubuf.cgShadowsHue, ubuf.cgShadowsSaturation, ubuf.cgShadowsLuminance);
    vec3 lab_m = apply_region_tint_oklab(lab, ubuf.cgMidtonesHue, ubuf.cgMidtonesSaturation, ubuf.cgMidtonesLuminance);
    vec3 lab_h = apply_region_tint_oklab(lab, ubuf.cgHighlightsHue, ubuf.cgHighlightsSaturation, ubuf.cgHighlightsLuminance);

    vec3 mixed = lab_s * shadow_mask + lab_m * midtone_mask + lab_h * highlight_mask;
    return max(oklab_to_linear_rgb_gamut(mixed), 0.0);
}

// --- AgX Tone Mapping (Ported from reference) ---
const float AGX_MIN_EV = -15.2;
const float AGX_MAX_EV = 8;

float agx_sigmoid(float x, float power) {
    return x / pow(1.0 + pow(x, power), 1.0 / power);
}

float agx_scaled_sigmoid(float x, float scale, float slope, float power, float tx, float ty) {
    return scale * agx_sigmoid(slope * (x - tx) / scale, power) + ty;
}

float agx_apply_curve_channel(float x) {
    const float TOE_TX = 0.6060606;
    const float TOE_TY = 0.43446;
    const float SLOPE = 2.3843;
    const float TOE_SCALE = -1.0359;
    const float TOE_POWER = 1.5;
    
    const float SH_TX = 0.6060606;
    const float SH_TY = 0.43446;
    const float SH_SCALE = 1.3475;
    const float SH_POWER = 1.5;
    
    const float INTERCEPT = -1.0112;

    if (x < TOE_TX) {
        return agx_scaled_sigmoid(x, TOE_SCALE, SLOPE, TOE_POWER, TOE_TX, TOE_TY);
    } else if (x <= SH_TX) {
        return SLOPE * x + INTERCEPT;
    } else {
        return agx_scaled_sigmoid(x, SH_SCALE, SLOPE, SH_POWER, SH_TX, SH_TY);
    }
}

vec3 aces_tonemap(vec3 color) {
    // Narkowicz 2015 ACES approximation
    float a = 2.51;
    float b = 0.03;
    float c = 2.43;
    float d = 0.59;
    float e = 0.14;
    
    // Apply the polynomial curve
    color = (color * (a * color + b)) / (color * (c * color + d) + e);
    
    return clamp(color, 0.0, 1.0);
}

// --- DaVinci Tonemapping ---
float davinci_rolloff(float x, float a, float b) {
    return a * (x / (x + b));
}

vec3 davinci_tonemap(vec3 color, float adaptation) {

    float input_white = 16.0;
    float output_white = 1.0;
    // float adaptation = 12.0;

    if (input_white <= output_white) {
        return min(color, vec3(output_white));
    }

    float b = (input_white - (adaptation / 100.0) * (input_white / output_white))
            / ((input_white / output_white) - 1.0);
    float a = output_white / (input_white / (input_white + b));

    color = min(color, vec3(input_white));

    color.r = davinci_rolloff(color.r, a, b);
    color.g = davinci_rolloff(color.g, a, b);
    color.b = davinci_rolloff(color.b, a, b);

    return clamp(color, vec3(0.0), vec3(output_white));
}

vec3 agx_tonemap(vec3 color) {
    const mat3 AgX_Inset = mat3(
        0.856627153315983, 0.137318972929847, 0.11189821299995,
        0.098403403513892, 0.826432433318306, 0.083220990554183,
        0.044970474436218, 0.036252551516413, 0.804880733512495
    );
    const mat3 AgX_Out = mat3(
        1.19687900512017, -0.098420828164883, -0.099837617823979,
        -0.052896851757456, 1.15190312990417, -0.098961176844843,
        -0.05514323170335, -0.053382142916275, 1.19837733946797
    );
    
    color = max(color, 1e-10);
    color = AgX_Inset * color;
    
    // Log encoding relative to 0.18
    vec3 x_rel = color / 0.18;
    vec3 log_encoded = (log2(x_rel) - AGX_MIN_EV) / (AGX_MAX_EV - AGX_MIN_EV);
    vec3 mapped = clamp(log_encoded, 0.0, 1.0);
    
    vec3 curved;
    curved.r = agx_apply_curve_channel(mapped.r);
    curved.g = agx_apply_curve_channel(mapped.g);
    curved.b = agx_apply_curve_channel(mapped.b);
    
    // AgX ends with bringing it back to linear space
    vec3 tonemapped_linear = pow(max(curved, 0.0), vec3(2.4));
    
    return AgX_Out * tonemapped_linear;
}

// --- Film Grain & Noise ---
float hash(vec2 p) {
    vec3 p3  = fract(vec3(p.xyx) * .1031);
    p3 += dot(p3, p3.yzx + 33.33);
    return fract((p3.x + p3.y) * p3.z);
}

float gradient_noise(vec2 p) {
    vec2 i = floor(p);
    vec2 f = fract(p);
    vec2 u = f * f * f * (f * (f * 6.0 - 15.0) + 10.0);
    float ga = hash(i + vec2(0.0, 0.0));
    float gb = hash(i + vec2(1.0, 0.0));
    float gc = hash(i + vec2(0.0, 1.0));
    float gd = hash(i + vec2(1.0, 1.0));
    return mix(mix(ga, gb, u.x), mix(gc, gd, u.x), u.y) * 2.0 - 1.0;
}

float dither(vec2 p) {
    return fract(sin(dot(p, vec2(12.9898, 78.233))) * 43758.5453) - 0.5;
}

void main()
{
    vec2 pixelPos = qt_TexCoord0 * ubuf.viewportSize;
    vec2 canvasUV = qt_TexCoord0;
    vec2 imgCoord;
    bool showBase = ubuf.showOriginal > 0.5;

    if (ubuf.compareMode > 1.5) {
        // Side by side: both panes show the currently visible region, left
        // pane before, right pane after. Only pixels already inside the canvas
        // exist in the base texture, so the visible window is fitted per pane.
        vec2 canvas = ubuf.viewportSize;
        float gap = 12.0;
        float paneW = (canvas.x - gap) * 0.5;
        float paneX = 0.0;
        if (pixelPos.x >= paneW + gap * 0.5) {
            paneX = paneW + gap;
        } else {
            showBase = true;
        }
        vec2 visMin = clamp(ubuf.imageRect.xy, vec2(0.0), canvas);
        vec2 visMax = clamp(ubuf.imageRect.xy + ubuf.imageRect.zw, vec2(0.0), canvas);
        vec2 visSize = max(visMax - visMin, vec2(1.0));
        float scale = paneW / visSize.x;
        vec2 size = visSize * scale;
        vec2 origin = vec2(paneX + (paneW - size.x) * 0.5, (canvas.y - size.y) * 0.5);
        imgCoord = (pixelPos - origin) / max(size, vec2(1.0));
        if (imgCoord.x < 0.0 || imgCoord.x > 1.0 || imgCoord.y < 0.0 || imgCoord.y > 1.0) {
            fragColor = ubuf.backgroundColor;
            return;
        }
        canvasUV = (visMin + imgCoord * visSize) / canvas;
    } else {
        if (pixelPos.x < ubuf.imageRect.x || pixelPos.x > ubuf.imageRect.x + ubuf.imageRect.z ||
            pixelPos.y < ubuf.imageRect.y || pixelPos.y > ubuf.imageRect.y + ubuf.imageRect.w) {
            fragColor = ubuf.backgroundColor;
            return;
        }
        imgCoord = (pixelPos - ubuf.imageRect.xy) / ubuf.imageRect.zw;
        // Split wipe: before on the left of the divider.
        if (ubuf.compareMode > 0.5 && pixelPos.x < ubuf.splitPos * ubuf.viewportSize.x) {
            showBase = true;
        }
    }

    // --- Lens profile correction (radial, in baked-image space) ---
    vec2 baseCanvasUV = canvasUV;
    vec2 canvasUVR = canvasUV;
    vec2 canvasUVB = canvasUV;
    float lensVigGain = 1.0;
    if (ubuf.lensActive > 0.5) {
        vec2 bakedSize = max(ubuf.sourceSize, vec2(2.0));
        vec2 bakedPx = imgCoord * bakedSize;
        vec2 d = bakedPx - ubuf.lensCenter;
        float r = length(d) / max(ubuf.lensHalfShort, 1.0);

        float ratio = 1.0;
        if (ubuf.lensDistModel > 0.5) {
            float model = 1.0;
            if (ubuf.lensDistModel < 1.5) {
                model = 1.0 + ubuf.lensDistK0 * r * r;
            } else if (ubuf.lensDistModel < 2.5) {
                float r2 = r * r;
                model = 1.0 + ubuf.lensDistK0 * r2 + ubuf.lensDistK1 * r2 * r2;
            } else {
                model = 1.0 + ubuf.lensDistK2 * r + ubuf.lensDistK1 * r * r +
                        ubuf.lensDistK0 * r * r * r;
            }
            ratio = 1.0 + (model - 1.0) * ubuf.lensAmountDist;
        }
        ratio /= max(ubuf.lensZoom, 1e-4);

        float ratioR = ratio;
        float ratioB = ratio;
        if (ubuf.lensTcaModel > 0.5) {
            float fr = ubuf.lensTcaModel > 1.5
                           ? ubuf.lensTcaVR + ubuf.lensTcaCR * r +
                                 ubuf.lensTcaBR * r * r
                           : ubuf.lensTcaVR;
            float fb = ubuf.lensTcaModel > 1.5
                           ? ubuf.lensTcaVB + ubuf.lensTcaCB * r +
                                 ubuf.lensTcaBB * r * r
                           : ubuf.lensTcaVB;
            ratioR *= 1.0 + (fr - 1.0) * ubuf.lensAmountCa;
            ratioB *= 1.0 + (fb - 1.0) * ubuf.lensAmountCa;
        }

        vec2 corrR = (bakedPx + d * (ratioR - 1.0)) / bakedSize;
        vec2 corrG = (bakedPx + d * (ratio - 1.0)) / bakedSize;
        vec2 corrB = (bakedPx + d * (ratioB - 1.0)) / bakedSize;
        canvasUVR = (ubuf.imageRect.xy + corrR * ubuf.imageRect.zw) / ubuf.viewportSize;
        canvasUV = (ubuf.imageRect.xy + corrG * ubuf.imageRect.zw) / ubuf.viewportSize;
        canvasUVB = (ubuf.imageRect.xy + corrB * ubuf.imageRect.zw) / ubuf.viewportSize;

        if (ubuf.lensVigActive > 0.5) {
            float rv = r * (ubuf.lensHalfShort / max(ubuf.lensHalfDiag, 1.0));
            float rv2 = rv * rv;
            float rv4 = rv2 * rv2;
            float rv6 = rv4 * rv2;
            float response = 1.0 + ubuf.lensVigK0 * rv2 + ubuf.lensVigK1 * rv4 +
                             ubuf.lensVigK2 * rv6;
            float gain = response > 1e-4 ? 1.0 / response : 1.0;
            lensVigGain = 1.0 + (gain - 1.0) * ubuf.lensAmountVig;
        }
    }

    vec4 tex = texture(source, canvasUV);
    if (ubuf.lensActive > 0.5 && ubuf.lensTcaModel > 0.5) {
        tex.r = texture(source, canvasUVR).r;
        tex.b = texture(source, canvasUVB).b;
    }

    if (ubuf.isPreview > 0.5) {  // embedded camera preview: already sRGB
        fragColor = texture(source, baseCanvasUV) * ubuf.qt_Opacity;
        return;
    }
    if (showBase) {
        // Original: the source with only the RAW base exposure, in display sRGB.
        vec4 baseTex = texture(source, baseCanvasUV);
        vec3 c = srgb_to_linear(baseTex.rgb);
        float ev = ubuf.baseExposure;
        if (ev > 0.0) {
            float g = exp2(ev * 0.85);
            float l = get_luma(max(c, 0.0));
            float t = l * g;
            if (l > 0.0 && l < 1.0) {
                float q = l * (g - 1.0) / (1.0 - l);
                float p = 1.0 + clamp((ev - 1.0) * 0.5, 0.0, 1.0);
                t = l + (1.0 - l) * (q / pow(1.0 + pow(q, p), 1.0 / p));
            } else if (l >= 1.0) {
                t = l;
            }
            c *= t / max(l, 1e-6);
            float s = clamp((1.0 - t / max(l * g, 1e-6) - 0.05) / 0.45, 0.0, 1.0);
            c = mix(c, vec3(t), s * s * (3.0 - 2.0 * s));
        }
        fragColor = vec4(linear_to_srgb(rec2020_to_srgb_gamut(max(c, 0.0))), baseTex.a) * ubuf.qt_Opacity;
        return;
    }

    // Denoise is not done here: the source is already denoised (AI blend,
    // or the Classic result once it is computed).
    vec3 color = srgb_to_linear(tex.rgb) * lensVigGain;

    // --- Approximated Blur for Local Contrast (Clarity, Structure, Sharpness) ---
    // Stronger two-scale blur with more taps to better emulate a single-pass local pyramid mask.
    vec2 texelSize = 1.0 / ubuf.sourceSize;
    vec3 blurredFine = texture(colorBlurFine, canvasUV).rgb;
    vec3 blurredCoarse = texture(colorBlurCoarse, canvasUV).rgb;
    vec3 blurred = mix(blurredFine, blurredCoarse, 0.35);

    // Compute edge mask with feathering, then gate by focus detection
    // Only Sharpening uses the mask (like ImageDeveloper's needSharpenMask):
    // skip its ~50 texture reads when Sharpening is 0, unless Alt shows it.
    float finalMask = 1.0;
    // Brush masks add their local Sharpness and Dehaze per pixel.
    float sharpnessAmount = clamp(ubuf.sharpness + mask_value(imgCoord, 12), -100.0, 100.0);
    float dehazeAmount = clamp(ubuf.dehaze + mask_value(imgCoord, 11), -100.0, 100.0);
    if (sharpnessAmount != 0.0 || ubuf.showSharpenMask > 0.5) {
        float edgeMask = compute_edge_mask(source, canvasUV, texelSize, ubuf.sharpenMask, ubuf.maskFeather);
        float focusGate = compute_focus_gate(source, canvasUV, texelSize, ubuf.focusDetect);
        finalMask = edgeMask * focusGate;
    }

    // Visualize spots (display only): log luminance minus its local mean,
    // on mid grey. Dust and small blemishes stand out as dots.
    if (ubuf.visualizeSpots > 0.5) {
        float l = log2(get_luma(max(color, 0.0)) + 1e-4);
        float mean = 0.0;
        for (int i = 0; i < 8; ++i) {
            float a = float(i) * 0.785398;
            vec2 d = vec2(cos(a), sin(a)) * texelSize;
            mean += log2(get_luma(srgb_to_linear(texture(source, canvasUV + d * 3.0).rgb)) + 1e-4);
            mean += log2(get_luma(srgb_to_linear(texture(source, canvasUV + d * 7.0).rgb)) + 1e-4);
        }
        float v = clamp(0.5 + 1.5 * (l - mean / 16.0), 0.0, 1.0);
        fragColor = vec4(vec3(v), 1.0) * ubuf.qt_Opacity;
        return;
    }

    // Alt+drag mask preview: show combined mask as grayscale and return early
    if (ubuf.showSharpenMask > 0.5 && (ubuf.sharpenMask > 0.0 || ubuf.focusDetect > 0.0)) {
        fragColor = vec4(vec3(finalMask), 1.0);
        return;
    }

    vec3 preSharp = color;
    color = apply_local_contrast(color, blurred, sharpnessAmount / 100.0, 0);
    // Blend sharpened vs original using combined mask
    color = mix(preSharp, color, finalMask);
    
    // Apply Structure (Mode 1, but with different scaling/interpretation if needed)
    color = apply_local_contrast(color, blurred, ubuf.structure / 100.0, 1);

    // Apply Dehaze
    color = apply_dehaze(color, dehazeAmount / 100.0);

    // Apply Centre Effects
    color = apply_centre_effects(color, ubuf.centre, imgCoord);

    // 1. White Balance
    color = apply_white_balance(color, ubuf.temperature / 100.0, ubuf.tint / 100.0) *
            ubuf.wbGain * mask_wb_gain(imgCoord);

    // 2. Exposure (mirrors photon::tone::exposureGain / exposureLuma): the
    //    positive side boosts within the headroom to white, so highlights roll
    //    off smoothly and the slider is continuous and monotone through 0.
    //    Brush masks add their local delta per pixel.
    float exposureAmount = ubuf.exposure + mask_value(imgCoord, 0);
    float exposure = exp2(exposureAmount > 0.0 ? exposureAmount * 0.85 : exposureAmount);

    color *= exposure;
    if (exposureAmount > 0.0) {
        float luma = get_luma(max(color, 0.0));
        float lPre = luma / exposure;
        float target = luma;
        float headroom = 1.0 - lPre;
        if (lPre > 0.0 && headroom > 0.0) {
            float q = lPre * (exposure - 1.0) / headroom;
            float p = 1.0 + clamp((exposureAmount - 1.0) * 0.5, 0.0, 1.0);
            float phi = q / pow(1.0 + pow(q, p), 1.0 / p);
            target = lPre + headroom * phi;
        } else if (lPre > 0.0) {
            target = lPre;  // at/over white: no boost
        }
        if (target < luma) {
            color = apply_luma_target(color, luma, target);
            // photon::tone::exposureDesaturation (film-like shoulder)
            float s = clamp((1.0 - target / max(luma, 1e-6) - 0.05) / 0.45, 0.0, 1.0);
            s = s * s * (3.0 - 2.0 * s);
            color = mix(color, vec3(target), s);
        }
    }
    vec4 deltaValue = texture(photon001Delta, canvasUV);
    color = apply_photon001_delta_stops(color, deltaValue.x, deltaValue.y);
    //color = davinci_tonemap(color, ubuf.adaptation);
    
    // Calibration (scene-linear, before the tone curve)
    color = apply_calibration(color);

    // 3. Contrast (mirrors photon::tone::contrastLuma): S-curve in stops
    //    around mid-grey, monotone for every slider value.
    color = max(vec3(0.0), color);
    float contrastAmount = ubuf.contrast + mask_value(imgCoord, 1);
    if (abs(contrastAmount - 1.0) > 0.001) {
        float lumaC = get_luma(color);
        if (lumaC > 1e-6) {
            float c = clamp((contrastAmount - 1.0) * 2.0, -1.0, 1.0);
            float s = log2(lumaC / 0.18);
            float u = s / 2.5;
            float target = lumaC * exp2(c * 0.45 * s * exp(-0.5 * u * u));
            color = apply_luma_target(color, lumaC, target);
        }
    }

    // --- HSL PANEL ---
    bool isBW = ubuf.profileIndex > 1.5;
    vec3 hsv = rgb_to_hsv(color);
    float hue = hsv.x;
    float sat = hsv.y;
    float hue_shift = 0.0;
    float sat_mult = 0.0;
    float lum_adj = 0.0;
    float influence_sum = 0.0;

    float centers[8] = { 358.0/360.0, 25.0/360.0, 60.0/360.0, 115.0/360.0, 180.0/360.0, 225.0/360.0, 280.0/360.0, 330.0/360.0 };
    float widths[8] = { 35.0/360.0, 45.0/360.0, 40.0/360.0, 90.0/360.0, 60.0/360.0, 60.0/360.0, 55.0/360.0, 50.0/360.0 };
    float h_adjs[8] = { ubuf.hslRedHue, ubuf.hslOrangeHue, ubuf.hslYellowHue, ubuf.hslGreenHue, ubuf.hslAquaHue, ubuf.hslBlueHue, ubuf.hslPurpleHue, ubuf.hslMagentaHue };
    float s_adjs[8] = { ubuf.hslRedSaturation, ubuf.hslOrangeSaturation, ubuf.hslYellowSaturation, ubuf.hslGreenSaturation, ubuf.hslAquaSaturation, ubuf.hslBlueSaturation, ubuf.hslPurpleSaturation, ubuf.hslMagentaSaturation };
    float l_adjs[8] = { ubuf.hslRedLuminance, ubuf.hslOrangeLuminance, ubuf.hslYellowLuminance, ubuf.hslGreenLuminance, ubuf.hslAquaLuminance, ubuf.hslBlueLuminance, ubuf.hslPurpleLuminance, ubuf.hslMagentaLuminance };

    for (int i = 0; i < 8; i++) {
        float influence = get_hsl_influence(hue, centers[i], widths[i]);
        influence_sum += influence;
        hue_shift += (h_adjs[i] / 100.0) * 0.1 * influence;
        sat_mult += (s_adjs[i] / 100.0) * influence;
        lum_adj += (l_adjs[i] / 100.0) * influence;
    }

    float norm = max(1.0, influence_sum);
    hue_shift /= norm;
    sat_mult /= norm;
    lum_adj /= norm;

    float chromaProtect = smoothstep(0.04, 0.22, sat);
    hue_shift *= chromaProtect;
    sat_mult = mix(sat_mult * 0.35, sat_mult, chromaProtect);
    lum_adj *= mix(0.4, 1.0, chromaProtect);

    if (!isBW && (abs(hue_shift) > 1e-5 || abs(sat_mult) > 1e-5 || abs(lum_adj) > 1e-5)) {
        vec3 lab = linear_rgb_to_oklab(max(color, 0.0));
        float hueOk = atan(lab.z, lab.y) + hue_shift * 6.28318530718;
        float srcL = lab.x;
        float chroma = length(lab.yz);
        chroma = max(chroma * (1.0 + clamp(sat_mult, -0.85, 1.25)), 0.0);
        // L scales with the cube root of the previous linear-luma response so
        // the slider keeps its familiar strength.
        float lumStops = clamp(lum_adj, -0.75, 0.75) * 0.70 / 3.0;
        float targetL = clamp(compute_target_luma(srcL, lumStops), 0.0, 1.0);
        // Keep chroma proportional to lightness: avoids pushing colours outside
        // the gamut in deep shadows/highlights (which caused noise/banding).
        float lumRatio = (srcL > 1e-4) ? clamp(targetL / srcL, 0.0, 4.0) : 1.0;
        chroma *= lumRatio;
        lab = vec3(targetL, chroma * cos(hueOk), chroma * sin(hueOk));
        color = max(oklab_to_linear_rgb_gamut(lab), 0.0);
    }

    // --- COLOR GRADING --- (Applied before global saturation/vibrance)
    if (!isBW) {
        color = color_grade(color, get_luma(max(color, 0.0)));
    }

    // 6. Saturation & Vibrance (Global) — perceptual chroma scaling in OKLab
    float saturationAmount = ubuf.saturation + mask_value(imgCoord, 2);
    if (!isBW && (abs(saturationAmount) > 0.001 || abs(ubuf.vibrance) > 0.001)) {
        vec3 lab = linear_rgb_to_oklab(max(color, 0.0));
        float hueOk = atan(lab.z, lab.y);
        float chroma = length(lab.yz);
        chroma *= max(1.0 + (saturationAmount / 100.0), 0.0);
        float satNorm = clamp(chroma / 0.32, 0.0, 1.0);
        chroma *= max(1.0 + (ubuf.vibrance / 100.0) * (1.0 - satNorm), 0.0);
        lab.y = chroma * cos(hueOk);
        lab.z = chroma * sin(hueOk);
        color = max(oklab_to_linear_rgb_gamut(lab), 0.0);
    }

    // 7. Tonemapping
    bool agx = ubuf.profileIndex > 0.5 && ubuf.profileIndex < 1.5;
    if (agx) {
        // AgX works on sRGB primaries; its output is sRGB.
        color = agx_tonemap(rec2020_to_srgb_gamut(color));
    }

    // 8.5. Black & White conversion with per-band luminance mix
    if (ubuf.profileIndex > 1.5) {
        vec3 bwHsv = rgb_to_hsv(max(color, 0.0));
        float bwDelta = 0.0;
        float bwCenters[8] = { 358.0/360.0, 25.0/360.0, 60.0/360.0, 115.0/360.0, 180.0/360.0, 225.0/360.0, 280.0/360.0, 330.0/360.0 };
        float bwWidths[8] = { 35.0/360.0, 45.0/360.0, 40.0/360.0, 90.0/360.0, 60.0/360.0, 60.0/360.0, 55.0/360.0, 50.0/360.0 };
        float bwAdjs[8] = { ubuf.bwMixRed, ubuf.bwMixOrange, ubuf.bwMixYellow, ubuf.bwMixGreen, ubuf.bwMixAqua, ubuf.bwMixBlue, ubuf.bwMixPurple, ubuf.bwMixMagenta };
        for (int i = 0; i < 8; i++) {
            bwDelta += (bwAdjs[i] / 100.0) * get_hsl_influence(bwHsv.x, bwCenters[i], bwWidths[i]);
        }
        bwDelta *= smoothstep(0.04, 0.22, bwHsv.y);
        float bwGray = get_luma(max(color, 0.0)) * exp2(bwDelta);
        color = vec3(max(bwGray, 0.0));
    }

    // Working space -> display sRGB (gamut-mapped), then display-encoded.
    if (!agx) color = rec2020_to_srgb_gamut(color);
    color = max(color, 0.0);
    vec3 final_rgb = linear_to_srgb(color);

    // 8. Tone Curve LUT (display-encoded domain, after sRGB encode)
    // 256×1024 texture: 4 stacked 256×256 planes (Luma, R, G, B),
    // each encoding 65536 entries packed as 16-bit RG bytes.
    if (ubuf.toneCurveActive > 0.5) {
        vec3 c = clamp(final_rgb, 0.0, 1.0);

        // Luma curve: remap the pixel's channel min/max through the curve,
        // then linearly reproject the channels between those bounds.
        float fMin = min(min(c.r, c.g), c.b);
        float fMax = max(max(c.r, c.g), c.b);
        float nMin = sample_tone_lut_channel(fMin, 0);
        float nMax = sample_tone_lut_channel(fMax, 0);
        float scale = (nMax - nMin) / (fMax - fMin + 0.00001);
        c = (c - vec3(fMin)) * scale + vec3(nMin);

        // Apply RGB channel curves after the luma remap.
        c.r = sample_tone_lut_channel(clamp(c.r, 0.0, 1.0), 1);
        c.g = sample_tone_lut_channel(clamp(c.g, 0.0, 1.0), 2);
        c.b = sample_tone_lut_channel(clamp(c.b, 0.0, 1.0), 3);

        // Keep values above 1.0 (HDR sources) unclamped.
        final_rgb = mix(c, final_rgb, step(1.001, max(final_rgb.r, max(final_rgb.g, final_rgb.b))));
    }

    // 9. Creative: Film Grain
    if (ubuf.grainAmount > 0.0) {
        // Image-relative grain space (long edge = 2000 units), shared with the
        // CPU export so grain looks the same at any zoom and resolution.
        vec2 srcSize = max(ubuf.sourceSize, vec2(1.0));
        vec2 grainCoord = imgCoord * srcSize * (2000.0 / max(srcSize.x, srcSize.y));
        float grain_frequency = (1.0 / max(ubuf.grainSize, 0.1));
        float noise_base = gradient_noise(grainCoord * grain_frequency);
        float noise_rough = gradient_noise(grainCoord * grain_frequency * 2.0 + vec2(5.2, 1.3));
        float noise = mix(noise_base, noise_rough, ubuf.grainRoughness);
        float luma_mask = smoothstep(0.05, 0.25, get_luma(final_rgb)) * (1.0 - smoothstep(0.5, 0.9, get_luma(final_rgb)));
        final_rgb += noise * (ubuf.grainAmount / 100.0) * 0.15 * luma_mask;
    }

    // 9. Creative: Vignette
    if (ubuf.vignetteAmount != 0.0) {
        vec2 uv_centered = (imgCoord - 0.5) * 2.0;
        float v_round = 1.0 - (ubuf.vignetteRoundness / 100.0);
        vec2 uv_round = sign(uv_centered) * pow(abs(uv_centered), vec2(v_round));
        float d = length(uv_round) * 0.5;
        float v_mid = ubuf.vignetteMidpoint / 100.0;
        float v_feather = max(ubuf.vignetteFeather / 100.0, 0.01);
        float vignette_mask = smoothstep(v_mid - v_feather, v_mid + v_feather, d);
        if (ubuf.vignetteAmount < 0.0) {
            final_rgb *= (1.0 + (ubuf.vignetteAmount / 100.0) * vignette_mask);
        } else {
            final_rgb = mix(final_rgb, vec3(1.0), (ubuf.vignetteAmount / 100.0) * vignette_mask);
        }
    }

    // Brush mask overlay (display only, never exported): the selected
    // mask's coverage tinted over the photo.
    if (ubuf.maskOverlay > 0.5) {
        float cover = clamp(mask_value(imgCoord, 13), 0.0, 1.0);
        final_rgb = mix(final_rgb, ubuf.maskOverlayColor.rgb, cover * ubuf.maskOverlayColor.a);
    }

    float dither_amount = 1.0 / 255.0;
    final_rgb += dither(pixelPos) * dither_amount;

    fragColor = vec4(clamp(final_rgb, 0.0, 1.0), tex.a) * ubuf.qt_Opacity;
}
