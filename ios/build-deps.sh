#!/usr/bin/env bash
# Cross-builds Photon's C libraries for iOS (arm64) on macOS into a prefix,
# static, with pkg-config files the main CMake reads as on the desktop: LibRaw,
# lcms2, libtiff, libjpeg-turbo, x264, a minimal FFmpeg and OpenCV (the
# modules Photon uses), and MoltenVK (Vulkan on Metal, device only: GPU
# compute and ncnn). The iOS twin of android/build-deps.sh.
#   build-deps.sh <sdk> <prefix>      sdk: iphoneos | iphonesimulator
set -euo pipefail

SDK=$1
PREFIX=$2
IOS_MIN=17.0
LIBRAW=0.22.0
LCMS2=2.16
TIFF=4.7.0
HWY=1.4.0
BROTLI=1.2.1
JXL=0.13.0
# libjpeg-turbo: Qt's own version and API (qtbase/src/3rdparty/libjpeg, here
# 3.2.0 with the libjpeg 8 API). Everything is linked statically into one
# binary on iOS, so Qt's JPEG reader may call these functions: a different
# API version (struct layout) crashes it. Update both with Qt.
JPEG=3.2.0
FFMPEG=7.1.1
X264=b35605ace3ddf7c1a5d67a2eb553f034aef41d55  # stable branch, 2025-06-08
OPENCV=4.13.0
# MoltenVK's release has no simulator slice in its iOS archive: the
# simulator build runs the compute paths on the CPU.
MOLTENVK=1.4.2
MOLTENVK_SHA256=b5d947b1660e6e9fed40b9cd2387e160aaab9e80b775c0cef7e14059405178c1

# The simulator is x86_64 (run by Rosetta on Apple silicon): Qt's prebuilt
# iOS libraries have no arm64 simulator slice.
case $SDK in
  iphoneos) MINFLAG=-miphoneos-version-min=$IOS_MIN; ARCH=arm64; CPU=aarch64 ;;
  iphonesimulator) MINFLAG=-mios-simulator-version-min=$IOS_MIN; ARCH=x86_64; CPU=x86_64 ;;
  *) echo "unknown SDK $SDK" >&2; exit 1 ;;
esac
SYSROOT=$(xcrun --sdk "$SDK" --show-sdk-path)
HOST=$CPU-apple-darwin
JOBS=$(sysctl -n hw.ncpu)
WORK=$(mktemp -d)
mkdir -p "$PREFIX/lib/pkgconfig"
cd "$WORK"

fetch() { curl -fsSL --retry 5 --retry-all-errors "$1" | tar xz; }

cmake_build() {  # <source dir> <extra cmake args...>
  local src=$1; shift
  cmake -S "$src" -B "$src/build-$SDK" -G Ninja \
    -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_SYSTEM_PROCESSOR=$CPU -DCMAKE_OSX_SYSROOT="$SDK" -DCMAKE_OSX_ARCHITECTURES=$ARCH \
    -DCMAKE_OSX_DEPLOYMENT_TARGET=$IOS_MIN -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_FIND_ROOT_PATH="$PREFIX" "$@"
  cmake --build "$src/build-$SDK"
  cmake --install "$src/build-$SDK"
}

autotools_env() {
  export CC="$(xcrun --sdk "$SDK" -f clang) -arch $ARCH -isysroot $SYSROOT $MINFLAG"
  export CXX="$(xcrun --sdk "$SDK" -f clang++) -arch $ARCH -isysroot $SYSROOT $MINFLAG"
  export AR=$(xcrun --sdk "$SDK" -f ar) RANLIB=$(xcrun --sdk "$SDK" -f ranlib)
  export CFLAGS="-O2" CXXFLAGS="-O2"
  export CPPFLAGS="-I$PREFIX/include" LDFLAGS="-L$PREFIX/lib"
}

# libjpeg-turbo (libtiff and LibRaw use it; Photon links it directly too)
fetch https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/$JPEG/libjpeg-turbo-$JPEG.tar.gz
# The simulator builds (x86_64) skip the assembly: no nasm needed, test builds.
NOASM=$([ $ARCH = x86_64 ] && echo yes || true)
cmake_build libjpeg-turbo-$JPEG -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_TURBOJPEG=OFF -DWITH_JPEG8=ON \
  $([ -n "$NOASM" ] && echo -DWITH_SIMD=OFF)

# libtiff: JPEG and zlib (the SDK's) only
fetch https://download.osgeo.org/libtiff/tiff-$TIFF.tar.gz
cmake_build tiff-$TIFF -Dtiff-tools=OFF -Dtiff-tests=OFF -Dtiff-contrib=OFF -Dtiff-docs=OFF \
  -Djpeg=ON -Dzlib=ON -Dlzma=OFF -Dzstd=OFF -Dwebp=OFF -Dlerc=OFF -Dlibdeflate=OFF -Djbig=OFF -Dold-jpeg=OFF -Dcxx=OFF

