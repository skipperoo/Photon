# 📋 Project Photon Task List

## Phase 0: Infrastructure & Setup [DONE]

- [x] **Test Environment Setup**
- [x] **CI/Lint Configuration**

## Phase 1: The "Real" Image (Core Engine) [DONE]

- [x] **RawEngine Implementation (C++)**
- [x] **RawViewport Integration**

## Phase 2: User Interface (Shadcn/Zinc Theme) [DONE]

- [x] **Theme System**
- [x] **Core Components**
- [x] **Layout Implementation**

## Phase 3: Processing Pipeline & Library [DONE]

- [x] **Basic Image Processing** (Exposure on CPU - to be optimized)
- [x] **Asynchronous Loading**
- [x] **Real Thumbnails** (LibRaw extraction + .PhotonData cache)
- [x] **Library Integration** (Double-click to open, filmstrip sync)
- [x] **Interactive Viewport** (Pan & Zoom)

## Phase 4: Advanced Tool Panel & GPU Pipeline [DONE]

- [x] **GPU-Accelerated Edits**
  - [x] Move Exposure/Contrast calculation to Fragment Shader.
  - [x] Implement Vibrance/Saturation in shader.
- [x] **Advanced Tool Panel (DevelopView.qml)**
  - [x] Implement `Collapsible.qml` component for accordions.
  - [x] **Light Section:** Highlights, Shadows, Whites, Blacks sliders.
  - [x] **Presence Section:** Vibrance, Saturation sliders.
  - [x] **Color (HSL) Section:** 8-band targeted adjustments.
  - [x] **Color Grading Section:** Shadows/Midtones/Highlights tinting.
  - [x] **Creative Section:** Film Grain and Advanced Vignette.
- [x] **Non-Destructive Edit Stack**
  - [x] Store edits in JSON sidecar files.
  - [x] Implement persistent Undo/Redo history.

## Phase 5: Advanced Features & Refinement [DONE]

- [x] **Histogram Component**
  - [x] Compute RGB/Luma distribution in C++ (Async).
  - [x] Render histogram overlay in QML/C++.
- [x] **Technical Polish**
  - [x] Implement Dithering for high-precision output.
  - [x] Optimize GPU pipeline performance.

## Phase 6: UX Enhancements [DONE]

- [x] **EXIF Metadata**
  - [x] Show EXIF metadata.
  - [x] Orient thumbnails using EXIF orientation.
- [x] **Stability & Polish**
  - [x] Fix viewport aspect ratio and stretching issues.
  - [x] Synchronize Histogram math with GPU pipeline.

## Phase 7: Advanced Edit Management [DONE]

- [x] **Restore to Original**
  - [x] Implement global reset logic in C++.
  - [x] Add "Restore" button with Lucide icon to viewport toolbar.
  - [x] Implement "isDefault" check to enable/disable reset action.

## Phase 8: Preset Foundations [DONE]

- [x] **Preset System**
  - [x] Implement `PresetManager` (C++) with cross-platform storage.
  - [x] Add `applySettings` batch logic to `RawEngine`.
  - [x] Create core `PresetPanel.qml` logic.

## Phase 9: Advanced Sidebar & Tool Selection [DONE]

- [x] **Sidebar Refactoring**
  - [x] Implement right-side Section Switcher (Icon-sized navigation).
  - [x] Move Presets to the right sidebar stack.
  - [x] Implement tabbed layout for Metadata, Edit, Crop, Lens, and Presets.
- [x] **Presets Refinement**
  - [x] Replace 'x' delete button with trash icon.
  - [x] Implement delete confirmation dialog.
- [x] **Tool Panels**
  - [x] Add Export panel placeholder.
- [x] **Develop UI Polish**
  - [x] Remove floating top bar in Development view (exclusive to Library/Settings).
  - [x] Add sidebar-based navigation for Library and Settings.

  ## Phase 11: Advanced Settings & Diagnostics [DONE]

  - [x] **GPU Management**
    - [x] Detect available Vulkan physical devices in C++.
    - [x] Implement robust GPU selection logic in `main.cpp` using multiple env vars.
  - [x] **Aesthetics & Theme**
    - [x] Implement Light/Dark mode toggle.
    - [x] Implement Accent color selection.
    - [x] Synchronize `Theme.qml` with persistent settings.
  - [x] **Cache & Maintenance**
    - [x] Implement "Clear Thumbnail Cache" logic.
    - [x] Context-aware enabling/disabling of cache maintenance.
  - [x] **Logging System**
    - [x] Implement `LogManager` C++ class with log level filtering.
    - [x] Add log file location selection to UI.
    - [x] Set default log location based on OS standards.

  ## Phase 12: Hybrid Denoising Pipeline [DONE]

  - [x] **Step 1: CPU Algorithm Refinement**
    - [x] Refactor `Denoiser.cpp` to use **Luma-only Block Matching**.
    - [x] Implement **Spatial Tiling** (256x256 tiles) for cache locality.
    - [x] Implement fully unrolled 16-point Walsh-Hadamard transform.
  - [x] **Step 2: Advanced GPU Preview (NLM)**
    - [x] Implement **Non-Local Means (NLM)** shader in `RawViewport.frag`.
    - [x] Optimize search radius and patch size for 60fps performance.

- [x] **Step 3: Vulkan-Native Search Offload [DONE]**
  - [x] Implement initial **Patch Search shaders** (3x3 patch SSD).
  - [x] Refactor `GpuSearcher` to use **plain Vulkan** (independent compute queue).
  - [x] Implement **Vulkan-to-CPU transfer** of search indices and SSD values.
  - [x] Integrate search results into the **BM3D aggregation phase** in `Denoiser.cpp`.
  - [x] Implement **CPU fallback** (handled automatically by checking Vulkan availability).
- [x] **Asynchronous Workflow**
  - [x] Run heavy denoising in background thread.
  - [x] Implement "Applying denoise..." UI indicator with rotating loader.
  - [x] Implement automatic abort logic when switching photos.
  - [x] Implement dynamic proxy scaling based on viewport size and zoom level.

## Phase 13: High-Performance Denoise Control [DONE]

- [x] **Explicit Execution Control**
  - [x] Add "Denoise" checkbox to UI.
  - [x] Implement immediate abort logic when unchecking.
- [x] **ROI-Driven Proxy Refinement**
  - [x] Update zoom logic to re-render visible crop in high-fidelity first.
  - [x] Apply BM3D only to the high-quality visible region.
- [x] **Lifecycle Management**
  - [x] Ensure `RawEngine` destructor clean-joins all background workers.
  - [x] Prevent segfaults on application close while denoising (Fixed race in `ThumbnailProvider` and resource cleanup).
- [x] **Viewport Constraints & Polish**
  - [x] Lock panning when zoom <= 100% (center image).
  - [x] Constrain pan offset to image boundaries when zoomed in.
  - [x] Implement double-click zoom cycle (100% -> 200% -> 400% -> 100%).
- [x] Fix pan/zoom interaction bug where double-click zoom triggered during pan.
- [x] Fix "Zoom Increases" bug during panning (Race condition in ROI calculation).
- [x] Fix rendering artifacts during zoom/pan with active denoising.

## Phase 18: Preview Rendering Optimization [DONE]

- [x] **Property Exposure**
  - [x] Expose `showingPreview` boolean property in `RawViewport` (C++).
- [x] **Shader Bypass Logic**
  - [x] Add `float isPreview` to uniform block in `RawViewport.frag`.
  - [x] Implement conditional branch in `main()` to bypass RAW pipeline when `isPreview > 0.5`.
- [x] **UI Integration**
  - [x] Update `ShaderEffect` in `App.qml` to pass `rawViewport.showingPreview` to the shader.

## Phase 19: Basic export functionality [DONE]

- [x] Export functionality (Save to JPEG/TIFF).

## Phase 20: Full Vulkan BM3D Denoising [SUPERSEDED by Phase 24]

- [x] **Architecture & Settings**
  - [x] Design `VulkanDenoiser` class architecture (plain Vulkan, compute shaders).
  - [x] Create compute shader infrastructure (grouping, transform, filter, aggregate).
- [x] **Compute Shader Implementation**
  - [x] Implement `bm3d_grouping.comp` - Block matching and group formation.
  - [x] Implement `bm3d_transform.comp` - 3D DCT + Walsh-Hadamard transform.
  - [x] Implement `bm3d_filter.comp` - Hard thresholding (step 1) and Wiener filtering (step 2).
  - [x] Implement `bm3d_aggregate.comp` - Inverse transform and weighted aggregation.
- [x] **Integration & Fallback**
  - [x] Implement wrapper `denoise()` method in `Denoiser` class.
  - [x] Rename existing `denoise()` to `denoiseCpu()` for CPU-only path.
  - [x] Integrate into `RawEngine` with async execution via `QtConcurrent`.
  - [x] Respect `previewDenoiseFull` setting for high-quality previews.
- _Note: GPU full-denoise was removed due to stability issues. Phase 24 replaced it with an enhanced CPU pipeline (YCbCr + Multi-Scale Guided Filter). GpuSearcher (compute-queue patch matching) is retained._

## Phase 21: Effects & Slider Refinements [DONE]

- [x] **UI Refinements**
  - [x] Map Contrast slider range to [-100, 100] in UI.
  - [x] Implement Effects section sliders: Clarity, Dehaze, Structure, Centrè.
  - [x] Update Sharpening slider in Detail section with range [0, 100].
- [x] **Engine & Shader Implementation**
  - [x] Expose new adjustment properties in `RawEngine` and `RawViewport`.
  - [x] Implement `apply_local_contrast` utility in `RawViewport.frag`.
  - [x] Implement `apply_dehaze` in `RawViewport.frag`.
  - [x] Implement `apply_centre` (radial tonal/color) in `RawViewport.frag`.
- [x] **Viewport Performance Optimization**
  - [x] Implement texture caching in `RawViewport` to decouple panning from texture uploads.
  - [x] Optimize 16-bit to 8-bit conversion/upload path.
  - [x] Throttled UI updates during pan.

## Phase 22: Deployment & Versioning [DONE]

- [x] **Versioning System**
  - [x] Create `Version.h.in` template for CMake.
  - [x] Display version string in Settings footer.
  - [x] Implement `tag_release.sh` for automated tagging.
  - [x] `tag_release.sh` now also updates `project(Photon VERSION X.Y.Z LANGUAGES CXX)` in `CMakeLists.txt`.
- [x] **CI/CD Infrastructure**
  - [x] Create GitHub Actions workflow for cross-platform builds.
  - [x] Configure Nightly builds for `develop` and Stable for `master`.
  - [x] Implement automated packaging: **Linux AppImage** (via linuxdeploy) and **Windows MSI** (via CPack/WiX).
  - [x] Fix YAML syntax and artifact collection in CI workflow.
  - [x] Resolve QML naming conflicts (renamed Slider to PhotonSlider) to fix AppImage crashes.
- [x] **Cross-Platform Compatibility**
  - [x] Make all `.PhotonData` path handling OS-agnostic using `QDir::toNativeSeparators`.
  - [x] Update CMake for vcpkg/MSVC compatibility on Windows.
- [x] **Performance Optimization**
  - [x] Implement high-performance compiler flags (-O3, LTO, AVX2/FMA) for Release builds.

## Phase 23: Adjust basic Tonemapping

