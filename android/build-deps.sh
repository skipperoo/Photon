#!/usr/bin/env bash
# Cross-builds Photon's C libraries for one Android ABI into a prefix, static
# and position-independent, with pkg-config files the main CMake reads as on
# the desktop. Also writes an opencv4.pc for the prebuilt OpenCV Android SDK.
#   build-deps.sh <abi> <prefix>      abi: x86_64 | arm64-v8a
set -euo pipefail

ABI=$1
PREFIX=$2
API=28  # Qt 6.11's minimum
LIBRAW=0.22.0
LCMS2=2.16
TIFF=4.7.0
HWY=1.4.0
BROTLI=1.2.1
JXL=0.13.0
JPEG=3.1.0
FFMPEG=7.1.1
X264=b35605ace3ddf7c1a5d67a2eb553f034aef41d55  # stable branch, 2025-06-08

case $ABI in
  x86_64) TRIPLE=x86_64-linux-android; ARCH=x86_64 ;;
  arm64-v8a) TRIPLE=aarch64-linux-android; ARCH=aarch64 ;;
  *) echo "unknown ABI $ABI" >&2; exit 1 ;;
esac

TC=$ANDROID_NDK_ROOT/build/cmake/android.toolchain.cmake
BIN=$ANDROID_NDK_ROOT/toolchains/llvm/prebuilt/linux-x86_64/bin
WORK=$(mktemp -d)
mkdir -p "$PREFIX"
cd "$WORK"

fetch() { curl -fsSL --retry 5 --retry-all-errors "$1" | tar xz; }

cmake_build() {  # <source dir> <extra cmake args...>
  local src=$1; shift
  cmake -S "$src" -B "$src/build-$ABI" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="$TC" -DANDROID_ABI="$ABI" -DANDROID_PLATFORM=$API \
    -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PREFIX" \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_FIND_ROOT_PATH="$PREFIX" "$@"
  cmake --build "$src/build-$ABI"
  cmake --install "$src/build-$ABI"
}

autotools_env() {
  export CC="$BIN/${TRIPLE}${API}-clang" CXX="$BIN/${TRIPLE}${API}-clang++"
  export AR="$BIN/llvm-ar" RANLIB="$BIN/llvm-ranlib" STRIP="$BIN/llvm-strip"
  export CFLAGS="-O2 -fPIC" CXXFLAGS="-O2 -fPIC"
  export CPPFLAGS="-I$PREFIX/include" LDFLAGS="-L$PREFIX/lib"
}

# libjpeg-turbo (libtiff and LibRaw use it; Photon links it directly too)
fetch https://github.com/libjpeg-turbo/libjpeg-turbo/releases/download/$JPEG/libjpeg-turbo-$JPEG.tar.gz
cmake_build libjpeg-turbo-$JPEG -DENABLE_SHARED=OFF -DENABLE_STATIC=ON -DWITH_TURBOJPEG=OFF

# libtiff: JPEG and zlib (the NDK's) only
fetch https://download.osgeo.org/libtiff/tiff-$TIFF.tar.gz
cmake_build tiff-$TIFF -Dtiff-tools=OFF -Dtiff-tests=OFF -Dtiff-contrib=OFF -Dtiff-docs=OFF \
  -Djpeg=ON -Dzlib=ON -Dlzma=OFF -Dzstd=OFF -Dwebp=OFF -Dlerc=OFF -Dlibdeflate=OFF -Djbig=OFF -Dold-jpeg=OFF -Dcxx=OFF

# lcms2
fetch https://github.com/mm2/Little-CMS/releases/download/lcms$LCMS2/lcms2-$LCMS2.tar.gz
(cd lcms2-$LCMS2 && autotools_env && ./configure --host=$TRIPLE --prefix="$PREFIX" \
   --enable-static --disable-shared --without-jpeg --without-tiff && make -j"$(nproc)" install)

