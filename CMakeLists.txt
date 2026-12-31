cmake_minimum_required(VERSION 3.16)

project(Photon VERSION 0.9.3 LANGUAGES CXX)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Set MSVC runtime to dynamic to match vcpkg libraries
if(MSVC)
    set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>DLL")
endif()

# Configure version header
if(NOT DEFINED PHOTON_GIT_COMMIT OR PHOTON_GIT_COMMIT STREQUAL "")
    execute_process(
        COMMAND git rev-parse --short HEAD
        WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
        OUTPUT_VARIABLE PHOTON_GIT_COMMIT
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_QUIET
    )
    if(NOT PHOTON_GIT_COMMIT)
        set(PHOTON_GIT_COMMIT "unknown")
    endif()
endif()

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/src/Version.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/Version.h"
)

option(PHOTON_ENABLE_ASAN "Build with AddressSanitizer" OFF)
option(PHOTON_ENABLE_AI_DENOISE "Build AI denoise (ncnn + RawNIND model)" ON)

# ShaderTools is build-time only (qt6_add_shaders). Photon must NOT link
# Qt6::ShaderTools: its exported glslang symbols would satisfy ncnn's static
# glslang at link time, mixing two glslang versions (crash in TShader::parse
# when the AI denoiser compiles its Vulkan shaders).
# Network: the single-instance socket (and remote mode); Widgets: the tray icon.
find_package(Qt6 REQUIRED COMPONENTS Quick QuickControls2 ShaderTools Gui Concurrent GuiPrivate Network Widgets)
# Vulkan: Qt's renderer and the GPU compute paths. Off on iOS (Qt renders
# with Metal there): the compute paths (VulkanComputeContext, ncnn) run on
# MoltenVK when ios/build-deps.sh put it in the prefix (device builds), else
# on the CPU.
if(IOS)
    set(PHOTON_ENABLE_VULKAN OFF CACHE BOOL "" FORCE)
    find_library(PHOTON_MOLTENVK_LIBRARY NAMES MoltenVK)
    if(PHOTON_MOLTENVK_LIBRARY)
        # ncnn links it statically too (its simplevk fallback on Apple).
        set(Vulkan_LIBRARY ${PHOTON_MOLTENVK_LIBRARY})
        message(STATUS "[ CMakeLists.txt ] - MoltenVK: ${PHOTON_MOLTENVK_LIBRARY}")
    endif()
endif()
option(PHOTON_ENABLE_VULKAN "Vulkan renderer and GPU compute" ON)
if(PHOTON_ENABLE_VULKAN)
    find_package(Vulkan REQUIRED)
    set(PHOTON_VULKAN_LIBRARIES Vulkan::Vulkan)
else()
    find_path(PHOTON_VULKAN_INCLUDE_DIR vulkan/vulkan.h REQUIRED)
    set(PHOTON_VULKAN_LIBRARIES)
endif()
find_package(JPEG REQUIRED)

if(WIN32)
    # Use find_package for vcpkg compatibility on Windows
    find_package(LibRaw REQUIRED)
    find_package(OpenCV REQUIRED)
    find_package(TIFF REQUIRED)
    find_package(lcms2 CONFIG REQUIRED)
    set(PHOTON_LCMS2_LIBRARIES lcms2::lcms2)
    add_compile_definitions(WIN32_LEAN_AND_MEAN)
    add_compile_definitions(NOMINMAX)
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(LIBRAW REQUIRED libraw)
    pkg_check_modules(OPENCV REQUIRED opencv4)
    pkg_check_modules(TIFF REQUIRED libtiff-4)
    pkg_check_modules(LCMS2 REQUIRED lcms2)
    # Full paths (_LINK_LIBRARIES): the libraries may sit outside the linker's
    # default paths (the Android build's cross-built prefix).
    foreach(lib LIBRAW OPENCV TIFF LCMS2)
        set(${lib}_LIBRARIES ${${lib}_LINK_LIBRARIES})
    endforeach()
    set(PHOTON_LCMS2_LIBRARIES ${LCMS2_LIBRARIES})
endif()

# Edit video export: H.264/MP4 through FFmpeg (libavcodec, libavformat,
# libavutil, libswscale). libx264 in FFmpeg gives the best quality; other
# H.264 encoders are used when it is missing.
option(PHOTON_ENABLE_VIDEO_EXPORT "Build the edit video export (needs FFmpeg)" ON)
if(PHOTON_ENABLE_VIDEO_EXPORT)
    if(WIN32)
        find_package(FFMPEG)  # vcpkg: ffmpeg[x264]
        set(PHOTON_FFMPEG_INCLUDE_DIRS ${FFMPEG_INCLUDE_DIRS})
        set(PHOTON_FFMPEG_LIBRARY_DIRS ${FFMPEG_LIBRARY_DIRS})
        set(PHOTON_FFMPEG_LIBRARIES ${FFMPEG_LIBRARIES})
    else()
        pkg_check_modules(FFMPEG IMPORTED_TARGET libavcodec libavformat libavutil libswscale)
        set(PHOTON_FFMPEG_LIBRARIES PkgConfig::FFMPEG)
    endif()
    if(NOT FFMPEG_FOUND)
        message(FATAL_ERROR "[ CMakeLists.txt ] - FFmpeg development files not found "
                            "(Fedora: ffmpeg-devel from RPM Fusion; Ubuntu: libavcodec-dev "
                            "libavformat-dev libavutil-dev libswscale-dev; Windows: vcpkg "
                            "ffmpeg[x264]). Use -DPHOTON_ENABLE_VIDEO_EXPORT=OFF to build "
                            "without the edit video.")
    endif()
