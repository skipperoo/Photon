# Android build environment for Photon: Qt for Android, the NDK Qt is built
# with, and Photon's C libraries cross-built for each ABI. Nothing on the host.
#   docker build -t photon-android android
#   android/build.sh            (configures and builds build-android/<abi>)
FROM ubuntu:24.04

ARG QT_VERSION=6.11.2
ARG NDK_VERSION=27.2.12479018
ARG ANDROID_PLATFORM=android-36
ARG BUILD_TOOLS=36.0.0
ARG CMDLINE_TOOLS=11076708
ARG OPENCV_VERSION=4.13.0
ARG ABIS="x86_64 arm64-v8a"

ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        openjdk-21-jdk-headless python3 python3-venv curl ca-certificates unzip xz-utils git \
        cmake ninja-build make build-essential pkg-config nasm file \
        libgl1 libegl1 libxkbcommon0 libfontconfig1 libglib2.0-0 libdbus-1-3 \
    && rm -rf /var/lib/apt/lists/*

# Qt: the desktop kit (host tools: moc, rcc, qsb, qmlcachegen) and the Android kits.
RUN python3 -m venv /opt/aqt && /opt/aqt/bin/pip install --no-cache-dir aqtinstall \
    && /opt/aqt/bin/aqt install-qt linux desktop ${QT_VERSION} linux_gcc_64 -m qtshadertools -O /opt/Qt \
    && for abi in ${ABIS}; do \
         /opt/aqt/bin/aqt install-qt all_os android ${QT_VERSION} android_$(echo $abi | tr - _) \
           -m qtshadertools -O /opt/Qt || exit 1; \
       done \
    && rm -rf /root/.cache

# Android SDK: platform, build tools and the NDK Qt is built with.
ENV ANDROID_SDK_ROOT=/opt/android-sdk
ENV ANDROID_NDK_ROOT=/opt/android-sdk/ndk/${NDK_VERSION}
RUN mkdir -p ${ANDROID_SDK_ROOT}/cmdline-tools \
    && curl -fsSL -o /tmp/clt.zip https://dl.google.com/android/repository/commandlinetools-linux-${CMDLINE_TOOLS}_latest.zip \
    && unzip -q /tmp/clt.zip -d ${ANDROID_SDK_ROOT}/cmdline-tools && mv ${ANDROID_SDK_ROOT}/cmdline-tools/cmdline-tools ${ANDROID_SDK_ROOT}/cmdline-tools/latest \
    && rm /tmp/clt.zip \
    && yes | ${ANDROID_SDK_ROOT}/cmdline-tools/latest/bin/sdkmanager --licenses > /dev/null \
    && ${ANDROID_SDK_ROOT}/cmdline-tools/latest/bin/sdkmanager \
         "platforms;${ANDROID_PLATFORM}" "build-tools;${BUILD_TOOLS}" "ndk;${NDK_VERSION}" "platform-tools"

# OpenCV: the official prebuilt Android SDK (libopencv_java4.so holds every module).
RUN curl -fsSL -o /tmp/ocv.zip https://github.com/opencv/opencv/releases/download/${OPENCV_VERSION}/opencv-${OPENCV_VERSION}-android-sdk.zip \
    && unzip -q /tmp/ocv.zip -d /opt && mv /opt/OpenCV-android-sdk /opt/opencv-android && rm /tmp/ocv.zip

# LibRaw, lcms2, libtiff, libjpeg-turbo: static, one prefix per ABI.
COPY build-deps.sh /opt/build-deps.sh
RUN for abi in ${ABIS}; do bash /opt/build-deps.sh $abi /opt/android-deps/$abi || exit 1; done

ENV QT_VERSION=${QT_VERSION}
WORKDIR /src
