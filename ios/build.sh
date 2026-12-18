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

# The cross-built prefix: absolute paths in its .pc files are used as they are.
export PKG_CONFIG_LIBDIR=$DEPS/lib/pkgconfig PKG_CONFIG_PATH=
"$QT/ios/bin/qt-cmake" -S "$ROOT" -B "$BUILD" -G Xcode \
  -DQT_HOST_PATH="$QT/macos" \
  -DCMAKE_OSX_SYSROOT="$SDK" -DCMAKE_OSX_ARCHITECTURES=$ARCH -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 \
  "-DCMAKE_FIND_ROOT_PATH=$DEPS" -DPHOTON_VULKAN_INCLUDE_DIR="$VULKAN_HEADERS" \
  -DPHOTON_ENABLE_REMOTE=OFF -DPHOTON_ENABLE_VIDEO_EXPORT=ON -DPHOTON_ENABLE_AI_DENOISE=ON \
  -DPHOTON_BUILD_TESTS=OFF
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