# lcms2
fetch https://github.com/mm2/Little-CMS/releases/download/lcms$LCMS2/lcms2-$LCMS2.tar.gz
(cd lcms2-$LCMS2 && autotools_env && ./configure --host=$HOST --prefix="$PREFIX" \
   --enable-static --disable-shared --without-jpeg --without-tiff && make -j"$JOBS" install)

# LibRaw: no OpenMP (Apple's clang has none). zlib is the SDK's, described
# for its configure.
printf 'Name: zlib\nDescription: SDK zlib\nVersion: 1.2.12\nLibs: -lz\nCflags:\n' > "$PREFIX/lib/pkgconfig/zlib.pc"
fetch https://www.libraw.org/data/LibRaw-$LIBRAW.tar.gz
(cd LibRaw-$LIBRAW && autotools_env && PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" ./configure --host=$HOST --prefix="$PREFIX" \
   --enable-static --disable-shared --disable-openmp --disable-examples --enable-jpeg --enable-zlib --disable-lcms --disable-jasper \
   && make -j"$JOBS" install)

# libjxl (JPEG XL compressed DNGs: ProRAW from iOS 17 on), with highway and
# brotli; lcms2 (above) as its colour management. pkg-config finds them here.
# Their helper executables are plain binaries (no iOS app bundle to install).
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
fetch https://github.com/google/highway/archive/refs/tags/$HWY.tar.gz
cmake_build highway-$HWY -DCMAKE_MACOSX_BUNDLE=OFF -DCMAKE_INSTALL_LIBDIR=lib -DHWY_ENABLE_TESTS=OFF -DHWY_ENABLE_EXAMPLES=OFF -DHWY_ENABLE_CONTRIB=OFF
fetch https://github.com/google/brotli/archive/refs/tags/v$BROTLI.tar.gz
cmake_build brotli-$BROTLI -DCMAKE_MACOSX_BUNDLE=OFF -DCMAKE_INSTALL_LIBDIR=lib -DBROTLI_DISABLE_TESTS=ON -DBROTLI_BUILD_TOOLS=OFF
fetch https://github.com/libjxl/libjxl/archive/refs/tags/v$JXL.tar.gz
cmake_build libjxl-$JXL -DCMAKE_MACOSX_BUNDLE=OFF -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_TESTING=OFF \
  -DJPEGXL_ENABLE_TOOLS=OFF -DJPEGXL_ENABLE_DOXYGEN=OFF -DJPEGXL_ENABLE_MANPAGES=OFF \
  -DJPEGXL_ENABLE_BENCHMARK=OFF -DJPEGXL_ENABLE_EXAMPLES=OFF -DJPEGXL_ENABLE_JNI=OFF \
  -DJPEGXL_ENABLE_SJPEG=OFF -DJPEGXL_ENABLE_OPENEXR=OFF -DJPEGXL_ENABLE_SKCMS=OFF \
  -DJPEGXL_ENABLE_TRANSCODE_JPEG=OFF -DJPEGXL_BUNDLE_LIBPNG=OFF \
  -DJPEGXL_FORCE_SYSTEM_HWY=ON -DJPEGXL_FORCE_SYSTEM_BROTLI=ON -DJPEGXL_FORCE_SYSTEM_LCMS2=ON
unset PKG_CONFIG_LIBDIR

# x264 and a minimal FFmpeg for the edit video: the H.264 encoders (the
# hardware VideoToolbox one first, libx264 as the fallback), the MP4 muxer and
# swscale. No autodetected system libraries.
fetch https://code.videolan.org/videolan/x264/-/archive/$X264/x264-$X264.tar.gz
(cd x264-$X264 && autotools_env && AS="$CC" ./configure --host=$HOST --sysroot="$SYSROOT" --prefix="$PREFIX" \
   --enable-static --enable-pic --disable-cli --disable-opencl $([ -n "$NOASM" ] && echo --disable-asm) && make -j"$JOBS" install)
fetch https://ffmpeg.org/releases/ffmpeg-$FFMPEG.tar.gz
(cd ffmpeg-$FFMPEG && autotools_env && PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" ./configure \
   --prefix="$PREFIX" --target-os=darwin --arch=$CPU $([ -n "$NOASM" ] && echo --disable-asm) --enable-cross-compile --sysroot="$SYSROOT" \
   --cc="$CC" --cxx="$CXX" --ar="$AR" --ranlib="$RANLIB" \
   --pkg-config=pkg-config --enable-pic --enable-static --disable-shared --disable-autodetect \
   --disable-programs --disable-doc --disable-network --disable-avdevice --disable-avfilter \
   --disable-everything --enable-gpl --enable-libx264 --enable-encoder=libx264 \
   --enable-videotoolbox --enable-encoder=h264_videotoolbox \
   --enable-muxer=mp4 --enable-protocol=file --enable-swscale \
   --extra-cflags="-I$PREFIX/include" --extra-ldflags="-L$PREFIX/lib" \
   && make -j"$JOBS" install)

# OpenCV: the modules Photon uses (stitching and what it needs), static.
fetch https://github.com/opencv/opencv/archive/refs/tags/$OPENCV.tar.gz
cmake_build opencv-$OPENCV -DBUILD_LIST=core,imgproc,features2d,flann,calib3d,stitching \
  -DBUILD_opencv_apps=OFF -DBUILD_TESTS=OFF -DBUILD_PERF_TESTS=OFF -DBUILD_EXAMPLES=OFF -DBUILD_DOCS=OFF \
  -DBUILD_opencv_objc=OFF -DAPPLE_FRAMEWORK=OFF -DBUILD_ZLIB=OFF -DWITH_PNG=OFF -DWITH_JPEG=OFF -DWITH_TIFF=OFF \
  -DWITH_WEBP=OFF -DWITH_OPENEXR=OFF -DWITH_OPENJPEG=OFF -DWITH_JASPER=OFF -DWITH_IPP=OFF -DWITH_ITT=OFF \
  -DWITH_OPENCL=OFF -DWITH_EIGEN=OFF -DWITH_LAPACK=OFF -DWITH_PROTOBUF=OFF -DWITH_FFMPEG=OFF -DWITH_AVFOUNDATION=OFF \
  -DWITH_ADE=OFF -DOPENCV_GENERATE_PKGCONFIG=OFF

# MoltenVK (Apache-2.0): the static library; the Vulkan headers come from
# Homebrew's vulkan-headers.
if [ "$SDK" = iphoneos ]; then
  curl -fsSL --retry 5 --retry-all-errors -o MoltenVK-ios.tar \
    https://github.com/KhronosGroup/MoltenVK/releases/download/v$MOLTENVK/MoltenVK-ios.tar
  echo "$MOLTENVK_SHA256  MoltenVK-ios.tar" | shasum -a 256 -c -
  tar xf MoltenVK-ios.tar
  cp MoltenVK/MoltenVK/static/MoltenVK.xcframework/ios-arm64/libMoltenVK.a "$PREFIX/lib/"
  mkdir -p "$PREFIX/share/licenses" && cp MoltenVK/LICENSE "$PREFIX/share/licenses/MoltenVK.txt"
fi

# Every library here is static, so each .pc lists its whole link line in Libs
# (CMake reads only Libs). Apple frameworks are linked by CMakeLists.txt.
PC=$PREFIX/lib/pkgconfig
sed -i '' 's/^Libs: .*/Libs: -L${libdir} -lraw -ljpeg -lz -lm -lc++/; /^Libs.private/d; /^Requires.private/d' "$PC/libraw.pc"
sed -i '' 's/^Libs: .*/Libs: -L${libdir} -ltiff -ljpeg -lz -lm/; /^Libs.private/d; /^Requires.private/d' "$PC/libtiff-4.pc"
sed -i '' 's/^Libs: .*/Libs: -L${libdir} -llcms2 -lm/; /^Libs.private/d' "$PC/lcms2.pc"
sed -i '' 's|^Libs: .*|Libs: -L${libdir} -ljxl -ljxl_cms -lhwy -lbrotlienc -lbrotlidec -lbrotlicommon -llcms2 -lm -lc++|; /^Libs.private/d; /^Requires/d; s|^Cflags: .*|Cflags: -I${includedir} -DJXL_STATIC_DEFINE -DJXL_CMS_STATIC_DEFINE|' "$PC/libjxl.pc"
for f in libavcodec libavformat libavutil libswscale x264; do
  priv=$(sed -n 's/^Libs.private: *//p' "$PC/$f.pc")
  priv=$(echo "$priv" | sed -E 's/-framework [A-Za-z]+//g')
  sed -i '' "s|^Libs: \(.*\)|Libs: \1 $priv|; /^Libs.private/d" "$PC/$f.pc"
done
OCV_LIBS="-lopencv_stitching -lopencv_calib3d -lopencv_features2d -lopencv_flann -lopencv_imgproc -lopencv_core"
for a in "$PREFIX"/lib/opencv4/3rdparty/lib*.a; do
  [ -f "$a" ] && OCV_LIBS="$OCV_LIBS -l$(basename "$a" .a | sed 's/^lib//')"
done
cat > "$PC/opencv4.pc" <<OPENCV
Name: OpenCV
Description: OpenCV $OPENCV, static ($SDK)
Version: $OPENCV
Libs: -L$PREFIX/lib -L$PREFIX/lib/opencv4/3rdparty $OCV_LIBS -lz
Cflags: -I$PREFIX/include/opencv4
OPENCV

rm -rf "$WORK"
echo "deps for $SDK in $PREFIX"
