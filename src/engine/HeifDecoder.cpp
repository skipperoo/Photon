#include "HeifDecoder.h"

// The Apple backend is HeifDecoderApple.mm; this file holds libheif
// (desktop), Android and the stub for builds without a decoder.

#if defined(PHOTON_HEIF_LIBHEIF)

#include <lcms2.h>
#include <libheif/heif.h>

#include <QFile>
#include <algorithm>
#include <array>
#include <memory>

namespace photon::heif {

namespace {

// The file's colour: its ICC profile, else its nclx primaries with the sRGB
// curve (iPhone files carry both), else sRGB.
cmsHPROFILE sourceProfile(const heif_image_handle* handle) {
  const heif_color_profile_type type =
      heif_image_handle_get_color_profile_type(handle);
  if (type == heif_color_profile_type_prof ||
      type == heif_color_profile_type_rICC) {
    std::vector<uint8_t> icc(
        heif_image_handle_get_raw_color_profile_size(handle));
    if (!icc.empty() &&
        !heif_image_handle_get_raw_color_profile(handle, icc.data()).code) {
      if (cmsHPROFILE profile =
              cmsOpenProfileFromMem(icc.data(), cmsUInt32Number(icc.size())))
        return profile;
    }
  }
  heif_color_profile_nclx* nclx = nullptr;
  if (!heif_image_handle_get_nclx_color_profile(handle, &nclx).code && nclx) {
    const cmsCIExyY white = {nclx->color_primary_white_x,
                             nclx->color_primary_white_y, 1.0};
    const cmsCIExyYTRIPLE primaries = {
        {nclx->color_primary_red_x, nclx->color_primary_red_y, 1.0},
        {nclx->color_primary_green_x, nclx->color_primary_green_y, 1.0},
        {nclx->color_primary_blue_x, nclx->color_primary_blue_y, 1.0}};
    heif_nclx_color_profile_free(nclx);
    const cmsFloat64Number srgb[5] = {2.4, 1.0 / 1.055, 0.055 / 1.055,
                                      1.0 / 12.92, 0.04045};
    cmsToneCurve* curve = cmsBuildParametricToneCurve(nullptr, 4, srgb);
    cmsToneCurve* curves[3] = {curve, curve, curve};
    cmsHPROFILE profile = cmsCreateRGBProfile(&white, &primaries, curves);
    cmsFreeToneCurve(curve);
    if (profile) return profile;
  }
  return cmsCreate_sRGBProfile();
}

// A matrix-shaper profile (every iPhone file) as its three curves, sampled
// per code value, and one matrix to linear sRGB.
struct MatrixShaper {
  std::array<std::vector<float>, 3> curve;
  float toSrgb[9];
};

bool matrixShaper(cmsHPROFILE profile, int maxCode, MatrixShaper& out) {
  if (cmsGetColorSpace(profile) != cmsSigRgbData || !cmsIsMatrixShaper(profile))
    return false;
  const auto* red =
      static_cast<const cmsCIEXYZ*>(cmsReadTag(profile, cmsSigRedColorantTag));
  const auto* green = static_cast<const cmsCIEXYZ*>(
      cmsReadTag(profile, cmsSigGreenColorantTag));
  const auto* blue =
      static_cast<const cmsCIEXYZ*>(cmsReadTag(profile, cmsSigBlueColorantTag));
  const cmsToneCurve* curves[3] = {
      static_cast<const cmsToneCurve*>(cmsReadTag(profile, cmsSigRedTRCTag)),
      static_cast<const cmsToneCurve*>(cmsReadTag(profile, cmsSigGreenTRCTag)),
      static_cast<const cmsToneCurve*>(cmsReadTag(profile, cmsSigBlueTRCTag))};
  if (!red || !green || !blue || !curves[0] || !curves[1] || !curves[2])
    return false;
  for (int c = 0; c < 3; ++c) {
    out.curve[size_t(c)].resize(size_t(maxCode) + 1);
    for (int i = 0; i <= maxCode; ++i)
      out.curve[size_t(c)][size_t(i)] =
          cmsEvalToneCurveFloat(curves[c], float(i) / float(maxCode));
  }
  // ICC colorants are D50 (PCS): XYZ D50 -> linear sRGB D65, Bradford-adapted.
  const double xyzToSrgb[9] = {3.1338561,  -1.6168667, -0.4906146,
                               -0.9787684, 1.9161415,  0.0334540,
                               0.0719453,  -0.2289914, 1.4052427};
  const cmsCIEXYZ* columns[3] = {red, green, blue};
  for (int row = 0; row < 3; ++row) {
    for (int col = 0; col < 3; ++col) {
      const double* m = xyzToSrgb + row * 3;
      out.toSrgb[row * 3 + col] =
          float(m[0] * columns[col]->X + m[1] * columns[col]->Y +
                m[2] * columns[col]->Z);
    }
  }
  return true;
}

cmsHPROFILE linearSrgbProfile() {
  const cmsCIExyY d65 = {0.3127, 0.3290, 1.0};
  const cmsCIExyYTRIPLE primaries = {
      {0.64, 0.33, 1.0}, {0.30, 0.60, 1.0}, {0.15, 0.06, 1.0}};
  cmsToneCurve* linear = cmsBuildGamma(nullptr, 1.0);
  cmsToneCurve* curves[3] = {linear, linear, linear};
  cmsHPROFILE profile = cmsCreateRGBProfile(&d65, &primaries, curves);
  cmsFreeToneCurve(linear);
  return profile;
}

}  // namespace

bool available() { return true; }

// shortcut: decodes at full size whatever maxEdge is (ImageDecoder scales
// after); fine on desktop, use the file's thumbnails if previews get slow.
LinearImage decode(const QString& path, int /*maxEdge*/) {
  LinearImage out;
  std::unique_ptr<heif_context, decltype(&heif_context_free)> context(
      heif_context_alloc(), heif_context_free);
  heif_error error = heif_context_read_from_file(
      context.get(), QFile::encodeName(path).constData(), nullptr);
  heif_image_handle* rawHandle = nullptr;
  if (!error.code)
    error = heif_context_get_primary_image_handle(context.get(), &rawHandle);
  if (error.code) {
    out.error = QString::fromUtf8(error.message);
    return out;
  }
  std::unique_ptr<heif_image_handle, decltype(&heif_image_handle_release)>
      handle(rawHandle, heif_image_handle_release);

  const int depth = heif_image_handle_get_luma_bits_per_pixel(handle.get());
  const bool deep = depth > 8;
  heif_image* rawImage = nullptr;
  // Applies the rotation / mirror properties: the pixels come out upright.
  error = heif_decode_image(
      handle.get(), &rawImage, heif_colorspace_RGB,
      deep ? heif_chroma_interleaved_RRGGBB_LE : heif_chroma_interleaved_RGB,
      nullptr);
  if (error.code) {
    out.error = QString::fromUtf8(error.message);
    return out;
  }
  std::unique_ptr<heif_image, decltype(&heif_image_release)> image(
      rawImage, heif_image_release);

  int stride = 0;
  const uint8_t* plane = heif_image_get_plane_readonly(
      image.get(), heif_channel_interleaved, &stride);
  const int width = heif_image_get_width(image.get(), heif_channel_interleaved);
  const int height =
      heif_image_get_height(image.get(), heif_channel_interleaved);
  if (!plane || width <= 0 || height <= 0) {
    out.error = QStringLiteral("no pixels");
    return out;
  }

  out.width = width;
  out.height = height;
  out.rgba.resize(size_t(width) * size_t(height) * 4);
  const int maxCode = (1 << (deep ? depth : 8)) - 1;
  auto sample = [&](const uint8_t* line, size_t i) {
    return std::min(
        deep ? int(line[2 * i]) | (int(line[2 * i + 1]) << 8) : int(line[i]),
        maxCode);
  };

  cmsHPROFILE source = sourceProfile(handle.get());
  MatrixShaper shaper;
  if (matrixShaper(source, maxCode, shaper)) {
    cmsCloseProfile(source);
    forRowBands(height, [&](int firstRow, int endRow) {
      for (int y = firstRow; y < endRow; ++y) {
        const uint8_t* line = plane + size_t(y) * size_t(stride);
        uint16_t* dst = out.rgba.data() + size_t(y) * size_t(width) * 4;
        for (int x = 0; x < width; ++x) {
          const float r = shaper.curve[0][size_t(sample(line, size_t(x) * 3))];
          const float g =
              shaper.curve[1][size_t(sample(line, size_t(x) * 3 + 1))];
          const float b =
              shaper.curve[2][size_t(sample(line, size_t(x) * 3 + 2))];
          const float* m = shaper.toSrgb;
          dst[4 * x] = toHalfBits(m[0] * r + m[1] * g + m[2] * b);
          dst[4 * x + 1] = toHalfBits(m[3] * r + m[4] * g + m[5] * b);
          dst[4 * x + 2] = toHalfBits(m[6] * r + m[7] * g + m[8] * b);
          dst[4 * x + 3] = 0x3c00;  // 1.0
        }
      }
    });
    return out;
  }

  // shortcut: other profiles (LUT-based ICC) go through lcms' float path,
  // ~10x slower; parallelise the rows if such files turn up.
  cmsHPROFILE target = linearSrgbProfile();
  // Floating-point output keeps the colours outside sRGB (unbounded).
  cmsHTRANSFORM transform =
      cmsCreateTransform(source, TYPE_RGB_16, target, TYPE_RGBA_HALF_FLT,
                         INTENT_RELATIVE_COLORIMETRIC, 0);
  cmsCloseProfile(source);
  cmsCloseProfile(target);
  if (!transform) {
    out = LinearImage();
    out.error = QStringLiteral("no colour transform");
    return out;
  }
  std::vector<uint16_t> row(size_t(width) * 3);
  const float scale = 65535.0f / float(maxCode);
  for (int y = 0; y < height; ++y) {
    const uint8_t* line = plane + size_t(y) * size_t(stride);
    for (size_t i = 0; i < row.size(); ++i)
      row[i] = uint16_t(float(sample(line, i)) * scale + 0.5f);
    cmsDoTransform(transform, row.data(),
                   out.rgba.data() + size_t(y) * size_t(width) * 4,
                   cmsUInt32Number(width));
  }
  cmsDeleteTransform(transform);
  return out;
}

}  // namespace photon::heif

