# 🌌 Photon Project Context

Photon is a high-performance, native RAW image editor built with C++ and Qt Quick, designed for a modern, non-destructive editing workflow.

## 🏗️ Project Overview

- **Purpose:** A professional-grade RAW photo editor with a clean, dark aesthetic (inspired by RapidRAW/Shadcn).
- **Architecture:**
  - **Frontend:** Qt Quick (QML) for a responsive, modern UI.
  - **Backend:** C++17 for core logic, image processing (via LibRaw), and high-performance rendering.
  - **Rendering:** Custom `RawViewport` (C++ QQuickItem) utilizing Vulkan/Qt RHI for GPU-accelerated image display.
- **Data Model:** Non-destructive editing using `.PhotonData` sidecar directories containing JSON edit stacks and cached thumbnails.

## 🛠️ Tech Stack

- **Language:** C++17
- **Framework:** Qt 6.8+ (Quick, ShaderTools, Gui, RHI)
- **Libraries:** LibRaw (RAW decoding), Vulkan, OpenCV, ncnn (AI denoise; fetched from a pinned source release at configure time), FFmpeg (edit video and the remote H.264 stream: libavcodec/libavformat/libavutil/libswscale, libx264 / hardware encoders), Qt WebSockets + OpenSSL libcrypto (remote mode), HEIC / HEIF (`src/engine/HeifDecoder.h`: ImageIO on Apple, the system `ImageDecoder` on Android via `HeifDecoder.java`, libheif on Linux / Windows), libjxl (JPEG XL compressed DNGs, i.e. ProRAW from iOS 17: `src/engine/JxlDng.h` decodes the tiles LibRaw cannot and hands LibRaw an uncompressed copy; RAW opens that decode pixels go through `photon::raw::openFile` in `RawDecode.h`)
- **App icons:** 1024 px masters are the iOS icon sets (`ios/Assets.xcassets/AppIcon.appiconset` = default dark "p", `AppIcon-<dark|light>-<design>.appiconset` = alternates); `python3 scripts/app-icons.py` regenerates the Android adaptive icons, the launcher `<activity-alias>` per icon in `android/package/AndroidManifest.xml` and the Settings thumbnails (`assets/app-icons`). Settings > App icon switches them (`src/platform/AppIcon.*`; Android applies it when the user leaves the app, `AppIcons.java`)
- **Bundled font:** Instrument Sans SemiBold (`assets/fonts`, SIL OFL; licence file next to it) for the edit video's labels
- **QML types from C++:** register them in `main.cpp` (`qmlRegisterType<…>("Main", 1, 0, …)`) like `RawViewport`; the generated module registration does not take effect for this app
- **Background mode:** `photon --server` runs the same app hidden with a tray icon (the app is a `QApplication`: KDE's tray is widget-based) and remote access on; `--install-service` / `--remove-service` / `--stop-service` / `--service-status` manage the login service (`ServiceManager`: systemd user unit on Linux, Run key + watchdog on Windows). One Photon per user (`SingleInstance`, local socket): a later launch shows the running window.
- **UI root:** `App.qml` is only the desktop window; the UI is `AppContent.qml`, which remote mode instantiates a second time in an offscreen window. Keep app state in the C++ singletons/sidecars (a new instance must restore it), and give dialogs `popupType: Popup.Item` (in-scene when non-native)
- **Responsive layout:** views read `window.sizeClass` / `narrowLayout` / `compactLayout` (compact < 640, medium < 1024, wide; logical px). Do not size a layout's child from that layout's own size (recursive rearrange): use the window. Window shortcuts work in remote sessions through `RemoteSession`'s shortcut matcher. Phones (compact) and tablets (`AppState.tablet`: Android / iOS with a shorter screen side of at least 600 logical px; any orientation) use `window.phoneLayout`; tablets get the slider lists instead of the ruler by default (`phoneRuler`). In landscape (`window.sideSheet`) the sheet stands beside the photo and the tools form a column at the right edge; its controls run parallel to the short side (`RulerScrubber.vertical`, vertical faders in `PhoneAdjustPanel`): the albums home, the phone Library mode, top bar / sheet / tool row in Develop and the ruler (`PhoneAdjustPanel`); keep the desktop panels reusable inside its sheets. Animation durations go through `Theme.ms()` (shortened with `AppState.reduceMotion`, the system Reduce Motion: `src/platform/Motion.h`). Ruler haptics go through `AppState.hapticTick()` / `hapticDetent()` (`src/platform/Haptics.cpp`, iOS `IosHaptics.mm`; off with the Haptics setting)
- **AI models:** RawNIND UtNet2 (GPL-3.0 weights), Bayer and Linear variants (Linear for X-Trans, Foveon, linear DNGs) — downloaded, SHA-256-verified and converted to ncnn with pnnx at configure time by `cmake/AiDenoiseModel.cmake`, staged in `build/models` and installed to `bin/models`; never committed to git. AI masks: ISNet general-use (Subject; U²-Net-P on devices under 4 GB, see `src/engine/DeviceMemory.h`, `PHOTON_LOW_MEMORY=1|0` forces it) and EfficientViT-SAM-L0 (Object), Apache-2.0, fetched and converted the same way by `cmake/AiMaskModels.cmake` (shared pnnx download: `cmake/Pnnx.cmake`). iOS also gets Core ML copies (`<name>.mlmodelc`: fp16 for the Neural Engine, the SAM encoder fp32 for the GPU, its decoder not converted) from `cmake/CoreMLModels.cmake` / `scripts/coreml-convert.py`, which folds a per-layer fp16 rescale into the denoise models' weights (their last layers reach ~1e9); the app runs them through `src/engine/CoreMLModel.h` in Auto, checking denoise against the ncnn CPU (5e-3), and falls back to ncnn
- **Build System:** CMake 3.16+

## 🚀 Key Commands

### Build & Run

- **Build (Debug):**

  ```bash
  mkdir -p build && cd build
  cmake -DCMAKE_BUILD_TYPE=Debug ..
  make -j$(nproc)
  ```

- **Run Application:** `./build/Photon`
- **AI denoise build options:** the first configure needs network access (ncnn source + model). `-DPHOTON_ENABLE_AI_DENOISE=OFF` builds without ncnn (Classic denoise only); `-DPHOTON_BUNDLE_AI_MODEL=OFF` skips the model download; `-DPHOTON_AI_MODEL_SOURCE_DIR=<dir>` uses prebuilt `rawnind_{bayer,linear}.ncnn.{param,bin}`; `-DFETCHCONTENT_SOURCE_DIR_NCNN=<dir>` builds ncnn from a local source tree. `-DPHOTON_BUNDLE_AI_MASK_MODELS=OFF` skips the AI mask models (`PHOTON_AI_MODEL_SOURCE_DIR` also takes prebuilt `isnet_general_use` / `efficientvit_sam_l0_{encoder,decoder}` ncnn files). Runtime overrides: `PHOTON_AI_MODEL_DIR`, `PHOTON_AI_DENOISE_DEVICE=cpu|gpu` (also the AI masks' device).
- **Android:** `android/build.sh [x86_64|arm64-v8a]` in the photon-android image (`docker build -t photon-android android`; its `build-deps.sh` cross-builds LibRaw, lcms2, libtiff, libjpeg-turbo, x264 and FFmpeg). Models ship as APK assets (`assets:/models`); CI: `.github/workflows/android.yml`.
- **iOS / iPadOS (macOS):** `ios/build-deps.sh <iphoneos|iphonesimulator> <prefix>` cross-builds the libraries (OpenCV included), then `ios/build.sh <sdk> <Qt version dir with ios/ and macos/> <prefix>` (Xcode generator; `brew install ninja pkgconf vulkan-headers`). Qt renders with Metal (`PHOTON_ENABLE_VULKAN=OFF`, `PHOTON_NO_VULKAN`); GPU compute and ncnn run on MoltenVK (static, from build-deps.sh, device builds only: `PHOTON_MOLTENVK`, `VulkanComputeContext` creates its own device), the simulator on the CPU. The edit video uses the VideoToolbox encoder (libx264 retry). Long jobs (export, import) hold a `photon::background::Activity` (`src/platform/Background.h`: iOS 26 continued-processing task, else a background task) and GPU work stops in the background (`background::gpuAllowed()`, CPU fallback). The library is in the app's private data (as on Android); Import offers the Photos library (PHPicker, originals incl. RAW) or Files, and exports are added to Photos (`src/platform/IosPhotos.mm`). Low-memory devices (`DeviceMemory.h`) use 256-px AI denoise tiles and one preview job at a time. CI: `.github/workflows/ios.yml` (simulator screenshots on an iPhone and an iPad, unsigned IPA for sideloading).
- **Edit video build option:** needs the FFmpeg development files (Fedora: `ffmpeg-devel` from RPM Fusion; Ubuntu: `libavcodec-dev libavformat-dev libavutil-dev libswscale-dev`; Windows: vcpkg `ffmpeg[x264]`). `-DPHOTON_ENABLE_VIDEO_EXPORT=OFF` builds without it.
- **HEIC build option:** needs libheif with an HEVC decoder plugin (Fedora: `libheif-devel` + `libheif-freeworld` from RPM Fusion; Ubuntu: `libheif-dev`, plus `libheif-plugin-libde265` from 24.04; Windows: vcpkg `libheif`). `-DPHOTON_ENABLE_HEIF=OFF` builds without it (HEIC files are then not listed).
- **Core ML build option (iOS):** needs macOS (Xcode's `coremlcompiler`) and Python 3.10+; the first configure creates a venv from `scripts/coreml-requirements.txt` (coremltools, torch, onnx2torch) and needs network access. `-DPHOTON_ENABLE_COREML=OFF` builds without it (ncnn on the GPU / CPU only).
- **JPEG XL DNG build option:** needs libjxl (Fedora: `libjxl-devel`; Ubuntu 24.04: `libjxl-dev`; Ubuntu 22.04: `scripts/build-libjxl.sh <prefix>`, then `PKG_CONFIG_PATH=<prefix>/lib/pkgconfig`; Windows: vcpkg `libjxl`; Android / iOS: built by their `build-deps.sh`). `-DPHOTON_ENABLE_JXL=OFF` builds without it (ProRAW from iOS 17 then fails to open).
- **Remote mode build option:** needs Qt WebSockets and OpenSSL (Fedora: `qt6-qtwebsockets-devel openssl-devel`; Ubuntu: the Qt WebSockets module and `libssl-dev`; Windows: the `qtwebsockets` Qt module and vcpkg `openssl`). `-DPHOTON_ENABLE_REMOTE=OFF` builds without it.

### Testing

- **Run All Tests:** `cd build && ctest --output-on-failure`
- **Run Single Test:** `cd build && ctest -R "test_name" -V` (or run executable directly in `./build/tests/auto/`)

### Formatting

- **C++:** `find src tests -name "*.cpp" -o -name "*.h" | xargs clang-format -i -style=file`
- **QML:** `qmlformat -i content/**/*.qml`

## 📂 Directory Structure

- `src/`: C++ source code (Engine, Viewport, Managers).
- `content/`: QML files, views, components, and UI themes.
- `cmake/`: Build configurations and modules.
- `docs/`: Living developer documentation (`pipeline.md` = how the develop pipeline works and its change history; `features.md` = algorithm/purpose history per feature).
- `research/`: Local-only study material (gitignored; pipeline/shader references and notes).
- `.PhotonData/`: (Runtime) Hidden directory for sidecar metadata and cache.

## 📋 Backlog & Feature Workflow

The active plan lives in `TASKS.md` under **Phase 40: Enhancements & Refinements** (plus its `Future work - To Be Discussed` list). Work is done one task at a time:

1. Pick the next task from the Phase 40 status board (default order; re-prioritize only by agreement).
2. Implement for **all pipeline paths**: GPU preview (`RawViewport.frag` + QML shader graph), CPU export (`ImageDeveloper.cpp`) and live histogram (`RawEngine`). They must agree.
3. Build, run automated tests, and smoke-run the app.
4. Ask the user for **visual confirmation** with exact photos/steps/expected result. **Never commit before confirmation.**
5. After confirmation: commit, update the status board + task notes in `TASKS.md`, add the feature to `docs/features.md`, and update `docs/pipeline.md` if the stage order changed.
6. Pick the next task.

- When requirements are ambiguous, or a hard/design decision is needed (domain, persistence, licensing, data sources), **stop and ask** instead of guessing.
- Items not selected for the current phase go to `Future work - To Be Discussed` in `TASKS.md`.

## 📚 Documentation Duties

Every completed feature must leave behind:

- **`docs/pipeline.md`** — updated stage order (GPU chain, CPU export, histogram) and a change-history entry (date, feature, one-line purpose).
- **`docs/features.md`** — a section with: purpose, algorithm/formulas, pipeline placement, key constants, files touched, date.
- **`AGENTS.md`** — only if conventions, commands or architecture changed.

Keep local study notes in `research/` as the deep reference for the current phase (gitignored).

## 📜 Development Conventions

### General Rules

- **GIT POLICY:** NEVER merge changes or perform git operations (commit, push, checkout) unless explicitly asked by the user.
- **Mobile work:** any feature or fix that touches the Android / iOS builds is developed on its own branch, never on `develop`, and that branch is always committed and pushed, so CI builds the APK / unsigned IPA for testing on the devices (download them from the run's artifacts with `gh run download <run> -D build-<ios|android>/<short commit hash>`: always into `build-ios/` / `build-android/` in the repo, both gitignored). Pushes to `mobile-*`, `android-*` and `ios-*` branches start the CI by themselves; on any other branch start it with `gh workflow run ios.yml --ref <branch>` (and `android.yml`). Merging into `develop` still waits for the user's confirmation.
- **STRICT SAFETY RULE:** ALWAYS build and manually RUN the application (`./build/Photon`) to verify runtime stability and UI correctness BEFORE merging any changes.
- **STRICT CODE INTEGRITY:** NEVER use ellipses (`...`) placeholders. Provide full content for all modifications.

### Logging Rule

- **Logging Prefix:** ALWAYS add logs using the prefix `[ FileName.cpp ] - message`.
- Use only `LogManager` for all trace and error information.

### C++ Style (Backend)

- **Standard:** C++20.
- **Naming:**
  - Classes: `PascalCase`.
  - Methods/Variables: `camelCase`.
  - Private Members: `m_variableName`.
- **Memory:** Strict RAII with `std::unique_ptr` for backend resources; parent-child ownership for `QObject` hierarchies.
- **Asynchrony:** Heavy IO (RAW loading) and processing MUST be handled in worker threads to maintain 60fps UI.

### QML Style (Frontend)

- **Theming:** ALWAYS use the `Theme` singleton (e.g., `color: Theme.background`). NEVER hardcode colors or spacing.
- **Structure:** Root item should use `id: root`. Properties first, then signals, then children.
- **Bindings:** Prefer declarative bindings over imperative assignments.

## 🏗️ Project Architecture

- **Integration:** MVVM-lite pattern. QML handles the View, C++ classes (exposed via `QML_ELEMENT`) handle the Logic/ViewModel.
- **Rendering:** Custom `RawViewport` (C++) renders content via Qt RHI/Vulkan.
- **Colour:** the develop working space is linear Rec.2020 (sources store it with the sRGB curve). Every primaries-dependent constant lives in `src/engine/ColorSpace.h` (the shaders mirror it), and the output space (display sRGB, export sRGB / Adobe RGB) is reached only at the start of the display-encoded stages. RAWs are decoded through `src/engine/RawDecode.h` everywhere (a develop decode calls `applyDngProfile` after `dcraw_make_mem_image`: the DNG's own gain table map, Apple ProRAW's local tone map, `src/engine/DngProfile.h`; such decodes take base exposure 0); caches of decode-derived data (AI denoise products, camera looks) carry `photon::raw::kDevelopDecodeVersion`, so bump it whenever the decode output changes.
- **Communication:** Signals flow from QML to C++ slots; properties are synchronized via `Q_PROPERTY` with notification signals.