endif()

# HEIC / HEIF stills (src/engine/HeifDecoder.h): ImageIO on Apple, the
# system decoder on Android (HeifDecoder.java), libheif elsewhere.
add_library(photon_heif STATIC src/engine/HeifDecoder.h)
target_link_libraries(photon_heif PUBLIC Qt6::Core)
if(APPLE)
    enable_language(OBJCXX)
    target_sources(photon_heif PRIVATE src/engine/HeifDecoderApple.mm)
    set_source_files_properties(src/engine/HeifDecoderApple.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_compile_definitions(photon_heif PRIVATE PHOTON_HEIF_APPLE)
    target_link_libraries(photon_heif PUBLIC "-framework ImageIO" "-framework CoreGraphics" "-framework Foundation")
elseif(ANDROID)
    target_sources(photon_heif PRIVATE src/engine/HeifDecoder.cpp)
    target_link_libraries(photon_heif PUBLIC jnigraphics)
else()
    target_sources(photon_heif PRIVATE src/engine/HeifDecoder.cpp)
    option(PHOTON_ENABLE_HEIF "Open HEIC / HEIF photos (needs libheif)" ON)
    if(PHOTON_ENABLE_HEIF)
        if(WIN32)
            find_package(libheif CONFIG)  # vcpkg: libheif
            if(TARGET heif)
                set(PHOTON_LIBHEIF heif)
            elseif(TARGET libheif::heif)
                set(PHOTON_LIBHEIF libheif::heif)
            endif()
        else()
            pkg_check_modules(LIBHEIF IMPORTED_TARGET libheif)
            if(LIBHEIF_FOUND)
                set(PHOTON_LIBHEIF PkgConfig::LIBHEIF)
            endif()
        endif()
        if(NOT PHOTON_LIBHEIF)
            message(FATAL_ERROR "[ CMakeLists.txt ] - libheif development files not found "
                                "(Fedora: libheif-devel, with libheif-freeworld from RPM Fusion "
                                "for HEVC; Ubuntu: libheif-dev, plus libheif-plugin-libde265 from 24.04; Windows: "
                                "vcpkg libheif). Use -DPHOTON_ENABLE_HEIF=OFF to build without "
                                "HEIC support.")
        endif()
        target_compile_definitions(photon_heif PRIVATE PHOTON_HEIF_LIBHEIF)
        target_link_libraries(photon_heif PRIVATE ${PHOTON_LIBHEIF} ${PHOTON_LCMS2_LIBRARIES})
        target_include_directories(photon_heif PRIVATE ${LCMS2_INCLUDE_DIRS})
    endif()
endif()

# JPEG XL compressed DNGs (ProRAW from iOS 17 on, src/engine/JxlDng.h):
# libjxl decodes the raw tiles LibRaw cannot. The mobile builds get a static
# libjxl from their build-deps.sh, Ubuntu 22.04 CI from scripts/build-libjxl.sh.
# DngProfile (the DNG's own gain table map, RawDecode.h) lives with it: every
# develop decode links this library.
add_library(photon_jxldng STATIC src/engine/JxlDng.h src/engine/JxlDng.cpp
    src/engine/DngProfile.h src/engine/DngProfile.cpp)
target_link_libraries(photon_jxldng PUBLIC Qt6::Core Qt6::Concurrent)
option(PHOTON_ENABLE_JXL "Open JPEG XL compressed DNGs (Apple ProRAW from iOS 17; needs libjxl)" ON)
if(PHOTON_ENABLE_JXL)
    if(WIN32)
        # vcpkg's libjxl has pkg-config files only.
        find_path(PHOTON_JXL_INCLUDE_DIR jxl/decode.h)
        find_library(PHOTON_JXL_LIBRARY NAMES jxl)
        if(PHOTON_JXL_INCLUDE_DIR AND PHOTON_JXL_LIBRARY)
            add_library(photon_libjxl INTERFACE)
            target_include_directories(photon_libjxl INTERFACE ${PHOTON_JXL_INCLUDE_DIR})
            target_link_libraries(photon_libjxl INTERFACE ${PHOTON_JXL_LIBRARY})
            set(PHOTON_LIBJXL photon_libjxl)
        endif()
    else()
        pkg_check_modules(LIBJXL IMPORTED_TARGET libjxl)
        if(LIBJXL_FOUND)
            set(PHOTON_LIBJXL PkgConfig::LIBJXL)
        endif()
    endif()
    if(NOT PHOTON_LIBJXL)
        message(FATAL_ERROR "[ CMakeLists.txt ] - libjxl development files not found "
                            "(Fedora: libjxl-devel; Ubuntu 24.04: libjxl-dev, 22.04: "
                            "scripts/build-libjxl.sh; Windows: vcpkg libjxl). Use "
                            "-DPHOTON_ENABLE_JXL=OFF to build without JPEG XL DNG support.")
    endif()
    target_compile_definitions(photon_jxldng PRIVATE PHOTON_JXL=1)
    target_link_libraries(photon_jxldng PRIVATE ${PHOTON_LIBJXL})
endif()

# Remote mode: Photon's UI streamed to a browser (e.g. an iPad) over HTTPS
# with a password. Needs Qt WebSockets and OpenSSL (libcrypto, for the local
# certificate authority).
option(PHOTON_ENABLE_REMOTE "Build remote mode (needs Qt WebSockets and OpenSSL)" ON)
if(PHOTON_ENABLE_REMOTE)
    find_package(Qt6 COMPONENTS WebSockets Network)
    find_package(OpenSSL COMPONENTS Crypto)
    if(NOT Qt6WebSockets_FOUND OR NOT OPENSSL_FOUND)
        message(FATAL_ERROR "[ CMakeLists.txt ] - Remote mode needs Qt WebSockets and OpenSSL "
                            "(Fedora: qt6-qtwebsockets-devel openssl-devel; Ubuntu: the Qt "
                            "WebSockets module and libssl-dev; Windows: the qtwebsockets Qt "
                            "module and vcpkg openssl). Use -DPHOTON_ENABLE_REMOTE=OFF to build "
                            "without it.")
    endif()
endif()

qt_standard_project_setup(REQUIRES 6.10)

if(PHOTON_ENABLE_AI_DENOISE)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/Ncnn.cmake)
endif()