#elif defined(Q_OS_ANDROID) || defined(__ANDROID__)

#include <android/bitmap.h>

#include <QJniEnvironment>
#include <QJniObject>
#include <cstring>

namespace photon::heif {

bool available() { return true; }

LinearImage decode(const QString& path, int maxEdge) {
  LinearImage out;
  // HeifDecoder.java: an RGBA_F16 bitmap in linear extended sRGB, upright.
  QJniObject bitmap = QJniObject::callStaticObjectMethod(
      "net/rblabs/photon/HeifDecoder", "decode",
      "(Ljava/lang/String;I)Landroid/graphics/Bitmap;",
      QJniObject::fromString(path).object<jstring>(), jint(maxEdge));
  QJniEnvironment env;
  if (env.checkAndClearExceptions() || !bitmap.isValid()) {
    out.error = QStringLiteral("the system decoder could not read the file");
    return out;
  }
  AndroidBitmapInfo info{};
  void* pixels = nullptr;
  if (AndroidBitmap_getInfo(env.jniEnv(), bitmap.object(), &info) !=
          ANDROID_BITMAP_RESULT_SUCCESS ||
      info.format != ANDROID_BITMAP_FORMAT_RGBA_F16 ||
      AndroidBitmap_lockPixels(env.jniEnv(), bitmap.object(), &pixels) !=
          ANDROID_BITMAP_RESULT_SUCCESS) {
    out.error = QStringLiteral("unexpected bitmap");
    bitmap.callMethod<void>("recycle");
    return out;
  }
  out.width = int(info.width);
  out.height = int(info.height);
  out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);
  for (int y = 0; y < out.height; ++y) {
    std::memcpy(out.rgba.data() + size_t(y) * size_t(out.width) * 4,
                static_cast<const uint8_t*>(pixels) + size_t(y) * info.stride,
                size_t(out.width) * 8);
  }
  AndroidBitmap_unlockPixels(env.jniEnv(), bitmap.object());
  bitmap.callMethod<void>("recycle");
  return out;
}

}  // namespace photon::heif

#elif !defined(PHOTON_HEIF_APPLE)

namespace photon::heif {

bool available() { return false; }

LinearImage decode(const QString&, int) {
  LinearImage out;
  out.error = QStringLiteral("built without a HEIF decoder");
  return out;
}

}  // namespace photon::heif

#endif
