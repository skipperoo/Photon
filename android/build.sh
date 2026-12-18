#!/usr/bin/env bash
# Builds the Photon APK in the photon-android image (android/Dockerfile).
#   android/build.sh [abi]        abi: x86_64 (emulator, default) | arm64-v8a
# Output: build-android/<abi>/android-build/Photon-signed.apk
set -euo pipefail
ABI=${1:-x86_64}
ROOT=$(cd "$(dirname "$0")/.." && pwd)

# HOME (Gradle's cache) is kept in build-android/ across builds.
docker run --rm -u "$(id -u):$(id -g)" -e HOME=/src/build-android/.home \
  -v "$ROOT:/src" photon-android bash -c '
set -euo pipefail
mkdir -p "$HOME"
ABI='"$ABI"'
QT=/opt/Qt/$QT_VERSION
DEPS=/opt/android-deps/$ABI
# AI models: reuse the converted files of the desktop build when present (same
# bytes, no download); otherwise the configure step fetches and converts them.
MODELS=
[ -f /src/build/models/isnet_general_use.ncnn.bin ] && MODELS=-DPHOTON_AI_MODEL_SOURCE_DIR=/src/build/models
# The cross-built prefix: absolute paths in its .pc files are used as they are.
export PKG_CONFIG_LIBDIR=$DEPS/lib/pkgconfig PKG_CONFIG_PATH= PKG_CONFIG_SYSROOT_DIR=/
$QT/android_${ABI//-/_}/bin/qt-cmake -S /src -B /src/build-android/$ABI -G Ninja \
  -DQT_HOST_PATH=$QT/gcc_64 \
  -DANDROID_SDK_ROOT=$ANDROID_SDK_ROOT -DANDROID_NDK_ROOT=$ANDROID_NDK_ROOT \
  -DCMAKE_BUILD_TYPE=Debug "-DCMAKE_CXX_FLAGS_DEBUG=-O2 -g" "-DCMAKE_C_FLAGS_DEBUG=-O2 -g" \
  "-DCMAKE_FIND_ROOT_PATH=$DEPS;/opt/opencv-android" \
  -DPHOTON_ENABLE_REMOTE=OFF -DPHOTON_ENABLE_VIDEO_EXPORT=ON -DPHOTON_ENABLE_AI_DENOISE=ON \
  -DPHOTON_BUILD_TESTS=OFF $MODELS
cmake --build /src/build-android/$ABI --target apk
# A debuggable APK (Debug type, optimised code) so `adb shell run-as` can read
# the log and the albums; signed with a local debug key (made once, kept in
# build-android/) so the signature stays the same across rebuilds.
KS=/src/build-android/debug.keystore
[ -f $KS ] || keytool -genkeypair -keystore $KS -storepass android -keypass android -alias debug \
  -dname "CN=Photon debug" -keyalg RSA -keysize 2048 -validity 10000 > /dev/null
OUT=/src/build-android/$ABI/android-build
$ANDROID_SDK_ROOT/build-tools/*/apksigner sign --ks $KS --ks-pass pass:android \
  --out $OUT/Photon-signed.apk $OUT/build/outputs/apk/debug/android-build-debug.apk
echo "APK: build-android/$ABI/android-build/Photon-signed.apk"
'

