#pragma once

#include <QRectF>
#include <algorithm>
#include <cmath>

namespace photon::geometry {

// The crop rect (normalized to the straightened photo's bounding box) kept
// inside the photo, so no corner of the bounding box shows. w, h: the photo
// before the straighten (after the 90° steps and flips); deg: the straighten.
//
// The crop tool enforces this while it is open; settings saved or pasted
// without it (another photo's straighten, an older edit) could ask for a rect
// past the photo's edges, which the bake, the export and the masks would then
// fill with black. A full rect becomes the tool's own auto crop (the photo's
// aspect, centred); any other rect shrinks about its centre until it fits.
inline QRectF fitCropToImage(const QRectF& crop, double w, double h,
                             double deg) {
  if (std::abs(deg) <= 0.01 || w <= 0 || h <= 0) return crop;
  const double rad = deg * M_PI / 180.0;
  const double c = std::cos(rad), s = std::sin(rad);
  const double bw = w * std::abs(c) + h * std::abs(s);
  const double bh = w * std::abs(s) + h * std::abs(c);
  // The crop tool's tolerance (0.0005 of the frame) plus the bake's pixel
  // rounding: rects the tool accepted stay as they are.
  const double accepted = 0.0005 * std::max(bw, bh) + 1.0;
  auto inside = [&](double nx, double ny, double tol) {
    const double px = nx * bw - bw / 2, py = ny * bh - bh / 2;
    // Undo QTransform::rotate(deg) (y down).
    const double ux = px * c + py * s, uy = -px * s + py * c;
    return std::abs(ux) <= w / 2 + tol && std::abs(uy) <= h / 2 + tol;
  };

  const double k = std::min(w / bw, h / bh);  // auto crop, the tool's formula
  const double aw = w * k / bw, ah = h * k / bh;
  const QRectF autoRect((1 - aw) / 2, (1 - ah) / 2, aw, ah);

  const double x0 = std::clamp(crop.left(), 0.0, 1.0);
  const double y0 = std::clamp(crop.top(), 0.0, 1.0);
  const double x1 = std::clamp(crop.right(), 0.0, 1.0);
  const double y1 = std::clamp(crop.bottom(), 0.0, 1.0);
  if (x1 - x0 >= 0.999 && y1 - y0 >= 0.999) return autoRect;
  if (x1 <= x0 || y1 <= y0) return crop;

  const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
  const double hw = (x1 - x0) / 2, hh = (y1 - y0) / 2;
  auto fits = [&](double t, double tol) {
    return inside(cx - hw * t, cy - hh * t, tol) && inside(cx + hw * t, cy - hh * t, tol) &&
           inside(cx + hw * t, cy + hh * t, tol) && inside(cx - hw * t, cy + hh * t, tol);
  };
  if (fits(1.0, accepted)) return crop;
  if (!inside(cx, cy, 0.0)) return autoRect;
  double lo = 0.0, hi = 1.0;  // the photo is convex: fitting is monotonic in t
  for (int i = 0; i < 40; ++i) {
    const double mid = (lo + hi) / 2;
    (fits(mid, 0.0) ? lo : hi) = mid;  // a shrunk rect fits exactly
  }
  return QRectF(cx - hw * lo, cy - hh * lo, 2 * hw * lo, 2 * hh * lo);
}

}  // namespace photon::geometry
