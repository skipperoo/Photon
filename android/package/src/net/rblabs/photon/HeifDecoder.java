package net.rblabs.photon;

import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.ColorSpace;
import android.graphics.ImageDecoder;
import android.util.Size;

import java.io.File;

// HEIC / HEIF stills through the system decoder (src/engine/HeifDecoder.cpp).
public final class HeifDecoder {
    private HeifDecoder() {}

    // An RGBA_F16 bitmap in linear extended sRGB (wide-gamut colours keep
    // values outside [0, 1]), upright, its long edge at most maxEdge when
    // > 0. Null when the file cannot be decoded.
    public static Bitmap decode(String path, int maxEdge) {
        final ColorSpace linear = ColorSpace.get(ColorSpace.Named.LINEAR_EXTENDED_SRGB);
        try {
            Bitmap decoded = ImageDecoder.decodeBitmap(ImageDecoder.createSource(new File(path)),
                    (decoder, info, source) -> {
                        decoder.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
                        decoder.setTargetColorSpace(linear);
                        Size size = info.getSize();
                        int longEdge = Math.max(size.getWidth(), size.getHeight());
                        if (maxEdge > 0 && longEdge > maxEdge) {
                            double k = (double) maxEdge / longEdge;
                            decoder.setTargetSize(Math.max(1, (int) Math.round(size.getWidth() * k)),
                                    Math.max(1, (int) Math.round(size.getHeight() * k)));
                        }
                    });
            if (decoded.getConfig() == Bitmap.Config.RGBA_F16 && linear.equals(decoded.getColorSpace()))
                return decoded;
            // The decoder kept 8 bits: convert through Skia.
            Bitmap converted = Bitmap.createBitmap(decoded.getWidth(), decoded.getHeight(),
                    Bitmap.Config.RGBA_F16, false, linear);
            new Canvas(converted).drawBitmap(decoded, 0, 0, null);
            decoded.recycle();
            return converted;
        } catch (Exception | OutOfMemoryError e) {
            return null;  // ImageDecoder.cpp logs the failure
        }
    }
}
