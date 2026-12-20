#!/usr/bin/env bash
# Builds Photon for iOS / iPadOS on macOS (Xcode, Qt for iOS and the macOS
# host Qt, deps from ios/build-deps.sh).
#   ios/build.sh <sdk> <qt dir> <deps prefix>
#     sdk: iphonesimulator (x86_64 simulator) | iphoneos (device, unsigned)
#     qt dir: the Qt version folder holding ios/ and macos/ (aqt layout)
# Output: build-ios/<sdk>/Release-<sdk>/Photon.app, and for iphoneos an
# unsigned build-ios/Photon-unsigned.ipa to sign while sideloading.
set -euo pipefail
SDK=$1
QT=$2
DEPS=$3
ROOT=$(cd "$(dirname "$0")/.." && pwd)
BUILD=$ROOT/build-ios/$SDK
ARCH=$([ "$SDK" = iphonesimulator ] && echo x86_64 || echo arm64)  # see build-deps.sh
VULKAN_HEADERS=$(brew --prefix vulkan-headers)/include

# ccache, when installed: the Xcode generator ignores compiler launchers, so
# Xcode's compiler settings point at wrappers (linking stays plain clang).
CCACHE_ARGS=()
if command -v ccache >/dev/null; then
  WRAP=$ROOT/build-ios/ccache-bin
  mkdir -p "$WRAP"
  for c in clang clang++; do
    printf '#!/bin/sh\nexec ccache "%s" "$@"\n' "$(xcrun -f "$c")" > "$WRAP/$c"
    chmod +x "$WRAP/$c"
  done
  # Paths below the checkout and Xcode's per-build module and index details
  # must not split the cache.
  export CCACHE_BASEDIR=$ROOT CCACHE_COMPILERCHECK=content CCACHE_NOHASHDIR=1 \
    CCACHE_SLOPPINESS=modules,pch_defines,time_macros,include_file_mtime,include_file_ctime,clang_index_store,ivfsoverlay,system_headers
  CCACHE_ARGS=(-DCMAKE_XCODE_ATTRIBUTE_CC="$WRAP/clang" -DCMAKE_XCODE_ATTRIBUTE_CPLUSPLUS="$WRAP/clang++"
               -DCMAKE_XCODE_ATTRIBUTE_LD="$(xcrun -f clang)" -DCMAKE_XCODE_ATTRIBUTE_LDPLUSPLUS="$(xcrun -f clang++)"
               -DCMAKE_XCODE_ATTRIBUTE_COMPILER_INDEX_STORE_ENABLE=NO)
fi

# The cross-built prefix: absolute paths in its .pc files are used as they are.
export PKG_CONFIG_LIBDIR=$DEPS/lib/pkgconfig PKG_CONFIG_PATH=
"$QT/ios/bin/qt-cmake" -S "$ROOT" -B "$BUILD" -G Xcode \
  -DQT_HOST_PATH="$QT/macos" \
  -DCMAKE_OSX_SYSROOT="$SDK" -DCMAKE_OSX_ARCHITECTURES=$ARCH -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 \
  "-DCMAKE_FIND_ROOT_PATH=$DEPS" -DPHOTON_VULKAN_INCLUDE_DIR="$VULKAN_HEADERS" \
  -DPHOTON_ENABLE_REMOTE=OFF -DPHOTON_ENABLE_VIDEO_EXPORT=ON -DPHOTON_ENABLE_AI_DENOISE=ON \
  -DPHOTON_BUILD_TESTS=OFF "${CCACHE_ARGS[@]}"
cmake --build "$BUILD" --config Release -- -sdk "$SDK" CODE_SIGNING_ALLOWED=NO -quiet

APP=$(find "$BUILD" -name Photon.app -type d -path "*Release-$SDK*" | head -1)
echo "app: $APP"
if [ "$SDK" = iphoneos ]; then
  STAGE=$(mktemp -d)
  mkdir "$STAGE/Payload"
  cp -R "$APP" "$STAGE/Payload/"
  (cd "$STAGE" && zip -qry "$ROOT/build-ios/Photon-unsigned.ipa" Payload)
  rm -rf "$STAGE"
  echo "ipa: build-ios/Photon-unsigned.ipa"
fi