# LibRaw: no OpenMP (LibRaw's own threads off; Photon parallelises around it).
# Its configure finds zlib (deflate-compressed DNGs) through pkg-config: the
# NDK's own libz, described here.
mkdir -p "$PREFIX/lib/pkgconfig"
printf 'Name: zlib\nDescription: NDK zlib\nVersion: 1.2.13\nLibs: -lz\nCflags:\n' > "$PREFIX/lib/pkgconfig/zlib.pc"
fetch https://www.libraw.org/data/LibRaw-$LIBRAW.tar.gz
(cd LibRaw-$LIBRAW && autotools_env && PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" ./configure --host=$TRIPLE --prefix="$PREFIX" \
   --enable-static --disable-shared --disable-openmp --disable-examples --enable-jpeg --enable-zlib --disable-lcms --disable-jasper \
   && make -j"$(nproc)" install)

# libjxl (JPEG XL compressed DNGs: ProRAW from iOS 17 on), with highway and
# brotli; lcms2 (above) as its colour management. pkg-config finds them here.
export PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig"
fetch https://github.com/google/highway/archive/refs/tags/$HWY.tar.gz
cmake_build highway-$HWY -DCMAKE_INSTALL_LIBDIR=lib -DHWY_ENABLE_TESTS=OFF -DHWY_ENABLE_EXAMPLES=OFF -DHWY_ENABLE_CONTRIB=OFF
fetch https://github.com/google/brotli/archive/refs/tags/v$BROTLI.tar.gz
cmake_build brotli-$BROTLI -DCMAKE_INSTALL_LIBDIR=lib -DBROTLI_DISABLE_TESTS=ON -DBROTLI_BUILD_TOOLS=OFF
fetch https://github.com/libjxl/libjxl/archive/refs/tags/v$JXL.tar.gz
cmake_build libjxl-$JXL -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_TESTING=OFF \
  -DJPEGXL_ENABLE_TOOLS=OFF -DJPEGXL_ENABLE_DOXYGEN=OFF -DJPEGXL_ENABLE_MANPAGES=OFF \
  -DJPEGXL_ENABLE_BENCHMARK=OFF -DJPEGXL_ENABLE_EXAMPLES=OFF -DJPEGXL_ENABLE_JNI=OFF \
  -DJPEGXL_ENABLE_SJPEG=OFF -DJPEGXL_ENABLE_OPENEXR=OFF -DJPEGXL_ENABLE_SKCMS=OFF \
  -DJPEGXL_ENABLE_TRANSCODE_JPEG=OFF -DJPEGXL_BUNDLE_LIBPNG=OFF \
  -DJPEGXL_FORCE_SYSTEM_HWY=ON -DJPEGXL_FORCE_SYSTEM_BROTLI=ON -DJPEGXL_FORCE_SYSTEM_LCMS2=ON
unset PKG_CONFIG_LIBDIR

# x264 and a minimal FFmpeg for the edit video: the H.264 encoder, the MP4
# muxer and swscale (GPL with x264, as the desktop builds' FFmpeg). x86_64
# (the emulator) without FFmpeg's assembly: its swscale code is not PIC.
fetch https://code.videolan.org/videolan/x264/-/archive/$X264/x264-$X264.tar.gz
(cd x264-$X264 && autotools_env && AS=$([ $ARCH = x86_64 ] && echo nasm || echo "$CC") \
   ./configure --host=$TRIPLE --cross-prefix="$BIN/llvm-" --prefix="$PREFIX" \
   --enable-static --enable-pic --disable-cli --disable-opencl && make -j"$(nproc)" install)
fetch https://ffmpeg.org/releases/ffmpeg-$FFMPEG.tar.gz
(cd ffmpeg-$FFMPEG && autotools_env && PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig" ./configure \
   --prefix="$PREFIX" --target-os=android --arch=$ARCH --enable-cross-compile \
   --cc="$CC" --cxx="$CXX" --ar="$AR" --ranlib="$RANLIB" --strip="$STRIP" --nm="$BIN/llvm-nm" \
   --pkg-config=pkg-config --enable-pic --enable-static --disable-shared \
   --disable-programs --disable-doc --disable-network --disable-avdevice --disable-avfilter \
   --disable-everything --enable-gpl --enable-libx264 --enable-encoder=libx264 \
   --enable-muxer=mp4 --enable-protocol=file --enable-swscale \
   --extra-cflags="-I$PREFIX/include" --extra-ldflags="-L$PREFIX/lib" \
   $([ $ARCH = x86_64 ] && echo --disable-asm) \
   && make -j"$(nproc)" install)

# Every library here is static, so each .pc lists its whole link line in Libs
# (CMake reads only Libs): the private dependencies move in, and LibRaw's
# -lstdc++ goes (the NDK's is a stub; Qt and OpenCV use libc++_shared).
PC=$PREFIX/lib/pkgconfig
sed -i 's/^Libs: .*/Libs: -L${libdir} -lraw -ljpeg -lz -lm/; /^Libs.private/d; /^Requires.private/d' "$PC/libraw.pc"
sed -i 's/^Libs: .*/Libs: -L${libdir} -ltiff -ljpeg -lz -lm/; /^Libs.private/d; /^Requires.private/d' "$PC/libtiff-4.pc"
sed -i 's/^Libs: .*/Libs: -L${libdir} -llcms2 -lm/; /^Libs.private/d' "$PC/lcms2.pc"
sed -i 's|^Libs: .*|Libs: -L${libdir} -ljxl -ljxl_cms -lhwy -lbrotlienc -lbrotlidec -lbrotlicommon -llcms2 -lm|; /^Libs.private/d; /^Requires/d; s|^Cflags: .*|Cflags: -I${includedir} -DJXL_STATIC_DEFINE -DJXL_CMS_STATIC_DEFINE|' "$PC/libjxl.pc"
# FFmpeg: its private libraries (x264, libm, ...) onto Libs.
for f in libavcodec libavformat libavutil libswscale x264; do
  priv=$(sed -n 's/^Libs.private: *//p' "$PC/$f.pc" | sed 's/-lpthread//g')  # in bionic libc
  sed -i "s|^Libs: \(.*\)|Libs: \1 $priv|; /^Libs.private/d" "$PC/$f.pc"
done

# OpenCV: the SDK's static modules (its libopencv_java4.so does not export
# the stitching classes) and the 3rdparty libraries they need on this ABI.
OCV=/opt/opencv-android/sdk/native
OCV_LIBS="-lopencv_stitching -lopencv_calib3d -lopencv_features2d -lopencv_flann -lopencv_imgproc -lopencv_core"
for l in ipphal ippiw ippicv tegra_hal kleidicv_hal kleidicv_thread kleidicv tbb ittnotify cpufeatures; do
  if [ -f "$OCV/3rdparty/libs/$ABI/lib$l.a" ]; then OCV_LIBS="$OCV_LIBS -l$l"; fi
done
cat > "$PC/opencv4.pc" <<OPENCV
Name: OpenCV
Description: OpenCV Android SDK, static ($ABI)
Version: 4
Libs: -L$OCV/staticlibs/$ABI -L$OCV/3rdparty/libs/$ABI $OCV_LIBS -ldl -llog -lz -lm
Cflags: -I$OCV/jni/include
OPENCV

rm -rf "$WORK"
echo "deps for $ABI in $PREFIX"
