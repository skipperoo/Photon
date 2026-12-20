#include "HeifDecoder.h"

#import <CoreGraphics/CoreGraphics.h>
#import <Foundation/Foundation.h>
#import <ImageIO/ImageIO.h>

#include <algorithm>

// HEIC / HEIF through ImageIO (iOS, macOS).
namespace photon::heif {

bool available() { return true; }

LinearImage decode(const QString& path, int maxEdge) {
  LinearImage out;
  @autoreleasepool {
    NSURL* url = [NSURL fileURLWithPath:path.toNSString()];
    CGImageSourceRef source = CGImageSourceCreateWithURL((__bridge CFURLRef)url, nullptr);
    if (!source) {
      out.error = QStringLiteral("ImageIO cannot open the file");
      return out;
    }
    NSDictionary* properties =
        CFBridgingRelease(CGImageSourceCopyPropertiesAtIndex(source, 0, nullptr));
    const int width = [properties[(id)kCGImagePropertyPixelWidth] intValue];
    const int height = [properties[(id)kCGImagePropertyPixelHeight] intValue];
    const int longEdge = std::max(width, height);

    CGImageRef image = nullptr;
    if (maxEdge > 0 && longEdge > maxEdge) {
      // Scaled while decoding and turned upright.
      NSDictionary* options = @{
        (id)kCGImageSourceCreateThumbnailFromImageAlways : @YES,
        (id)kCGImageSourceCreateThumbnailWithTransform : @YES,
        (id)kCGImageSourceThumbnailMaxPixelSize : @(maxEdge),
      };
      image = CGImageSourceCreateThumbnailAtIndex(source, 0, (__bridge CFDictionaryRef)options);
    } else {
      // Full size at the file's bit depth; ImageDecoder applies the orientation.
      image = CGImageSourceCreateImageAtIndex(source, 0, nullptr);
      NSNumber* orientation = properties[(id)kCGImagePropertyOrientation];
      if (orientation) out.orientation = std::clamp(orientation.intValue, 1, 8);
    }
    CFRelease(source);
    if (!image) {
      out.error = QStringLiteral("ImageIO cannot decode the file");
      return out;
    }

    out.width = int(CGImageGetWidth(image));
    out.height = int(CGImageGetHeight(image));
    out.rgba.resize(size_t(out.width) * size_t(out.height) * 4);
    // Half floats, linear extended sRGB: CoreGraphics converts from the file's
    // profile (Display P3 on iPhones) without clipping the gamut.
    CGColorSpaceRef linear = CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearSRGB);
    CGContextRef context = CGBitmapContextCreate(
        out.rgba.data(), size_t(out.width), size_t(out.height), 16, size_t(out.width) * 8, linear,
        kCGImageAlphaNoneSkipLast | kCGBitmapFloatComponents | kCGBitmapByteOrder16Little);
    CGColorSpaceRelease(linear);
    if (!context) {
      CGImageRelease(image);
      out = LinearImage();
      out.error = QStringLiteral("no half-float bitmap context");
      return out;
    }
    CGContextSetBlendMode(context, kCGBlendModeCopy);
    CGContextDrawImage(context, CGRectMake(0, 0, out.width, out.height), image);
    CGContextRelease(context);
    CGImageRelease(image);
  }
  return out;
}

}  // namespace photon::heif