qt_add_executable(Photon
    src/main.cpp
    src/engine/RawEngine.cpp
    src/engine/RawEngine.h
    src/engine/Simd.h
    src/engine/Denoiser.cpp
    src/engine/Denoiser.h
    src/engine/DenoiseChroma.h
    src/engine/AiDenoiser.cpp
    src/engine/AiDenoiser.h
    src/engine/AiSegmenter.cpp
    src/engine/AiSegmenter.h
    src/engine/DeviceMemory.h
    src/engine/GpuSearcher.cpp
    src/engine/GpuSearcher.h
    src/engine/GpuChromaFilter.cpp
    src/engine/GpuChromaFilter.h
    src/engine/ImageDeveloper.cpp
    src/engine/ImageDeveloper.h
    src/engine/ImageDecoder.cpp
    src/engine/ImageDecoder.h
    src/engine/LensFun.cpp
    src/engine/LensFun.h
    src/engine/HdrMerge.cpp
    src/engine/HdrMerge.h
    src/engine/CameraLook.cpp
    src/engine/CameraLook.h
    src/engine/CameraLookMath.h
    src/engine/EditVideo.cpp
    src/engine/EditVideo.h
    src/engine/VideoEncoder.cpp
    src/engine/VideoEncoder.h
    src/engine/DevelopProfile.h
    src/engine/SceneWhite.h
    src/engine/ToneMath.h
    src/engine/RawDecode.h
    src/engine/FileNames.h
    src/engine/ToneMask.cpp
    src/engine/ToneMask.h
    src/engine/Mask.cpp
    src/engine/Mask.h
    src/engine/MaskRenderer.cpp
        src/engine/Spot.cpp
    src/engine/MaskRenderer.h
        src/engine/Spot.h
    src/components/ToneMaskProvider.h
    src/components/MaskTexture.cpp
    src/components/MaskTexture.h
    src/engine/VulkanComputeContext.cpp
    src/engine/VulkanComputeContext.h
    src/platform/Background.cpp
    src/platform/Background.h
    src/engine/patch_search.comp
    src/engine/Panorama.cpp
    src/engine/Panorama.h
    src/components/RawViewport.cpp
    src/components/EditVideoPreview.cpp
    src/components/EditVideoPreview.h
    src/components/RawViewport.h
    src/components/ToneLutProvider.h
    src/managers/AppStateManager.cpp
    src/managers/AppStateManager.h
    src/managers/EditStack.h
    src/managers/ThumbnailProvider.cpp
    src/managers/ThumbnailProvider.h
    src/managers/ThumbnailImageProvider.cpp
    src/managers/ThumbnailImageProvider.h
    src/managers/FileScanner.cpp
    src/managers/FileScanner.h
    src/managers/KeyTracker.h
    src/managers/ServiceManager.cpp
    src/managers/ServiceManager.h
    src/managers/SingleInstance.cpp
    src/managers/SingleInstance.h
    src/managers/PresetManager.cpp
    src/managers/PresetManager.h
    src/managers/LogManager.cpp
    src/managers/LogManager.h
    src/managers/ExportManager.cpp
    src/managers/ExportManager.h
    src/managers/PresetRender.cpp
    src/managers/PresetRender.h
    src/managers/PresetInstaller.cpp
    src/managers/PresetInstaller.h
    src/managers/EditVideoSource.cpp
    src/managers/EditVideoSource.h
    src/managers/EditVideoController.cpp
    src/managers/EditVideoController.h
    src/managers/PreviewManager.cpp
    src/managers/PreviewManager.h
    src/managers/SystemMemory.h
    src/managers/CrashReporter.cpp
    src/managers/CrashReporter.h
)

# Mark Theme.qml as a singleton (must be before qt_add_qml_module)
set_source_files_properties(content/theme/Theme.qml PROPERTIES
    QT_QML_SINGLETON_TYPE TRUE
)