- [x] [DaVinci Tone Mapping DCTL](https://github.com/thatcherfreeman/utility-dctls?tab=readme-ov-file#davinci-tone-mapping-dctl)

## Phase 24: Enhanced Denoiser — YCbCr + Multi-Scale Guided Filter [DONE]

- [x] **YCbCr Pipeline Refactor**
  - [x] Implement AVX2-optimized RGB↔YCbCr conversion (BT.601 coefficients).
  - [x] Refactor `denoiseCpu()` to convert to YCbCr, run BM3D on Y only, guided filter on Cb/Cr.
  - [x] Generalize `run_bm3d_step_joint()` to support arbitrary channel count (1 or 3).
- [x] **SIMD Box Filter**
  - [x] Implement O(1) separable box filter (horizontal + vertical running-sum passes).
  - [x] AVX2 vectorized vertical pass (8 columns at a time).
- [x] **Guided Filter Kernel**
  - [x] Implement full guided filter math (mean_I, mean_p, var, cov, a, b coefficients).
  - [x] All element-wise operations SIMD-optimized (AVX2/FMA).
- [x] **Multi-Scale Integration**
  - [x] Apply guided filter at 3 scales: Fine (r=2, ε=0.01), Medium (r=4, ε=0.04), Coarse (r=8, ε=0.1).
- [x] **GpuDenoiser Cleanup**
  - [x] Remove dead `denoiseGpu()` method and GPU denoise parameters from `Denoiser`.
  - [x] Remove `useGpuDenoise` setting from `AppStateManager` and QML settings toggle.
  - [x] Clean GpuDenoiser references from test CMakeLists.
  - [x] Update SPECIFICATION.md to document new chroma pipeline architecture.

## Phase 25: Configurable Denoise Parameters UI [DONE]

- [x] **DenoiseParams Struct**
  - [x] Added `DenoiseParams` struct with `searchWindow`, `groupSize`, `chromaRadius`, `chromaDenoise` fields.
  - [x] Updated `block_matching_joint` to use parameterized search window and group size.
  - [x] Updated `multiscale_guided_filter` to use parameterized radii and epsilon scaling.
- [x] **RawEngine Integration**
  - [x] Added 4 new Q_PROPERTY declarations: `denoiseSearchWindow`, `denoiseGroupSize`, `denoiseChromaRadius`, `denoiseChromaAmount`.
  - [x] Setters with validation, clamping, and denoise result invalidation.
  - [x] JSON serialization/deserialization for `.PhotonData` edit stacks.
  - [x] Updated `resetToDefaults()` and `isDefault()`.
  - [x] `startAsyncDenoise()` constructs `DenoiseParams` from member variables.
- [x] **ImageDeveloper Integration**
  - [x] Export path reads new params from JSON and passes `DenoiseParams` to `Denoiser::denoise()`.
- [x] **QML UI**
  - [x] Added "Advanced" subsection in Detail panel under Noise Reduction.
  - [x] Sliders: Search Window (9-39, step 2), Group Size (4-16, step 4), Chroma Radius (1-16), Chroma Denoise (0-100).
  - [x] Added `stepSize` property passthrough in `ControlGroup` → `PhotonSlider`.

## Phase 26: GPU Chroma Filter & Sharpness Fix [DONE]

- [x] **GPU-Accelerated Guided Filter (`GpuChromaFilter`)**
  - [x] Created `box_filter.comp` — separable horizontal/vertical box filter with coalesced memory access.
  - [x] Created `guided_ops.comp` — element-wise operations: multiply, compute a/b coefficients, final output.
  - [x] Created `GpuChromaFilter` class following `GpuSearcher` Vulkan compute pattern.
  - [x] Single command buffer records all 51 dispatches (3 passes × 17 ops) with pipeline barriers.
  - [x] Automatic CPU SIMD fallback when Vulkan is unavailable.
  - [x] Integrated into `Denoiser::denoiseCpu()` — GPU path tried first for Cb and Cr channels.
- [x] **Sharpness Slider Fix**
  - [x] Widened fragment shader blur kernel from 5-tap (1.5 texel radius) to 13-tap dual-radius (1.5 + 3.0–4.0 texels).
  - [x] Effective unsharp mask now works on BM3D-denoised images.
- [x] **Build & Infrastructure**
  - [x] Added `box_filter.comp` and `guided_ops.comp` to CMakeLists compute_shaders target.
  - [x] Added `GpuChromaFilter.cpp/.h` to main and test CMakeLists.
  - [x] Added `CmdPipelineBarrier` to `VulkanFunctions` struct and loader.
- [x] **Documentation**
  - [x] Updated SPECIFICATION.md denoising pipeline section.

## Phase 27: Edge-Selective Sharpening Mask [DONE]

- [x] **Scharr Edge Detection in Fragment Shader**
  - [x] Implemented `compute_edge_mask()` using 3×3 Scharr kernels (Gx/Gy) on luminance.
  - [x] Threshold/gain curve controlled by `sharpenMask` parameter (0–100).
  - [x] Smooth Hermite interpolation for natural mask transitions.
  - [x] Sharpening applied selectively: `mix(preSharp, sharpened, finalMask)`.
- [x] **Mask Feather (Option 1)**
  - [x] Spatial smoothing by averaging mask at 4 cardinal neighbors (radius 1–6 texels).
  - [x] `maskFeather` parameter (0–100) controls blur radius.
- [x] **Focus Detection (Option 2)**
  - [x] Local-contrast gating via `|color − blurred|` from existing unsharp mask blur (zero extra samples).
  - [x] `focusDetect` parameter (0–100) restricts sharpening to in-focus areas.
  - [x] Combined mask: `finalMask = edgeMask × focusGate`.
- [x] **Alt+Drag Mask Preview**
  - [x] `showSharpenMask` uniform renders combined mask as grayscale overlay.
  - [x] Created `KeyTracker` C++ singleton with global `QEvent` filter for reliable Alt key detection.
  - [x] `Connections` in App.qml resets preview on Alt release.
- [x] **Q_PROPERTY Chain**
  - [x] `sharpenMask`, `maskFeather`, `focusDetect`: RawEngine → RawViewport → QML ShaderEffect (persisted).
  - [x] `showSharpenMask`: RawViewport → QML ShaderEffect (transient, not persisted).
  - [x] JSON serialization, `resetToDefaults()`, `isDefault()` for all three parameters.
- [x] **UI — DevelopView**
  - [x] "Masking", "Feather", "Focus" sliders (0–100) in Detail section.
  - [x] Alt+drag activates grayscale combined mask preview on all three sliders.
- [x] **Slider Reset Fix**
  - [x] Fixed ControlGroup slider not resetting visually on photo switch (broken QML binding after user drag).
- [x] **Documentation**
  - [x] Updated SPECIFICATION.md with feather and focus detection details.
  - [x] Updated TASKS.md.

## Phase 28: Tone Curve, Library Improvements & Auto-Scan [DONE]

- [x] **Histogram Fix**
  - [x] Changed normalization from global max to P99 percentile (skip bins 0/255).
  - [x] Prevents single dominant bin from compressing entire histogram.
- [x] **Library Sorting**
  - [x] Sort dropdown (Date/Name/Rating) with ascending/descending toggle.
  - [x] Smart `refreshFiles()`: filter → sort → append pipeline.
  - [x] Home button to return to Welcome view (Lucide house icon).
- [x] **Auto-Scan**
  - [x] `scanIntervalSeconds` Q_PROPERTY on AppStateManager with QSettings persistence.
  - [x] QTimer in LibraryView: periodic scan, smart diff (append-only, no flicker).
  - [x] "Library" settings section in SettingView with interval spinner.
- [x] **Tone Curve**
  - [x] `ToneCurve.qml` Canvas component: 4 channels (L/R/G/B), tab selector.
  - [x] Click to add points, drag to move, double-click to remove interior points.
  - [x] Endpoints draggable vertically only, interior points constrained between neighbors.
  - [x] Monotonic cubic Hermite spline (Fritsch-Carlson) for smooth curves.
  - [x] 4 × QVariantList Q_PROPERTYs: `toneCurveLuma/Red/Green/Blue`.
  - [x] C++ spline→256-entry LUT computation in `RawEngine::rebuildToneLut()` (later superseded by Phase 34 full 65536 precision).
  - [x] 256×4 `QImage` LUT texture (one row per channel) via `ToneLutProvider` image provider (later superseded by Phase 34 packed 16-bit LUT texture).
  - [x] `sampler2D toneLUT` in fragment shader, applied after tonemapping.
  - [x] Luma curve applied as ratio to preserve color relationships.
  - [x] Per-channel (R/G/B) curves applied independently.
  - [x] JSON serialization of control points, `resetToDefaults()`, `isDefault()`.
  - [x] Collapsible "Tone Curve" section after "Light" in DevelopView.
- [x] **Documentation**
  - [x] Updated SPECIFICATION.md and TASKS.md.
- [x] Before/after view + keybind to `\`
- [x] Return to WelcomeView to change workspace

## Phase 29: Stability Fixes & Filmstrip Sort Sync [DONE]

- [x] **Preview Task Serialization**
  - [x] Prevent overlapping `refreshPreview()` tasks in PreviewManager (guards: `m_refreshRunning` / `m_pendingRefreshPath`).
  - [x] Fixes segfault caused by concurrent `develop()` + `denoise()` pipelines competing for global thread pool.
- [x] **Histogram Buffer Safety**
  - [x] `clearProcessedImage()` waits for in-flight histogram `QtConcurrent::run` future before freeing `m_processedImage`.
- [x] **Spline LUT Hardening**
  - [x] `evalMonotonicSpline` / `evalMonotonicSplineLut` sort control points by X and deduplicate before evaluation.
  - [x] Prevents NaN/inf from unsorted or duplicate-X points in malformed JSON.
- [x] **Filmstrip Sort Sync**
  - [x] Sort properties (`sortProperty`, `sortAscending`) moved to shared `window` root object.
  - [x] Library and filmstrip both read/write the same properties; sort order stays in sync.
  - [x] App.qml `refreshFiles()` applies identical sort logic (Name/Date/Rating, asc/desc).

## Phase 30: Crop & Geometry [DONE]

- [x] **Backend Q_PROPERTYs**
  - [x] `cropRect` (QRectF), `cropAspectRatio` (float), `straightenAngle` (float ±45°), `orientationSteps` (int 0–3), `flipHorizontal`/`flipVertical` (bool) on RawEngine → RawViewport.
  - [x] Added to `stateToJson()`, `applyJsonToState()`, `resetToDefaults()`.
- [x] **CropPanel.qml**
  - [x] Aspect ratio preset grid (Free, Original, 1:1, 5:4, 4:3, 3:2, 16:9, 21:9, 65:24).
  - [x] Landscape/portrait toggle (click active preset).
  - [x] Straighten slider ±45° with reset button.
  - [x] Straighten tool (ruler icon) — draw reference line to auto-level.
  - [x] Rotate Left/Right (90° steps), Flip Horizontal/Vertical toggles.
  - [x] Reset all crop/geometry button.
  - [x] Commit-on-Enter: changes saved to engine only on Enter; ESC discards.
- [x] **CropOverlay.qml**
  - [x] Semi-transparent dark mask outside crop rect (50% in crop mode, 100% otherwise).
  - [x] Rule of Thirds grid lines.
  - [x] 8 drag handles (corners + edges) for resize with aspect ratio lock.
  - [x] Center drag to move crop rect.
  - [x] Straighten tool Canvas overlay with dashed reference line.
- [x] **Visual Transforms**
  - [x] QML `Rotation` + `Scale` transforms on ShaderEffect for orientationSteps, straighten, flip.
- [x] **Export Integration**
  - [x] `ImageDeveloper::develop()` applies orientation steps → flip → straighten → crop rect on rotated frame.
- [x] **Icons**
  - [x] Lucide SVGs: rotate-cw, flip-horizontal, flip-vertical, ruler.
- [x] **isDefault() & resetToDefaults()**
  - [x] Crop and geometry properties included in both.
- [x] **Documentation**
  - [x] Updated SPECIFICATION.md and TASKS.md.

## Phase 31: Baked Geometry Pipeline [DONE]

- [x] **Engine Infrastructure**
  - [x] Add `m_geometryBuffer`, `m_geometryWidth`, `m_geometryHeight`, `m_geometryBaked`, `m_inCropMode` state to `RawEngine`.
  - [x] Add `Q_PROPERTY(bool geometryBaked)` exposed to QML.
  - [x] Add `QFutureWatcher<void> m_geometryLoadWatcher` for async geometry baking.
- [x] **`applyGeometryTransforms()` Static Utility**
  - [x] Reusable `QImage` transform: orientation (N×90°) → flip → straighten → crop on rotated frame.
  - [x] Transform order matches `ImageDeveloper::develop()`.
- [x] **`reloadWithGeometry()`**
  - [x] Async re-decode RAW from disk → apply geometry → store in `m_geometryBuffer`.
  - [x] Sets `geometryBaked = true`, emits `imageLoaded`.
- [x] **`enterCropMode()` / `exitCropMode()`**
  - [x] Enter: clears geometry bake, re-processes original image for live QML preview.
  - [x] Exit (ESC): re-bakes geometry if non-default; returns to develop panel.
- [x] **`getProcessedData()` Integration**
  - [x] Returns `m_geometryBuffer` when geometry is baked, otherwise existing pipeline.
- [x] **RawViewport Bridge**
  - [x] `geometryBaked` Q_PROPERTY, `geometryBakedChanged` signal.
  - [x] `Q_INVOKABLE reloadWithGeometry()`, `enterCropMode()`, `exitCropMode()`.
  - [x] `updatePaintNode()` syncs `m_imageWidth`/`m_imageHeight` when buffer dimensions change.
- [x] **QML Integration**
  - [x] ShaderEffect transforms conditional on `!geometryBaked` (neutral when baked).
  - [x] Enter → `commitEdit()` + `reloadWithGeometry()` + switch to Edit panel.
  - [x] ESC → `discardCrop()` + `exitCropMode()`.
  - [x] Sidebar button clicks call `enterCropMode()`/`exitCropMode()` appropriately.
- [x] **Undo/Redo & Reset**
  - [x] Undo/redo outside crop mode re-bakes geometry when properties changed.
  - [x] `resetToOriginal()` clears geometry bake.
- [x] **Documentation**
  - [x] Updated SPECIFICATION.md with baked geometry pipeline details.
  - [x] Updated TASKS.md with Phase 31.

## Phase 32: Crop Coordinate Parity & Domain Clamp [DONE]

- [x] **Domain-Safe Crop Interaction**
  - [x] Enforced crop validity against rotated image quadrilateral domain (not only [0,1] bounds).
  - [x] Incremental drag updates with projection from last valid rect to avoid border skips/jumps.
- [x] **Preview Behavior Refinement**
  - [x] Crop mode resets zoom/pan and auto-fits transformed bounds for full-domain visibility.
  - [x] Disabled extra non-active crop mask when geometry is already baked (avoid double-crop visual mismatch).
- [x] **Bake/Export Coordinate Parity**
  - [x] Unified deterministic normalized→pixel crop mapping in engine/export:
    - `left=floor(x*W)`, `top=floor(y*H)`, `right=ceil((x+w)*W)`, `bottom=ceil((y+h)*H)` (clamped).
  - [x] Verified parity between `RawEngine::applyGeometryTransforms()` and `ImageDeveloper::develop()`.
- [x] **Diagnostics & Verification**
  - [x] Added temporary crop debug traces in QML/C++ for preview vs bake reconciliation.
  - [x] Build + tests pass; user-validated that crop overlay domain movement and preview/bake match.

## Phase 33: Post-Crop Quality & Stability [DONE]

- [x] **Denoise + Zoom Aspect Fix**
  - [x] Fixed X-axis stretch when enabling denoise while zoomed in.
  - [x] `RawViewport::updatePaintNode()` keeps logical image dimensions stable when using partial denoise ROI textures.
- [x] **Tone/HSL Engine-Only Quality Pass (No UI Changes)**
  - [x] Added smoother tonal masks and safer luma-target remap for Whites/Blacks/Highlights/Shadows.
  - [x] Broadened/normalized HSL hue influence and added low-chroma protection to reduce harsh transitions/artifacts.
  - [x] Applied parity updates across shader (`RawViewport.frag`), CPU export (`ImageDeveloper.cpp`), and histogram simulation (`RawEngine.cpp`).
  - [x] Fixed positive-slider whiteout regression by applying brightening shoulder compression only when target luma exceeds 1.0.
- [x] **Research & Documentation**
  - [x] Added comparative analysis against darktable in `tones_report.md` (tone transitions, HSL behavior, tone-curve banding, denoise softness).
  - [x] Captured implementation touchpoints for follow-up engine changes.

## Phase 34: 65536 Tone Curve LUT Precision [DONE]

- [x] Upgraded tone-curve LUT precision from 256 to 65536 entries per channel.
- [x] Reworked LUT texture contract to 256×1024 with 4 stacked 256×256 planes (Luma/R/G/B), packing 16-bit values in RG bytes.
- [x] Updated shader tone-curve sampling to decode packed 16-bit LUT values from centered texture samples.
- [x] Updated CPU export path (`ImageDeveloper`) to use matching 65536-entry LUT indexing and 16-bit identity detection.
- [x] Updated QML tone LUT source texture sizing to `Qt.size(256, 1024)`.
- [x] Reduced black-point aggressiveness by attenuating positive low-luma tone-curve lift (shader + CPU parity).
- [x] Updated SPECIFICATION.md and TASKS.md to reflect the new precision contract and completed work.

## Phase 35: Selective Preset Save Workflow [DONE]

- [x] Added reusable `SettingsSelectionDialog.qml` component for settings-key selection (designed for preset save now, copy/paste reuse later).
- [x] Implemented hierarchical checkbox groups with cascading parent behavior (parent check/uncheck applies to all children).
- [x] Added sectioned key coverage for Light, Presence, Color, HSL, Color Grading, Effects, Creative, Detail, Denoise, Tone Curve, and Geometry.
- [x] Simplified preset selection granularity to match workflow expectations:
  - [x] HSL grouped into single **Color Correction** checkbox.
  - [x] Tone curve channels grouped into single **Tone Curve** checkbox.
- [x] Improved selection dialog usability:
  - [x] Increased dialog width and switched to plain section layout with column wrapping by visible height.
  - [x] Kept rounded dialog corners consistent (including top corners).
- [x] Updated preset save flow in `PresetPanel.qml`:
  - [x] Save button opens selection dialog first.
  - [x] After selection, user names preset.
  - [x] Only selected keys are saved to preset JSON.
- [x] Preset apply behavior remains partial-safe (`RawEngine::applyJsonToState` only applies keys present in the preset map).
- [x] Registered the new component in QML module files (`qmldir`, `CMakeLists.txt`).
- [x] Updated SPECIFICATION.md and TASKS.md.

## Phase 36: Reusable Right-Click Edit Context Menu [DONE]

- [x] Added reusable `PhotoContextMenu.qml` component for thumbnail/viewport contextual actions.
- [x] Wired right-click activation in:
  - [x] Library grid thumbnails (`LibraryView.qml`)
  - [x] Filmstrip thumbnails (`App.qml`)
  - [x] Develop viewport (`App.qml`)
- [x] Implemented contextual actions:
  - [x] Copy settings (opens reusable `SettingsSelectionDialog`, stores filtered keys only).
  - [x] Paste settings (dynamic text: "Paste settings to N photos" when multi-selection is active).
  - [x] Rating actions (No rating + 1★..5★) for selected photos.
  - [x] Filter actions (criteria cycle + star threshold) synchronized with library filter state.
  - [x] Rotate right/left and flip horizontal/vertical actions.
- [x] Extended `AppStateManager` with batch sidecar edit operations for selected photos:
  - [x] `loadSettingsForImage(...)`
  - [x] `applySettingsForSelected(...)`
  - [x] `rotateSelectedRight/Left(...)`
  - [x] `flipSelectedHorizontal/Vertical(...)`
  - [x] `editsUpdated()` signal for UI refresh.
- [x] Added missing Lucide-style icon assets (`copy`, `clipboard-paste`, `star`, `filter`) and registered resources.
- [x] Polished context-menu UX:
  - [x] Fixed menu icon contrast via dedicated high-contrast menu icon assets.
  - [x] Restored rating/filter submenu structure.
  - [x] Kept filter criteria cycling in active context-menu flow for faster iteration.
- [x] Build + tests + offscreen runtime smoke validated after integration.

---

# Taking back control of the codebase

## Phase 37: Old session Not Found and log rotation

- [x] Pop up error when continue session folder is not found, then reset it and return to WelcomeView
- [x] Auto log cleanup

## Phase 38: Panorama and other improvements

- [x] Panorama Stitching
  - [x] OpenCV integration
  - [x] Stitching
- [ ] Dng export
  - [x] Implement a DNG-like export
  - [ ] Move the implementation to ExportManager
- [x] New tone processing pipeline
  - [x] Implement new pipeline
  - [x] Port it to ImageDeveloper
  - [x] Tune tone targeting
  - [x] Multi-Pass tone processing

## Backlog / Future

- [ ] **Perspective Correction**
  - [ ] Keystone/perspective transform controls.
- [ ] Let the user decide whether to use auto brightness or not (and threshold)

> Moved into the active plan: **Lens Correction (lensfun)** → Phase 40 task 40.6; **HDR merge** → Phase 40 task 40.7.
> Active plan, workflow and deferred ideas: **Phase 40: Enhancements & Refinements** at the end of this file.

## Phase 39: Color Science Parity with `research/shaders` Reference Pipeline

Scope: Tasks 1-10 (Task 11 is follow-up). Every task carries a `Check:` annotation; the complete manual verification list is in `# User checks` at the end of this file.

### 1. Separable Gaussian in the Photon001 pyramid — DONE

- [x] GPU: `Photon001GaussianSmall/Big` split into H→V passes (`App.qml` chain, RGBA16F intermediates)
- [x] CPU export (`ImageDeveloper.cpp`) and histogram (`RawEngine.cpp`) blur helpers truly separable
- **Check:** no horizontal/vertical "plus-shaped" bias in the tone mask on diagonal detail; all tone sliders at 0 leave the image untouched.

### 2. True separable color blur for local contrast — DONE

- [x] New `Photon001ColorGaussian.frag` + 4 QML passes; `RawViewport.frag` samples `colorBlurFine/Coarse`
- [x] Fixed V-pass double sRGB→linear conversion: the second axis converted its already-linear input again, making the blur too dark and globally lifting exposure via `2^(log_ratio)`. Added `inputIsLinear` (H pass converts once, V pass uses linear input)
- **Check:** sharpening/structure symmetric on diagonals, no directional halos.
- **Known issue:** `apply_local_contrast` gains (10x/2x) raise global exposure → rewrite in Task 10.

### 3. Unify luma weights + ProPhoto matrix precision — DONE

- [x] Working-domain weights `(0.30, 0.59, 0.11)` and high-precision ProPhoto matrices in GPU + both CPU paths
- **Check:** neutral grays stay neutral; preview/export consistent; no color cast.

### 4. Explicit clamp/domain guards — DONE

- [x] Non-negative guards after vibrance/grading and before sRGB encode, GPU + CPU export
- **Check:** extreme sliders (Vibrance +100, Highlights -80, Shadows +80, AgX + steep curve) produce no colored speckle, black halos, or posterization.

### 5. Unified tone core — PARTIAL

- [x] Removed dead in-shader tone path (`apply_photon001_tone_ranges`, `compute_toe_target*`) and unused helpers
- [x] CPU tone reference test: `testPhoton001ToneRangesReferenceBehavior` (identity at defaults + every slider responds)
- [x] Live histogram: `ensureHistogramBlurCache` computes fine/coarse blurs once per processed image; slider-driven updates reuse the cache instead of recomputing 73 bilinear samples per pixel
- [x] Full consistency: preview, export and histogram share the same constants and formulas; GPU-vs-CPU parity is verified manually (no RHI harness for unit tests)
- **Check:** `ctest -R tst_RawEngine` passes; preview, export and histogram agree at the same edit.

### 6. Real scene statistics + host-side adaptation parameters — DONE

- [x] Replaced the same-resolution `minmaxmean`/`moments`/`reductionsum` passes and their per-pixel magic multipliers (`*96`, `*32`, `*128`) with global scene statistics computed on the host (working log-luma mean/std/range/highlight fraction)
- [x] Derived parameters passed as uniforms/props: `sceneDetailScale`, `sceneHighlightPin`, `sceneCompression` (GPU + both CPU paths use the same formulas)
- [x] Tonal windows retuned: Shadows centred lower (`toneMid-2.4`, half-width 2.0) so it reaches deeper shadows with less midtone spill; Blacks moved to the deepest range (`toneMid-4.6`) so it no longer behaves like a second Shadows control
- **Check:** tone response adapts to scene statistics instead of per-pixel gates; no patchy/mottled tone from statistics.

### 7. Local Laplacian detail reconstruction — DONE

- [x] Replaced the fake multi-reference loop with two genuine Laplacian levels of the log-luminance pyramid (`src - gaussSmall`, `gaussSmall - gaussBig`), used as the detail mask
- [x] Same reconstruction in `Photon001Delta.frag` and both CPU paths
- [x] Earlier artifact mitigations retained: tonal-windowed `deltaMask`, positive endpoint fade, whites endpoint split
- **Check:** the 2026-09-16 `/tmp/photon/task1-*.png` artifacts stay gone (no colored blotching in foam, no shadow/highlight cross-talk); no halos at strong edges.

### 8. Exposure endpoint pinning + deltamask — DONE (pinning reverted)

- [x] Reference `pinWeight = (exposure/8.4883)^4` endpoint rolloff was ported, but the reference's `exposure` variable is 1-based (neutral at 1.0); with Photon's 0-based stop exposure it crushed midtones for 0 < exposure < 1 (screenshots 2026-09-16 19:26). Reverted to the previous scene-white shoulder, which is smooth across the full exposure range. If pinning is wanted later it needs a host-side calibration of the exposure scale.
- [x] Removed the duplicate pre-delta shoulder; the recovery shoulder inside the delta application remains intentionally (protects non-whites deltas)
- [x] Whites endpoint split: the delta texture carries the whites stop separately (`.y`); the whites move bypasses the recovery shoulder/positive fade so Whites+ actually moves the white point (GPU + both CPU paths)
- **Check:** Whites + keeps whites white (no grey collapse); Highlights + has no color artifacts; Shadows + does not lift highlights; Exposure +2 EV rolls off smoothly.

### 9. Move pass graph from QML to cached C++ RHI render graph — DEFERRED

- [ ] Replace the hidden QML `ShaderEffect` chain with a cached C++ render graph at image/pyramid resolution
- Reason: current QML chain passes the user checks (output identical, editing feels light); the RHI rewrite is a large architectural change with regression risk and no user-visible gain today. Revisit if pass overhead becomes measurable on large images.
- **Check:** identical output; edits update only on parameter change; reduced GPU cost.

### 10. Perceptual creative ops — DONE

- [x] Two-sided Clarity (negative softens; GPU + both CPU paths use the signed amount)
- [x] Symmetric Clarity: one luminance-selected pin (`clarityPin`) replaces the asymmetric highlight/shadow pin pair, so ±amounts act symmetrically
- [x] Luma-preserving local contrast (see above)
- [x] Saturation/Vibrance scale OKLab chroma about a preserved lightness/hue (gamut-friendlier, no hue swing)
- [x] HSL panel applies hue rotation / chroma scale / lightness in OKLCh; band influence is still computed from HSV hue so the existing 8-band targeting is unchanged
- [x] Color grading rotates hue toward the zone hue and adjusts chroma/lightness in OKLab, blended in OKLab before a single conversion back
- [x] Contrast is a perceptual S-curve on luma (smoothstep blend, 1.0 = identity) instead of `pow()`
- **Check:** Clarity -100 softens without flattening highlights; sharpening/structure do not brighten the image; hue stable under luma changes.

### 11. Wire extras + final validation — FOLLOW-UP

- [ ] AgX/ACES/DaVinci, denoise and local adjustments integrated into the new graph _only if Task 9 is done_; they work unchanged today
- **Check:** all existing controls still work and the `# User checks` list is fully verified.

# User checks

Final verification for Phase 39 Tasks 1-10. Build with `./build_release.sh` and run `dist/linux/Photon-Linux-x86_64.AppImage`. Use the same RAW and settings for every preview-vs-export comparison. Reference issue photos: `/tmp/photon/` (`task1-og.png`, `task1-1/2/3.png`, `task2-og.png`, `task2-1/2.png`).

## Automated checks

- [x] `./build_release.sh` completes and the AppImage launches (Wayland and X11).
- [x] `ctest --test-dir build-release --output-on-failure` → `tst_RawEngine` 12/12, `tst_AppStateManager` 11/11.
- [x] `testPhoton001ToneRangesReferenceBehavior` present and passing (identity at defaults; every tone slider responds in both directions).

## Task 1 — Tone ranges (must resolve the 2026-09-16 findings; depends on Tasks 6-8)

Steps: open a high-contrast photo; move one tone slider at a time to ±60-100.

- [x] All tone sliders at 0 → identical to "Before".
- [x] Shadows +60 → shadows lift, highlights unchanged (no cross-talk; `/tmp/photon/task1-1.png` issue gone).
- [x] Highlights +60 → highlights brighter, no colored mottling in foam/speculars (`task1-2.png` issue gone).
- [x] Whites +60 → whites stay white/neutral, no grey collapse (`task1-3.png` issue gone).
- [x] Blacks ±60 → only deep shadows change.
- [x] No halos or staircase masks on diagonal edges.
- [x] Export with the same settings matches the preview.

## Task 2 — Local contrast

Steps: photo with fine diagonal texture (foliage); Sharpening +50, then Structure +50, one at a time.

- [x] Sharpening +50 → detail sharpens, overall exposure unchanged (`task2-1.png` issue gone).
- [x] Structure +50 → texture definition increases, overall exposure unchanged (`task2-2.png` issue gone).
  - Fixed 2026-09-16: the color blur's V pass was double-converting sRGB→linear, making the blur too dark and globally lifting exposure. Please re-check sharpening/structure at +50.
- [x] Sliders at 0 → unchanged.

## Task 3 — Luma weights + ProPhoto matrix

- [x] Neutral grays stay neutral; no color cast; tone response follows the reference weights.
- [x] Preview vs export consistent.

## Task 4 — Clamp guards

- [x] Vibrance +100 / Highlights -80 / Shadows +80 / AgX / steep tone curve → no colored speckle, black halos, or posterized patches; exported file equally clean.

## Task 5 — Unified tone core

- [x] Automated tests pass (above).
- [x] Preview, export and histogram agree at the same edit (after Tasks 6-7 parity work).
  - The histogram takes a while to recompute, it should be live
  - Fixed 2026-09-16: blur cache added (`ensureHistogramBlurCache`); please re-check liveness.

## Task 6 — Scene statistics + adaptation

- [x] Slider strength adapts to the scene (dark and bright images both behave; nothing stalls or clips hard).
- [x] No patchy/mottled tone from per-pixel statistics.
  - Changed 2026-09-16: the fake same-resolution reduction passes and their per-pixel multipliers were replaced by host-computed scene statistics (`sceneDetailScale`, `sceneHighlightPin`, `sceneCompression`). Please re-check a dark, a normal, and a high-key image with Shadows/Highlights/Clarity moves.
  - Changed 2026-09-16: Shadows now reaches deeper shadows with less midtone spill, and Blacks targets only the deepest tones. Please re-check that Shadows moves deep detail without touching midtones, and that Blacks is clearly distinct from Shadows.

## Task 7 — Laplacian reconstruction

- [x] The Task 1 artifact list stays clear on all test photos.
  - In the branch photo (/home/leonardo/Pictures/PhotonTest/\_DSC3762.ARW) the artifacts are still there
  - Fixed 2026-09-16: the heuristic reference loop was replaced by two genuine Laplacian levels (`src-gaussSmall`, `gaussSmall-gaussBig`) plus the tagged mitigations (windowed `deltaMask`, `positiveFade`). Please re-check the branch photo and the `task1-1/2/3.png` cases; confirm no new halos.
- [x] Strong edges (branches against sky, rocks against water) show no halos or zipper artifacts.

## Task 8 — Endpoint pinning + deltamask

- [x] Whites/Highlights behavior from Task 1 holds at +100.
  - Fixed 2026-09-16: whites now bypasses the recovery shoulder/fade and moves the white point directly (delta texture `.y`), so Whites+ should brighten whites instead of turning them grey. Please re-check.
  - Changed 2026-09-16: the pre-delta scene-white shoulder was replaced by the reference `(exposure/8.4883)^4` endpoint pinning. Please re-check Whites/Highlights at +100.
- [x] Exposure +2 EV → smooth highlight rolloff, no abrupt clipping.
  - Fixed 2026-09-16: the endpoint-pinning port was reverted (it crushed midtones for exposure 0–0.85; see Phase 39 Task 8); the previous shoulder is restored. Please re-check exposure at 0.15 / 0.3 / 0.5 / +2 EV for smooth, monotonic brightening.
  - Tuned 2026-09-16: the positive half now uses a 0.85× gain taper plus a continuous exponential soft-clip starting at 65% of scene white (knee deepens with EV, asymptote at display white). Highlights ramp smoothly instead of washing out, preserving detail and control range at higher EV. Please confirm highlights no longer blow out abruptly and still have usable range.

## Task 9 — C++ pass graph

- [x] Output identical to the QML-graph build.
- [x] Editing feels lighter; the preview updates only when parameters change.

## Task 10 — Perceptual creative ops + contrast

- [x] Clarity -100 → softens (two-sided clarity) with highlights intact; +100 enhances as before; 0 unchanged.
  - It softens a tiny bit but it is not symmetrical with the positive enhancement
  - Fixed 2026-09-16: clarity now uses a single luminance-selected pin, making ±amounts symmetric; CPU test asserts the two directions are within 2x. Please re-check symmetry.
- [x] Sharpening/Structure no longer raise global exposure.
- [x] HSL/grading/vibrance keep hue stable on saturated colors; contrast behaves like an S-curve.
  - Reworked 2026-09-16: HSL panel, 3-way grading and Saturation/Vibrance now operate in OKLab/OKLCh, and Contrast is a smoothstep S-curve on luma. Automated checks: saturated-color hue must stay within 4° under HSL luminance/saturation changes; +Contrast darkens below mid-gray, brightens above, and leaves mid-gray unchanged. Please verify visually: equal slider amounts should look even across hues; per-band HSL luminance/saturation should not swing hue; grading tints should be clean; Contrast +100 should deepen without washing saturation, -100 should flatten symmetrically.
  - Fixed 2026-09-16 (round 2): per-band HSL luminance in deep shadows/highlights produced banding/halos because chroma was kept constant while OKLab lightness moved outside the sRGB gamut (channels clipped). Chroma is now gamut-mapped along the hue ray (bisection) and target lightness is clamped, in GPU + both CPU paths. Automated check: saturated yellow at HSL luminance ±80 must keep its OKLab hue within 5°. Please re-check the Yellow band luminance in the sky/shadows for banding and halos.
  - Fixed 2026-09-16 (round 3): gamut mapping still produced chroma speckle because absolute chroma was preserved while lightness moved (deep shadows have very little gamut headroom). Chroma now scales proportionally with lightness (relative chroma preserved), so colours stay in gamut instead of being clipped; lightness strength is normalised to the previous linear-luma response (÷3 on the OKLab exponent). Automated check: relative chroma (`C/L`) must stay within 15% under HSL luminance −80. Please re-check Yellow luminance ±100 in sky/shadows.

---

# Phase 40: Enhancements & Refinements

Planning + tracking for the selected pipeline enhancements (tone, comparison views, geometry, merge, camera look). Every task below carries its own algorithm, constants and file references so it is self-contained.

## Workflow

1. Pick the next task below (default order is the table order; may be re-prioritized by agreement).
2. Implement for **all three paths**: GPU preview (`RawViewport.frag` + QML shader graph), CPU export (`ImageDeveloper.cpp`), live histogram (`RawEngine`). Preview/export/histogram must agree.
3. Build + run automated tests + smoke-run the app.
4. Ask the user for **visual confirmation** (provide exact photos, steps, expected result). **Do not commit before confirmation.**
5. After confirmation: commit, update the task status/notes here, add an entry to `docs/features.md`, and update `docs/pipeline.md` if the stage order changed.
6. Pick the next task.

Status legend: `TODO` · `IN PROGRESS` · `AWAITING VISUAL CONFIRMATION` · `DONE` · `DEFERRED`

## Status board

| # | Task | Status | Commit |
|---|------|--------|--------|
| 40.1 | Calibration panel | DONE | `c116e1c` |
| 40.2 | Colored slider component | DONE | `52f709c` |
| 40.3 | Before/after modes + split view | DONE | `4e07a63` |
| 40.4 | Parametric tone curve | DONE | `e60731e` |
| 40.5 | Process version per photo + history panel | DONE | `2fbdc2c` |
| 40.6 | Lensfun integration | DONE | `9f1df25` |
| 40.7 | HDR merge (OpenCV alignment) | DONE | `d538d7f` |
| 40.8 | Camera-look fitting from embedded JPEG | DONE | `8531c59` |
| 40.9 | AI denoise (RawNIND/ncnn) + colour pass, export parity, 50000 K WB | DONE | `8d9156e` |
| 40.10 | Light sliders: local tone mapping, fitted to Reference (adb-driven exports); 16-bit preview; integer Contrast | DONE | `fa54ec5` |
| 40.11 | 16-bit TIFF export | DONE | `0c1158e` |
| 40.12 | Adobe RGB export + ICC-aware import | DONE | `1f7c70d` |
| 40.13 | Full-headroom RAW decode + highlight recovery | DONE | `87344f8` |
| 40.14 | Rec.2020 wide-gamut working space | DONE | `c3b58e9` |
| 40.15 | Clarity fitted to Reference (large-scale) | DONE | `b17ba0e` |
| 40.16 | Denoise after the decode change (AI cache key + 16-bit, noise-adaptive Classic BM3D, base-exposure domain, Rec.2020 Y'CbCr), camera look in library previews, Camera Look above Light, Settings ▸ Clear Cache | DONE | `887324a` |
| 40.17 | AI denoise for non-Bayer RAWs (RawNIND linear model: X-Trans, Foveon, linear DNGs); shorter AI status text | DONE | `7fe9e38` |
| 40.18 | Edit video export (MP4): preview dialog (playable; aspect, resolution, label style/shape/position, slider line on/off, edits shown one by one, the rest as Tweaks); before/after slider ending (rest right, eased sweeps back left and right at twice the speed); house dropdowns style-free; 5 aspect ratios with blurred extension; FFmpeg/libx264 | DONE | `e0f75cb` |
| 40.19 | Preset library: one-level folders (menu + drag), favorites (pinned section + favorites-only filter), project presets in `<folder>/.PhotonData/presets`, import/export (.json / .zip) | DONE | `0c5d843` |
| 40.27 | Library thumbnails show the edit: the Library grid and the filmstrip use the edited preview (rendered with the full edit) while it is newer than the file and the sidecar; per-photo revision reloads; batch edits queue every preview | DONE | (this commit) |
| 40.28 | Local adjustments: brush masks (pressure, erase, feather, flow, edge-aware), linear/radial gradients, colour/luminance ranges, AI masks (Subject: ISNet; Object: EfficientViT-SAM clicks), spot removal (heal / clone / content-aware fill); all three paths, export, library previews, edit video steps | DONE | (this commit) |
| 40.29 | Virtual copies: "Create virtual copy" / "Remove virtual copy" in the photo menu; library ids `<file>.vc<N>` with their own sidecar, rating and preview, one RAW | DONE | (this commit) |
| 40.32 | Mobile library and UI: All photos (import / shot date / name), albums (create, rename, delete, import into, move to), swipe-to-select, tablets on the phone UI (sliders by default), landscape sheet with vertical ruler and nested tabs, view transitions (Reduce Motion), iOS edge swipe back, Library sort kept across launches (`library/sort`) | DONE | `b0f1758` |
| 40.31 | Panorama for large sets (sequential + cross-row matching, 6 MP alignment, pair re-judging, DP seams, threaded multi-band blend on GPU/CPU) and Panorama dialog (preview, progress, cancel); network folders (async folder scan, preview progress); bulk edit dialog; Develop rating filter keeps a listed photo; filmstrip wheel reaches the end; slim style-free scrollbar; rating filter "None" | DONE | (this commit) |
| 40.30 | Background mode: `photon --server` (tray, remote on), start at login (systemd user service; Windows Run key + watchdog), restart after a crash (5 in 5 min), single instance with hand-over, Settings ▸ Background & startup, service flags; remote pen pressure (Settings ▸ Pen: on/off, sensitivity); remote folder picker with New folder | AWAITING VISUAL CONFIRMATION | |
| 40.24 | Camera look gate fix: accept a fit that is not worse than the current rendering (the 30 % gate rejected real S-curves when the base exposure already matched the camera, e.g. _DSC9128 / 8808 / 8711); photos without a usable look cached (no refit per slider move or export) and named in the panel; look cache version 3 | DONE | (this commit) |
| 40.26 | Quit with a remote session: no segfault (remote server/session owned in `main`, destroyed before the QML engine and the Vulkan instance); the device is told "Photon was closed" (goodbye + closing handshake, ≤ 1 s) | DONE | (this commit) |
| 40.25 | Remote toolbox: separate Ctrl / Alt / Shift toggles (combinable, pill shows the combination); Alt from the toolbox drives the sharpening mask preview (KeyTracker reads pointer modifiers); Develop selects the first photo when nothing is selected | DONE | (this commit) |
| 40.23 | Responsive layout (compact < 640, medium < 1024, wide; Develop sheet ⅓ + tabs, focus mode, filmstrip toggle, corner histogram, icon top bar, phone Library, full-screen dialogs); remote toolbox (drag, fan-out, Ctrl/Shift one-shot, panels); preset drag-to-rearrange option; fixes: remote shortcuts (matcher hook), histogram on open, odd-width stream padding, decoder fallback, iPhone bottom inset, upload hint | DONE | (this commit) |
| 40.22 | Remote H.264 stream (StreamEncoder: NVENC/AMF/QSV/VideoToolbox/x264, WebCodecs client, 2 in flight, sharp JPEG still on settle); AgX camera look (own curve fitted on AgX's output); home-screen icon inline; photos-per-row cap | DONE | `0f9f364` |
| 40.21 | Remote QoL: Upload from the device into the open folder (sanitized, sandboxed, photo types only; progress, cancel, history); Library photos per row (slider, Ctrl/touchpad wheel); Crop Apply/Cancel buttons; yellow favorite star | DONE | `25a5dcc` |
| 40.20 | Remote mode: the UI rendered offscreen (QQuickRenderControl, a fresh AppContent per window) and streamed to a browser over HTTPS + WebSocket (JPEG frames, newest wins), input back as QPA events; local CA certificates, PBKDF2 password + tokens; in-scene dialogs; Exports view (share/download, multi-select, zip); drag-to-scroll in Develop and Settings | DONE | `230e860` |

## 40.27 Library thumbnails show the edit — DONE

> Implemented 2026-12-01, confirmed visually. `ThumbnailProvider::getThumbnail` reads `.PhotonData/cache/previews/<file>.preview.jpg` (decoded to a 720 px long edge) when the photo has a sidecar and the preview is newer than the file and the sidecar, else the embedded thumbnail; the memory cache is keyed by that source. `PreviewManager::previewReady` → `ThumbnailProvider::thumbnailChanged`; the delegates add `?rev=N` to the URL and keep the old image while loading. `PreviewManager::refreshPreview` keeps an ordered queue (a batch paste refreshed only the last photo). Test: `testThumbnailShowsEdit`.

## 40.28 Local adjustments: masks, AI masks, spot removal — DONE

> Implemented 2026-12-08, confirmed visually over three review rounds. **Masks** (`src/engine/Mask.{h,cpp}`, `MaskRenderer`): components (brush strokes in lens-corrected source coordinates, linear/radial gradients, colour/luminance ranges, AI rasters) combine into a per-pixel field of local slider deltas, uploaded as `MaskTexture` (whole frame + visible part) and added in the log, delta and final passes; the export and the histogram run the same field. Strokes live once per sidecar in the `__strokes` pool; brush mode Ctrl+Z removes strokes only. **AI masks** (`AiSegmenter`): ISNet general-use and EfficientViT-SAM-L0 (Apache-2.0), fetched and converted at configure time (`cmake/AiMaskModels.cmake`, `cmake/Pnnx.cmake`), rasters cached by source key in `.PhotonData/cache/aimasks`. **Spot removal** (`Spot.{h,cpp}`): heal (Poisson), clone, content-aware fill in the develop source after lens correction and before geometry, sources searched automatically. UI: `MasksPanel`, `MaskOverlay`, `MaskHandles`, `RetouchPanel`, `SpotOverlay`. Tests: `tst_Mask`, `tst_AiSegmenter`, mask/spot cases in `tst_RawEngine`.
>
> Open: pen pressure from the remote page (the browser's pressure is not sent yet).

## 40.31 Panorama for large sets, network folders, bulk edit — DONE

> Implemented 2026-12-17, confirmed visually. Details in `docs/features.md` (Network folders, preview progress and the Panorama dialog; Panorama stitching for large sets; Bulk edit and filmstrip fixes). Panorama expects photos in shooting order (stated in the dialog). Open: refined alignment still takes 70-100 s on 21 frames. Tests: `tst_Panorama`, `testFolderScanAsync`.

## 40.29 Virtual copies — DONE

> Implemented 2026-12-08, confirmed visually. A copy is the library id `<abs path>.vc<N>` (`src/engine/PhotoId.h`): everything named in `.PhotonData` uses the id's file name (`DSC1234.ARW.vc1.json`), decoding and the file-keyed caches (AI denoise, camera look, AI mask rasters) read the file through `photon::photo::filePath`. `FileScanner` lists each photo, then its copies; `AppStateManager::createVirtualCopy` copies the source's edit history, `removeVirtualCopies` deletes a copy's sidecar, rating and preview (no confirmation). Exports are named `DSC1234-copy1`. Test: `TestMask::photoIds`.

## 40.24 Camera look acceptance gate — DONE

> Fixed 2026-11-21, confirmed visually. On `_DSC9128` (Standard + DRO Auto, night) the slider did nothing: the fit (rank correlation 0.974) was rejected by the 30 % improvement gate (linear 0.88, encoded 0.63) because Photon's base exposure already matches the camera's mid-grey, so the remaining S-curve (shadows ~0.9 EV darker) barely moves the linear error. 3 of 31 test RAWs were affected (9128, 8808, 8711). The gate now only requires the fit to be no worse than the current rendering (`kMinImprovement` 1.0); the rank-correlation gate still rejects unrelated JPEGs. Determinate failures (no JPEG, aspect, samples, gates) are cached as `"unavailable"` in the looks cache and exposed as `cameraLookUnavailable` (panel text); transient decode errors are not cached. `kCameraLookVersion` 3. Tests: synthetic S-curve with scatter (accepted, old gate rejected it), unavailable cache round trip, `_DSC9128` fit.

## 40.23 Responsive layout, remote toolbox — DONE

> Implemented 2026-11-19, confirmed on iPhone and iPad (Safari, home-screen app) and on the desktop. **Size classes** in `AppContent.qml` (`sizeClass` from the logical width: compact < 640, medium < 1024, wide; Tailwind sm/lg, close to Material 3). **Develop:** a `GridLayout` arranges photo | panel (280/320) | rail (wide) or photo, sheet grabber, rail as horizontal tabs (Flickable), panel `StackLayout` as a sheet at `window.height × sheetFraction` (⅓, drag 0.2–0.7; sized from the window: a size taken from the enclosing layout made it rearrange recursively). Focus mode (Tab, toolbar button) hides panel and rail; filmstrip toggled from the toolbar (shown by default only when wide and ≥ 900 px tall); narrow layouts show the histogram over the photo (`DevelopView`/`PresetPanel` `compact` hide histogram, camera info and the spinner row; status inline next to Profile). Top bar icon-only below 1024 (40 px buttons on phones); Library 2 per row on phones, compact cards (name over the photo) under 240 px; dialogs full-screen under 640. **Remote:** toolbox button (drag, position per device, fan-out arc fitted to the screen), Ctrl/Shift one-shot modifier (badge), Panels (Tab). **Fixes:** window shortcuts in the offscreen window (Qt Quick Controls' matcher wants an active / visible window): `RemoteSession` installs a matcher through `qt_quick_set_shortcut_context_matcher` before creating the UI (each shortcut keeps the matcher in place when it registers); histogram requested when the processed image is first built (on first paint, after the load-time request); `StreamEncoder` pads odd frames pixel for pixel (a 3× frame was painted at a third); decoder `no-preference`, one keyframe request per recovery, two failures → JPEG; stage to the bottom edge; histogram shapes use `Shape.CurveRenderer` (no multisampled layers).

## 40.22 Remote H.264 stream, AgX camera look — DONE

> Implemented 2026-11-19, confirmed on the iPad over cellular (5–6 → 25–30 fps, h264_nvenc) and visually for AgX. **Stream:** `photon::video::StreamEncoder` (FFmpeg; encoders tried in order h264_nvenc, h264_amf, h264_qsv, h264_videotoolbox, libx264 superfast/zerolatency, libopenh264; no B-frames, one access unit per frame, Annex B with in-band SPS/PPS, IDR only on request, BT.709 limited tagged sRGB). `RemoteServer` sends `{"type":"video", codec}` before a keyframe, then video frames (2 in flight), and a JPEG still (q92) 250 ms after the last frame; falls back to JPEG when the encoder fails or the client reports `video-failed`; `keyframe` requests restart the decoder. Client: WebCodecs `VideoDecoder` (support checked before login), frames drawn only when newer than the last drawn. Measured (2360×1640, NVENC): 14–17 ms encode, P-frames 1–9 KB vs 180–345 KB JPEG. **AgX camera look:** the fit also pairs each sample's AgX rendering (exposure + roll-off, Rec.2020→sRGB gamut map, AgX) with the camera JPEG → `CameraLook::agxTone` (cache version 2); preview LUT, export (`cameraLookAgx`) and histogram pick the curve of the profile; CPU AgX moved to `AgxToneMap.h`. Test: `testCameraLookAgxFit` (_DSC7864: AgX mid-grey 0.242 → 0.471, camera 0.468). **Icon:** the page embeds the 180 px icon as a data URL (iOS fetches linked icons without the accepted certificate exception).

## 40.21 Remote quality of life — DONE

> Implemented 2026-11-18, confirmed on the iPad and desktop. **Upload:** `POST /upload?t=…&name=…` in `RemoteServer` streams the body into a hidden `.photon-upload-XXXXXX.part` in the open folder, renamed to a free name when complete (deleted if cut off; 60 s idle timeout, free-space check, ≤ 4 GB); `sanitizeUploadName` keeps a plain name (no path, control or reserved characters, no leading dot, reserved Windows names prefixed) with a Library extension (`ImageDecoder` RAW + bitmap lists). The page's Upload sheet opens the picker on a real tap (iOS), uploads one at a time with XHR progress, cancel (X), Lucide check/cross, Clear history. **Library photos per row:** `AppState.libraryColumns` (persisted, 0 = fit 440 px cells), slider with a layout-grid icon, Ctrl + wheel (WheelHandler accepts touchpads too: its default is mouse only). **Crop:** Apply / Cancel row at the end of the Crop panel (`confirm()` / `cancel()`, shared with Enter / Esc). **Favorite star:** tinted `Theme.ratingStar`.

## 40.20 Remote mode — DONE

> Implemented 2026-11-18, confirmed on an iPad (Safari and home-screen web app). `App.qml` is now a thin window around `AppContent.qml` (the whole UI). `RemoteSession` creates a fresh `AppContent` in an offscreen `QQuickWindow` driven by `QQuickRenderControl` (moving the live item failed: ShaderEffectSource layers stay on the desktop window's QRhi); the desktop unloads its copy meanwhile. `RemoteServer`: one HTTPS port (plain HTTP redirected), the client page (`assets/remote/index.html`), WebSocket upgrade only from its own origin, PBKDF2 password + session tokens, throttling, JPEG frames acked by the client, input through `QWindowSystemInterface` from a registered "Photon remote mouse", the Exports endpoints (list/thumb/file with byte ranges/zip). `RemoteCertificates`: local CA + server certificate (OpenSSL). Non-native, in-scene dialogs during a session (`AA_DontUseNativeDialogs` + `popupType: Popup.Item`). Develop adjustments and Settings use a plain Flickable (drag to scroll). Measured: 2360×1640 frames ≈ 90 KB, render 10–40 ms, encode 11–15 ms, input → frame 60–80 ms on localhost.
>
> Open: Breeze-styled non-native dialogs (proposal: fix the base Quick Controls style to Basic); H.264 instead of JPEG if Wi-Fi bandwidth needs it; pinch-to-zoom; touch-sized targets.

## 40.19 Preset library — DONE

> Implemented 2026-11-18, confirmed visually. `PresetManager` (C++) owns two libraries: global (`<app data>/presets`) and project (`<open folder>/.PhotonData/presets`, following `AppStateManager::currentFolder` via `main.cpp`). Each holds unfiled presets plus one level of folders (sub-directories). Favorites and the favorites-only filter are stored in `<global>/.presets-state`. Import/export uses Qt's private `QZipReader`/`QZipWriter`. `PresetPanel.qml` was rewritten with Favorites / This folder / All presets sections, drag-to-folder, context menus and save/import/export dialogs. Tests: `tst_PresetManager` (9 tests).

## 40.1 Calibration panel — DONE

> Implemented 2026-10-12, confirmed visually, committed `c116e1c`. Shared math in `src/engine/Calibration.h` (host-computed white-preserving primary matrix + shadows tint); GPU receives 3 matrix-row uniforms + normalized tint in `RawViewport.frag` (inserted after the tone-ranges pass, before Contrast); CPU export in `ImageDeveloper.cpp` and histogram in `RawEngine.cpp` use the shared header; UI section in `DevelopView.qml`; preset group in `SettingsSelectionDialog.qml`. Tests: `tst_RawEngine testCalibrationReferenceBehavior` (defaults identical, primaries keep neutrals, saturated red reacts, tint only in deep shadows). Full suite 3/3 green; AppImage builds and starts clean.

**Goal:** Reference-style Calibration section: Shadows Tint + Red/Green/Blue primary Hue/Saturation (7 sliders, −100…+100, default 0).

**Algorithm (verified from the reference implementation):**
- Primary matrix over the working linear space (Rec.2020/RGB): each primary `(1,0,0)/(0,1,0)/(0,0,1)` converted to OkLCh, hue rotated by `(hue/100)·0.5 rad`, chroma scaled by `1 + (sat/100)·0.6`, back to linear; then rescale columns by `k = inverse(M)·(1,1,1)` so neutral (1,1,1) maps to itself.
- Shadows tint: `Y0 = luma(c)`, `w = 1 − smooth(−5.0, −0.5, log2(Y0/0.18))`, `c.g *= (1 − 0.3·tint·w)`, then restore luminance `c *= Y0/Y1`.
- Conditional: skip entirely when all 7 values are 0 (no cost).

**Pipeline placement:** scene-linear, immediately before the tone/contrast stage (with today's Photon001 chain: after the tone-ranges pass, before Contrast; once a luminance tone LUT exists, directly in front of it).

**Implementation:**
- [x] `DevelopView.qml`: new "Calibration" collapsible section (after Color Grading) — Shadows Tint, then Red/Green/Blue primary Hue + Saturation.
- [x] Edit stack: 7 values in the JSON (load/save/reset/isDefault in `RawEngine`), plus preset/selective-save group.
- [x] `RawViewport.frag`: matrix rows + tint (host-computed matrix, OKLab-based, applied in linear space).
- [x] `ImageDeveloper.cpp`: same formulas/order via `src/engine/Calibration.h`.
- [x] Histogram path in `RawEngine.cpp`: same.
- [x] Tests: greys stay neutral at any hue/sat; matrix is identity at defaults; shadows tint only deep shadows; preview vs export parity (automated + visual).

**Visual confirmation:** saturated photo — Red Hue ±100 shifts only reds toward orange/magenta; Blue Sat −100 desaturates blues without touching greens; Shadows Tint +100 tints only deep shadows green/magenta; neutrals never shift.

## 40.2 Colored slider component — DONE

> Implemented 2026-10-12, confirmed visually, committed `52f709c`. `SliderRamps.qml` is a QML singleton (registered as `QT_QML_SINGLETON_TYPE`) holding the ramp functions; `PhotonSlider` renders a 25-stop gradient track when a `trackRamp` is set, fills the handle with the live sampled colour (neutral ring), hides the accent fill over gradients, and draws centre-out fill + a subtle neutral tick for auto-detected bipolar sliders (default = range midpoint); `ControlGroup` passes `trackRamp` through. 15 sliders wired in `DevelopView.qml` (WB 2, Calibration 7, HSL 3, Color Grading 3, the latter two reading the selected band/region hue). Note: the first attempt used a `.js` library, which added a `scripts` entry to the generated module qmldir and made the legacy `import "../components"` directory imports ambiguous — the singleton avoids Qt script imports entirely. AppImage builds and starts clean.

**Goal:** reusable coloured slider UI: gradient track showing the control's colour range, handle filled with the live colour at the current value (thin neutral ring), band-anchored hue hints in the HSL panel, and centre-out fill for every bipolar slider (neutral in the middle).

**Decisions (2026-10-12):**
- Handle = live sampled colour (sampled from the track ramp) with a neutral ring.
- First pass covers **every colour-related slider**: White Balance (Temp/Tint), Calibration (7), HSL panel (Hue/Saturation/Luminance per band), Color Grading (Hue/Saturation/Luminance).
- HSL Hue hints are **band-anchored ±36°** (matches the shader's ±0.1·360° shift at ±100).
- Centre-out fill applies to **all centred sliders app-wide** (auto-detected: default value at the range midpoint).

**Implementation:**
- [x] `content/components/SliderRamps.qml`: shared ramp singleton (WB temp/tint exact from the shader formulas; primary/band hue/sat/lum; rainbow; shadows tint green↔magenta; zone tint).
- [x] `PhotonSlider.qml`: `trackRamp` function (t01→color) rendering a multi-stop gradient track; handle colour sampled from the ramp; bipolar fill from the neutral position; subtle neutral tick.
- [x] `ControlGroup.qml`: pass `trackRamp` through.
- [x] `DevelopView.qml`: ramps on White Balance, Calibration, HSL and Color Grading sliders.

**Visual confirmation:** gradient tracks render smoothly; while dragging, the handle shows the live colour; neutral midpoints look neutral; Exposure/Highlights/etc. fill from the centre to the handle; HSL Hue shows the selected band's colours; all sliders still reset (double-click) and drag as before.

## 40.3 Before/after modes + split view — DONE

> Implemented 2026-10-12, confirmed visually (including the zoom fix), committed `4e07a63`. Shader (`RawViewport.frag`): new `compareMode`/`splitPos` uniforms; side-by-side maps the base image into two panes in-shader (shared zoom/pan, all multipass tone/colour textures remapped via `canvasUV` so alignment holds); wipe shows the unedited base to the left of a divider. Because the pipeline at defaults is identity, the unedited base texture is exactly the "before" look (no second render chain). `App.qml`: compare state + `Y`/`Shift+Y` shortcuts, `B`/`\` unchanged (now mutually exclusive with compare modes), toolbar eye/compare/split buttons, draggable divider (double-click resets to centre), "Before"/"After" pane labels, toast status. New `compare.svg`/`split.svg` icons in CMake; pre-existing `AbstractButton.IconOnly` warnings fixed. C++ suite 3/3; AppImage builds and starts clean.
> Fixed 2026-10-12 (zoom): the panes originally fitted the whole image at the shared zoom, which requests pixels outside the canvas window and produced vertical stripe artifacts at zoom > 1. Side-by-side now fits the **currently visible region** into each pane (same semantics as Reference); the wipe is unchanged. At fit zoom the framing is identical to the per-pane full-image fit.

**Goal:** Reference-style comparison: `B`/`\` keep working (full-frame toggle), add **split wipe** (`Shift+Y`) and **side-by-side** (`Y`); "Before" must be the **unedited-looking baseline render** (import/incoming edit stack), not the raw embedded preview.

**Reference behaviour:** two renders (dedicated `Before` texture + processed `After`), split = clip rect + half-UV sub-rect, pan/zoom synced, WB picker maps through the pane clicked. We add a **draggable divider**.

**Implementation:**
- [ ] Store a `beforeStack` per image (snapshot at open/import); render it through the existing chain.
- [ ] Split mode: `splitMode`/`splitPos` uniforms in the final shader (processed one side, original the other) + draggable handle in QML; keep zoom/pan shared.
- [ ] Side-by-side: second shader-chain instance at half width, synced viewport uniforms; labels "Before"/"After".
- [ ] Shortcuts: `Y` side-by-side, `Shift+Y` split, `B`/`\` toggle/hold original.
- [ ] Ensure sharpen/denoise/effects behave sanely in the Before pane (Baseline = no user edits, but same optics).

**Visual confirmation:** same photo zoomed at 100 %, split wipe drags smoothly; Before side changes only when the baseline changes; side-by-side stays aligned while panning/zooming; toggling modes never leaks a stale texture.

## 40.4 Parametric tone curve — DONE

> Follow-up (2026-10-12, same task): the parametric curve and the point curves are now **mutually exclusive** via a `toneCurveMode` selector ("Points" / "Parametric", default manual). In parametric mode the point curves are not applied (their data stays saved in the edit stack/sidecar), the channel tabs and point handles are hidden and point editing is disabled — the graph shows the parametric curve read-only. Switching back to Points restores the stored points. LUT builders (engine + export) branch on the mode; the mode is in the JSON, reset/isDefault and the preset selective-save group. Curve endpoints now move on both axes like the reference (left endpoint clamps to `next.x − 0.01`, right to `prev.x + 0.01`). Tests extended with mutual-exclusivity checks (23/23).
> Implemented 2026-10-12, confirmed visually (including the exclusivity selector and endpoint drag), committed `e60731e`. RawEngine: 7 new edit values (parametric highlights/lights/darks/shadows + 3 splits); the LUT builder now composes `parametric → master (Luma point curve) → per-channel RGB` (compose with linear sampling; per-channel LUTs stay pure because the luma stage already runs through the min/max reprojection). GPU: the tone-curve stage moved to the **display-encoded domain** (after linear→sRGB), with the same min/max reprojection and >1.0 bypass. CPU export (`ImageDeveloper`): same composition, same stage move. Histogram: curve applied in display domain and bins now use display-encoded values (previously linear — more balanced/accurate histogram, visible change). UI: 4 parametric + 3 split sliders in the Tone Curve section; the curve graph draws the composed parametric+point curve; new values are in the edit JSON, reset/isDefault and the preset selective-save group. Tests: updated luma-mapping test for the display domain + new `testParametricToneCurveBehavior` (highlights reach only the top, shadows only the bottom, endpoints pinned, monotone); suite 23/23, ctest 3/3, AppImage builds and starts clean.

**Goal:** add the 4-region parametric curve (Highlights/Lights/Darks/Shadows + movable split points at 25/50/75 %) and compose it with the existing point curves: `parametric → master(L) → R/G/B`.

**Algorithm:**

```cpp
// per region (a,b,amt): center=(a+b)/2, half=(b-a)*0.75+0.05
t   = clamp((x - ctr) / half, -1, 1);
win = 0.5 + 0.5*cos(t*PI);
d  += (amt/100.0f) * 0.22f * win;
base(x) = clamp(x + d*4*x*(1-x), 0, 1);
// monotone: v[i] = max(v[i], v[i-1]);  then compose master, then per-channel
```

- [ ] Build into the existing LUT generation (`RawEngine::rebuildToneLut` / `evalMonotonicSpline`), 65536 entries, no new texture.
- [ ] `ToneCurve.qml`: add the 4 parametric sliders + 3 split sliders; the point UI stays as the master/R/G/B curves.
- [ ] Port to `ImageDeveloper.cpp` and the histogram path.
- [ ] **Curve domain (decided 2026-10-12):** move curve application to the **display-encoded domain** (after linear→sRGB) to match Reference. Applied **globally, no process-version gate** — existing edits may visibly change (accepted).

**Visual confirmation:** with a point curve active, parametric +50 Highlights brightens only the top range; splits move the region boundaries visibly; combined curve stays monotone (no reversals); preview = export.

## 40.5 Process version per photo + history panel — DONE

> Follow-up 2 (2026-10-12): legacy steps without metadata now get **labels/deltas derived from state diffs on load** (reopening an old photo shows meaningful entries instead of "Edit"); the History list **preserves its scroll position** when clicking a step; **reset is non-destructive** — it appends a single "Reset" step at the end and never discards entries (only Clear History removes steps); Clear History also drops the leftover delta from the "Current" entry.
> Follow-up (2026-10-12): a persistent virtual **Original** step is always the last entry and resets all edits; resetting commits a single **Reset** step (pending label, not a diff list). Steps now also store a signed value hint (`__delta`) shown flushed right in muted text ("+10", "+0.50", "-20"; contrast converted to UI units ×200). Labels are entity-specific: `HSL Hue (Red)`, `HSL Luminance (Yellow)`, `Grading Hue (Shadows)`, `Calibration Red Hue`, `B&W Mix (Red)`, `Parametric Highlights`, `Parametric Splits`, `Tone Curve Points`, etc. The Clear button ignores the virtual entry. Tests extended (25/25).
> Implemented 2026-10-12, confirmed visually (including the follow-ups), committed `2fbdc2c`. Engine: history steps now carry labels derived from the state diff (sensor-key → group table, up to 3 groups joined); `commitEdit` stores `__step`, caps the stack at `kHistoryLimit = 100` (oldest dropped) and persists the stack together with a trailing `{"__index": N}` marker so the current position survives sessions (old arrays without the marker load with index = last). New API: `historySteps` (newest-first `{index,label,current,future}`), `jumpToHistory`, `clearHistory`; undo/redo share `applyHistoryIndex` (which also persists and rebakes geometry); presets commit with the label "Preset", the first state is "Open". `processVersion` (default 1) is stored per photo in the JSON and reset to the current version on load; exposed with `currentProcessVersion` (1, no rendering branches yet). UI: new **History** panel in the sidebar (clock icon) listing steps (current highlighted, future dimmed), click to jump; "Clear History" button; header shows `Process v1`. Tests: `testHistoryStepsAndProcessVersion` (labels, jump/redo, clear, cap, sidecar marker, process-version round-trip); suite 25/25, ctest 3/3, AppImage builds and starts clean.

**Goal:** (a) a per-photo `processVersion` stored in the edit stack so behaviour changes can be rolled out without altering existing edits; (b) a History panel listing the edit timeline with jump-to.

**Design:**
- `processVersion` (int, default 1) in the edit JSON; renderer branches behaviour by version. First consumer will be a future rendering retune (e.g. the tone-slider rewrite in Future work); 40.4 ships globally without a gate.
- History: per-photo **persisted step list** (default cap 100) stored in the `.PhotonData` sidecar; every applied edit becomes a step; panel lists steps with click-to-restore ("copy to before", clear); integrates with existing undo/redo but survives sessions (decided 2026-10-12).

- [ ] Data model + JSON + migration of existing stacks (missing field = version 1).
- [ ] History panel UI in the develop sidebar.
- [ ] Restore/undo/redo interplay tested.

**Visual confirmation:** editing a photo fills the history; clicking an old step restores exactly that state; reopening the app keeps history; a v1 photo keeps its old rendering.

## 40.6 Lensfun integration — DONE

> Implemented 2026-10-12, confirmed visually (including the real-time GPU move, defaults 50, manual dropdowns and UI fixes), committed `9f1df25`. Bundled the **lensfun database** (`assets/lensfun/`, 56 XML files, CC BY-SA 3.0 + full license + `ATTRIBUTION.md`; exposed to the app as `:/lensfun` via `qt_add_resources`, ~0.5 MB in the AppImage). New `src/engine/LensFun.{h,cpp}`: streaming XML parser (cameras/lenses/calibration; safe text reader for elements with children), name-similarity matcher (normalized longest-common-substring ≥ 0.5, camera crop-factor lookup) and focal interpolation for distortion/TCA plus nearest focal/aperture for vignetting; `applyProfile()` does a parallel bilinear remap in the Hugin convention — distortion `poly3/poly5/ptlens`, TCA `linear/poly3`, vignetting `pa` as the inverse response (`1/(1+k1r²+k2r⁴+k3r⁶)`, r=1 at corner), with the lensfun auto-scale to avoid black borders. Pipeline: applied on the **full-resolution source before geometry** (16-bit on preview bake, 8-bit in export) so the existing single resample carries it; export re-matches from transient EXIF keys injected by `ExportManager`. Edit state: `lensProfileEnabled` + Distortion/CA/Vignetting amounts (0..100, default 100), JSON/reset/isDefault, history label "Lens Correction", preset selective-save group. UI: real **Lens panel** (enable switch, matched-profile line or "no matching profile", three sliders, CC BY-SA attribution). Tests: parser/matcher/interpolation/vignetting+distortion correction, engine edit-state round-trip and a real-database test (>1000 lenses, Sony FE 16-35 match); 28/28, ctest 3/3, AppImage builds and starts clean.
> Note (fidelity): DB coefficients are applied in the image's Hugin normalization; lensfun's cross-crop-factor/aspect coefficient rescaling and per-aperture vignetting interpolation are not implemented (same-crop use, the common case, is exact).

**Goal:** automatic lens correction in the Lens tab: distortion, TCA (lateral CA) and vignetting from the lensfun database, auto-matched from EXIF with amount sliders + manual override.

**Design:**
- Parse lensfun XML (distortion/TCA/vignetting polynomials, calibrated points → interpolate).
- Match camera + lens + focal + aperture + crop factor from EXIF; fall back to nearest focal.
- Insert into the geometry stage before crop (single resample), alongside the existing manual correction sliders.
- **Data source (decided 2026-10-12): bundle a lensfun DB snapshot** with the app (CC-BY-SA — add attribution to `NOTICE`/About and ship the license text; note installer size). System/user path override still supported for newer DBs.

- [ ] Parser + DB loader (new `src/engine/LensFun` module); bundle the DB as a Qt resource or installed data dir.
- [ ] Enable the Lens tab UI (checkbox + amount sliders + "no profile found" state).
- [ ] Wire into the geometry/baked pipeline and export path.
- [ ] Tests on synthetic polynomials (distortion sign, vignette normalization); license/attribution in packaging.

**Visual confirmation:** wide-angle shot — barrel distortion straightens; corners brighten with vignetting correction; CA sliders remove colour fringes; disable = pixel-identical to today.

## 40.7 HDR merge (OpenCV alignment) — DONE

> Implemented 2026-10-13, confirmed visually (crash, colour, thumbnail and filmstrip fixes plus the dialog preview), committed `d538d7f`. New `src/engine/HdrMerge.{h,cpp}` + `HdrMergeMath.h` (pure math, unit-tested without OpenCV): frames decode to 16-bit linear sRGB via LibRaw/ImageDecoder (RGB order, camera→sRGB through `rgb_cam`); Debevec radiance merge, weights `w_i = (1/gain_i)·(1 − smoothstep(0.80·clip, 0.96·clip, max(v_i)))` with a floor on the longest exposure and the middle frame as the all-clipped fallback; gains from EXIF `t·ISO/N²` for adjacent-brightness frame pairs validated against the median log-ratio of well-exposed pixels (measured fallback without EXIF); alignment with OpenCV SIFT + `estimateAffinePartial2D` RANSAC on a ≤1200 px luma work image, gated at 12 % of the diagonal; deghost None/Low/Medium/High = log-ratio thresholds 1.0/0.6/0.35, dilate + Gaussian feather radius 2/3/5 computed at ≤1024 px from a no-mask prediction pass, stretched back to full resolution. Output: linear DNG via the panorama writer (ColorMatrix1 = sRGB→XYZ D65, illuminant 21, AsShotNeutral from the reference frame, peak-normalised 16-bit U16 with a BaselineExposure tag), written to a `.part` file and atomically renamed; 256 px uncompressed thumbnail. UI: `HdrDialog` (preview pane 2/3 left, auto-rendered at 1024 px on open and by Show Preview; options 1/3 right: Align switch + Deghost combo; Show Preview / Merge / Cancel), window-level "Merging HDR..." pill, Photo ▸ Merge Photos ▸ HDR enabled with ≥2 selected photos. Tests: `testHdrMergeRadiometric` (gains recovered, highlights present, static bracket ghost-free); suite 29/29, ctest 3/3, AppImage builds and starts clean.
> Follow-up 3 (2026-10-12): DNG thumbnails are written uncompressed (libtiff's TIFF-JPEG keeps the DQT/DHT in the JPEGTables tag which LibRaw/Qt never merge back, so the embedded thumbnail was undecodable and the filmstrip showed a placeholder). Same fix applied to the panorama writer.
> Follow-up 2 (2026-10-12): fixed the merge crash (the reference frame's deghost mask was never resized to full resolution → heap-buffer-overflow in the merge; every mask is now full-res plus a defensive size clamp, both workers are exception-guarded); fixed the colours (frames stay in RGB order and are converted camera→sRGB via LibRaw's `rgb_cam` on load; the DNG uses ColorMatrix1 = sRGB→XYZ D65, the dcraw/panorama convention, verified empirically against LibRaw); the DNG is written to a `.part` file and atomically renamed so the auto-scan never picks up half-written files (which broke the filmstrip thumbnail).
> Follow-up (2026-10-12): JPEG/TIFF brackets are supported (16-bit sRGB → linear via the shared decode path; without EXIF exposure the gains come from the measured median log-ratio); a window-level busy pill ("Merging HDR...") appears while merging; the dialog gained a live **preview** (left 2/3 preview pane, auto-rendered on open and by "Show Preview" at 1024 px; right 1/3 options + Show Preview / Merge / Cancel) so alignment and deghosting can be checked before the full merge. Also fixed the filmstrip wheel scrolling (removed the hand-rolled wheel handler whose bounds went stale after auto-refresh; native ListView scrolling uses the correct content limits).
**Goal:** enable Photo ▸ Merge Photos ▸ HDR; merge bracketed exposures into one linear DNG.

**Algorithm:**
- Radiance merge (Debevec-style, **not** exposure fusion): relative exposure `k_i` per frame, weighted mean of `v_i/k_i`.
- Gains: robust median of `ln(b_green/a_green)` on well-exposed pixels between adjacent-brightness frames; EXIF `log2(t·ISO/N²)` fallback.
- Weights: `w_i = k_i·(1 − smoothstep(0.80·clip, 0.96·clip, max_channel))`, small floors so fully clipped pixels still contribute.
- Alignment (we keep OpenCV): SIFT + `estimateAffinePartial2D`/`findHomography` RANSAC on gamma-encoded luma (or `findTransformECC` for small offsets); plausibility gate.
- Deghost: None/Low/Medium/High → log-ratio thresholds 1.0/0.6/0.35, dilate+feather 2/3/5; consistency computed at ≤1024 px; optional ghost overlay.
- Output: linear DNG (reuse `Panorama.cpp` DNG writer): 16-bit float if practical, else U16 + `BaselineExposure` scaling (peak → 0.95); keep ColorMatrix/AsShotNeutral from the reference frame. **(Decided 2026-10-12: linear DNG, matching panorama.)**
- Background thread + progress/cancel + toast, like Panorama.

- [ ] `src/engine/HdrMerge.{h,cpp}` (decode via `raw_to_linear` helper shared with Panorama).
- [ ] Options dialog (align on/off, deghost level) + enable the context-menu item.
- [ ] Linear DNG writing + library reload check.
- [ ] Tests: synthetic 3-bracket (gains recovered, highlights present, no ghosts when static).

**Visual confirmation:** open a 3-shot bracket — HDR DNG opens in Photon with recovered highlights and clean shadows; no double edges with deghost Medium; alignment fixes small handheld offsets.

## 40.8 Camera-look fitting from embedded JPEG — DONE

> Implemented 2026-10-13, confirmed visually (including the highlight-protection and opt-in default fixes from review), committed `8531c59`. New `src/engine/CameraLook.{h,cpp}` + `CameraLookMath.h` (pure math, unit-tested): the raw is decoded with the render's exact LibRaw parameters at half size and paired with the embedded camera JPEG (`unpack_thumb`/`dcraw_make_mem_thumb`, same orientation mapping as the filmstrip) — fixed 192 px proxies, 2 % aspect gate, midtone filters (scene 0.001–1.5, JPEG 0.004–0.98, luma 0.015–0.85). The tone curve is a **quantile-matched 32-knot monotone curve** (reference algorithm: knot `i` = median of the i-th 1/32 of the sorted scene/JPEG luminances) with submission gates: ties-aware rank correlation ≥ 0.5 and a ≥ 30 % cut of the held-out error vs the current rendering, in linear and gamma-encoded values. **Highlight protection (divergence from the reference):** above the last fitted knot the curve runs straight to display white at scene white instead of the exponential shoulder — visual review found highlight-heavy photos burned and not recoverable otherwise. Application: blended with the current rendering by a per-photo amount and composed into the existing display-domain tone LUT as a pre-curve on luminance (`decode → curve → encode`), so GPU preview, CPU export and histogram agree with no shader change; skipped for the AgX profile. Per-photo **Camera Look → Amount** (0–100, opt-in default 0): edit JSON key `cameraLookAmount`, history label "Camera Look", reset/isDefault, preset/copy-settings group, export composition with the same amount; the fit runs lazily on the first raise and caches in `.PhotonData/cache/looks/<file>.json` (`kCameraLookVersion`). Develop panel got the requested order (Light, Presence, Tone Curve, HSL — renamed from Color, Black & White Mix, Color Grading, Detail, Creative, Effects, Camera Look, Calibration). Tests: synthetic quantile-fit recovery, shuffled/narrow rejection, white anchor, amount blend, JSON round-trip; suite 30/30, ctest 3/3, AppImage builds and starts clean.
> Scope note (2026-10-13): on the tone-only cut the user chose to ship the luminance curve alone; the **full look** (chroma curve + colour matrix/hue-sat tables, per-model profile store) moved to Future work — the tone curve was the dominant ingredient and the colour fit needs pooled profiles.

**Goal:** out-of-the-box rendering reminiscent of the camera JPEG by fitting a per-photo tone curve from the embedded preview, so the classic sliders start from a familiar baseline.

**Algorithm:**
- Extract the embedded JPEG (LibRaw `dcraw_make_mem_thumb`) + its tone: quantile-match camera-JPEG luminance against the developed RAW luminance (implemented as quantile-matched knots, see the note above).
- Fit a **32-knot monotone curve** in scene-luminance → display-luminance space, applied inside the tone stage **before** the user sliders (sliders remain additive/relative on top).
- **Scope (revised 2026-10-13):** tone curve shipped (opt-in per photo); chroma curve + colour fitting deferred to Future work.
- Fallback to current rendering when no JPEG preview exists; the look is off by default (opt-in).

- [x] Preview extraction + fitting (worker thread, cached in `.PhotonData`).
- [x] Tone curve application in the tone stage + CPU export + histogram (per-photo amount).
- [ ] Colour fitting: chromaticity matrix + hue/sat table per camera model, profile store on disk → moved to Future work.
- [x] Per-photo toggle (Camera Look → Amount, opt-in default) + tests on synthetic pairs.

**Visual confirmation:** RAW vs camera JPEG of the same shot — the fitted rendering is close in contrast/tonality with highlight detail preserved; sliders behave relative to the fitted baseline; amount 0 returns to today's rendering.

## 40.9 AI denoise + export parity — DONE

> Implemented and confirmed visually 2026-11-15 on `feature/ai-denoise`, committed `8d9156e`. Feasibility study in `research/ai-denoise.md` (local).

- [x] **AI denoise:** RawNIND UtNet2 (GPL-3.0 weights, darktable-ai `model_bayer.onnx`) via ncnn 20261020, built from pinned source with Vulkan. The model runs once per photo on the Bayer mosaic; its camera-RGB output is fitted (3×3 LS) onto LibRaw's linear output and written back so LibRaw applies its own curve and orientation. The product is cached in `.PhotonData/denoise` (12-bit, MED + deflate). GPU blobs are fp32 (fp16 overflows on the 1e6 output scale). Measured on a 24 MP photo: ~5–8 s on a GTX 1650, ~25 s on the CPU.
- [x] **Colour pass:** chroma BM3D (1/4) + guided filter (1/2) on the AI result, cached; Detail keeps Denoise / Noise Reduction / Color (instant YCbCr blends).
- [x] **Settings:** engine AI (default) / Classic, which also covers unsupported photos (X-Trans, bitmaps, no model); AI device Auto / CPU / GPU by name.
- [x] **Packaging:** model downloaded and converted with pnnx at configure time (SHA-256 pinned), bundled in `bin/models`. The AppImage copies it and no longer bundles the Vulkan loader (an old loader crashed ncnn GPU init). A GPU-init crash marker falls back to the CPU next session. ncnn nets are released before ncnn's exit handler (the reverse order deadlocked the NVIDIA driver).
- [x] **Export parity:** export, previews and batch edits read the history-selected state (`EditStack.h`; they used the `__index` marker, so exports had no edits). Scene white is measured like the preview; Classic denoise runs pre-edit; lens vignetting is applied in linear light; geometry runs before the pipeline; Sharpness/Structure/Dehaze/Centrè/Grain/Vignette are ported to export; the live NLM is gated.
- [x] **RAW temperature:** 2000–50000 K on a logarithmic slider.
- [x] Tests: tiling/mock-model runner, cache round trip, blends, engine integration on a real ARW (when the model and sample exist), edit-stack, export-uses-history, 50000 K gains.

## Future work - To Be Discussed

Deferred (candidates, not scheduled; priorities to be discussed):

- [ ] **Basic-slider tone rewrite** — filmic luminance LUT (contrast/whites/blacks) + edge-aware guided-filter base for highs/shadows. Biggest remaining quality win; must ship behind process version.
- [x] **Denoise product cache** — done for AI denoise in 40.9 (Classic BM3D still recomputes per view).
- [x] **AI denoise** — shipped in 40.9 (RawNIND via ncnn, weights bundled).
- [ ] **AI denoise follow-ups** — linear-RGB RawNIND variant for X-Trans/DNG, cache size limit/eviction, GPU guided filter in the colour pass (shared Vulkan context), resolution-normalised texel radii in the preview.
- [ ] **Panorama finishing** — boundary warp, auto crop, fill edges; enable gain compensation by default.
- [ ] **Camera-look full model** — chroma curve (colourfulness by display luminance) and colour fitting (per-photo chromaticity matrix, per-model hue/sat tables, profile store pooled from previews). The shipped cut (Phase 40.8) is the opt-in fitted luminance curve with white-anchored highlights.
- [ ] **Profiles browser** — live thumbnails, hover preview, `.cube` LUT import, Amount slider.
- [ ] **XMP sidecar interoperability** — read/write `crs:` settings so edits survive round-trips with LR.
- [ ] **Monitor ICC profiles + soft proofing** — currently ICC is decode-only; display rarely sRGB.
- [ ] **Export upgrade** — ICC embedding, WebP/AVIF/JXL, output sharpening, HDR gain-map JPEG (pairs with 40.7).
- [ ] **Local masks / local adjustments** — brushes, gradients, ranges; largest missing editing dimension.
- [ ] **Smart previews** — proxies so offline originals remain editable.
- [ ] **Second-window loupe** — second monitor support.
- [ ] **Activity stack** — unified background-task list with cancel (imports/exports/merges/denoise).
- [ ] **Calibrated Auto tone** — recipe tuned against Reference results.
- [ ] **Face detection / People view**, **geocoding + map link** — catalog intelligence.
- [ ] **Perspective correction (keystone)** — currently in Backlog/Future above.
- [ ] **Contact-sheet PDF export**.
- [ ] **SAM 3 / AI masks** — research only; heavy runtime + model licensing.
- [ ] **Curve presets import/export** (`.lccurve`-style) — small follow-up to 40.4.
- [x] **GPU compute on iOS / iPadOS (Apple A and M chips)** — done 2026-12-19 with MoltenVK (ncnn and VulkanComputeContext unchanged; measurement on the phone pending; Core ML stays an option). — the iOS build has no Vulkan (`PHOTON_NO_VULKAN`): the preview already renders on the GPU through Qt's Metal backend, but the compute paths (`VulkanComputeContext`: guided-filter chroma denoise, patch search) and ncnn (AI denoise, AI masks) run on the CPU. Options to weigh: port the compute shaders to QRhi compute (Metal on Apple, Vulkan elsewhere: one path, also serves macOS), ncnn's Vulkan through MoltenVK, Core ML / the Neural Engine for the AI models (converted models; likely the fastest on Apple). Measure against the CPU on an A-series iPhone and an M-series iPad.
