#version 440

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

layout(binding = 1) uniform sampler2D source;
layout(binding = 2) uniform sampler2D maskBase;
layout(binding = 3) uniform sampler2D maskDetail;

layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    float exposure;
    float temperature;
    float tint;
    vec3 wbGain;
    vec4 imageRect;
    vec2 viewportSize;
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

const float PHOTON001_FLARE_LINEAR = 0.000244140625; // 2^-12
const float PHOTON001_EPS = 0.00000190734;

const mat3 RGB_TO_PROPHOTO = mat3(
    // linear Rec.2020 -> ProPhoto (ImageDeveloper.cpp), column-major
    0.83527615, 0.05413021, -0.00239579,
    0.04872147, 0.92893104, 0.03638952,
    0.11602142, 0.01698558, 0.96602152
);

const vec3 WORKING_LUMA_WEIGHTS = vec3(0.30, 0.59, 0.11);

// Exposure (mirrors photon::tone::exposureGain / exposureLuma, ToneMath.h).
float exposure_gain(float ev) {
    return exp2(ev > 0.0 ? ev * 0.85 : ev);
}

float exposure_luma(float l, float ev) {
    float g = exposure_gain(ev);
    if (ev <= 0.0 || l <= 0.0) return l * g;
    float headroom = 1.0 - l;
    if (headroom <= 0.0) return l;
    float q = l * (g - 1.0) / headroom;
    float p = 1.0 + clamp((ev - 1.0) * 0.5, 0.0, 1.0);
    float phi = q / pow(1.0 + pow(q, p), 1.0 / p);
    return l + headroom * phi;
}

vec3 srgb_to_linear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

vec3 apply_white_balance(vec3 color, float temp, float tnt) {
    vec3 temp_mult = vec3(1.0 + temp * 0.2, 1.0 + temp * 0.05, 1.0 - temp * 0.2);
    vec3 tint_mult = vec3(1.0 + tnt * 0.25, 1.0 - tnt * 0.25, 1.0 + tnt * 0.25);
    return color * temp_mult * tint_mult;
}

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

void main() {
    vec2 pixelPos = qt_TexCoord0 * ubuf.viewportSize;
    if (pixelPos.x < ubuf.imageRect.x || pixelPos.x > ubuf.imageRect.x + ubuf.imageRect.z ||
        pixelPos.y < ubuf.imageRect.y || pixelPos.y > ubuf.imageRect.y + ubuf.imageRect.w) {
        fragColor = vec4(0.0, 0.0, 0.0, 1.0);
        return;
    }

    // Frame coordinates of this pixel (brush masks).
    vec2 imgUV = (pixelPos - ubuf.imageRect.xy) / max(ubuf.imageRect.zw, vec2(1.0));
    vec3 color = srgb_to_linear(texture(source, qt_TexCoord0).rgb);
    color = apply_white_balance(color, ubuf.temperature / 100.0, ubuf.tint / 100.0) *
            ubuf.wbGain * mask_wb_gain(imgUV);
    float ev = ubuf.exposure + mask_value(imgUV, 0);
    float gain = exposure_gain(ev);
    color *= gain;
    if (ev > 0.0) {
        float luma = dot(max(color, vec3(0.0)), vec3(0.2627002, 0.6779981, 0.0593017));  // Rec.2020
        float target = exposure_luma(luma / gain, ev);
        if (target < luma) {
            color *= target / max(luma, 1e-4);
            // photon::tone::exposureDesaturation (film-like shoulder)
            float s = clamp((1.0 - target / max(luma, 1e-6) - 0.05) / 0.45, 0.0, 1.0);
            s = s * s * (3.0 - 2.0 * s);
            color = mix(color, vec3(target), s);
        }
    }

    // x: working (unrendered) log luminance (local detail, flare floor);
    // y: Rec.709 log luminance (tone band positions);
    // z: log2 of the brightest channel (lift roll-off).
    float logL = photon001_encode_log_luma(photon001_working_luma_linear(color));
    float logActual = photon001_encode_log_luma(
        dot(max(color, vec3(0.0)), vec3(0.2627002, 0.6779981, 0.0593017)));  // Rec.2020
    float logMax = log2(max(max(color.r, max(color.g, color.b)), 1e-6));
    fragColor = vec4(logL, logActual, logMax, 1.0);
}