# Mark SliderRamps.qml as a singleton (must be before qt_add_qml_module)
set_source_files_properties(content/components/SliderRamps.qml PROPERTIES
    QT_QML_SINGLETON_TYPE TRUE
)

qt6_add_shaders(Photon "raw_shaders"
    PREFIX "/Main/shaders"
    BASE "src/components"
    FILES
        src/components/RawViewport.vert
        src/components/RawViewport.frag
        src/components/Photon001Log.frag
        src/components/Photon001GaussianSmall.frag
        src/components/Photon001GaussianBig.frag
        src/components/Photon001ColorGaussian.frag
        src/components/Photon001Delta.frag
        src/components/PatchSearch.vert
        src/components/PatchSearch.frag
        src/components/ColorMask.frag
)

qt6_add_shaders(Photon "compute_shaders"
    PREFIX "/Main/shaders"
    BASE "src/engine"
    BATCHABLE compute_shaders
    OUTPUT_TYPE spirv
    GLSL "450"
    ESSL "0"
    FILES
        src/engine/patch_search.comp
        src/engine/box_filter.comp
        src/engine/guided_ops.comp
)

qt_add_qml_module(Photon
    URI "Main"
    VERSION 1.0
    RESOURCE_PREFIX "/"
    SOURCES
        src/components/RawViewport.cpp
        src/components/EditVideoPreview.cpp
        src/components/EditVideoPreview.h
        src/components/RawViewport.h
        src/components/ToneLutProvider.h
        src/engine/RawEngine.cpp
        src/engine/RawEngine.h
        src/engine/Denoiser.cpp
        src/engine/Denoiser.h
        src/engine/AiDenoiser.cpp
        src/engine/AiDenoiser.h
        src/engine/AiSegmenter.cpp
        src/engine/AiSegmenter.h
        src/engine/ToneMask.cpp
        src/engine/ToneMask.h
        src/engine/Mask.cpp
        src/engine/Mask.h
        src/engine/MaskRenderer.cpp
        src/engine/Spot.cpp
        src/engine/MaskRenderer.h
        src/engine/Spot.h
        src/components/MaskTexture.cpp
        src/components/MaskTexture.h
        src/engine/GpuSearcher.cpp
        src/engine/GpuSearcher.h
        src/engine/GpuChromaFilter.cpp
        src/engine/GpuChromaFilter.h
        src/engine/ImageDeveloper.cpp
        src/engine/ImageDeveloper.h
        src/engine/ImageDecoder.cpp
        src/engine/ImageDecoder.h
        src/engine/Panorama.cpp
        src/engine/Panorama.h
        src/engine/VulkanComputeContext.cpp
        src/engine/VulkanComputeContext.h
        src/platform/Background.cpp
        src/platform/Background.h
        src/managers/AppStateManager.cpp
        src/managers/AppStateManager.h
        src/managers/ThumbnailProvider.cpp
        src/managers/ThumbnailProvider.h
        src/managers/ThumbnailImageProvider.cpp
        src/managers/ThumbnailImageProvider.h
        src/managers/FileScanner.cpp
        src/managers/FileScanner.h
        src/managers/KeyTracker.h
        src/managers/ServiceManager.cpp
        src/managers/ServiceManager.h
        src/managers/SingleInstance.cpp
        src/managers/SingleInstance.h
        src/managers/PresetManager.cpp
        src/managers/PresetManager.h
        src/managers/LogManager.cpp
        src/managers/LogManager.h
        src/managers/ExportManager.cpp
        src/managers/ExportManager.h
        src/managers/PresetRender.cpp
        src/managers/PresetRender.h
        src/managers/PresetInstaller.cpp
        src/managers/PresetInstaller.h
        src/managers/EditVideoSource.cpp
        src/managers/EditVideoSource.h
        src/managers/EditVideoController.cpp
        src/managers/EditVideoController.h
        src/managers/PreviewManager.cpp
        src/managers/PreviewManager.h
        src/managers/RemoteSession.cpp
        src/managers/RemoteSession.h
        src/managers/CrashReporter.cpp
        src/managers/CrashReporter.h
    QML_FILES
        content/views/App.qml
        content/views/AppContent.qml
        content/views/WelcomeView.qml
        content/views/LibraryView.qml
        content/views/DevelopView.qml
        content/views/SettingView.qml
        content/views/PhoneAlbumsView.qml
        content/components/PhotonButton.qml
        content/components/PhotonSwitch.qml
        content/components/PhotonCheckbox.qml
        content/components/PhotonInput.qml
        content/components/PhotonSlider.qml
        content/components/PhotonComboBox.qml
        content/components/PhotonSpinBox.qml
        content/components/EditableValueLabel.qml
        content/components/PhotonScrollBar.qml
        content/components/PhotonToast.qml
        content/components/PhotonToastManager.qml
        content/components/Card.qml
        content/components/Collapsible.qml
        content/components/RulerScrubber.qml
        content/components/PhoneAdjustPanel.qml
        content/components/PhoneIconButton.qml
        content/components/ControlGroup.qml
        content/components/SliderRamps.qml
        content/components/CropOverlay.qml
        content/components/CropPanel.qml
        content/components/Histogram.qml
        content/components/ToneCurve.qml
        content/components/PresetPanel.qml
        content/components/SettingsSelectionDialog.qml
        content/components/HistoryPanel.qml
        content/components/LensPanel.qml
        content/components/HdrDialog.qml
        content/components/PanoramaDialog.qml
        content/components/BulkEditDialog.qml
        content/components/AlbumNameDialog.qml
        content/components/PresetOfferDialog.qml
        content/components/AlbumPicker.qml
        content/components/PhotonIcon.qml
        content/components/FolderPicker.qml
        content/components/EditVideoDialog.qml
        content/components/PhotoContextMenu.qml
        content/components/PopupEnter.qml
        content/components/PopupExit.qml
        content/components/MetadataPanel.qml
        content/components/ExportPanel.qml
        content/components/MasksPanel.qml
        content/components/MaskOverlay.qml
        content/components/MaskHandles.qml
        content/components/RetouchPanel.qml
        content/components/SpotOverlay.qml
        content/theme/Theme.qml
    RESOURCES
        assets/fonts/InstrumentSans-SemiBold.ttf
        assets/remote/index.html
        assets/icons/photon.png
        assets/icons/search.svg
        assets/icons/hand.svg
        assets/icons/zoom-in.svg
        assets/icons/zoom-out.svg
        assets/icons/pipette.svg
        assets/icons/undo.svg
        assets/icons/redo.svg
        assets/icons/flip-horizontal.svg
        assets/icons/flip-vertical.svg
        assets/icons/rotate-cw.svg
        assets/icons/rotate-ccw.svg
        assets/icons/ruler.svg
        assets/icons/info.svg
        assets/icons/settings.svg
        assets/icons/crop.svg
        assets/icons/chevron-left.svg
        assets/icons/x.svg
        assets/icons/list.svg
        assets/icons/sliders-horizontal.svg
        assets/icons/ellipsis-vertical.svg
        assets/icons/share-2.svg
        assets/icons/layers.svg
        assets/icons/sparkles.svg
        assets/icons/square-check.svg
        assets/icons/brush.svg
        assets/icons/bandage.svg
        assets/icons/telescope.svg
        assets/icons/bookmark.svg
        assets/icons/library.svg
        assets/icons/gear.svg
        assets/icons/tube.svg
        assets/icons/trash.svg
        assets/icons/download.svg
        assets/icons/upload.svg
        assets/icons/layout-grid.svg
        assets/icons/film.svg
        assets/icons/maximize.svg
        assets/icons/histogram.svg
        assets/icons/check.svg
        assets/icons/panorama.svg
        assets/icons/hdr.svg
        assets/icons/folder.svg
        assets/icons/home.svg
        assets/icons/eye.svg
        assets/icons/eye-off.svg
        assets/icons/history.svg
        assets/icons/compare.svg
        assets/icons/split.svg
        assets/icons/copy.svg
        assets/icons/clipboard-paste.svg
        assets/icons/star.svg
        assets/icons/filter.svg
        assets/icons/copy-menu.svg
        assets/icons/sliders-horizontal-menu.svg
        assets/icons/chevron-right.svg
        assets/icons/chevron-down.svg
        assets/icons/ellipsis.svg
        assets/icons/arrow-up.svg
        assets/icons/arrow-down.svg
        assets/icons/star-filled.svg
        assets/icons/plus.svg
        assets/icons/image-plus.svg
        assets/icons/circle-x.svg
        assets/icons/triangle-alert.svg
        assets/icons/clipboard-paste-menu.svg
        assets/icons/rotate-cw-menu.svg
        assets/icons/flip-horizontal-menu.svg
        assets/icons/flip-vertical-menu.svg
)

