#!/usr/bin/env bash
# Builds libjxl (JPEG XL decoding for ProRAW DNGs, src/engine/JxlDng.h) and
# what it needs (highway, brotli) as static libraries into a prefix, for
# systems without a libjxl package (Ubuntu 22.04: the Linux release build).
# lcms2 comes from the system. Then:
#   PKG_CONFIG_PATH=<prefix>/lib/pkgconfig cmake ...
#   build-libjxl.sh <prefix>
set -euo pipefail

PREFIX=$(realpath -m "$1")
HWY=1.4.0
BROTLI=1.2.1
JXL=0.13.0

WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK"
fetch() { curl -fsSL --retry 5 --retry-all-errors "$1" | tar xz; }

cmake_build() {  # <source dir> <extra cmake args...>
  local src=$1; shift
  cmake -S "$src" -B "$src/build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF \
    -DCMAKE_POSITION_INDEPENDENT_CODE=ON -DCMAKE_PREFIX_PATH="$PREFIX" "$@"
  cmake --build "$src/build"
  cmake --install "$src/build"
}

export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig${PKG_CONFIG_PATH:+:$PKG_CONFIG_PATH}"
fetch https://github.com/google/highway/archive/refs/tags/$HWY.tar.gz
cmake_build highway-$HWY -DHWY_ENABLE_TESTS=OFF -DHWY_ENABLE_EXAMPLES=OFF -DHWY_ENABLE_CONTRIB=OFF
fetch https://github.com/google/brotli/archive/refs/tags/v$BROTLI.tar.gz
cmake_build brotli-$BROTLI -DBROTLI_DISABLE_TESTS=ON -DBROTLI_BUILD_TOOLS=OFF
fetch https://github.com/libjxl/libjxl/archive/refs/tags/v$JXL.tar.gz
cmake_build libjxl-$JXL -DBUILD_TESTING=OFF -DJPEGXL_STATIC=OFF \
  -DJPEGXL_ENABLE_TOOLS=OFF -DJPEGXL_ENABLE_DOXYGEN=OFF -DJPEGXL_ENABLE_MANPAGES=OFF \
  -DJPEGXL_ENABLE_BENCHMARK=OFF -DJPEGXL_ENABLE_EXAMPLES=OFF -DJPEGXL_ENABLE_JNI=OFF \
  -DJPEGXL_ENABLE_SJPEG=OFF -DJPEGXL_ENABLE_OPENEXR=OFF -DJPEGXL_ENABLE_SKCMS=OFF \
  -DJPEGXL_ENABLE_TRANSCODE_JPEG=OFF -DJPEGXL_BUNDLE_LIBPNG=OFF \
  -DJPEGXL_FORCE_SYSTEM_HWY=ON -DJPEGXL_FORCE_SYSTEM_BROTLI=ON -DJPEGXL_FORCE_SYSTEM_LCMS2=ON

# Static: CMake reads only Libs and Cflags, so they carry the whole link line.
sed -i 's|^Libs: .*|Libs: -L${libdir} -ljxl -ljxl_cms -lhwy -lbrotlienc -lbrotlidec -lbrotlicommon -llcms2 -lstdc++ -lm -lpthread|; /^Libs.private/d; /^Requires/d; s|^Cflags: .*|Cflags: -I${includedir} -DJXL_STATIC_DEFINE -DJXL_CMS_STATIC_DEFINE|' \
  "$PREFIX/lib/pkgconfig/libjxl.pc"
echo "libjxl $JXL in $PREFIX"