# Bundled lensfun database (CC BY-SA 3.0, see assets/lensfun/ATTRIBUTION.md)
file(GLOB LENSFUN_DB_FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/lensfun/*.xml")
list(APPEND LENSFUN_DB_FILES "${CMAKE_CURRENT_SOURCE_DIR}/assets/lensfun/timestamp.txt")
qt_add_resources(Photon "lensfun_db"
    PREFIX "/lensfun"
    BASE "assets/lensfun"
    FILES ${LENSFUN_DB_FILES}
)

# Android installs over an older build only when this grows: 0.7.3 -> 703.
math(EXPR PHOTON_ANDROID_VERSION_CODE "${PROJECT_VERSION_MAJOR} * 10000 + ${PROJECT_VERSION_MINOR} * 100 + ${PROJECT_VERSION_PATCH}")
set_target_properties(Photon PROPERTIES
    MACOSX_BUNDLE_BUNDLE_VERSION ${PROJECT_VERSION}
    MACOSX_BUNDLE_SHORT_VERSION_STRING ${PROJECT_VERSION_MAJOR}.${PROJECT_VERSION_MINOR}
    MACOSX_BUNDLE TRUE
    WIN32_EXECUTABLE TRUE
    QT_ANDROID_PACKAGE_NAME net.rblabs.photon
    QT_ANDROID_APP_NAME Photon
    QT_ANDROID_VERSION_NAME ${PROJECT_VERSION}
    # Android 10: exports go to the gallery through MediaStore without a
    # storage permission.
    QT_ANDROID_MIN_SDK_VERSION 29
    QT_ANDROID_VERSION_CODE ${PHOTON_ANDROID_VERSION_CODE}
    QT_ANDROID_APP_ICON "@mipmap/ic_launcher"
    # Manifest (dark theme) and launcher icon.
    QT_ANDROID_PACKAGE_SOURCE_DIR ${CMAKE_CURRENT_SOURCE_DIR}/android/package
)

if(IOS)
    # iPhone and iPad; the library is private, exports go to Photos.
    set_target_properties(Photon PROPERTIES
        MACOSX_BUNDLE_GUI_IDENTIFIER net.rblabs.photon
        MACOSX_BUNDLE_INFO_PLIST ${CMAKE_CURRENT_SOURCE_DIR}/ios/Info.plist.in
        XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER net.rblabs.photon
        XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
        # The app icon: ios/Assets.xcassets (1024 px icons). AppIcon is the
        # default; the AppIcon-* sets are the alternates (Settings > App icon),
        # listed in Info.plist by actool.
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME AppIcon
        XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_INCLUDE_ALL_APPICON_ASSETS YES
    )
    target_sources(Photon PRIVATE ios/Assets.xcassets)
    set_source_files_properties(ios/Assets.xcassets PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

target_sources(Photon PRIVATE src/platform/Haptics.cpp src/platform/Haptics.h
    src/platform/Motion.cpp src/platform/Motion.h
    src/platform/AppIcon.cpp src/platform/AppIcon.h
    src/platform/UrlScheme.cpp src/platform/UrlScheme.h)
# Settings > App icon: thumbnails of the variants (scripts/app-icons.py).
file(GLOB PHOTON_APP_ICON_THUMBS RELATIVE ${CMAKE_CURRENT_SOURCE_DIR} CONFIGURE_DEPENDS assets/app-icons/*.png)
qt_add_resources(Photon "app_icons" PREFIX "/Main" FILES ${PHOTON_APP_ICON_THUMBS})
if(ANDROID)
    target_sources(Photon PRIVATE src/platform/AndroidGallery.cpp src/platform/AndroidGallery.h)
endif()
if(IOS)
    enable_language(OBJCXX)
    target_sources(Photon PRIVATE src/platform/IosPhotos.mm src/platform/IosPhotos.h src/platform/IosHaptics.mm
        src/platform/IosAppIcon.mm src/platform/IosMotion.mm)
    set_source_files_properties(src/platform/IosPhotos.mm src/platform/IosHaptics.mm src/platform/IosAppIcon.mm
        src/platform/IosMotion.mm
        PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(Photon PRIVATE "-framework Photos" "-framework PhotosUI" "-framework UniformTypeIdentifiers")
    # Background jobs; FFmpeg's VideoToolbox encoder.
    target_sources(Photon PRIVATE src/platform/IosBackground.mm)
    set_source_files_properties(src/platform/IosBackground.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(Photon PRIVATE "-framework BackgroundTasks" "-framework VideoToolbox"
        "-framework CoreMedia" "-framework CoreVideo" "-framework CoreFoundation")
    if(PHOTON_MOLTENVK_LIBRARY)
        target_compile_definitions(Photon PRIVATE PHOTON_MOLTENVK=1)
        target_link_libraries(Photon PRIVATE ${PHOTON_MOLTENVK_LIBRARY} "-framework Metal"
            "-framework QuartzCore" "-framework IOSurface" "-framework CoreGraphics"
            "-framework Foundation" "-framework UIKit")
    endif()
endif()

if(WIN32)
    set(PHOTON_RC_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/photon.ico")
    configure_file(
        "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/photon.rc.in"
        "${CMAKE_CURRENT_BINARY_DIR}/photon.rc"
        @ONLY
    )
    target_sources(Photon PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/photon.rc")
endif()

if(WIN32)
    target_link_libraries(Photon
      PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Gui Qt6::Concurrent Qt6::GuiPrivate Qt6::Network Qt6::Widgets
        PRIVATE ${LibRaw_LIBRARIES}
        PRIVATE ${OpenCV_LIBRARIES}
        PRIVATE ${TIFF_LIBRARIES}
        PRIVATE JPEG::JPEG
        PRIVATE ${PHOTON_LCMS2_LIBRARIES} photon_heif photon_jxldng
        PRIVATE ${PHOTON_VULKAN_LIBRARIES}
        PRIVATE Dbghelp
    )
else()
    target_link_libraries(Photon
        PRIVATE Qt6::Quick Qt6::QuickControls2 Qt6::Gui Qt6::Concurrent Qt6::GuiPrivate Qt6::Network Qt6::Widgets
        PRIVATE ${LIBRAW_LIBRARIES}
        PRIVATE ${OPENCV_LIBRARIES}
        PRIVATE ${TIFF_LIBRARIES}
        PRIVATE JPEG::JPEG
        PRIVATE ${PHOTON_LCMS2_LIBRARIES} photon_heif photon_jxldng
        PRIVATE ${PHOTON_VULKAN_LIBRARIES}
    )
endif()

if(PHOTON_ENABLE_REMOTE)
    target_sources(Photon PRIVATE
        src/managers/RemoteServer.cpp
        src/managers/RemoteServer.h
        src/managers/RemoteHttp.h
        src/managers/RemoteCertificates.cpp
        src/managers/RemoteCertificates.h
    )
    target_link_libraries(Photon PRIVATE Qt6::WebSockets Qt6::Network OpenSSL::Crypto)
    target_compile_definitions(Photon PRIVATE PHOTON_HAS_REMOTE=1)
    # The H.264 stream needs FFmpeg (the edit video's); JPEG frames otherwise.
    if(PHOTON_ENABLE_VIDEO_EXPORT)
        target_sources(Photon PRIVATE
            src/engine/StreamEncoder.cpp
            src/engine/StreamEncoder.h
        )
        target_compile_definitions(Photon PRIVATE PHOTON_HAS_REMOTE_VIDEO=1)
    endif()
endif()

if(PHOTON_ENABLE_VIDEO_EXPORT)
    target_include_directories(Photon PRIVATE ${PHOTON_FFMPEG_INCLUDE_DIRS})
    target_link_directories(Photon PRIVATE ${PHOTON_FFMPEG_LIBRARY_DIRS})
    target_link_libraries(Photon PRIVATE ${PHOTON_FFMPEG_LIBRARIES})
    target_compile_definitions(Photon PRIVATE PHOTON_HAS_VIDEO_EXPORT=1)
endif()

# x86 builds use AVX2/FMA directly; other CPUs (ARM) get the same intrinsics
# through SIMDe (src/engine/Simd.h).
# CMAKE_OSX_ARCHITECTURES: the iOS simulator build (x86_64, run by Rosetta,
# which has AVX2 since macOS 15).
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|amd64|i.86|x86)$" OR CMAKE_OSX_ARCHITECTURES STREQUAL "x86_64")
    if(NOT MSVC)
        target_compile_options(Photon PRIVATE -mavx2 -mfma)
    endif()
else()
    include(cmake/Simde.cmake)
endif()

# Performance Optimizations
if(MSVC)
    target_compile_options(Photon PRIVATE /O2 /arch:AVX2 /Zi)
    target_link_options(Photon PRIVATE /DEBUG)
    if(NOT PHOTON_ENABLE_ASAN)
        target_compile_options(Photon PRIVATE /GL)
        target_link_options(Photon PRIVATE /LTCG)
    endif()
else()
    target_compile_options(Photon PRIVATE -O3 -g1)
    target_link_options(Photon PRIVATE -rdynamic)
    if(NOT PHOTON_ENABLE_ASAN)
        target_compile_options(Photon PRIVATE -flto=auto)
        target_link_options(Photon PRIVATE -flto=auto)
    endif()
endif()

if(PHOTON_ENABLE_ASAN)
    if(MSVC)
        add_compile_options(/fsanitize=address /Zi)
        add_link_options(/DEBUG)
    else()
        add_compile_options(-fsanitize=address -fno-omit-frame-pointer -g)
        add_link_options(-fsanitize=address)
    endif()
endif()
target_include_directories(Photon PRIVATE
    src
    src/engine
    src/components
    src/managers
    ${CMAKE_CURRENT_BINARY_DIR}
    $<$<NOT:$<BOOL:${WIN32}>>:${OPENCV_INCLUDE_DIRS}>
)
if(NOT PHOTON_ENABLE_VULKAN)
    target_include_directories(Photon PRIVATE ${PHOTON_VULKAN_INCLUDE_DIR})
    target_compile_definitions(Photon PRIVATE PHOTON_NO_VULKAN=1)
endif()

# Ensure QML types are registered before main
set_target_properties(Photon PROPERTIES
    QT_QML_IMPORT_PATH "${CMAKE_BINARY_DIR}/Main"
)


include(GNUInstallDirs)

if(PHOTON_ENABLE_AI_DENOISE)
    target_link_libraries(Photon PRIVATE ncnn)
    target_compile_definitions(Photon PRIVATE PHOTON_HAS_AI_DENOISE=1)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/AiDenoiseModel.cmake)
    include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/AiMaskModels.cmake)
    # Core ML copies of the models for the Neural Engine (iOS; ncnn stays the
    # fallback): src/engine/CoreMLModel.h, cmake/CoreMLModels.cmake.
    option(PHOTON_ENABLE_COREML "Run the AI models with Core ML on iOS (Neural Engine)" ON)
    if(IOS AND PHOTON_ENABLE_COREML)
        include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/CoreMLModels.cmake)
        target_sources(Photon PRIVATE src/engine/CoreMLModel.mm src/engine/CoreMLModel.h)
        set_source_files_properties(src/engine/CoreMLModel.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
        target_link_libraries(Photon PRIVATE "-framework CoreML")
        target_compile_definitions(Photon PRIVATE PHOTON_COREML=1)
    endif()
    if(ANDROID)
        # No folder next to the executable on Android: the staged models go
        # into the APK's assets (read as assets:/models, see modelSearchDirs).
        file(GLOB _photon_android_models "${CMAKE_BINARY_DIR}/models/*")
        if(_photon_android_models)
            add_custom_command(TARGET Photon POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/android-build/assets/models"
                COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_photon_android_models}
                        "${CMAKE_BINARY_DIR}/android-build/assets/models/"
                COMMENT "[ CMakeLists.txt ] - staging AI models into the APK assets")
        endif()
    elseif(IOS)
        # Into the app bundle's models/ (applicationDirPath()/models).
        file(GLOB _photon_ios_models LIST_DIRECTORIES false "${CMAKE_BINARY_DIR}/models/*")
        target_sources(Photon PRIVATE ${_photon_ios_models})
        set_source_files_properties(${_photon_ios_models} PROPERTIES MACOSX_PACKAGE_LOCATION models)
        # Core ML models are folders: each file keeps its place in its .mlmodelc.
        file(GLOB_RECURSE _photon_ios_coreml LIST_DIRECTORIES false "${CMAKE_BINARY_DIR}/models/*.mlmodelc/*")
        foreach(_f IN LISTS _photon_ios_coreml)
            file(RELATIVE_PATH _rel "${CMAKE_BINARY_DIR}/models" "${_f}")
            get_filename_component(_dir "${_rel}" DIRECTORY)
            target_sources(Photon PRIVATE "${_f}")
            set_source_files_properties("${_f}" PROPERTIES MACOSX_PACKAGE_LOCATION "models/${_dir}")
        endforeach()
    endif()
endif()

install(TARGETS Photon
    BUNDLE DESTINATION .
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

qt_generate_deploy_app_script(
    TARGET Photon
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)

install(SCRIPT ${deploy_script})

qt_generate_deploy_qml_app_script(
    TARGET Photon
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
)
install(SCRIPT ${deploy_script})
# Install QML content
install(DIRECTORY content/ DESTINATION ${CMAKE_INSTALL_BINDIR}/content)
# Install Assets
install(DIRECTORY assets/ DESTINATION ${CMAKE_INSTALL_BINDIR}/assets)

# Install vcpkg DLLs on Windows
# if(WIN32)
  # Find LibRaw DLL based on build configuration
  #  if(CMAKE_BUILD_TYPE STREQUAL "Debug")
  #    file(GLOB LIBRAW_DLL "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin/rawd.dll")
  #  else()
  #    file(GLOB LIBRAW_DLL "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/raw.dll")
  #  endif()
  #  if(LIBRAW_DLL)
  #    install(FILES ${LIBRAW_DLL} DESTINATION ${CMAKE_INSTALL_BINDIR})
  #  endif()
  #  
  #  # Find and install all vcpkg DLLs (but not raw.dll again)
  #  file(GLOB VCPKG_DLLS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/*.dll")
  #  if(VCPKG_DLLS)
  #    list(REMOVE_ITEM VCPKG_DLLS "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin/raw.dll")
  #    install(FILES ${VCPKG_DLLS} DESTINATION ${CMAKE_INSTALL_BINDIR})
  #  endif()
  #endif()

if(WIN32)
    # 1. Determine the correct vcpkg bin folder based on build type
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        set(VCPKG_BIN_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin")
    else()
        set(VCPKG_BIN_DIR "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin")
    endif()

    # 2. Grab ALL DLLs from that folder (this handles LibRaw, OpenCV, and any others automatically)
    file(GLOB VCPKG_DLLS "${VCPKG_BIN_DIR}/*.dll")
    
    # 3. Install them
    if(VCPKG_DLLS)
        install(FILES ${VCPKG_DLLS} DESTINATION ${CMAKE_INSTALL_BINDIR})
    endif()
endif()

if(WIN32)
  set(CPACK_GENERATOR "WIX")
  set(CPACK_WIX_UPGRADE_GUID "d2b3c4e5-f6a7-4b8c-9d0e-1f2a3b4c5d6e")
  set(CPACK_PACKAGE_VENDOR "RBLabs")
  set(CPACK_PACKAGE_INSTALL_DIRECTORY "Photon")
  set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_SOURCE_DIR}/LICENSE.txt")
  set(CPACK_WIX_PRODUCT_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/icons/photon.ico")
  set(CPACK_WIX_UI_REF "WixUI_FeatureTree")
  set(CPACK_WIX_ROOT_FEATURE_TITLE "Photon")
  set(CPACK_WIX_ROOT_FEATURE_DESCRIPTION "Professional RAW image editor")
  set(CPACK_PACKAGE_EXECUTABLES "Photon" "Photon")
  set(CPACK_WIX_PROGRAM_MENU_FOLDER "Photon")
  set(CPACK_WIX_EXTRA_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/cmake/wix/DesktopShortcut.wxs")
  set(CPACK_WIX_PATCH_FILE "${CMAKE_CURRENT_SOURCE_DIR}/cmake/wix/patch.xml")
  set(CPACK_PACKAGING_INSTALL_PREFIX "")
endif()

set(CPACK_PACKAGE_NAME "Photon")
set(CPACK_PACKAGE_CONTACT "support@rblabs.net")
set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "High-performance native RAW image editor")
set(CPACK_PACKAGE_VERSION "${PROJECT_VERSION}")

include(CPack)

# The community presets site that photon://preset/<id> links install from.
set(PHOTON_PRESETS_SITE "https://photon.rblabs.net" CACHE STRING "Community presets site (scheme and host)")
target_compile_definitions(Photon PRIVATE PHOTON_PRESETS_SITE="${PHOTON_PRESETS_SITE}")

option(PHOTON_BUILD_TESTS "Build the unit tests" ON)
if(PHOTON_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()
