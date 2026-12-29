# Photon Feature Documentation

Algorithm/purpose history per feature. One section per feature, appended when the feature completes
(see the Phase 40 workflow in `TASKS.md` / `AGENTS.md`).

**Entry template**

```
## <Feature name> (YYYY-MM-DD)

- Purpose: ...
- Algorithm: formulas/constants, color space, references
- Pipeline placement: stage + position (GPU / CPU export / histogram)
- Key constants: ...
- Files: ...
```

---

## Baseline — existing pipeline (documented 2026-10-12)

Short entries for features that predate this document; details live in `TASKS.md` and `docs/pipeline.md`.

### Tone ranges — Photon001 multi-pass (2026-09)

- Purpose: Highlights / Shadows / Whites / Blacks / Clarity on screen (and export) with detail preservation.
- Algorithm: log-luma texture → separable Gaussians (small/big) + linear-RGB blurs → `Photon001Delta.frag` builds per-range tent-window deltas around the tone mid (Shadows `toneMid−2.4` hw 2.0, Highlights `toneMid+1.0` hw 1.9, Whites `toneMid+3.1` hw 2.2, Blacks `toneMid−4.6` hw 1.9) plus two-level Laplacian detail; applied multiplicatively as EV stops on luma with a recovery shoulder and whites endpoint split. Scene stats (`sceneDetailScale/HighlightPin/Compression`) computed on the host.
- Placement: stage 2.5 in the final pass; mirrored in `ImageDeveloper.cpp` and the histogram.
- Files: `content/views/App.qml`, `src/components/Photon001*.frag`, `src/components/RawViewport.frag`, `src/engine/ImageDeveloper.cpp`, `src/engine/RawEngine.cpp`.

### Perceptual color ops — OKLab (2026-09-16)

- Purpose: HSL 8-band panel, 3-way color grading, Saturation/Vibrance, Contrast without hue shifts or gamut speckle.
- Algorithm: OKLab/OKLCh conversions; hue rotation and chroma scaling with gamut mapping along the hue ray (bisection); relative-chroma preservation when moving lightness; Contrast = smoothstep S-curve on luma (`strength = clamp((v−1)·1.2, −0.6, 0.6)`).
- Placement: stages 3-6.
- Files: `src/components/RawViewport.frag`, `src/engine/ImageDeveloper.cpp`.

### Tone curve LUT (Phase 28/34)

- Purpose: Luma + per-channel R/G/B point curves baked to a 65536-entry LUT.
- Algorithm: monotone cubic Hermite (Fritsch–Carlson) evaluation; luma curve remaps `[fMin,fMax]` then per-channel LUTs; packed into a 256×1024 RG16 texture; identity detection skips the stage.
- Placement: stage 8 (linear, pre-sRGB). Display-domain + parametric regions planned (Phase 40.3).
- Files: `content/components/ToneCurve.qml`, `src/engine/RawEngine.cpp` (`evalMonotonicSpline`, `rebuildToneLut`), `src/components/ToneLutProvider.h`, `src/engine/ImageDeveloper.cpp`.

### AgX + Black & White profiles (v0.3.0, 2026-10-03)

- Purpose: selectable rendering profile per photo (`normal`, `agx`, `black_and_white`).
- Algorithm: AgX inset/out matrices + log2 relative to 0.18 over [−15.2, +8] EV, piecewise sigmoid toe/shoulder curve, `pow(curved, 2.4)`; B&W mix scales gray by band-weighted `bwMix` deltas in the same 8 HSV bands as the HSL panel, applied after the tone curve.
- Placement: AgX stage 7 (normal profile); B&W stage 8.5.
- Files: `src/engine/DevelopProfile.h`, `src/components/RawViewport.frag`, `src/engine/ImageDeveloper.cpp`, `content/views/DevelopView.qml`.

### Denoise — GPU NLM preview + BM3D (Phases 13-27)

- Purpose: noise reduction for preview (fast) and final/export (quality).
- Algorithm: preview = approximate non-local means in the final shader (3×3 patch SSD over 7×7, spatial Gaussian, `h = 0.01 + amount/100·0.1`); final = BM3D on YCbCr (8×8 DCT + Kaiser, hard-threshold + Wiener), GPU block matching (`patch_search.comp`) and GPU multi-scale guided chroma filter with CPU fallbacks; ROI/proxy preview scaling, stride 4 final / 8 preview.
- Placement: pre-WB (preview stage 0), post-develop on export. **Superseded 2026-11-15:** export denoises pre-edit like the preview, and the live NLM only stands in until the BM3D result is shown (see "Export parity" and "AI denoise" below).
- Files: `src/engine/Denoiser.{h,cpp}`, `src/engine/GpuSearcher.*`, `src/engine/GpuChromaFilter.*`, `src/engine/patch_search.comp`, `src/components/RawViewport.frag`, `src/engine/ImageDeveloper.cpp`.

### Panorama stitching (Phase 38)

- Purpose: merge overlapping photos into a `.pano.dng` sidecar.
- Algorithm: OpenCV SIFT → `BestOf2NearestMatcher` → `HomographyBasedEstimator` + `BundleAdjusterRay` → `CylindricalWarper` → `VoronoiSeamFinder` → `MultiBandBlender`; writes a 16-bit linear DNG (thumbnail JPEG in IFD0, LINEARRAW in IFD1) via libtiff, plus optional gain compensation (currently disabled).
- Placement: preprocessing; output re-enters the RAW pipeline.
- Files: `src/engine/Panorama.{h,cpp}`, `content/components/PhotoContextMenu.qml`.

### Bitmap decoding + export (v0.3.0)

- Purpose: JPEG/TIFF import alongside RAW; JPG/TIFF export.
- Algorithm: libjpeg-turbo + libtiff decode to 16-bit sRGB, EXIF/TIFF parsing (orientation, ICC), lcms2 ICC→sRGB conversion; bitmaps bypass RAW develop and use the same GPU/CPU edit chain via a custom pixel buffer.
- Files: `src/engine/ImageDecoder.{h,cpp}`, `src/managers/ExportManager.cpp`.

---

## Calibration panel (2026-10-12, Phase 40.1)

- Purpose: Reference-style calibration — per-primary hue/saturation trims and a shadows tint, for fine colour-model adjustments without touching WB.
- Algorithm: build a white-preserving 3×3 matrix in linear sRGB: each primary `(1,0,0)/(0,1,0)/(0,0,1)` → OkLab → OkLCh, hue rotated by `(hue/100)·0.5 rad`, chroma scaled by `1+(sat/100)·0.6`, back to linear; the matrix columns are then rescaled by `k = M⁻¹·(1,1,1)` so neutral maps to itself (`K=0.5`, `0.6` at ±100). Shadows tint: `Y0 = luma(c)`, `w = 1 − smoothstep(−5, −0.5, log2(Y0/0.18))`, `c.g *= 1 − 0.3·tint·w`, then luminance restored `c *= Y0/Y1`. Identity/neutral skips all work.
- Pipeline placement: scene-linear, after the Photon001 tone-ranges pass and before Contrast, on all three paths (GPU matrix rows via uniforms, CPU export, live histogram).
- Key constants: `kCalibHueRadians = 0.5`, `kCalibSatFactor = 0.6`, `kShadowTintFactor = 0.3`, middle grey 0.18; slider range ±100.
- Files: `src/engine/Calibration.h`, `src/engine/RawEngine.{h,cpp}`, `src/engine/ImageDeveloper.cpp`, `src/components/RawViewport.{h,cpp,frag}`, `content/views/App.qml`, `content/views/DevelopView.qml`, `content/components/SettingsSelectionDialog.qml`, `tests/auto/tst_RawEngine.cpp` (`testCalibrationReferenceBehavior`).
- Commit: `c116e1c`.

---

## Colored slider component (2026-10-12, Phase 40.2)

- Purpose: colour-aware slider feedback — gradient tracks for colour controls, a handle that previews the live colour, centre-out fill for bipolar sliders, and HSL hue hints.
- Algorithm: `SliderRamps` singleton builds ramp colours: WB Temperature/Tint use the exact shader multipliers normalised to max 1 (`(1+u·0.20, 1+u·0.05, 1−u·0.20)` / `(1+u·0.25, 1−u·0.25, 1+u·0.25)`, u = −1..1); primary Hue rotates ±28.65° (0.5 rad) around the primary hue; band Hue spans the selected band ±36° (the shader's ±0.1·360° at ±100); primary/band Saturation fades grey→colour; Luminance darkens→lightens; Grading Hue is a full rainbow; Shadows Tint interpolates green→grey→magenta. `PhotonSlider` renders a 25-stop horizontal `Gradient` when `trackRamp` is set and samples the ramp at the current value for the handle fill; a slider is bipolar (centre-out fill + neutral tick) when its default value is the exact range midpoint.
- Pipeline placement: UI only (no effect on GPU/CPU/histogram rendering).
- Key constants: 25 gradient stops; neutral tick 2 px at 30 % opacity; ramp hue shifts 28.65°/36°.
- Files: `content/components/SliderRamps.qml` (singleton, registered via `QT_QML_SINGLETON_TYPE`), `content/components/PhotonSlider.qml`, `content/components/ControlGroup.qml`, `content/views/DevelopView.qml`, `CMakeLists.txt`.
- Commit: `52f709c`.

---

## Before/after compare modes (2026-10-12, Phase 40.3)

- Purpose: compare the edited image against the unedited development — full-frame toggle, side-by-side panes, and a draggable split wipe.
- Algorithm: the unedited base texture *is* the pipeline at defaults (every stage is identity at neutral), so no second render chain is needed. The final shader gained `compareMode` (0 off, 1 wipe, 2 side-by-side) and `splitPos`; in side-by-side the currently visible region (`imageRect ∩ canvas`) is fitted into each half (left = before, right = after) and all multipass tone/colour textures are sampled through the remapped canvas position; the wipe shows the base to the left of a divider.
- Pipeline placement: final pass only (`RawViewport.frag`); the underlying develop pipeline is untouched.
- Key constants: 12 px gap between panes; divider clamped to 2%…98%, double-click recentres; wipe position is canvas-relative.
- Files: `src/components/RawViewport.frag`, `content/views/App.qml` (`compareMode`/`splitPos`, `Y`/`Shift+Y`, overlay divider + labels, toolbar), `assets/icons/compare.svg`, `assets/icons/split.svg`, `CMakeLists.txt`.
- Commit: `4e07a63`. Fix note: the first cut re-fitted the whole image at shared zoom, which sampled outside the captured canvas window (vertical stripe artifacts at zoom > 1); the panes now fit the visible region.

---

## Parametric tone curve + display-domain curve stage (2026-10-12, Phase 40.4)

- Purpose: Reference-style parametric tone curve (Highlights/Lights/Darks/Shadows with movable region splits), mutually exclusive with the free-hand point curves; curves now run where they visually belong (display-encoded values).
- Algorithm: parametric LUT built per node: for each region `(a,b,amt)` with `ctr=(a+b)/2`, `half=(b-a)*0.75+0.05`, `win=0.5+0.5*cos(clamp((x-ctr)/half,-1,1)*PI)`, `d += (amt/100)*0.22*win`, then `clamp(x + d*4x(1-x), 0, 1)` and a monotone prefix-max pass. Composition `parametric → master (Luma) → R/G/B` with linear-sampled LUT composition; the luma stage uses the existing min/max reprojection, so the per-channel LUTs stay pure (identity when unused). Parametric and point curves are mutually exclusive via `toneCurveMode` ("manual" default / "parametric"); the inactive set stays stored in the edit stack/sidecar and is not applied.
- Pipeline placement: stage 8 of the final pass, now **after** the linear→sRGB encode; same order on the CPU export and histogram (histogram also bins display-encoded values now).
- Key constants: region amplitude 0.22; split defaults 25/50/75 (ranges 10–70/20–80/30–90); endpoint drag limits `next.x − 0.01` / `prev.x + 0.01`.
- Files: `src/engine/RawEngine.{h,cpp}`, `src/engine/ImageDeveloper.cpp`, `src/components/RawViewport.{h,cpp,frag}`, `content/components/ToneCurve.qml`, `content/views/DevelopView.qml`, `content/components/SettingsSelectionDialog.qml`, `tests/auto/tst_RawEngine.cpp`.
- Commit: `e60731e`.

---

## History panel + process version (2026-10-12, Phase 40.5)

- Purpose: a persistent per-photo edit timeline (Reference-style) with meaningful labels, jump-to-step, a non-destructive Original entry, and per-photo process versioning for future rendering retunes.
- Algorithm: every commit stores `__step` (label) and `__delta` (signed hint) inside the state object; labels come from a key→entity mapping (HSL band/channel, grading region, calibration, parametric curve, …) and deltas from the numeric change of the first changed key (contrast converted to UI units ×200). Legacy steps without metadata get labels/deltas derived by diffing consecutive states when the history is read. The sidecar keeps the full stack plus a trailing `{"__index": N}` marker; the list is capped at `kHistoryLimit = 100`. Reset appends a single "Reset" step and keeps all entries; Clear History keeps only the current state; a virtual "Original" entry (index −1) always sits last and resets non-destructively.
- Pipeline placement: state management only; no rendering effect (processVersion is storage-only until a retune ships).
- Key constants: `kHistoryLimit = 100`, `kCurrentProcessVersion = 1`.
- Files: `src/engine/RawEngine.{h,cpp}`, `src/components/RawViewport.{h,cpp}`, `content/components/HistoryPanel.qml`, `content/views/App.qml`, `assets/icons/history.svg`, `tests/auto/tst_RawEngine.cpp`.
- Commit: `2fbdc2c`.

---

## Lens corrections (lensfun) (2026-10-12, Phase 40.6)

- Purpose: automatic lens corrections (distortion, lateral CA, vignetting) from a bundled lensfun database, with manual Reference-style profile selection.
- Algorithm: `LensFun` parses the DB XML (cameras, lenses, calibration), matches the lens by normalized name similarity (longest common substring ≥ 0.5), interpolates distortion/TCA between bracketing focals and picks nearest focal+aperture for vignetting. Corrections: `poly3`/`poly5`/`ptlens` distortion (`rd/ru`), `linear`/`poly3` TCA channel scales, `pa` vignetting as the inverse response `1/(1+k1r²+k2r⁴+k3r⁶)` (r = 1 at the corner), all in the Hugin normalization (r = 1 at half the short side) with an auto-scale so no correction samples outside the source. Preview runs in the final shader in real time (radial in baked-image space; the original centre maps through the rigid geometry, so radii transfer), export on the developed pixels before geometry.
- Pipeline placement: preview stage 0.25 (per-channel base sampling + vignetting gain); CPU export before the geometry transforms.
- Key constants: name-score threshold 0.5; amounts default 50 (0-100); auto-scale computed per photo.
- Files: `assets/lensfun/`, `src/engine/LensFun.{h,cpp}`, `src/engine/RawEngine.{h,cpp}`, `src/engine/ImageDeveloper.cpp`, `src/managers/ExportManager.cpp`, `src/components/RawViewport.{h,cpp,frag}`, `content/components/LensPanel.qml`, `content/views/App.qml`, `tests/auto/tst_RawEngine.cpp`.
- Commit: `9f1df25`.

---

## HDR merge (2026-10-13, Phase 40.7)

- Purpose: merge bracketed exposures into one linear DNG with recovered highlights and clean shadows, with alignment and optional deghosting.
- Algorithm: frames decode to 16-bit linear sRGB via LibRaw/ImageDecoder (RGB order, camera→sRGB through `rgb_cam`; JPEG/TIFF brackets use the shared decode path). Debevec-style radiance merge: `merged = Σ w_i·v_i·gain_i / Σ w_i` with `w_i = (1/gain_i)·(1 − smoothstep(0.80·clip, 0.96·clip, max(v_i)))`, a weight floor on the longest exposure and the middle frame as the all-clipped fallback. Gains: EXIF `t·ISO/N²` between adjacent-brightness frames validated against the median log-ratio of well-exposed pixels (measured gains when EXIF is absent). Alignment: SIFT + `estimateAffinePartial2D` RANSAC on a ≤1200 px gamma-encoded luma image, rejected when corners move >12 % of the diagonal. Deghost: a first no-mask pass predicts the fusion; per-frame log-ratio masks (thresholds 1.0/0.6/0.35 for Low/Medium/High, computed at ≤1024 px) are dilated + Gaussian-feathered (radius 2/3/5) and stretched to full resolution.
- Output: linear DNG through the panorama writer — ColorMatrix1 = sRGB→XYZ D65, illuminant 21, AsShotNeutral from the reference frame, peak-normalised 16-bit U16 with a BaselineExposure tag — written to a `.part` file and atomically renamed; 256 px thumbnail stored uncompressed (libtiff's TIFF-JPEG keeps DQT/DHT in the JPEGTables tag that LibRaw/Qt never merge back).
- Pipeline placement: a tool before the develop pipeline; the merged DNG enters the library as a normal RAW file (no develop-stage change).
- Key constants: clip 0.99; weight window 0.80–0.96·clip; align work edge 1200 px; deghost work edge 1024 px, dilate/feather radii 2/3/5; plausibility gate 12 % diagonal; preview render 1024 px; thumbnail 256 px.
- Files: `src/engine/HdrMerge.{h,cpp}`, `src/engine/HdrMergeMath.h`, `content/components/HdrDialog.qml`, `src/engine/Panorama.cpp` (shared writer + thumbnail fix), `content/views/App.qml`, `content/views/LibraryView.qml`, `content/components/PhotoContextMenu.qml`, `src/main.cpp`, `tests/auto/tst_RawEngine.cpp`.
- Commit: `d538d7f`. Follow-up fixes along the way: merge crash (reference deghost mask never resized to full resolution), RGB order + ColorMatrix convention, atomic `.part` writes (auto-scan picked up half-written files), uncompressed DNG thumbnails (panorama writer too), JPEG/TIFF bracket support, dialog preview + window-level busy pill, filmstrip wheel bounds after auto-refresh.

---

## Camera look from the embedded camera JPEG (2026-10-13, Phase 40.8)

- Purpose: an optional per-photo tone curve fitted from the camera's own JPEG, so the classic sliders can start from a rendering close to the camera's look (opt-in: per-photo Camera Look → Amount 0–100, default 0).
- Algorithm: the raw is decoded with the render's exact LibRaw parameters at half size and paired with the embedded camera JPEG (`unpack_thumb`/`dcraw_make_mem_thumb`, same orientation mapping as the filmstrip); fixed 192 px proxies, 2 % aspect gate, midtone filters (scene 0.001–1.5, JPEG 0.004–0.98, luma 0.015–0.85). `fitCameraToneCurve` builds a 32-knot monotone curve by quantile matching (median of the i-th 1/32 of the sorted scene luminances against the sorted JPEG luminances) and enforces submission gates: ties-aware rank correlation ≥ 0.5 and a ≥ 30 % cut of the held-out error vs the current rendering, in linear and gamma-encoded values. Above the last fitted knot the curve runs straight to display white at scene white (highlight protection — divergence from the reference's exponential shoulder, which crushed highlight detail and removed slider headroom). Application blends the curve with the current rendering by the amount and composes it into the display-encoded tone LUT as a pre-curve on luminance (`decode → curve → encode`), so the existing GPU LUT stage, CPU export and histogram all agree without shader changes; skipped for the AgX profile.
- Pipeline placement: inside the existing tone-curve LUT stage (luminance plane only), before the user curves; the fit itself is a tool before the pipeline, cached per photo in `.PhotonData/cache/looks/<file>.json` (`kCameraLookVersion`) and run lazily on the first Amount raise.
- Key constants: proxy 192 px; 32 knots; gates 0.5 / 0.7; amount default 0 (opt-in), range 0–100; look version 1.
- Files: `src/engine/CameraLook.{h,cpp}`, `src/engine/CameraLookMath.h`, `src/engine/RawEngine.{h,cpp}`, `src/engine/ImageDeveloper.cpp`, `src/managers/ExportManager.cpp`, `src/components/RawViewport.{h,cpp}`, `content/views/DevelopView.qml`, `content/components/SettingsSelectionDialog.qml`, `tests/auto/tst_RawEngine.cpp`.
- Commit: `8531c59`. Scope note: the chroma curve and colour fitting (per-photo matrix, per-model hue/sat tables, pooled profile store) are deferred to Future work — the tone curve was the dominant ingredient of the look.

---

## RAW Kelvin white balance (2026-10-28, post-40.8)

- Purpose: a real colour-temperature slider for RAW photos (2000–50000 K on a logarithmic track — 5500 K ≈ 31 %, 10000 K at the middle — blue→amber Planckian track) while JPEG/TIFF keep the relative temperature slider; the value is stored per photo in the edit stack.
- Algorithm: blackbody (Planckian locus, Kang et al.) → linear sRGB, normalized to green; the applied gains are the target temperature's gains relative to the **5500 K neutral anchor** (the as-shot rendering), green = 1. LibRaw's camera matrices are already white-balanced, so the as-shot Kelvin is not recoverable — 5500 K is the fixed anchor, and slider values are true Planckian corrections around it. The tint slider stays relative on top.
- Pipeline placement: white-balance stage — final shader (`wbGain` vec3) and the Photon001 log pass (so the tone-range stats see the same balance), CPU export (`ImageDeveloper`, gains injected by `ExportManager`) and the histogram. Legacy relative temperature values migrate on load (±100 ≈ ±3000 K) and RAW rendering ignores the relative value.
- Key constants: range 2000–50000 K (`kMinKelvin`/`kMaxKelvin`; Kang et al. high-temperature branch extrapolated above 25000 K, converging to the locus limit); neutral 5500 K; migration ±100 → ±3000 K.
- Files: `src/engine/WhiteBalance.h`, `src/engine/RawEngine.{h,cpp}`, `src/components/RawViewport.{h,cpp}`, `src/components/RawViewport.frag`, `src/components/Photon001Log.frag`, `src/engine/ImageDeveloper.cpp`, `src/managers/ExportManager.cpp`, `content/views/App.qml`, `content/views/DevelopView.qml`, `content/components/SliderRamps.qml`, `content/components/SettingsSelectionDialog.qml`, `tests/auto/tst_RawEngine.cpp`.
- Commit: `7bc48f4`.

---

## Editable slider values (2026-10-28, post-40.8)

- Purpose: click any slider's numeric readout to type a value directly; Enter or clicking outside commits, Escape cancels.
- Algorithm: `EditableValueLabel` (Text + a themed Popup with a TextField, accent border while active) right-aligned to the number so it never overflows the panel card; typed values are clamped to the slider range, snapped to `stepSize` and rounded to the displayed precision before emitting. The host applies them through the slider's `moved`/`released` path, so edits, history and presets behave exactly like dragging.
- Pipeline placement: UI only.
- Files: `content/components/EditableValueLabel.qml`, `ControlGroup.qml`, `CropPanel.qml`, `ExportPanel.qml`, `content/views/App.qml`, `CMakeLists.txt`.
- Commit: `7bc48f4`.

---

## Export parity with the preview (2026-11-15, post-40.8)

- Purpose: exports looked clearly different from the preview. Export now runs the same stages, in the same order and space, as the GPU preview.
- Fixes:
  - **Scene white:** export read `sceneWhite` from the edit stack, which never contained it, so it always used 1.0; the preview uses the measured 97th-percentile linear luma. Export now measures it the same way (`photon::computeSceneWhite`, shared with `RawEngine`), which changes the exposure highlight knee and every Photon001 tone range (Highlights/Shadows/Whites/Blacks/Clarity).
  - **GPU-only effects:** Sharpness (Scharr edge mask, feather, focus gate), Structure, Dehaze, Centrè, Film grain and Vignette are now ported 1:1 to `ImageDeveloper` (same constants as `RawViewport.frag`).
  - **Order and frame:** denoise (pre-edit), lens corrections and geometry now run before the tone/colour pipeline, as in the baked preview, so Centrè/Vignette/Grain sit relative to the cropped frame. Classic denoise previously ran on the finished 8-bit image.
  - **Lens vignetting:** the gain is applied in linear light (it was multiplied into display-encoded values, over-correcting the corners).
  - **Live NLM:** the shader's NLM stand-in no longer runs with denoise switched off, nor stacks on top of the finished BM3D result (`liveDenoiseAmount`).
  - **Grain coordinates:** image-relative (long edge = 2000 units) in both paths, so grain no longer changes with zoom or output size.
- Known remaining difference: the preview's texel-sized radii follow the displayed texture (half size at fit zoom); export matches the 100 % view.
- Files: `src/engine/ImageDeveloper.cpp`, `src/engine/SceneWhite.h`, `src/engine/RawEngine.cpp`, `src/engine/LensFun.cpp`, `src/components/RawViewport.{h,cpp,frag}`, `content/views/App.qml`, `tests/auto/tst_RawEngine.cpp`.

---

## AI denoise — RawNIND via ncnn (2026-11-15, post-40.8)

- Purpose: learned denoising of real sensor noise. **Settings ▸ Denoise ▸ Engine** picks AI (default) or Classic for every photo; Classic is used automatically for photos AI cannot handle. Detail ▸ Denoise keeps three controls: Denoise on/off, **Noise Reduction** (luma) and **Color** (chroma).
- Model: RawNIND UtNet2, Bayer variant (Brummer & De Vleeschouwer, arXiv:2501.08924), GPL-3.0 weights as published by darktable-ai (`model_bayer.onnx`, SHA-256 `da27509d…`). It is a 5-level U-Net (32→512 channels, LeakyReLU 0.2, ~7.8 M parameters, ~97 GFLOP per 512-cell tile). Input: 4 planes (R, G1, G2, B) of 512×512 cells, black-subtracted, normalised to the white level, not white-balanced. Output: camera RGB, 1024×1024 (joint denoise + demosaic), scaled ~1e6 relative to the input.
- Runtime: ncnn 20261020 (BSD-3), built from pinned source with Vulkan. The model is converted at configure time with pnnx (`cmake/AiDenoiseModel.cmake`; download and conversion pinned by SHA-256, fp16 weights) and bundled in `bin/models` (not stored in git). GPU fp16 *storage* overflows on the 1e6 output, so all blobs stay fp32. The device is chosen once per session: the best Vulkan GPU (discrete first) is kept only if a synthetic check tile matches the CPU (relative error < 1e-3) and runs faster. Override with `PHOTON_AI_DENOISE_DEVICE=cpu|gpu`; model folder override `PHOTON_AI_MODEL_DIR`.
- Algorithm (once per photo, worker thread):
  1. LibRaw unpack. Supported: standard Bayer (`filters ≥ 1000`, 3 colours, square pixels, not Fuji-rotated). Everything else (X-Trans, Foveon, bitmaps, linear DNGs) falls back to Classic.
  2. Normalised mosaic `(raw − black[c] − cblack pattern) / (maximum − black)`, cropped to an RGGB phase; cells ≥ 0.98 are marked clipped.
  3. Tiles of 512 cells with 64-cell overlap (cell-wise mirror padding keeps the CFA phase). Each tile's channel means are matched back to the input (gain clamped to 1e6 ± 15 %), then tiles are blended with smoothstep partition-of-unity weights.
  4. LibRaw `dcraw_process()` of the same file gives the plain linear image. A 3×3 least-squares fit maps the model's camera RGB onto LibRaw's linear output (white balance + colour matrix + scale in one step, on unclipped samples; analytic `rgb_cam × pre_mul` fallback).
  5. The fitted linear RGB is written back into LibRaw's buffer (clipped areas keep LibRaw's own values), then `dcraw_make_mem_image()` applies LibRaw's own output curve and orientation. The product is therefore pixel-aligned with, and in the same space as, the plain develop source.
  6. Cached as `.PhotonData/denoise/<file>.ai-<key>.pdn` (lossless 16-bit samples since 2026-11-16, LOCO-I/MED predictor, byte-shuffled deflate strips of 64 rows; the key includes the develop decode version).
- Colour pass (after AI): the AI result gets Classic's chroma chain once per photo at full strength (`Denoiser::denoiseChroma`): chroma BM3D on Cb/Cr at 1/4 resolution (block matching guided by luma, σ = 2 × the chroma noise measured on those planes since 2026-11-16, at the RAW base exposure; stride 8, two passes), bilinear-upsampled to 1/2, multi-scale guided filter at 1/2 guided by the clean luma (radius 4, strength 100), upsampled to full size, luma untouched. Cached as `.aic-<key>.pdn`. CPU box filters are parallel. ~11 s per 24 MP.
- Use: `Y = lerp(Yplain, Yai, NR)`, `C = lerp(lerp(Cplain, Cai, NR), Ccolor, Color)` in a (Y, B−Y, R−Y) basis (`blendDenoised`), applied to the develop source before every stage, so preview, histogram, geometry bake, library previews (cache only) and export (computes if missing) all agree. Moving either slider re-blends and never re-runs anything. Edit stack keys: `denoiseAmount`, `denoiseColor` (older edits migrate from `denoiseChromaAmount`). A legacy per-photo `denoiseMode` key is ignored.
- Classic fallback: Noise Reduction drives the BM3D luma strength, and Color drives both chroma stages (`chromaBm3d` and `chromaDenoise`). Search window, group size and chroma radius keep their stored or default values and are no longer shown.
- Device: Settings ▸ Denoise ▸ AI denoise device = Auto (GPU only if it matches the CPU on a check tile and is faster), CPU, or a GPU by name; it applies from the next tile (`photon::ai::setDevicePreference`). A GPU initialisation that crashes leaves `ai-denoise-gpu-init.marker` in the app data folder, so the next session uses the CPU; choosing a device in Settings clears it.
- Measured (i7-9750H + GTX 1650, 24 MP Sony ARW): 4.6 s per photo on the GPU (89 ms per tile), about 20 s on the CPU (540 ms per tile); cache reload 0.2 s; cache size ~45 MB (12-bit; 62.6 MB in 16-bit since 2026-11-16); channel means within 0.5 % of LibRaw's plain render.
- Files: `src/engine/AiDenoiser.{h,cpp}`, `src/engine/RawEngine.{h,cpp}`, `src/components/RawViewport.{h,cpp}`, `src/managers/ExportManager.cpp`, `src/managers/PreviewManager.cpp`, `src/main.cpp`, `content/views/DevelopView.qml`, `content/components/MetadataPanel.qml`, `content/components/SettingsSelectionDialog.qml`, `cmake/Ncnn.cmake`, `cmake/AiDenoiseModel.cmake`, `cmake/rawnind/*`, `CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/auto/tst_RawEngine.cpp`.

---

## Edit-stack reads in export, previews and batch edits (2026-11-15, post-40.8)

- Purpose: since the History panel (Phase 40.5), sidecars end with a `{"__index": i}` marker. Export, library previews, copy/paste settings and batch rotate/flip read or overwrote `arr.last()`, which is that marker. As a result exports rendered photos with **no edits**, and batch edits on photos with history could replace the marker with a partial state.
- Fix: `src/managers/EditStack.h` (`currentState`, `currentSettings`, `replaceCurrentState`) mirrors `RawEngine::loadEdits`; every reader and writer uses it. Batch edits now replace the current state in place and keep the history and the marker (and its legacy rating).
- Files: `src/managers/EditStack.h`, `ExportManager.cpp`, `PreviewManager.cpp`, `AppStateManager.cpp`, `tests/auto/tst_RawEngine.cpp`.

---

## Light sliders: continuous, monotone ranges (2026-11-15)

- Purpose: Exposure, Contrast, Highlights, Shadows, Whites, Blacks and Clarity were discontinuous, non-monotone or coupled. The positive-EV knee jumped at 0; a `sign(shadows)` pin made Blacks jump; an `(h+s)/max(|h|,|s|)` offset coupled Highlights and Shadows; Contrast pivoted at 0.5 linear and clamped values above 1; Clarity switched hard at mid-grey; and the GPU log/delta passes used `2^EV` instead of the tapered gain. All paths now share `src/engine/ToneMath.h`; the GLSL mirrors it line by line.
- Exposure: gain `2^(0.85·EV)` (positive) / `2^EV`. Positive EV saturates within the headroom to white: `out = L + (1−L)·φ(q)`, `q = L(g−1)/(1−L)`, `φ = q/(1+q^p)^(1/p)` with `p = 1` up to +1 EV, rising to 2 at +3 EV. It is the identity at 0 EV, monotone in EV and in luminance, and white stays white.
- Contrast: `out = L·2^(c·0.45·s·e^(−(s/2.5)²/2))`, `s = log2(L/0.18)`, `c = (contrast−1)·2`. Monotone (slope ≥ 0.55) and symmetric about mid-grey.
- Tone ranges: **superseded 2026-11-16** by display-referred zones, local tone mapping, the white anchor and the lift roll-off (see "Tone sliders fitted to Reference" below). The first version placed the bands relative to `log2(0.18·sceneWhite)` and compressed lifts above scene white with a shoulder that jumped at slider 0.
- Safety: `bandSafetyScale()` (computed once per render; a GPU uniform) scales the band shifts so their combined slope stays ≤ 0.9, so no slider combination inverts tones.
- Lift cap near black: `1 + 9·smoothstep(0, 0.002, L)` since the Reference fit (was 0.08, then 0.02).
- Exposure and Contrast on the step-wedge test (`testLightSlidersSmoothMonotoneAndRanged`): Contrast pivots at 18 % linear, ±0.7 stops; no jumps, monotone, no inversion, including opposite-band combinations and +2 EV.
- Contrast is an integer slider (`stepSize: 1`, engine value `1 + round(v)/200`).
- Files: `src/engine/ToneMath.h`, `ImageDeveloper.cpp`, `RawEngine.cpp`, `src/components/RawViewport.{h,cpp,frag}`, `Photon001Log.frag`, `Photon001Delta.frag`, `content/views/App.qml`, `tests/auto/tst_RawEngine.cpp`.

## Tone sliders fitted to Reference + local tone mapping (2026-11-16)

- Purpose: make Highlights, Shadows, Whites and Blacks behave like Reference, the editor Photon is matched against. The earlier hand-tuned versions washed out whites, flattened midtones, posterized, clipped whites at the first step and placed their zones differently in every photo.
- Method: Reference was driven over adb in an Android emulator. Each slider was exported at −100, −50, −25, +25, +50 and +100 on three photos (`testphoton/_DSC7870`, `_DSC9064`, `_DSC9111`; 16-bit TIFF, 2048 px, sRGB).
  - The response is the mean shift in stops versus the photo's own base, binned by displayed brightness (`testphoton/reference/reference_tables.csv`, local only).
  - Each slider's parameters were fitted by Nelder–Mead through our CPU export at 768 px, minimising the pixel-share-weighted squared error over photos × values × bins (stops clamped to ±6).
  - Whites was refined from the tables (per-pixel model).
- Zones (`src/engine/ToneMath.h`): `x = log2(L / 0.18)` of the exposed, rendered Rec.709 luminance (display white is x = 2.47).

  | Slider | Shape | Gain at −100 / +100 | Reads |
  |---|---|---|---|
  | Shadows | bump at −5.44, −3.16 / +6.0: strongest ~3 % display, fading out by ~55 % | 1.89 / 2.19 stops | mask |
  | Highlights | bump at 0.83 (~57 %), −5.0 / +4.0: from ~25 % up to white | 0.99 / 1.03 stops | mask |
  | Whites | +: ramp from −6.96 over 5.82 (full at ~32 %), amount `2.65·v^2.62`; −: `0.553·v·t²`, t from −4.88 to display white | −0.55 at white / up to +2.65 | pixel |
  | Blacks | levels on the display-encoded luminance e: − `e' = max(e − bp, 0)/(1 − bp)`, `bp = 0.20·|v|^1.14`; + `e' = e + o(1 − e)`, `o = 0.064·v^1.02` | crushes to black / lifts the output black | pixel |

  Reference is asymmetric, hence the separate −/+ gains. Its Highlights is broad with a fixed centre: a centre placed from the scene white fitted no better, so `highlightsCenter()` returns the constant and the scene white no longer affects the render. Its Whites accelerates on + and keeps growing up to white on −. Its Blacks is a black point (−) and an output-black lift (+), which match its tables far better than a band (fit error 9.0 → 2.5).
- Per pixel:
  - **Lift roll-off:** every positive shift R (Highlights, Shadows, +Whites, Clarity) becomes `log2(S(2^R·S⁻¹(m)) / m)`, with `S(g) = g/(1 + g⁴)^¼` and `m` the brightest channel (the log pass's `.z`). Identity at R = 0, monotone, never reaches white for m < 1. +Whites joined the roll-off (it used to multiply past white and blow out).
  - **No white anchor:** Reference darkens near-white tones with their region. At `_DSC9064`'s tail tip it gives −0.81 stop grading to −1.4 in the fur around it. A per-pixel anchor left the clipped tip as a hard-edged white blob.
  - **Blacks is applied to the result of the other shifts** (a monotone map of a monotone map), so combinations can't invert tones.
  - Darkening fades near the flare floor (closed form). The lift cap near black is `1 + 9·smoothstep(0, 0.002, L)` (was 0.02), because Reference lifts deep shadows by 2–3 stops. Clarity and the Shadows detail fade out below ~2 % display.
- **+Shadows keeps local contrast:** in the regions it lifts it adds `0.3 · shadows · w_S · detail` (the Clarity detail, two Laplacian levels of the log luminance).
- Safety: `bandSafetyScale()` adds the worst slope of the regional bands (mask) and the pixel bands (Whites), keeping the total ≤ 0.9, so there's no tone inversion. −Shadows bakes in the slope limit the fit had reached (2.05 → 1.89), so a single slider never engages the scale, which would couple the other sliders to it.
- **Export = preview:**
  - The CPU tone stage reads the pixel after white balance and exposure but before the stage-0.5 effects (`photon001_wb_exposure_cpp`), exactly like the GPU log pass.
  - Its Clarity/Shadows detail is the working log luminance of that colour, blurred in log with the GPU taps (`photon001_blur_log_cpp`: σ 1 / 3.5 px). Before, linear-RGB blurs biased the detail dark.
  - The preview's eight blur passes step in image pixels at any zoom (`rawViewport.blurUnitSize = viewportSize · sourceSize / imageRect.size`). Before, their radius shrank when zooming in.
  - The live histogram still estimates Clarity detail from linear blurs.
- Tone mask (`src/engine/ToneMask.{h,cpp}`): fast guided filter (He & Sun) on log2 luminance.
  1. Grid: the white-balanced, unexposed Rec.709 luminance of the develop source (denoised, lens-corrected, cropped), log-averaged into a grid with a 512-cell long edge.
  2. Self-guided filter on the grid: box radius `r = 0.02 · long edge` (10 cells). The coefficient is `a = v²/(v² + ε²)` with `ε = 0.7 stops²` instead of the plain `v/(v + ε)`. That's a sharper edge/texture split: ±0.7-stop variations (fabric folds, shading) stay in the region (a < 0.3), while edges of 2+ stops are followed (a > 0.6). Then `b = mean·(1 − a)`, both box-averaged.
  3. Per cell it stores `a`, the local mean `μ = b̄/(1 − ā)` and the grid value `g`.
  4. Per pixel (bilinear): `mask = a·(E(g) + shrink(I − E(g))) + (1 − a)·E(μ)`, where `I` is the exposed pixel's log luminance and `E` the exposure map. `shrink(d) = d − T·tanh(d/T)`, `T = 0.5 stop`, drops sub-cell texture but passes hard edges, and `shrink′ < 1`.
  5. GPU texture: `(3·w) × h` RGBA8888, planes `a | μ | g` as 16-bit values in R/G (`μ, g = −16 + 20·t`), filtered bilinearly by hand in `Photon001Delta.frag`. A 1 × 1 texture is the identity.
- Pipeline placement: GPU — `RawEngine::updateToneMask` (worker thread, 80 ms debounce, rerun on source pixels / WB / geometry bake) → `ToneMaskProvider` (`image://tonemask/<version>`) → `toneMaskImage` → delta pass (binding 4, with `imageRect`/`viewportSize`/`maskRoi`). CPU export — computed once after the blur precompute (only when a tone slider ≠ 0). Histogram — cached per processed image and WB. The final pass applies the delta without a shoulder (`apply_photon001_delta_stops`).
- 16-bit preview: `RawViewport` uploads the 16-bit source as `RGBA16F`, and the four `ShaderEffectSource` captures of the viewport use `RGBA16F`, so the preview no longer bands at slider extremes.
- Validation:
  - `testToneSlidersMatchReference` renders the three photos and fails if a slider's error against the Reference tables exceeds its fitted value by more than 25 % (Highlights 1.0, Shadows 3.14, Whites 2.76, Blacks 2.48). It skips when `testphoton` is absent (CI).
  - `testLightSlidersSmoothMonotoneAndRanged`: zones of the fitted model on the step wedge, plus no jumps (a step 3× both its neighbours), monotonicity and no inversion, including opposite-slider combinations and +2 EV.
  - `testToneBandsLocalNoHaloKeepDetail`: no halo at a hard 5.3-stop edge. −Blacks crushes and Whites compresses by design, so their detail isn't checked.
  - `testToneMaskEncoding`: GPU encoding vs CPU planes, identity, shrinkage monotonicity.
- Key constants: zones above; `kShadowsDetail 0.3`, `kLiftShoulder 4`, `kMaxLiftStops 4`, `kClarityBlackStart −7`, `kClarityBlackSpan 3`; mask `kGridLongEdge 512`, `kGridRadius 0.02`, `kGridEps 0.7`, `kDetailThreshold 0.5`, `kLogMin −16`, `kLogRange 20`.
- Files: `src/engine/ToneMath.h`, `src/engine/ToneMask.{h,cpp}`, `src/components/ToneMaskProvider.h`, `src/components/RawViewport.{h,cpp,frag}`, `src/components/Photon001Log.frag`, `src/components/Photon001Delta.frag`, `src/engine/RawEngine.{h,cpp}`, `src/engine/ImageDeveloper.cpp`, `src/main.cpp`, `content/views/App.qml`, `content/views/DevelopView.qml`, `content/components/ControlGroup.qml`, `tests/auto/tst_RawEngine.cpp`.

---

*Phase 40 features are appended here as they complete.*

## Full-range RAW decode + highlight recovery (2026-11-16)

- Purpose: LibRaw's auto-bright brightened every RAW until 1 % of its pixels clipped, destroying that highlight detail before editing (e.g. `_DSC9064`'s white tail tip, which Reference renders at 86 % with detail). All develop-source decodes now keep the sensor's full range.
- Shared decode (`src/engine/RawDecode.h`, used by RawEngine, ExportManager, PreviewManager, the AI denoise products, CameraLook and the Reference fixture): `photon::raw::configureDevelopDecode()` sets 16-bit output, camera WB, `no_auto_bright = 1` and `highlight = 2` (blend clipped channels).
- Base exposure: `photon::raw::baseExposure()` measures what auto-bright used to add. The brightest 1 % of each channel should reach white: `ev = log2(1 / L99) / 0.85` in exposure-slider units. It is measured on the plain source in every path (before AI denoise), and the pipeline adds it to the slider (`exposure + baseExposure`) through the exposure roll-off, so highlights get a soft shoulder instead of a hard clip. Rendered files (JPEG/TIFF) get 0.
- Shoulder desaturation (`photon::tone::exposureDesaturation`): the more the roll-off compresses a pixel (target vs its plainly gained luminance), the closer its colour moves to neutral: `s = smoothstep((1 − target/luma − 0.05) / 0.45)`, `c' = mix(c, target, s)`. Without it, bright tinted areas kept their tint (the tail tip turned cyan) or clipped their dominant channel. Mirrored in the CPU export, the histogram, `Photon001Log.frag` and `RawViewport.frag`.
- Effect on the test photos (base render): no pixel has all channels clipped any more (`_DSC9064`: 0.36 % → 0). The tail tip is near neutral (#e5ebe8, Reference #cfd7db) and recoverable with −Exposure/−Highlights. Overall brightness is within ~5–10 %.
- Files: `src/engine/RawDecode.h`, `ToneMath.h`, `ImageDeveloper.cpp`, `RawEngine.{h,cpp}`, `AiDenoiser.cpp`, `CameraLook.cpp`, `src/managers/ExportManager.cpp`, `PreviewManager.cpp`, `src/components/RawViewport.h`, `RawViewport.frag`, `Photon001Log.frag`, `content/views/App.qml`, `tests/auto/tst_RawEngine.cpp`.

## Rec.2020 working space (2026-11-16)

- Purpose: colours outside sRGB (saturated flowers, neon, deep skies) were clipped at decode, because LibRaw rendered into sRGB primaries. Now they survive until the output, and an Adobe RGB export keeps the part of them Adobe RGB can hold.
- Storage: RAWs decode into linear Rec.2020 primaries with the sRGB transfer curve (`configureDevelopDecode`: `output_color = 8`, `gamm = {1/2.4, 12.92}`; the old BT.709 curve never matched the pipeline's sRGB decode LUTs). JPEG/TIFF develop sources are converted into the same space by lcms2 (`ImageDecoder::decode(path, true)`, relative colorimetric from the embedded profile, or from sRGB when untagged). Thumbnails still decode to sRGB.
- Maths (`src/engine/ColorSpace.h`, mirrored in `RawViewport.frag` / `Photon001Log.frag`):
  - Luminance uses the Rec.2020 Y weights (0.2627, 0.6780, 0.0593).
  - OKLab is Ottosson's M1 composed with Rec.2020 → sRGB, so hues match sRGB-defined OKLab.
  - The working luminance's ProPhoto matrix is composed from Rec.2020.
  - Calibration, HSL, colour grading and saturation follow automatically; the tone mask and scene white use the Rec.2020 luminance.
  - AgX keeps its sRGB-primary maths: its input is converted and gamut-mapped first, and its output is sRGB.
- Output: at the start of the display-encoded stages (CPU stage 9, GPU before `linear_to_srgb`, the histogram before binning), the working space converts to the output primaries: display sRGB, or sRGB / Adobe RGB on export.
  - The gamut mapping is luminance-preserving: a colour with a negative channel moves towards grey of the same luminance until it reaches 0, so hue is kept and nothing clips to another colour.
  - The display-encoded stages (tone curve, B&W, grain, vignette) then work in the output encoding.
  - This replaces the earlier sRGB → Adobe RGB conversion at the very end of the export.
- "Before" (show original) renders the source with only the RAW base exposure and the output conversion; the camera's embedded preview is still shown as-is.
- Shortcut: the denoisers keep Rec.709 weights for their internal luma/chroma split (documented in code).
- Validation: `testColorSpaceRec2020` (matrix round trips, luminance agreement, OKLab neutral white, gamut mapping keeps luminance and hue; Adobe RGB keeps more of a Rec.2020 green than sRGB). Colour tests build their patches from intended sRGB colours via `srgb16ToWorking16`. The Reference fit holds (Highlights 0.95, Shadows 2.92, Whites 2.38, Blacks 2.51).
- Files: `src/engine/ColorSpace.h`, `RawDecode.h`, `ImageDecoder.{h,cpp}`, `ImageDeveloper.cpp`, `RawEngine.cpp`, `Calibration.h`, `SceneWhite.h`, `ToneMask.cpp`, `CameraLook.cpp`, `src/components/RawViewport.frag`, `Photon001Log.frag`, `content/views/App.qml`, `src/managers/ExportManager.cpp`, `PreviewManager.cpp`, `tests/auto/tst_RawEngine.cpp`.

## Clarity matched to Reference (2026-11-16)

- Purpose: our Clarity boosted 1–3.5 px detail (about 0.06 % of the long edge). Reference's works at a much larger scale and differently per tone.
- Measurement (Reference exports of three photos, `testphoton/reference`): per-pixel regression of Reference's Clarity shift on `log L − G_R(log L)`.
  - The correlation peaks at R ≈ 16–40 px at 2048 px (1–2 % of the long edge), r ≈ 0.5–0.7.
  - +100 gives about 0.6–1.5× detail in shadows and midtones, ~0 above ~65 %.
  - −100 gives ~0 below 15 %, then about −0.3 to −0.65× in midtones and highlights.
  - A local-Laplacian-style remap fits only slightly better. The remaining effect is photo-adaptive (image-scale compression on one photo, expansion on another), so it isn't modelled.
- Model (`ToneMath.h`, mirrored in `Photon001Delta.frag`): `detail = clamp(pixelLog − mask, ±2.5)`, the pixel against the edge-aware tone mask (whose scale is 2 % of the long edge), so flat areas and hard edges stay untouched.
  - **+Clarity:** `1.0 · (1 − smoothstep((x − 0.3)/1.2))`, full up to ~48 %, gone by ~73 %.
  - **−Clarity:** `0.3 · smoothstep((x + 4.5)/4.5)`, from ~10 % to full at mid-grey.
  - It still fades out in the deepest shadows, and goes through the lift roll-off. The tone mask is now computed when Clarity is used, too.
- Validation:
  - **Spatial, against Reference:** correlation 0.36–0.48; regression gain Reference/ours 0.68–1.06 (+100) and 0.83–1.25 (−100). Adding the old fine-scale detail on top made the correlation worse, so it was dropped.
  - **Binned fixture:** `testToneSlidersMatchReference` guards the per-tone means (error 2.43, was 2.53).
- Files: `src/engine/ToneMath.h`, `src/components/Photon001Delta.frag`, `src/engine/ImageDeveloper.cpp`, `src/engine/RawEngine.cpp`, `tests/auto/tst_RawEngine.cpp`.

## Denoise after the full-range / Rec.2020 decode (2026-11-16)

- Purpose: after the decode changes, AI denoise brightened and saturated photos, AI + Color even more so, and Classic flattened detail into 8×8 blocks.
- **AI: stale cache.** Products were keyed on model + file only, so products from the old auto-bright sRGB decode were blended into the new darker Rec.2020 source.
  - `photon::raw::kDevelopDecodeVersion` (RawDecode.h, now 2) is part of the AI model fingerprint (`-v<algorithm>-d<decode>`).
  - The camera-look cache stores it too (`"decode"`), so caches of decode-derived data are rebuilt whenever the decode changes.
  - With a fresh product the AI result matches the plain image: mean RGB 55.6/64.3/83.0 against 55.4/64.2/83.1, and chroma goes down, not up.
- **AI cache precision:** samples are now stored losslessly in 16 bit (`kCacheVersion` 4). The source is up to ~5 EV darker than before, so 12 bits posterised lifted shadows. Cost: 62.6 MB per 24 MP product, against ~45 MB before.
- **Classic: noise-adaptive BM3D.** σ was `0.8 × amount` on the 0..255 scale (σ = 40 at amount 50), with λ up to 4.5 and patch-match tolerances up to 23 000 per-pixel MSE. That is far above real photo noise, so real detail was averaged into blocks. This was already the case before the decode changes (checked by rendering the old decode with the same denoiser).
  - `Denoiser::estimateNoiseSigma`: Donoho's MAD on the finest Haar diagonal band, `median(|a − b − c + d| / 2) / 0.6745`, per image, for luma and (averaged) Cb/Cr. The sRGB curve keeps shot noise roughly level-independent, so one value describes the image.
  - `sigmaForAmount`: `σ = measured × amount / 50`, so 50 removes the measured noise and 100 twice it. Same for Color on the chroma noise. The AI colour pass uses strength 1 = 2 × the chroma noise of its 1/4 planes.
  - `Bm3dParams::forSigma`: reference constants (Lebrun, IPOL 2012): λ = 2.7, match tolerances 2500 / 400 (5000 / 3500 at σ ≥ 35).
- **Denoise domain:** every pass works on `255 · encodeSrgb(decodeSrgb(v) · g)`, unclipped, with `g = exposureGain(baseExposure)`, the brightness its filters were tuned for. It returns to the 16-bit source encoding afterwards. Callers pass `DenoiseParams::exposureGain` (export `obj["baseExposure"]`, preview `m_baseExposure`, AI colour pass measured on the product). `Denoiser::searchLuma` gives GpuSearcher the same luma.
- **Y'CbCr of the working space:** the denoisers and `blendDenoised` use the Rec.2020 luma weights (BT.2020 non-constant-luminance Y'CbCr) instead of BT.601 / Rec.709.
- **Camera look everywhere:** `cameralook::applyToSettings` (load, or fit and save when missing, stale or purged) is used by export and, newly, by library previews, which previously ignored the look.
- **Settings ▸ Maintenance ▸ Clear Cache** (`AppStateManager::clearCache`): deletes `.PhotonData/cache` (thumbnails, previews, camera looks) and `.PhotonData/denoise` (AI products), never edits or ratings. It reports the space freed in a toast.
- UI: the Camera Look section moved above Light.
- Validation:
  - `testDenoiseNoiseAdaptive`: σ = 6 is estimated as 6.05; at amount 50 the residual is 1.2 RMS and a 60-level edge stays at 60.
  - `testDenoiseAtBaseExposure`: the same scene stored 4 EV darker gives the same result with its gain.
  - `testClearCacheKeepsUserData`.
  - The cache round trip is lossless.
  - Visual: 1:1 crops of 9111 at 0/25/50/100 show progressive noise removal with edges kept and no blocks.
- Files: `src/engine/Denoiser.{h,cpp}`, `DenoiseChroma.h`, `AiDenoiser.{h,cpp}`, `RawDecode.h`, `ColorSpace.h`, `CameraLook.{h,cpp}`, `ImageDeveloper.cpp`, `RawEngine.cpp`, `src/managers/{AppStateManager,ExportManager,PreviewManager}`, `content/views/{DevelopView,SettingView,App}.qml`, tests.

## AI denoise for non-Bayer RAWs: RawNIND linear model (2026-11-17)

- Purpose: AI denoise covered only standard Bayer sensors, so Fujifilm X-Trans, Foveon and linear DNGs fell back to Classic. The darktable-ai archive we already download (`rawdenoise-nind.dtmodel`, pinned) also contains `model_linear.onnx`. Its config says it is for "X-Trans, Foveon, or any already-demosaicked pipeline", with input `lin_rec2020`, which is our working space.
- Model: same UtNet2 architecture and training data. Input is 3 planes of demosaicked linear Rec.2020, output is 3 planes at the same resolution (a 1×1 conv at the end, no 2× upsampling).
  - Converted by `cmake/AiDenoiseModel.cmake` alongside the Bayer model: `pnnx … inputshape=[1,3,512,512]`.
  - Pinned hashes: ONNX `df957efa…`, param `9686a7ce…`, bin `ebbbedbd…`.
  - Staged as `rawnind_linear.ncnn.{param,bin}`; the AppImage requires both models.
- Output scale: about **−3.1 × 10⁹ × input**. Negative, with per-channel values from −3.0 to −3.4 × 10⁹ on flat noisy fields; one strongly saturated field reached −2.3 × 10⁹ on its weak channel.
  - The per-tile mean match (`matchedGain`, shared with the Bayer runner) now works relative to a signed nominal: tolerance ±30 % for Linear, ±15 % for Bayer.
  - A model of the wrong sign keeps the nominal gain, so a bad result is visibly wrong rather than silently rescaled.
- Routing (`modelForRaw`):
  - A standard Bayer layout uses the Bayer model when it is present.
  - Every other RAW LibRaw can develop uses the Linear model.
  - JPEG/TIFF stay on Classic: their noise has been through the camera's NR, sharpening, tone curve and compression, so it is outside what either model was trained on.
  - The chosen model keys the cache: each model has its own fingerprint, so existing Bayer products stay valid.
- Linear path (`computeLinear`):
  1. The develop source (LibRaw's demosaic with `configureDevelopDecode`) is decoded to linear float.
  2. `denoiseLinear` runs it in 512-pixel tiles with 64-pixel feathered overlap and mirrored edges.
  3. Clipped pixels (a channel ≥ 0.98, dilated by 2 px) keep the plain values.
  4. Negatives are gamut-mapped towards grey (luminance kept), then the result is encoded to the 16-bit working space.
  - The product keeps the plain image's colours exactly.
  - A float camera-RGB input, unclipped, was measured and dropped: it made no difference, because LibRaw already clips each channel at the black level before demosaicking. In extreme noise (ISO 6400 shadows) the Bayer model is a little more accurate there because it reads the raw mosaic.
- Engine: models load independently; a build or folder with only one model works for the photos that model covers. Each GPU net is checked against the CPU on its own synthetic tile, and the log reports the measured output scale. Device reported per model.
- Status text is short so it fits the panel line: `AI · Bayer · GPU`, `AI · Linear · CPU`, `AI: RAW only · Classic`, `No AI model · Classic`, `AI failed · Classic`. Reasons go to the log.
- Measured:
  - `DSCF7929.RAF` (X-Trans, 4934×3296): 26 s on a GTX 1650 including the colour pass, mean within 0.02 levels.
  - `_DSC9064` (ISO 6400) through the linear model: flat-area noise removed like the Bayer model, slightly greyer in the deepest shadows (see above).
- Tests: `testAiDenoiseLinearMock` checks the signed gain, seams, abort and failure paths. `testAiDenoiseLinearIntegration` runs the RAF through the engine: Linear model chosen, the ARW gets Bayer, roughness drops, mean is kept, the status fits, the product is cached.
- Files: `cmake/AiDenoiseModel.cmake`, `cmake/rawnind/NOTICE.md`, `build_internal.sh`, `src/engine/AiDenoiser.{h,cpp}`, `src/engine/RawEngine.cpp`, `tests/auto/tst_RawEngine.cpp`.

## Edit video (2026-11-18)

- Purpose: a short shareable clip of a photo's edit.
  - It starts on the unedited photo, then applies the chosen Develop groups one at a time in panel order, each fading in under a label with the group's name.
  - The groups left unchecked are applied together as **Tweaks** at the end.
  - It closes with: back to the original, then a slow before/after slider across the photo. The line rests on the right, sweeps back to the left (the original) at twice the speed, waits a second, sweeps to the right again (the finished edit) at twice the speed, fades out, and the edit holds.
- UI:
  - With exactly one photo selected, Export ▸ Format ▸ **Edit video (MP4)** (listed only when the build can encode) ▸ Start Export opens `EditVideoDialog.qml`.
  - The dialog shows a playable preview (Play/Pause, scrubber, time) next to: Aspect ratio (Original, 4:5, 5:4, 16:9, 9:16), Resolution (1080p / 4K), Label style (Frosted glass, Liquid glass, White, Black), Label shape (Rounded rectangle, Capsule), Label position (Top, Center, Bottom), Show slider line, and the edits shown one by one (checkboxes).
  - With several photos selected, the panel says to select one.
- Groups (`EditVideo.cpp`, `editGroups()`), in panel order: Profile, Camera Look, Light (including white balance and the export's Kelvin gains), Presence, Tone Curve, HSL, Black & White Mix, Color Grading, Detail (sharpening, denoise), Creative (grain, vignette), Effects (Clarity, Dehaze, Structure, Centrè), Calibration.
  - Geometry (crop, rotation, flips), lens corrections and the render keys are in every frame (`baselineKeys()`).
  - `testEditVideoGroups` checks that every stored and injected key belongs to exactly one group or to the baseline.
- Steps: `planSteps(shown, tweaks)` gives the original (no group), one step per shown group (cumulative group mask), then Tweaks (all groups) when some edited groups are hidden.
  - `stepSettings(full, mask)` is the edit without the keys of the groups outside the mask, so `ImageDeveloper` uses its own defaults for them.
  - `EditVideoSource` develops a mask exactly like the export (`loadDevelopSource`), at full resolution for the export or downscaled to a 1600 px long edge for the preview. AI denoise switches on in steps whose mask includes Detail.
- Preview (`EditVideoController`, QML singleton `EditVideo`):
  - **Opening:** it loads the photo once and applies the edited groups cumulatively; a group whose render does not change the image (e.g. B&W mix on a colour photo) is left out of the list.
  - **Recomposing:** toggling an edit renders only the missing masks on a worker thread (latest choice wins); label options and aspect only recompose, with no renders.
  - **Display:** frames are composed at a 540 px short side and shown by `EditVideoPreview` (a `QQuickItem` with a texture node, registered in `main.cpp` like `RawViewport`).
  - **Export:** the dialog's Export passes exactly these choices to `ExportManager::startVideoExport(path, folder, VideoExportOptions)`.
  - Measured (Release, 24 MP ARW): preview ready in 7 s; export 70 s.
- Canvas (`canvasSize`): even dimensions, e.g. 1080×1350 (4:5), 1080×1920 (9:16). The photo fits the canvas; free space shows the same frame cover-scaled, blurred (three box passes at 1/8 scale ≈ Gaussian) and dimmed by 11 %, like the iPhone's blurred extension.
- Timeline (`Timing`, 30 fps):
  - intro 1.2 s;
  - per step: crossfade 1.0 s (cubic ease in-out), label in 0.35 s, hold 0.5 s after the fade, out 0.35 s, rest 0.2 s;
  - closing: hold 0.8 s, to the original 0.6 s, hold 0.6 s, slow slider 3.0 s, line resting on the right 0.6 s, sweep back to the left 1.5 s, resting on the left 1.0 s, sweep to the right 1.5 s, then the line fading out over 0.5 s within a 3.0 s end hold. All sweeps use the cubic ease in-out; the two return sweeps take half the first one's time.
  - Slider (`Composer::split`): the line travels across the photo, not the canvas, with after on its left. At the edges it stays fully on the photo. The blurred surroundings crossfade with the sweep position, so they match the side being revealed. `showLine = false` keeps the sweeps without the line.
  - Effects crossfade between rendered steps; interpolating slider values would need a full render per frame and looks practically the same.
- Label (`Composer::drawPill`):
  - **Type and size:** Instrument Sans SemiBold (bundled, SIL OFL) at 4.2 % of the short side, letter spacing 101 %. Height is 2.3× the type size, grows from 94 % to 100 % as it fades in, and has a soft shadow.
  - **Shape:** rounded rectangle (radius 0.28 h, default) or capsule (h / 2).
  - **Position:** centered horizontally; top or bottom sit 7 % of the short side inside the photo (not the extension).
  - **Frosted glass:** the frame behind blurred at 1/4 scale, a dark tint (rgb 16,16,18 at 40 %), a top sheen; no border.
  - **Liquid glass:** clear glass from a signed-distance-field rounded box.
    - Near the rim (0.34 h) the scene is sampled outwards along the edge normal, up to 0.15 h, so it bends like a thick lens; the scene inside is lifted 5 %.
    - Light from the upper left: a specular rim highlight, a thin light rim all around (it defines the shape on any scene) and a soft shade on the far side.
    - An 8 % tint and a soft text shadow keep white text readable.
  - **White:** white at 93 % with near-black text. **Black:** near-black at 89 % with white text.
- Encoder (`VideoEncoder.cpp`): FFmpeg libavcodec/libavformat.
  - **libx264:** CRF 16, preset slow, High profile, 2 B-frames, keyframe every 2 s.
  - **Fallbacks:** OpenH264, Media Foundation or NVENC (CQ 18) at a high bit rate (24 Mbit/s at 1080p, scaled with the pixel count).
  - **Colour:** BGRA → yuv420p with swscale (bicubic, accurate rounding, full chroma interpolation), BT.709 coefficients, full → limited range. Tagged BT.709 primaries and matrix with the sRGB transfer, limited range.
  - **File:** MP4 with `+faststart`; a failed or cancelled export leaves no file.
  - Written against the API common to FFmpeg 4.4 and 8.x.
- Build: `PHOTON_ENABLE_VIDEO_EXPORT` (ON) needs FFmpeg's development files: pkg-config on Linux, vcpkg `ffmpeg[x264]` on Windows. CI and the Docker builds install them; the AppImage and the installer bundle the libraries.
- Fixed on the way:
  - The export's "finished" handler was connected on every export; it is connected once now.
  - Dropdowns: under KDE Breeze, the open list drew the selected first row empty. `PhotonComboBox` is now built on the style-free templates (`T.ComboBox`, `T.ItemDelegate`, `T.Popup`). The plain `ComboBox`es in Settings and Export use it too. Checked by rendering the open list offscreen under Breeze, Basic and Fusion.
  - The folder field's `file://` URL (from the folder picker) was used as a path; it is converted to a local path for all exports.
- Tests:
  - `testEditVideoGroups`: key coverage, masks.
  - `testEditVideoCanvas`.
  - `testEditVideoComposer`: intro, fade, extension, the slider (sweep, resting on the right, eased half-length sweep back left, resting left, sweep right, line fading), hidden line, and a portrait photo on a wide canvas (line on the photo's edges, surroundings following); font loaded from the app's resource path.
  - `testEditVideoPlanAndPill`: plans with and without Tweaks; positions; the four styles; shapes.
  - `testEditVideoController`: real photo; only effective groups listed; hiding groups folds them into Tweaks; label and aspect recompose without renders.
  - `testEditVideoEncode`: H.264 yuv420p with the colour tags, frame count, colours within 4 levels.
- Files: `src/engine/EditVideo.{h,cpp}`, `src/engine/VideoEncoder.{h,cpp}`, `src/managers/EditVideoSource.{h,cpp}`, `src/managers/EditVideoController.{h,cpp}`, `src/components/EditVideoPreview.{h,cpp}`, `src/managers/ExportManager.{h,cpp}`, `src/main.cpp`, `content/components/{ExportPanel,EditVideoDialog}.qml`, `assets/fonts/`, CMake, CI workflows, Dockerfiles, tests.

## Preset library (2026-11-18)

- Purpose: keep presets organized, shareable and per project.
- Libraries (`PresetManager`, scopes `"global"` / `"project"`):
  - **global:** `QStandardPaths::AppLocalDataLocation/presets`, available everywhere;
  - **project:** `<open folder>/.PhotonData/presets`. It exists only while that folder is open; `main.cpp` forwards `AppStateManager::currentFolderChanged` to `setProjectFolder`. The presets travel with the photos.
- Layout: a preset is `<root>[/<folder>]/<name>.json`, holding the Develop settings that were picked when saving. Folders are one level of sub-directories. Names are sanitized for file systems: `/\:*?"<>|` become `_`, leading dots are dropped, and names are capped at 120 characters. Lists are sorted naturally and case-insensitively (`QCollator`).
- Favorites (global only): keys `folder/name` (just `name` when unfiled) are stored with `favoritesOnly` in `<global>/.presets-state`. The file has no `.json` extension, so it is never listed as a preset. Stars follow renames and moves within global presets and are dropped when a preset is deleted or leaves the global library.
- Move vs copy: a move fails when the destination name is taken; a copy (also used for import) picks a free name, `Name (2)`, `Name (3)`, and so on.
- Import / export:
  - **Export:** one preset as `.json`; a folder, a whole library or the favorites as `.zip` with entries `<folder>/<name>.json` (`QZipWriter`).
  - **Import:** `.json` files go to the chosen library. Zip entries keep their parent directory as the folder; `__MACOSX` and hidden entries are ignored.
  - **Limits:** each preset is at most 1 MB and must be a non-empty JSON object; a zip holds at most 2000 entries. The result `{imported, skipped, message}` is shown as a toast.
- Live updates: a `QFileSystemWatcher` on each root and folder refreshes the panel when files change outside the app.
- UI (`PresetPanel.qml`):
  - **Sections:** Favorites (with each preset's folder), This folder (`<name>`) and All presets. Folder headers collapse and are drop targets; section titles are drop targets that move a preset out of its folder.
  - **Rows:** click applies the preset (one "Preset" history step). Hovering shows a star (global presets) and "⋯".
  - **Header:** favorites-only toggle, new folder, import/export menu, save (+). The save dialog asks for the name, the library (All presets / This folder) and the folder.
- Files: `src/managers/PresetManager.{h,cpp}`, `src/main.cpp`, `content/components/PresetPanel.qml`, `content/views/App.qml` (toast), `tests/auto/tst_PresetManager.cpp`.

## Remote mode (2026-11-18)

- Purpose: use Photon from an iPad (or any browser on the network) with the real app: the computer's GPU, AI denoise, folders and edits; the device shows the UI at its own size and sharpness.
- Structure:
  - `App.qml` is a thin desktop window around `AppContent.qml` (the whole UI). One UI runs at a time: during a session the desktop window unloads its copy and shows "Photon is being used remotely" with **Use Photon here**.
  - `RemoteSession`: an offscreen `QQuickWindow` driven by `QQuickRenderControl` (Vulkan, its own QRhi) into an RGBA8 texture at the device's logical size × devicePixelRatio; each changed frame (scene changes coalesced to one per 16 ms) is read back. A fresh `AppContent` is created in it (moving the live item failed: ShaderEffectSource layers and other scene-graph resources stay tied to the window that created them); state is in the C++ singletons and sidecars, so the folder, photo, view and edits carry over. `AppContent` loads the file list on creation.
  - Ending a session (Remote Access switched off or the port changed from the device, the desktop's **Use Photon here**) is deferred to the event loop: it is usually triggered by a handler inside the UI being destroyed. The server objects are released with `deleteLater()`, and sockets handed to the WebSocket server are reparented away from the TLS server (it deleted them while still in use).
  - During a session dialogs are non-native and drawn in the scene (`Qt::AA_DontUseNativeDialogs`, `popupType: Popup.Item` on every FileDialog / FolderDialog / MessageDialog).
- Server (`RemoteServer`, one port, default 8443):
  - **Requests:** each connection's first byte tells TLS from plain HTTP (redirected to HTTPS). Routes: `/` the client page, `/photon-remote-ca.crt` the authority (iOS offers to install it), `/apple-touch-icon.png` (180×180, opaque), `/exports/…`.
  - **WebSocket:** an upgrade is accepted only when `Origin` equals `https://<Host>`; it is handed to `QWebSocketServer::handleConnection` (the buffered handshake is re-signalled).
  - **Login:** password (PBKDF2-HMAC-SHA256, 210 000 iterations, 16-byte salt, stored in the settings) or a session token (32 random bytes, 7 days, in memory); wrong passwords answered after 1 s, 5 failures in 10 minutes block the address. One client at a time (a new login takes over); the session survives a dropped connection for 60 s.
  - **Frames:** JPEG (quality 82) encoded on a worker thread; the next frame is sent only after the client acknowledged the previous one (newest wins). Header: `seq` (last input applied, for the latency readout), size, devicePixelRatio, render/encode times. The page carries a version (a hash of its content); a page that reconnects to a newer Photon reloads (home-screen web apps keep an old page running).
  - **Input:** pointer, wheel and key messages become `QWindowSystemInterface` events from a registered "Photon remote mouse" (Qt then makes double-clicks, hover and shortcuts); the offscreen window is made the focus window. Cmd acts as Ctrl.
  - **Exports:** `/exports/list|thumb|file|zip?t=<token>` serve only image/video files directly inside `<open folder>/Export` (no separators, hidden files or symlinks); thumbnails 480 px on a worker thread (cached, 64 MB); files streamed in 256 KB chunks with one byte range (video playback); several files as a stored zip built in a temporary file (under 4 GB) and deleted after sending.
- Certificates (`RemoteCertificates`, in `<app data>/remote`): a local CA (P-256, 10 years, `CA:TRUE, pathlen:0`) signs a server certificate (P-256, 800 days: iOS rejects more than 825) for localhost, the host name, `<host>.local` and every address; it is re-issued when these change.
- Client page (`assets/remote/index.html`): a canvas sized to the visible area inside the safe areas plus 15 px at the top (not `100vh`, taller than the visible area on iPad Safari); pointer positions mapped through the frame's logical size; tap = click, drag past 8 px = drag, long-press 500 ms = right click, two fingers = wheel; hidden text area for the on-screen keyboard; reconnect with backoff; stats readout (fps, Mbit/s, input → frame). Exports view: grid, viewer (Share via the Web Share API, Download, long-press for Save to Photos), multi-select (Share several, Download several as one zip).
- Settings › Remote Access: switch (needs a password), password (8+ characters; changing it signs out devices), port, the addresses of interfaces that are up and not virtual, connection status.
- Drag to scroll: the Develop adjustments and Settings use a plain `Flickable` (ScrollView ignored mouse drags).
- Measured (localhost, 2360×1640): frame ≈ 90 KB, render 10–40 ms, encode 11–15 ms, input → frame 60–80 ms.
- Files: `src/managers/RemoteSession.{h,cpp}`, `RemoteServer.{h,cpp}`, `RemoteCertificates.{h,cpp}`, `assets/remote/index.html`, `content/views/App.qml`, `AppContent.qml` (was App.qml), `SettingView.qml`, `DevelopView.qml`, `WelcomeView.qml`, `ExportPanel.qml`, `PresetPanel.qml`, `src/main.cpp`, `CMakeLists.txt` (`PHOTON_ENABLE_REMOTE`), CI workflows, `tests/auto/tst_RawEngine.cpp` (shader graph read from AppContent.qml).

## Upload from the device (remote mode, 2026-11-18)

- Purpose: add photos from the iPad (Photos, Files, camera) to the open folder while editing remotely.
- UI: **Upload** in the top bar and the Develop sidebar (above Exports), shown only in the remote UI (`RemoteSession.showUpload()`). The page shows an Upload sheet whose **Choose Photos…** opens the picker on a real tap (iOS opens a file picker only from a tap in the page). The picker's `accept` lists `image/jpeg`, `image/tiff` and the RAW extensions (`image/jpeg` makes iOS convert HEIC to JPEG). Files upload one at a time (XHR progress); each row has a cancel X while waiting/uploading, then a green circle-check (saved as …) or a red circle-x (reason / cancelled) and no progress bar; **Clear history** is enabled when nothing is pending.
- Server (`RemoteServer::beginUpload`): `POST /upload?t=<token>&name=<file>` with a Content-Length; only into `AppState.currentFolder` (409 when none is open); `sanitizeUploadName` keeps the last path component, drops control characters and `<>:"|?*`, leading dots, trailing dots/spaces, caps the base at 180 characters, prefixes reserved Windows names, and requires a Library extension (`ImageDecoder::rawExtensions()` + `bitmapExtensions()`, 415 otherwise); ≤ 4 GB (413) and free space + 64 MB (507). The body streams into a hidden `.photon-upload-XXXXXX.part` (QTemporaryFile, removed if the upload stops: disconnect or 60 s idle), then is renamed to a free name (`Name (2).ext`, never overwriting). `RemoteSession::photoUploaded` makes the Library refresh at once.
- Files: `src/managers/RemoteServer.{h,cpp}`, `RemoteSession.h`, `assets/remote/index.html`, `assets/icons/upload.svg`, `content/views/AppContent.qml`.

## Library photos per row (2026-11-18)

- Purpose: choose how big the Library's photos are.
- `AppState.libraryColumns` (settings key `library/columns`, 0–10; 0 = as many 440 px cells as fit, the previous layout). The grid's cell width is ⌊width / columns⌋ and the height keeps the 440:400 proportions; sized from the parent's width so the automatic mode still grows with the window.
- Controls: a slider (layout-grid icon) left of Filter; Ctrl + wheel over the grid (one step per 120 units: up = fewer, bigger photos). The `WheelHandler` accepts touchpads too (its default is mouse wheels only).
- Files: `content/views/LibraryView.qml`, `src/managers/AppStateManager.{h,cpp}`, `assets/icons/layout-grid.svg`.

## Crop Apply / Cancel buttons (2026-11-18)

- The Crop panel ends with **Cancel** and **Apply** (`CropPanel.cancel()` / `confirm()`), the same actions as Esc / Enter, for tablets without a keyboard.
- Files: `content/components/CropPanel.qml`, `content/views/AppContent.qml`.

## Camera look for the AgX profile (2026-11-19)

- Purpose: the Camera Look did nothing with AgX (it was skipped: AgX is a tone map of its own, so the normal look would have added its contrast on top).
- Fit (`fitCameraLook`): the same samples also go through the render's pre-AgX steps (base exposure gain and highlight roll-off with its desaturation, Rec.2020 → sRGB gamut map) and AgX (`photon::agx::tonemap`, now shared from `AgxToneMap.h` with the export); the AgX output's Rec.709 luminance is paired with the camera JPEG's and fitted with the same quantile matching and acceptance gates → `CameraLook::agxTone` (may be invalid when AgX alone is as close as the gates allow). Cache version 2 (`agx` object in the look file).
- Use: `CameraLook::forProfile(agx)`; the preview's luminance LUT (`RawEngine::rebuildToneLut`, rebuilt on profile change), the histogram (same LUT) and the export (`cameraLookAgx` injected by `applyToSettings`, chosen in `ImageDeveloper` when AgX is on) agree.
- Measured (`_DSC7864`): mid-grey under AgX 0.242 → 0.471 with the AgX look; the camera (normal look) puts it at 0.468.
- Files: `src/engine/CameraLook.{h,cpp}`, `AgxToneMap.h`, `ImageDeveloper.cpp`, `RawEngine.cpp`, `EditVideo.cpp`, `tests/auto/tst_RawEngine.cpp` (`testCameraLookAgxFit`).

## Remote mode H.264 stream (2026-11-19)

- Purpose: remote mode on slow links (cellular): JPEG frames of 100–400 KB each with one frame in flight gave ~0.5 s of lag and 5–6 fps.
- Encoder (`photon::video::StreamEncoder`, FFmpeg): tries h264_nvenc (p2, ull, VBR cq 24, zerolatency), h264_amf (ultralowlatency), h264_qsv (veryfast, async_depth 1), h264_videotoolbox (realtime), libx264 (superfast, zerolatency, CRF 23), libopenh264; no B-frames, low-delay flag, GOP 600 with forced IDR on request, millisecond timestamps (frames come on change), RGBA → BT.709 limited 4:2:0 (swscale), tagged BT.709 / sRGB curve, Annex B with SPS/PPS in-band; odd sizes padded to even. The WebCodecs codec string comes from the first SPS.
- Server: a client that can decode (hello `video: true`) gets `{"type":"video", codec, encoder}` before each new configuration's keyframe, then video frames (header `kind: video`, `id`, `key`), at most two unacknowledged; 250 ms after the last frame a JPEG still (q92) of the settled screen (video is soft and 4:2:0). Encoder failure → JPEG frames for the session; `video-failed` from the client → JPEG; `keyframe` from the client → next frame is an IDR.
- Client: `VideoDecoder` (optimizeForLatency, prefer-hardware) configured from the server's message; frames decoded, drawn (visible part) and acknowledged; a decoder error rebuilds it and asks for a keyframe; frames are drawn only when newer than the last drawn (a late still never covers a newer video frame). The ⓘ readout shows H.264 (encoder) or JPEG.
- Measured: 2360×1640 with NVENC 14–17 ms per frame, P-frames 1–9 KB (JPEG 180–345 KB); iPad on cellular 5–6 → 25–30 fps.
- Also: the home-screen icon is embedded in the page as a data URL (iOS fetches a linked icon without the certificate exception accepted in Safari); photos per row capped so cells stay ≥ 200 px.
- Files: `src/engine/StreamEncoder.{h,cpp}`, `src/managers/RemoteServer.{h,cpp}`, `assets/remote/index.html`, `CMakeLists.txt` (`PHOTON_HAS_REMOTE_VIDEO` when FFmpeg is on), `content/views/LibraryView.qml`.

## Responsive layout (2026-11-19)

- Purpose: one layout for every screen: desktop windows of any width and remote devices (iPad portrait and landscape, phones), which render the UI at their own logical size.
- Size classes (`AppContent.qml`): `sizeClass` = compact below 640, medium below 1024, wide from 1024 logical px (Tailwind sm 640 / lg 1024 / xl 1280, close to Material 3's window size classes); `narrowLayout` = not wide.
- Develop (`developGrid`, a `GridLayout`):
  - **Wide:** photo | panel (280 px below 1280, 320 px above) | 48 px rail.
  - **Narrow:** photo (full width), an 18 px grabber, the rail as a row of 48 px tabs (horizontal Flickable when they do not fit), the panel stack as a sheet of `window.height × sheetFraction` (default ⅓; drag 0.2–0.7; double-click resets). The size comes from the window, not from an enclosing layout (that made the layouts rearrange recursively).
  - **Focus mode:** Tab (a window shortcut; while typing in a field Tab moves to the next field) or the toolbar's maximize button hides panel and rail (sheet and tabs); a toast says how to bring them back.
  - **Filmstrip:** the toolbar's film button; `filmstripShown` starts true only when wide and at least 900 px tall.
  - **Histogram:** on narrow layouts a `Histogram` over the photo's top right corner (toolbar button to hide it); `DevelopView.compact` / `PresetPanel.compact` drop the histogram, the camera info and the spinner row there (the loading / denoise status shows next to Profile).
  - **Toolbar:** on phones without the zoom slider and the file name.
- Top bar: icon-only buttons (tooltips) below 1024 px, 40 px with 2 px gaps and no wordmark on phones.
- Library: `columns` = the setting (at most cells of 150 px), else 2 below 600 px wide, else 440 px cells; cards under 240 px put the name over the photo; the per-row slider hides when at most two fit.
- Dialogs (settings selection, HDR, edit video) fill the overlay when it is under 640 px wide.
- Presets: `dragToRearrange` (⋯ menu checkbox; default on when wide); off, rows do not start a drag and the list (a plain Flickable) scrolls.
- Files: `content/views/AppContent.qml`, `DevelopView.qml`, `LibraryView.qml`, `content/components/PresetPanel.qml`, `Histogram.qml`, the three dialogs, icons `film`, `maximize`, `histogram`, `check`.

## Remote toolbox and fixes (2026-11-19)

- Toolbox (`assets/remote/index.html`): one 48 px button (Lucide toolbox); drag it when closed (clamped to the safe areas, position stored per device as a share of the screen); tap to fan out the tools on an arc of radius 72 px turned toward the screen's centre — near a corner the arc turns (±7.5° steps) and narrows (112° → 90° → 72°, pushed outward to keep ~50 px between tools) until all fit. Tools: connection info, keyboard (hidden text area), panels (sends Tab), modifiers (separate Ctrl, Alt and Shift toggles, combinable, applied to the next tap or click only; the toolbox's pill shows the combination, e.g. `Ctrl+Alt+Shift`, and grows toward the screen's centre — 2026-11-21). Staggered spring transition; none under reduced motion.
- Remote keyboard shortcuts: Qt Quick Controls' shortcut matcher requires the shortcut's window to be active (window shortcuts) or visible (application shortcuts); the offscreen window is neither. `RemoteSession` installs its own matcher (`qt_quick_set_shortcut_context_matcher`, exported by QtQuick) before creating the remote UI — each shortcut stores the matcher current when it registers — accepting the offscreen window's shortcuts and passing others to the previous matcher; restored at teardown.
- Histogram on open: the processed image is built lazily on first paint, after the load-time histogram request had found no source; `getProcessedImage()` now queues `requestHistogramUpdate()` when it builds the image. Histogram shapes draw with `Shape.CurveRenderer` (multisampled layers do not render offscreen).
- Stream: odd-width frames are padded pixel for pixel (a frame with a device pixel ratio of 3 was painted at a third of its size); the page decodes with `hardwareAcceleration: "no-preference"`, asks for one keyframe per recovery and switches to JPEG after two decode failures in a row; the server renders one frame per keyframe request burst.
- Page: the stage reaches the bottom edge (under the home indicator); the upload hint wraps.

## Camera look acceptance gate (2026-11-21)

- Purpose: on some photos (e.g. `_DSC9128`, `_DSC8808`, `_DSC8711`) the Camera Look slider did nothing. The camera had applied its curve; the fit was rejected.
- Cause: the improvement gate required a ≥ 30 % cut of the held-out error in both linear and gamma-encoded values. When Photon's base exposure already lands the mid-tones where the camera does, the camera's remaining S-curve sits mostly in the shadows, where linear errors are tiny, and per-pixel scatter a global curve cannot remove (local DRO, misregistration) dominates. `_DSC9128`: rank correlation 0.974, error ratio 0.88 linear / 0.63 encoded, curve 0.030 → 0.016 in the deep shadows.
- Change: `kMinImprovement` 0.7 → 1.0 (the fit must not be worse than the current rendering). The rank-correlation gate (≥ 0.5) still rejects a JPEG of a different picture. The 30 % rule came from the reference's shared profile store; per photo it is too strict.
- Unavailable looks: determinate failures (no embedded JPEG, aspect mismatch, too few samples, rejected fit) set `CameraLook::unavailable`, are saved as `{"unavailable": true}` in `.PhotonData/cache/looks/<file>.json` and are not refitted on every slider move or export; transient decode errors are not cached. `RawEngine`/`RawViewport` expose `cameraLookUnavailable`; the panel says the amount has no effect for that photo.
- Key constants: `kMinImprovement` 1.0, `kCameraLookVersion` 3.
- Files: `src/engine/CameraLookMath.h`, `src/engine/CameraLook.{h,cpp}`, `src/engine/RawEngine.{h,cpp}`, `src/components/RawViewport.h`, `content/views/DevelopView.qml`, `tests/auto/tst_RawEngine.cpp`.

## Remote Alt and Develop's default photo (2026-11-21)

- Alt from the remote toolbox: the sharpening mask preview (Alt while dragging Masking / Feather / Focus) follows `KeyTracker.altPressed`, which only saw Alt key events; the toolbox sends Alt as a modifier of the pointer events. `KeyTracker` now also holds Alt while a mouse press or drag carries the modifier (released with the button; releasing the Alt key clears both).
- Develop always shows a photo: entering Develop with no current image or an empty selection selects the current image when it is listed, else the first photo of the filtered list (`ensureDevelopPhoto`, `AppContent.qml`), and scrolls the filmstrip to it.
- Files: `assets/remote/index.html`, `src/managers/KeyTracker.h`, `content/views/AppContent.qml`.

## Quitting with a remote session (2026-11-21)

- Crash: `RemoteSession` / `RemoteServer` were children of the application, so they were destroyed after the QML engine and the `QVulkanInstance` (locals in `main`); the session's offscreen `QRhi` was then torn down on a destroyed instance (segfault in `QQuickRenderControl` / the NVIDIA driver). `main` now owns both with `std::unique_ptr` declared after the engine: server, session (with the UI it created), engine, Vulkan instance, in that order.
- Device left showing the UI: the goodbye was only queued (no event loop after `exec()`), and closing a socket with unread data resets it, discarding unsent data. `~RemoteServer` now sends `bye` ("Photon was closed") and waits up to 1 s in a local event loop for the WebSocket closing handshake.
- Verified with a scripted client (isolated config, XWayland window closed with `wmctrl`): exit 139 → 0; reset → clean close, JPEG and H.264 (NVENC).
- Files: `src/main.cpp`, `src/managers/RemoteServer.cpp`.

---

## Audit fixes (2026-11-30)

- Purpose: a whole-repo audit (bugs, data safety, remote-mode security, performance, dead code), 27 accepted findings, implemented and tested by hand.
- Data safety: edit sidecars written atomically (`QSaveFile`) through one helper (`photon::editstack::sidecarPath/load/save` in `EditStack.h`); a sidecar that is not a JSON list is renamed to `<name>.json.<yyyyMMdd-HHmmss>.bad`, logged and reported as an error toast (`AppStateManager::reportError` → `errorReported`), and the photo starts from defaults. Export, HDR merge, panorama and remote uploads pick a free name (`photon::files::freePath`, `"name (2).ext"`, never the source); failed exports are counted with their reason (`exportFinished(ok, failed, firstError)`), with a toast at the end and a per-photo step + progress bar (Decoding / AI denoise / Developing / Saving; progress from the AI tiles, BM3D patches via `DenoiseParams::progress`, and develop rows). Cancel no longer blocks the UI.
- Remote mode: IPv4 only, local network only (README and Settings say: use a VPN, never expose the port); a global limit of 20 wrong passwords per 10 min next to the per-address 5; PBKDF2 off the UI thread (at most 2 checks queued); expired tokens and old failures pruned; downloads exempt from the 15 s request timeout; Host header validated before the HTTP→HTTPS redirect; keys owner-only before any byte is written; `RAND_bytes` failures refused. Request parsing in `RemoteHttp.h`, covered by `tst_RemoteHttp`.
- Preview: GPU NLM stand-in removed (no effect, about 450 texture reads per pixel, and it dropped the lens vignetting/TCA); lens correction baked on the CPU with the export's `applyProfile` before the geometry (screen-space correction had no pixels beyond the view when zoomed: edge streaks), the shader corrects only in crop mode; `applyProfile` 1250 → 567 ms at 42 MP (model resolved once, one sample without TCA, no resample for vignetting only, LUTs for the sRGB transfer); `imageRect` is always the whole image (it became the partial-denoise rectangle, misplacing lens centre, vignette, grain, blur radii and the crop overlay) and the denoise ROI is padded by 4 %; sharpen mask skipped at Sharpness 0; viewport textures built through a 65536-entry half-float LUT, row-parallel (~50 ms at 42 MP, was ~0.5 s); the render thread never waits on the engine lock (keeps its texture while a decode or bake runs); the histogram tone mask and the AI blend run in workers.
- Removed: `cacheSizeGB` setting (unused), committed `photon.out`, `compile_commands.json`, `docs/lerp-function`.
- Key constants: re-bake debounce 250 ms; ROI margin 4 %; global login failures 20 / 10 min; pending logins 2.
- Files: `src/managers/EditStack.h`, `AppStateManager.{h,cpp}`, `ExportManager.{h,cpp}`, `FileScanner.cpp`, `PreviewManager.cpp`, `RemoteServer.{h,cpp}`, `RemoteHttp.h`, `RemoteCertificates.cpp`, `src/engine/FileNames.h`, `RawEngine.{h,cpp}`, `ImageDeveloper.{h,cpp}`, `Denoiser.{h,cpp}`, `AiDenoiser.{h,cpp}`, `LensFun.cpp`, `HdrMerge.cpp`, `Panorama.cpp`, `src/components/RawViewport.{h,cpp,frag}`, `content/views/AppContent.qml`, `SettingView.qml`, `content/components/ExportPanel.qml`, `README.md`, `.github/workflows/asan.yml`, `tests/` (`tst_RemoteHttp`, sidecar, export, texture and lens-bake tests).

---

## White balance picker (2026-11-30)

- Purpose: set Temperature and Tint by clicking a neutral grey or white in the photo.
- UI: a Lucide pipette button right-aligned on the White Balance title (Light panel; title now 14 px medium). Pipette mode: the pipette cursor over the viewport (white over a dark outline, hot spot at the tip; set on the interaction layer, the topmost item under the pointer), no dragging or double-click zoom (wheel zoom stays), Esc cancels; other panels, another photo or view, and compare modes end it, and starting it turns compare modes off. A 200 x 200 loupe below-right of the cursor (flipped near an edge, always inside the viewport) shows the rendered 10 x 10 viewport pixels under the cursor magnified with a grid, their dominant (per-channel median) colour as a swatch + hex, and what a click would set ("Temperature 5330 -> 4850 K", "Tint 0 -> +12"; red when a slider would hit its end). A click applies both as one "White Balance" history step and leaves the mode.
- Algorithm: the per-channel median of the displayed source (baked buffer or develop source, linear working RGB before any white balance) under the same 10 x 10 square (`RawEngine::sampleSourceLinear`, never waits for the engine lock), then `photon::whitebalance::solveNeutral`: the pipeline's own white balance model (temperature multipliers for rendered files, Kelvin gains relative to the as-shot temperature for RAWs, tint multipliers) solved for a neutral result. For each temperature the best tint has a closed form in log space (`s = -(log R/G + log B/G)/2`, `n = 4 tanh(s/2)`); the temperature is scanned (log-spaced for Kelvin) and refined, then rounded like the sliders. No pipeline change: the picker only sets the sliders, so preview, export and histogram agree.
- Loupe colour: `grabToImage` of the loupe's `ShaderEffectSource` on the desktop; the remote session's offscreen window cannot grab items, so `RemoteSession` keeps its latest streamed frame on the window and the square is read from it.
- Qt notes: `whiteBalanceAt` returns a `QVariant` (QML's AOT compiler crashed reading the fields of a `QVariantMap` return type, Qt 6.11); the button uses `QtQuick.Controls.Basic` explicitly (`qtquickcontrols2.conf` is not loaded, and the platform style ignores `icon.color`).
- Files: `src/engine/WhiteBalance.h`, `RawEngine.{h,cpp}`, `src/components/RawViewport.{h,cpp}`, `src/managers/RemoteSession.cpp`, `content/views/DevelopView.qml`, `AppContent.qml`, `assets/icons/pipette.svg`, `CMakeLists.txt`, `tests/auto/tst_RawEngine.cpp`.

---

## Camera as-shot temperature (2026-11-30)

- Purpose: the RAW Temperature slider opens at the temperature the camera chose (it showed a fixed 5500 K for every photo).
- Algorithm: `photon::raw::asShotKelvin`: the as-shot white in camera RGB (`1 / cam_mul`) to XYZ through the inverse of `cam_xyz` (XYZ -> camera), xy, then the correlated colour temperature (`kelvinFromXy`: closest point of the Planckian locus in CIE 1960 uv, log scan + refine, rounded to 10 K); 5500 K when the multipliers or the matrix are unusable or the white is more than 0.05 Duv off the locus. The Kelvin gains are relative to this anchor (`relativeGains(K, asShot)`), so the default rendering stays the camera's.
- Edit state: camera-anchored temperatures are saved as `whiteBalanceKelvin`. Older edits (`temperatureKelvin`, relative to 5500 K; or the oldest relative `temperature`) render with exactly their original multipliers in the export and library previews (`photon::raw::applyRawWhiteBalance`), and Develop shows them converted to the camera anchor with the tint (`legacyToAnchored`: temperature and tint matched on both colour ratios, exact unless a slider reaches its end); the next edit saves the new key. Library previews now apply RAW temperature edits (they showed the as-shot white balance).
- Pipeline placement: unchanged stages; the white balance multipliers' anchor changed (preview `wbGain`, export and library previews through `applyRawWhiteBalance`).
- Key constants: fallback / rendered-file anchor 5500 K; Duv limit 0.05.
- Files: `src/engine/WhiteBalance.h`, `RawDecode.h`, `RawEngine.{h,cpp}`, `src/managers/ExportManager.cpp`, `PreviewManager.cpp`, `src/engine/EditVideo.cpp`, `content/components/SettingsSelectionDialog.qml`, `tests/auto/tst_RawEngine.cpp`.


---

## Library thumbnails show the edit (2026-12-01)

- Purpose: the Library grid and the Develop filmstrip showed every RAW as the camera's embedded JPEG, so edits (and rotations or flips from the Library menu) never appeared there.
- Algorithm: `ThumbnailProvider::getThumbnail` uses the photo's edited preview (`.PhotonData/cache/previews/<file>.preview.jpg`, rendered by `PreviewManager` with the full edit, geometry included) when the photo has an edit sidecar and the preview is newer than both the file and the sidecar. It's decoded straight to a 720 px long edge (`QImageReader::setScaledSize`). Otherwise the embedded thumbnail is used as before. The memory cache keys each thumbnail by its source (embedded, or the preview's modification time), so a newer preview is never hidden behind an old entry.
- Refresh: `PreviewManager::previewReady` → `ThumbnailProvider::onPreviewReady` drops the cached thumbnail and emits `thumbnailChanged(path)`. The Library and filmstrip delegates bump a per-photo revision appended to the URL (`image://thumbnail/<path>?rev=N`, stripped by `ThumbnailImageProvider`), keep the old image while loading (`retainWhileLoading`) and skip QML's pixmap cache (the provider caches).
- Batch edits: `AppStateManager::updateSelected` (paste settings, rotate, flip) queues a preview refresh for every photo it changes. `PreviewManager::refreshPreview` now keeps an ordered queue of pending paths, each once (it kept only the latest, so a batch paste refreshed one photo).
- Files: `src/managers/ThumbnailProvider.{h,cpp}`, `ThumbnailImageProvider.cpp`, `PreviewManager.{h,cpp}`, `AppStateManager.cpp`, `src/main.cpp`, `content/views/LibraryView.qml`, `AppContent.qml`, `tests/auto/tst_RawEngine.cpp` (`testThumbnailShowsEdit`).

---

## Brush masks, gradients and range masks (2026-12-08)

- Purpose: local adjustments. Each mask carries its own Temperature, Tint, Exposure, Contrast, Highlights, Shadows, Whites, Blacks, Clarity, Dehaze, Saturation and Sharpness, applied only where the mask covers the photo.
- Coverage, in order: brush strokes (max coverage per cell; flow × stylus pressure, read from the window's tablet events by `KeyTracker.penPressure`; feather = smoothstep falloff from `1 − feather` of the radius), then components combined with Add `m + (1 − m)k`, Subtract `m(1 − k)` or Intersect `mk`:
  - Linear: full at p0, none at p1, smoothstep between.
  - Radial: an ellipse (radii as fractions of the long edge, angle). The feather fades inside the edge. `inside = false` inverts the part.
  - Color range: OKLab a/b distance to a picked colour, relative to the target's chroma (`d = |ab − target| / max(|target|, 0.02)`), full within `range` (default 0.5), fading to `range × (1 + feather)`. An absolute distance selected the whole of a muted photo.
  - Subject, Object: an AI raster (see "AI masks" below).
  - Luminance range: a log2 luminance window `[lo, hi]` with a soft edge of `feather × 2` stops.
- Invert applies last.
- Edge-aware: a two-region classifier on the guide. Features are (log2 luma, 20·a, 20·b). Box means weighted by the coverage `p` (inside) and by `1 − p` (outside) come from a 2048-cell whole-frame grid (radius = half the largest brush radius). Each covered cell takes `side = smoothstep(0.25, 0.75, dOut / (dIn + dOut))`, limited by `min(1, 4m)`, and moves toward it by a confidence `both · sep / (sep + 0.05)`. Both regions must hold more than 2 % of the window. The guided filter it replaces leaked across textured edges at any ε. Timing: 3072×2048 in 0.3 s (plain 30–45 ms), 8640×5760 in 0.6–0.8 s.
- Guide: log2 luma plus OKLab a/b of the develop source (no WB or tone), box-averaged to a 3072 px long edge. The preview builds it from the baked frame, the export from its prepared source, and the histogram builds its own at 1024 (`shortcut:` comment).
- Field: 14 channels, see `photon::mask::Channel`. The preview uses two levels, a base grid of at most 1024 px plus a detail ROI of the visible area. Each level has one job running and one pending; coverages are shared by an MD5 key. Export renders up to 12 M cells and samples bilinearly above that.
- Coordinates: strokes and components live in the lens-corrected, uncropped source (normalized). Radius is a fraction of the long edge. `frameMap` maps them through orientation, flip, straighten and crop.
- Sidecar: masks hold stroke ids; bodies live in the marker's `__strokes` pool. Pressure is stored as `p` with 3 decimals, and only when some point is below 0.999.
- UI: Masks tab (K) with the mask list (visibility, duplicate, delete), brush (size, feather, flow, erase/Alt), overlay (O), Invert, Edge-aware, "Add to mask" (Linear, Radial, Color range, Luminance range, Subject, Object) with on-photo handles and a colour/luminance picker. A linear gradient has a middle handle that moves it without turning it. `[ ]` change the size, `Shift+[ ]` the feather. Ctrl+Z in the Masks tab removes the newest stroke first, then undoes. The panels scroll by drag (touch and remote mode).
- Copy settings: "Local adjustments ▸ Brush masks", off by default.
- Files: `src/engine/Mask.{h,cpp}`, `MaskRenderer.{h,cpp}`, `src/components/MaskTexture.{h,cpp}`, `RawViewport.{h,cpp}`, `RawViewport.frag`, `Photon001Log.frag`, `Photon001Delta.frag`, `src/engine/ImageDeveloper.cpp`, `RawEngine.{h,cpp}`, `src/managers/EditStack.h`, `content/components/MasksPanel.qml`, `MaskOverlay.qml`, `MaskHandles.qml`, `content/views/AppContent.qml`, `tests/auto/tst_Mask.cpp`, `tst_RawEngine.cpp`.

## Spot removal: heal, clone, content-aware fill (2026-12-08)

- Purpose: remove dust, blemishes and small distractions.
- Interaction: a click makes a round spot; a drag paints a longer one.
- Applied on the 16-bit develop source after lens correction and before geometry: in the preview bake worker and in `ImageDeveloper` (step 0b′), both through `photon::spot::apply`, the spots in order.
- Heal: in linear light, the healed patch is `S · exp(m)`. `m` is the membrane (harmonic) interpolation of `log(I) − log(S)` from the target's one-pixel boundary, solved coarse-to-fine with Gauss-Seidel: 400 sweeps at the coarsest level, 40 on mid levels, 10 on levels above 64 K cells. The source's texture takes the surroundings' tone with no seam. Blended by the feathered coverage × opacity.
- Clone: the source as is.
- Source search (`findSources`, deterministic): on the guide, candidates within max(8 r, 64 px) on an r/4 lattice, refined to single guide pixels. Score = context ring match (Δlog-luma² + 400·Δab², ring width max(r/2, 6 px)) + 2 × the texture-energy mismatch + a slight preference for near offsets. Excluded: off-photo, overlapping the dilated target or another spot. Rings and interiors above 1500 cells are subsampled.
  - The bake searches sources and stores them back into the current history state, so the export uses the same source. `/` steps to the next-best distinct minimum, at least r away.
  - A moved target with an automatic source is searched again; a dragged source stays.
- Fill (content-aware): Wexler-style completion. 7×7 patches, PatchMatch (propagation plus random search, seed from the spot) and mean voting, coarse to fine from a membrane fill. The finest level ends with each pixel taken from its centred patch's best match, which keeps texture sharp.
  - Working area: the spot plus a margin of max(64 px, spot size), capped at 1.5 M cells (`shortcut:` above that it upsamples).
  - Patches are cached by the pixels they read (`fillKey`: MD5 of the fill version, the spot and the working area's 16-bit pixels): in memory (64 per open photo), then on disk in `<folder>/.PhotonData/cache/fills` ("PHFL" files, 512 MB per folder, least recently used pruned). The export reads the same files, so it does not synthesize again.
- Visualize spots (V): display only. Log luminance minus the mean of 16 taps at 3 and 7 px, on mid grey.
- Sidecar: `spots` array `{id, mode, r, feather, opacity, pts, dx, dy, auto}`; `dx`/`dy` are present once a source exists.
- UI: Retouch tab (H, bandage icon). Heal / Clone / Fill, Size, Feather, Opacity (the selected spot or the defaults), Next source, Delete, Clear all. `[ ]` change the size, Esc deselects, Delete removes.
- Copy settings: "Local adjustments ▸ Spot removal", off by default.
- Not shown in crop mode (the unbaked view).
- Denoise waits while the Retouch tab is open (each spot edit re-bakes) and runs once on leaving it.
- Timing (8640×5760): guide plus search 0.13 s; heal at r = 1 % 33 ms, at r = 5 % 0.29 s; fill at r = 1 % 0.45 s, at r = 4 % 2.5 s. Each spot edit re-bakes the full frame.
- Files: `src/engine/Spot.{h,cpp}`, `RawEngine.{h,cpp}`, `ImageDeveloper.cpp`, `src/components/RawViewport.{h,cpp,frag}`, `content/components/RetouchPanel.qml`, `SpotOverlay.qml`, `SettingsSelectionDialog.qml`, `content/views/AppContent.qml`, `assets/icons/bandage.svg` (Lucide, ISC), `tests/auto/tst_Mask.cpp` (`testHealSeamless`, `testCloneCopiesSource`, `testSpotOrder`, `testFindSourcesMatchesTexture`, `testFillDeterministic`), `tst_RawEngine.cpp` (`testSpotSourceStored`).

## AI masks: Subject and Object (2026-12-08)

- Purpose: select the photo's main subject, or any object by clicking it, as parts of a brush mask (combined with Add / Subtract / Intersect like the other components).
- Models (Apache-2.0, converted to ncnn at configure time by `cmake/AiMaskModels.cmake`, never in git):
  - Subject: ISNet (DIS) general-use weights, as published by rembg. Input: 1024×1024 (stretched), `v / max(v) − 0.5`. Output: the first sigmoid map, used as a probability (no min-max stretch, so a photo without a clear subject stays soft).
  - Object: EfficientViT-SAM-L0. The encoder reads the long side at 512, padded bottom-right, with ImageNet mean/std on 0..255, and gives a 256×64×64 embedding (cached for the last input). The decoder takes 16 prompt slots: clicks in 1024 prompt space, labels 1 / 0, padding −1. Of its 4 masks (256×256 over the padded prompt space), the best predicted IoU wins. Coverage = `sigmoid(3 · logit)`: SAM's cut at 0 with a soft edge and no background haze.
  - BiRefNet-lite was tried for Subject and dropped: its Swin windows and deformable convolutions do not convert to ncnn.
- Input: the develop source before geometry, after lens correction and spots. `prepareInput` box-averages the stored values to a 1024 long edge, then converts Rec.2020 → sRGB, 8-bit (53 ms at 45 MP). The preview bake captures it whenever lens or spots change the pixels; otherwise it comes from the decoded source.
- Key: a raster's key is MD5(algorithm version, model id, the component's prompt, `sourceKey`). `sourceKey` = file path, size and mtime, decode version, lens geometry (enabled, distortion, CA) and spots. Tonal edits, vignetting and denoise do not change it, so the editor, the export (`sourcePath` in its settings) and the library preview (cache only, `aiMaskCompute = false`) share one raster.
- Rasters: 8-bit, at the input's size, in normalized source coordinates (like strokes). They are held in memory (`photon::mask::registerAiRaster`, 32 most recent) and on disk in `<folder>/.PhotonData/cache/aimasks/<key>.mask` ("PHAM" files). Resolved masks carry a transient `aiKey`, never saved; `componentFromJson` keeps it and the rasterizer samples the raster bilinearly through the frame → source map. A component without its raster adds nothing.
- Engine: one job at a time on a worker, started by `RawEngine::ensureAiMasks` after an edit or a new image. It waits while a load or bake runs, skips failed keys for the session and re-resolves the masks when done. Object parts need at least one positive click. The SAM decoder runs on the CPU with custom layers for pnnx's `torch.eq` (constant written as param 0 at configure time), `torch.logical_not` and `Tensor.to`; ArgMax and Gather are never run.
- Device: the shared AI GPU (`photon::ai::gpuForOtherModels`, honouring the Settings device, `PHOTON_AI_DENOISE_DEVICE` and the crash marker). In Auto only a discrete GPU is used: a UHD 630 ran ISNet in 3.3 s warm (plus ~6 s pipeline compilation) against 1.5 s on the CPU. GPU nets use fp32 arithmetic, and the SAM encoder also uses fp32 storage (fp16 overflowed). A non-finite GPU output falls back to the CPU.
- Timing (i7 CPU, 8 threads): ISNet 1.5–2 s, SAM encoder 0.6–1.3 s, each click 0.12–0.15 s.
- UI: "Subject" and "Object" in "Add to mask" (only when the models are installed). The Object card has Add clicks / Done, an Exclude switch (or Alt+click), the click count and a busy / error line. Clicks show on the photo (filled = part of it, hollow red = not), and Ctrl+Z removes the last one.
- Files: `src/engine/AiSegmenter.{h,cpp}`, `Mask.{h,cpp}`, `AiDenoiser.{h,cpp}` (`modelSearchDirs`, `gpuForOtherModels`), `RawEngine.{h,cpp}`, `ImageDeveloper.cpp`, `src/managers/ExportManager.cpp`, `PreviewManager.cpp`, `src/components/RawViewport.{h,cpp}`, `content/components/MasksPanel.qml`, `MaskHandles.qml`, `MaskOverlay.qml`, `content/views/AppContent.qml`, `cmake/AiMaskModels.cmake`, `cmake/Pnnx.cmake`, `cmake/aimask/`, `tests/auto/tst_AiSegmenter.cpp`.

## Virtual copies (2026-12-08)

- Purpose: edit one photo several ways without duplicating the file. "Create virtual copy" in the photo context menu (Library and Develop) adds a library entry that reads the same file with its own edits; "Remove virtual copy" deletes a copy.
- Id: a library entry is identified by a path-like id. The original is the file's path; copy N (N ≥ 1) is the path plus `.vc<N>`, e.g. `/photos/DSC1234.ARW.vc2` (`src/engine/PhotoId.h`: `filePath`, `copyIndex`, `copyId`, `displayName`, `exportBaseName`, `filePaths`).
- Storage: everything in `.PhotonData` named after the photo uses the id's file name, so each copy has its own edit sidecar (`edits/DSC1234.ARW.vc2.json`), rating, preview and thumbnail. The library lists copy N for every `edits/<file>.vc<N>.json`, right after its photo (`FileScanner`; sorts by date or rating fall back to the name).
- File access: decoding, EXIF, size and date go through `filePath()`. Products of the file alone are keyed on the file and shared by the copies: AI denoise, camera look, AI mask rasters (`sourceKey`), spot fills (content keyed). HDR merge and panorama read each file once.
- Create: the copy starts from the source entry's sidecar (its whole history) and takes the next number after the highest copy; its preview is rendered at once. In Develop, a single new copy becomes the open photo.
- Remove: deletes the copy's sidecar, rating and preview (leaving it first if it is open). Originals cannot be removed.
- Names: the library shows "DSC1234.ARW (copy 2)"; exports are named `DSC1234-copy2.<ext>` (videos too).
- Files: `src/engine/PhotoId.h`, `src/managers/FileScanner.cpp`, `AppStateManager.{h,cpp}`, `ExportManager.cpp`, `PreviewManager.{h,cpp}`, `ThumbnailProvider.cpp`, `src/engine/RawEngine.cpp`, `AiDenoiser.cpp`, `CameraLook.cpp`, `AiSegmenter.cpp`, `HdrMerge.cpp`, `Panorama.cpp`, `content/components/PhotoContextMenu.qml`, `content/views/AppContent.qml`, `LibraryView.qml`, `tests/auto/tst_Mask.cpp` (`photoIds`).

## Background mode: start at login, tray, restart after a crash (2026-12-08)

- Purpose: keep Photon available to the remote page (editing on the go) even after a crash, and let a desktop launch reuse that running Photon instead of starting a second one.
- One process: `photon --server` runs the normal app with its window hidden, a tray icon (`Qt.labs.platform` `SystemTrayIcon` in `App.qml`; the app is a `QApplication` because KDE's tray and the fallback tray are widgets) and remote access on (`RemoteServer::setEnabled`, needs the password from Settings). Closing the window hides it (`quitOnLastWindowClosed` off in server mode); Quit in the tray menu exits with 0. Without a tray (stock GNOME) it runs hidden and a launch shows it.
- Single instance (`SingleInstance`): a per-user `QLocalServer` (`$XDG_RUNTIME_DIR/photon.sock`, `photon-<user>` pipe on Windows) with one-line commands `ping` / `show` / `quit`. A desktop launch sends `show` and exits; a `--server` start that finds the desktop app sends `quit`, waits for it to exit and opens its own window (the session restores from the sidecars).
- Supervisor: Linux writes `~/.config/systemd/user/photon.service` (`ExecStart="<exe or $APPIMAGE>" --server`, `Restart=on-failure`, `RestartSec=3`, `StartLimitBurst=5` in `StartLimitIntervalSec=300`, `PartOf`/`WantedBy=graphical-session.target`). Windows (untested so far) adds `"<exe>" --server` to `HKCU\Software\Microsoft\Windows\CurrentVersion\Run`; that process is a watchdog (`ServiceManager::runWatchdog`) running `--server --server-child` and restarting it 3 s after a non-zero exit (75 = restart on request, not counted), giving up after 5 crashes in 5 minutes; its record is `<app data>/server-status.json`.
- After a restart the service starts on the Welcome screen, like the app (Continue session opens the last folder): opening a folder at start rendered its previews behind the Welcome screen. The window comes back open when it was open at the crash (`server/windowOpen` + the crash reporter's pending report) or after Restart in Settings (`server/reopenWindow`). SIGTERM (logout, `systemctl stop`) quits cleanly through the event loop.
- Controls: `--install-service` (installs and starts), `--remove-service`, `--stop-service`, `--service-status`; Settings ▸ Background & startup (start at login, status refreshed every 5 s, last crash with its report, Start / Stop / Restart) calls the same `ServiceManager` functions.
- Remote pen pressure: the page sends `pressure` with pen pointer events; `RemoteServer::penPressure` sets `KeyTracker::penPressure` before the mouse event (synthetic tablet events would turn into mouse events only on some platforms). Settings ▸ Pen: pressure on/off (`pen/pressureEnabled`) and sensitivity, applied in `KeyTracker::setPenPressure` to tablet and remote pens alike as p^γ with γ = 1.6 / 1 / 0.45 / 0.2 for Low / Normal / High (default) / Very high (High: a raw 0.3 paints at 0.58, Very high at 0.79); a lifting pen keeps its last pressure until the release (no full-flow dot at the stroke's end), and the brush paints only while the button is down.
- Files: `src/managers/ServiceManager.{h,cpp}`, `SingleInstance.{h,cpp}`, `src/main.cpp`, `AppStateManager.{h,cpp}`, `KeyTracker.h`, `RemoteServer.{h,cpp}`, `assets/remote/index.html`, `content/views/App.qml`, `SettingView.qml`, `CMakeLists.txt` (Qt Network and Qt Widgets now required).

## Remote folder picker with New folder (2026-12-08)

- Purpose: in a remote session the folder dialogs are Qt's in-scene `FolderDialog` (native dialogs are off there), which cannot create a folder, so exporting into a new folder from the iPad was impossible.
- `FolderPicker.qml` (in-scene `Dialog`, full screen on phones): the browsed folder's subfolders (`Qt.labs.folderlistmodel`), Up, New folder (name field → `AppState.createFolder`, which accepts a plain name only: no `/`, `\`, `.`, `..`, nothing that exists), Choose this folder. Same interface as `FolderDialog` (`currentFolder` path or URL in, `selectedFolder` file URL out). The Welcome view's Open Folder and the Export panel's folder button use it while `RemoteSession.active`; the desktop keeps the native dialog.
- Files: `content/components/FolderPicker.qml`, `content/views/WelcomeView.qml`, `content/components/ExportPanel.qml`, `src/managers/AppStateManager.{h,cpp}`, `CMakeLists.txt`, `tests/auto/tst_AppStateManager.cpp` (`testCreateFolder`).

## Fixes: progress bars, scrollable Export panel, Original crop ratio (2026-12-08)

- Progress bars: with the `QApplication` (tray), KDE's platform theme switched Qt Quick Controls to its desktop style, which sized a `ProgressBar`'s track and fill differently (a thick fill on a thin track). `main.cpp` keeps Fusion on Linux unless `QT_QUICK_CONTROLS_STYLE` is set, and the Export panel's two bars are plain track + fill rectangles (as the AI denoise bar), independent of the style.
- Export panel: its column sits in a `Flickable` (content height = max(panel, column)), so it scrolls on short screens and keeps the buttons at the bottom when it fits.
- Crop "Original" (stored as `cropAspectRatio` 0) locked nothing: the overlay's handles and the panel's presets only locked ratios > 0. `lockedRatio()` (CropOverlay, CropPanel) resolves 0 to the photo's aspect after its 90° steps (sourceWidth / sourceHeight, swapped for odd steps).
- Files: `src/main.cpp`, `content/components/ExportPanel.qml`, `CropOverlay.qml`, `CropPanel.qml`.
- Remote login after the computer restarted Photon: the page drops frames older than the last one drawn, and frame ids count per server process, so a page left open from before the restart dropped every new frame and stayed on the login view until refreshed. The welcome message now resets `lastDrawnId` (and the latency bookkeeping). File: `assets/remote/index.html`.

## Network folders, preview progress and the Panorama dialog (2026-12-17)

- Purpose: on a folder on a network mount (NFS over Wi-Fi) the window froze: every folder scan ran on the UI thread and opened two files per photo (rating file, else the edit sidecar), up to four scans per folder open plus the auto-scan timer; opening a folder also waited on the UI thread for the previous folder's preview renders. Background preview rendering showed no progress, and Panorama started stitching at once with no preview or progress.
- Folder scan: `FileScanner::scanAsync` lists the folder on a one-thread pool and emits `scanFinished(folder, files)` for the latest request only; the Library, the filmstrip and their auto-scan timers apply the result (`applyFiles`, `appendNewFiles`); Develop picks its photo once the list arrives. The scan lists `.PhotonData/ratings` and `.PhotonData/edits` once and opens only rating files / sidecars that exist.
- Preview rendering: `PreviewManager::startFolderScan` scans on a worker and never waits: each scan has a generation, queued renders of an older one skip. `done` / `total` properties; the Library's top bar shows "Rendering previews N / M" with a bar while it runs.
- Background service: starts on the Welcome screen (no folder opened at start; the last-photo setting is gone).
- Panorama dialog (`PanoramaDialog.qml`, both photo menus): a reduced-resolution preview on open (`Panorama::previewAsync`, composed with each photo at most 1024 px, temporary PNG), "Even out exposure" (gain compensation), Create; both show the step and a progress bar. Stop / Cancel (`Panorama::cancel`, checked at every step; a cancelled save removes its partial DNG). Create during the preview stops the preview first.
- Files: `src/managers/FileScanner.{h,cpp}`, `src/managers/PreviewManager.{h,cpp}`, `src/managers/AppStateManager.{h,cpp}`, `src/main.cpp`, `src/engine/Panorama.{h,cpp}`, `content/components/PanoramaDialog.qml`, `content/views/LibraryView.qml`, `content/views/AppContent.qml`, `CMakeLists.txt`, `tests/CMakeLists.txt`, `tests/auto/tst_Panorama.cpp`, `tests/auto/tst_AppStateManager.cpp` (`testFolderScanAsync`).
- Buttons (`PhotonButton.qml`; the top bar's are 120 px, wider when a label needs it): their own horizontal padding (12 px, 8 px icon-only) and icon + text centred together, with the text eliding when the button is narrower. They took the Qt Controls style's padding and centred the text alone in the space beside a left-edge icon: with the Fusion style (kept since the tray switched to `QApplication`) the top bar's 100 px buttons showed the icon flush left and a gap before the text.

## Panorama stitching for large sets (2026-12-17)

- Purpose: 50 photos never finished: every photo was matched with every other (1 225 pairs) at full resolution, and the single-threaded bundle adjustment (numerical Jacobian over every match, up to 1 000 iterations) ran for many minutes; every photo was held at full size three times (about 7 GB for 50 24 MP frames).
- Expected input (stated in the dialog): photos in shooting order, each overlapping the next; several rows and columns in any direction.
- Pipeline (`Panorama::stitchPhotos`, the stitching_detailed layout):
  1. Load, 4 photos at a time: the file read once (kept in memory for the blend pass up to 4 GB, then read again), LibRaw half-size decode, SIFT (at most 3 000 features) on a 6 MP copy for Create (the half-size decode of a 24 MP RAW) and 0.6 MP for the preview, a 1 MP copy for seams and gains (previews also keep a copy at the compose scale). Alignment at 0.6 MP left ~10 px RMS at full resolution, which broke straight lines at the seams; 6 MP gives 5.1 px against 5.4 px for the original full-resolution, all-pairs pipeline (23 frames).
  2. Match each photo with the next two; where the chain breaks (a row shot again from the same side), match the two groups across, then any groups still apart. Photos no match ties in are left out and named.
  3. Rough alignment: homography estimate + ray bundle adjustment (100 iterations).
  4. The pairs whose views reach each other (angle between optical axes below the sum of half-diagonal fields of view) are matched too; refined bundle adjustment (200 iterations, from the rough cameras). Then up to 3 rounds drop the pairs whose inlier matches miss by more than 3x the median pair error (and 8 px at full resolution) unless a photo would lose its last link, and refine again: weak false pairs (~20 matches just over the confidence threshold) had pulled the alignment off by up to 1 800 px. Every round judges all the pairs again, dropped ones included, and stops when the dropped set repeats: a false pair also throws its photos' true pairs off (one 5 600 px off put 1 300-match pairs at 30 px), and those come back once it is gone (21 city frames: 157 pairs kept instead of 135). The result is logged (`Alignment error: N px RMS over P pairs, worst pair W px`).
  5. Exposure gains (linear) and seams on the 1 MP warped copies (each seam mask is dilated a pixel and scaled up, so photos overlap ~2x the scale ratio around it: at 0.1 MP that 30 px band doubled misaligned lines). Seams: OpenCV's `DpSeamFinder` (colour + gradient cost, on display-encoded copies) runs them where the photos agree. A rotation-only alignment cannot fit near and far things at once (the camera moves a few cm between rows), so a nearby house or wall differs between photos by ~20 px however well the rest lines up: the original full-resolution pipeline had the same ghosting under a plain average and looked clean only where its seams happened to miss it; Voronoi seams cut through a window and a downpipe on the city set. OpenCV's graph cut still broke the downpipe and took 2 min for 21 frames (DP: ~10 s).
  6. Blend (multi-band) one photo at a time at the compose scale (full resolution, or the preview size), up to four photos decoded, warped, gain-corrected and cut to their seams ahead on worker threads (only the feed is in order); the seam masks are resized onto each photo's warped mask. The DNG is written row by row from the blend (no full-size 16U/RGB copies).
- Blending, three ways to the same multi-band result (`Blending on ...` in the log): OpenCV's MultiBandBlender on OpenCL when the whole panorama's pyramid fits the GPU (largest buffer 6 B/px of the padded panorama within 90 % of the device's allocation limit; pyramid ~14 B/px plus one photo's ~30 B/px within half its memory); else `PyramidBlender` when one photo's laplacian fits (~24 B/px): the laplacian built on the GPU, the weight pyramid on a CPU worker, the panorama's pyramids in system RAM with a fused multiply-add; else OpenCV's blender on the CPU. 23 frames (57 MP): 17 s / 25 s / 35 s. The budgets are generous because OpenCL cannot report free memory and OpenCV can abort the process when an allocation fails while unwinding (a GTX 1650 4 GB failed a 184 MP blend, and crashed at a 66 MP one with the tighter first estimate). A GPU blend that throws is redone on the CPU; after each GPU feed `cv::ocl::finish()` (the photo is read asynchronously from memory freed next). OpenCV keeps the OpenCL on/off switch on the shared context, so each stitch turns it back on after attaching (`OpenCLExecutionContext::getCurrent()`).
- Phases are logged with their time (`[ Panorama.cpp ] - <phase>: N ms`).
- Files: `src/engine/Panorama.{h,cpp}`, `content/components/PanoramaDialog.qml`, `tests/CMakeLists.txt`, `tests/auto/tst_Panorama.cpp` (`benchmark`: set `PHOTON_PANO_BENCH` to a list of photos, `PHOTON_PANO_BENCH_FULL=1` for the full stitch).

## Bulk edit and filmstrip fixes (2026-12-17)

- Bulk edit (context menu → "Bulk edit…", Library and Develop): a dialog with every Develop slider (Light, Presence, parametric Tone Curve, HSL per band, Black & White Mix, Color Grading, Detail, Creative, Effects, Calibration, Camera Look; the panels' ranges and defaults). Moving a slider (or ticking it) includes it; Apply writes the included values over the same keys of every selected photo, whatever they were (`AppState.applySettingsForSelected`, the open photo through the viewport, the path paste settings uses: `applySettingsToSelection` in `AppContent.qml`). Contrast is shown -100..100 and stored as `1 + v / 200`; Temperature is the as-shot-relative value (-100..100), since Kelvin depends on each photo. Files: `content/components/BulkEditDialog.qml`, `PhotoContextMenu.qml`, `AppContent.qml`, `LibraryView.qml`, `assets/icons/sliders-horizontal-menu.svg`, `CMakeLists.txt`.
- Develop, rating filter: rating the open photo out of the filter selects the next photo still listed (else the previous) and scrolls the filmstrip to it; it used to leave a photo that is no longer listed open, with the filmstrip back at the start.
- Filmstrip wheel: a ListView's content starts at `originX`, which moves once items are removed; the wheel clamped to 0..width and could no longer reach the end (dragging uses the view's own bounds).

## Phone layout and AI models on Android (2026-12-18)

- Purpose: the narrow (remote/tablet) layout wasted a phone's screen; phones get their own layout, designed for Android and iOS alike, and the AI models ship in the APK.
- When: `window.phoneLayout` (compact size class, < 640 logical px): phones in portrait, a phone-sized remote browser, a very narrow desktop window. Landscape phones keep the side-panel layout (its rail now scrolls when it does not fit).
- Albums home (`PhoneAlbumsView.qml`, in place of Welcome): the library's albums (`AppState.libraryAlbums()`: one folder per import day, newest first, photo count, cover), Import photos (phones only), Open a folder, Continue in the last folder, Settings.
- Album (`LibraryView` phone mode): 3-column square grid, rating chips (≥ 1, 3, 5), tap opens, long-press selects; while selecting the bottom row is Rate / Copy edits / Paste / Merge (HDR, Panorama) / Export / More.
- Develop: top bar (back, file name → Info and History, undo, redo, hold for the original, menu; shows loading and denoise progress), the tool row (Adjust, Crop, Masks, Heal, Presets, Export; the open tool closes its sheet), swipe sideways at fit zoom for the next photo, two-finger pinch and pan. Crop has Cancel / Done in the top bar.
- Adjust (`PhoneAdjustPanel.qml`): a strip of groups, a row of the group's values (dot = changed, double-tap resets) and the ruler (`RulerScrubber.qml`: 0..1 position, linear or the slider's own mapping, snaps on crossing the default). The list mode shows the desktop sections of the group (`DevelopView.sections`, `Collapsible.flat`).
- AI models on Android: staged into the APK assets (`assets:/models`, searched by `modelSearchDirs`). Auto runs them on the CPU on Android (`kAutoUsesCpu`): phone GPUs are integrated, and the emulator's host GPU crashes it.
- Fix (all platforms): an AI mask on a photo whose decode had been dropped (cropped photo after load, crop mode) failed with "the photo is not loaded" and was never retried; the job now decodes again under the processor lock, as the geometry bake does.
- Files: `content/views/{AppContent,LibraryView,DevelopView,PhoneAlbumsView}.qml`, `content/components/{PhoneAdjustPanel,PhoneIconButton,RulerScrubber,Collapsible,MasksPanel,RetouchPanel,ExportPanel}.qml`, `content/theme/Theme.qml`, `src/managers/AppStateManager.{h,cpp}`, `src/engine/AiDenoiser.cpp`, `src/engine/RawEngine.cpp`, `CMakeLists.txt`, `android/build.sh`, new Lucide icons.

## Phone refinements: full ruler, low-memory AI, edit video on Android (2026-12-18)

- Adjust: the ruler is the default; Settings → Editing → "Adjust with the ruler" (`AppState.phoneRuler`, `phone/ruler`) switches to the slider lists, in a sheet resized with the grabber (`phoneSheetFraction`). The ruler covers every Develop slider and selector: Profile (Normal / AgX / Black & White), Camera look, white balance picker, the parametric curve and its splits, HSL and Calibration as one chip per colour with Hue / Sat / Lum tabs, Color Grading's zones the same way, Black & White mix (B&W profile; HSL and Grading hidden there), Detail with the Denoise on/off switch, Effects with Centrè, vignette and grain, the lens profile switch and amounts. Selectors show their options in place of the ruler. Masking, Feather and Focus show the sharpening edge mask while dragged (Alt on the desktop).
- Gestures: hold the photo 0.7 s in Adjust for the original (release for the edit); the eye shows which one is on screen (crossed out: original). Two-finger pinch now works (the MouseArea no longer keeps the touch from the PinchHandler on phones). The menu opens under its dots. A haptic tick when the ruler crosses its default or a tenth of its range (`photon::haptics::tick`, Android CLOCK_TICK).
- Crop on phones: aspect presets as a row of chips, Straighten on a ruler.
- Settings on phones: no Background & startup (`ServiceManager::supported()` is false on Android).
- AI masks memory: the mask job no longer keeps a full decode it made for the model (1.3 GB on a 24 MP photo): it decodes at half size for the 1024 px input and frees it. On Android the subject model and the object encoder are unloaded after each run. Devices with less than 4 GB (`photon::lowMemoryDevice()`, `src/engine/DeviceMemory.h`: under 3.5 GiB reported; `PHOTON_LOW_MEMORY=1|0` forces it) use U²-Net-P (320 px, Apache-2.0, `u2netp.ncnn.*`) for Subject; the model is part of the mask's cache key, and Settings and the Subject part say so. 24 MP ARW on the emulator: ISNet peak 3.06 GB (4 GB device; was killed at 3.4 GB), U²-Net-P peak 1.28 GB and 2.1 s (3 GB device).
- Edit video on Android: x264 + a minimal static FFmpeg (H.264 encoder, MP4 muxer, swscale) in the Android image; the video goes to the gallery (MediaStore video collection, Pictures/Photon). Its dialog is one column on phones.
- CI: `.github/workflows/android.yml` builds the arm64 APK in the photon-android image (optional stable key: `ANDROID_KEYSTORE_BASE64`).
- Files: `content/components/{PhoneAdjustPanel,RulerScrubber,CropPanel,EditVideoDialog,MasksPanel}.qml`, `content/views/{AppContent,SettingView}.qml`, `src/engine/{AiSegmenter.cpp,RawEngine.cpp,DeviceMemory.h}`, `src/managers/{AppStateManager,ExportManager,ServiceManager}.*`, `src/platform/{Haptics,AndroidGallery}.*`, `cmake/AiMaskModels.cmake`, `cmake/aimask/NOTICE.md`, `android/{build.sh,build-deps.sh}`, `.github/workflows/android.yml`, `assets/icons/eye-off.svg`.

## JPEG XL DNGs (Apple ProRAW, iOS 17+) (2026-12-25)

- Purpose: ProRAW from iPhone 15 Pro and later stores its tiles JPEG XL compressed (DNG 1.7, compression 52546), which LibRaw cannot decode; those photos failed to open on every platform.
- Algorithm: `src/engine/JxlDng.h` parses the DNG's IFDs, decodes each JPEG XL tile with libjxl (lossless or lossy) and hands LibRaw an uncompressed copy of the file; `photon::raw::openFile` (`RawDecode.h`) routes every RAW open that decodes pixels through it. The decoded buffer is freed right after LibRaw's unpack.
- Memory: half-size decodes of linear DNGs (`ensureHalfSize`) for previews, so 48 MP ProRAW no longer runs iPhones out of memory; on iOS the heavy-job budget (`HeavyDecodeSlot`) comes from `os_proc_available_memory`.
- Build: libjxl (`-DPHOTON_ENABLE_JXL=OFF` builds without it); Android / iOS build it in their `build-deps.sh`, Ubuntu 22.04 with `scripts/build-libjxl.sh`.
- Files: `src/engine/{JxlDng.h,JxlDng.cpp,RawDecode.h,RawEngine.*,AiDenoiser.cpp,CameraLook.cpp,HdrMerge.cpp,Panorama.cpp}`, `src/managers/{PreviewManager.cpp,ThumbnailProvider.cpp,ExportManager.cpp,SystemMemory.h}` (`HeavyDecodeSlot`), `tests/auto/tst_JxlDng.cpp`, `CMakeLists.txt`, `android/build-deps.sh`, `ios/build-deps.sh`, `scripts/build-libjxl.sh`, CI workflows.

## AI denoise and AI masks on the Neural Engine (Core ML, iOS) (2026-12-25)

- Purpose: ncnn reaches the iPhone's GPU through MoltenVK or the CPU; the Neural Engine is only reachable through Core ML.
- Conversion (`cmake/CoreMLModels.cmake`, `scripts/coreml-convert.py`, macOS configure): ONNX → onnx2torch → `torch.jit.trace` → coremltools ML program (iOS 17, fp16, input `in0`, output `out0`; denoise with enumerated 512 / 256 tiles) → `xcrun coremlcompiler` → `models/<name>.mlmodelc`. SAM's bicubic upsample is replaced by an exact conv + pixel-shuffle form (5 taps per phase).
- fp16 rescale for RawNIND: its activations reach 3.7e5 (Bayer) and 1.1e9 (Linear), past fp16's 65504. The network is positively homogeneous (conv, deconv, LeakyReLU, maxpool, concat, pixel shuffle), so a power-of-two divisor per conv (target peak 1024, per-channel scales through concat) is folded into the weights; the output scale is stored as `photon.outputScale` in the model metadata and applied by `CoreMLModel`.
- Precision: denoise, ISNet and U²-Net-P in fp16 (Neural Engine); the SAM encoder in fp32 (its linear attention overflows fp16; Core ML runs it on the GPU); the SAM decoder stays on ncnn.
- Runtime: `src/engine/CoreMLModel.{h,mm}` (compute units All). In Auto (no `PHOTON_AI_DENOISE_DEVICE` override) AI denoise times Core ML against the ncnn CPU on its check tile and accepts it when the relative error is below 5e-3 and it is faster, else the GPU / CPU as before; the masks use Core ML when the `.mlmodelc` loads and fall back to the CPU for the session if a prediction fails.
- Measured (iPhone, A20 Pro): Bayer check tile 6 ms, rel. error 1.6e-3, 24 MP denoise 1.6 s (GPU 3.0-5.3 s); Linear check tile 9 ms, rel. error 2.0e-3; SAM encode 2.2 s; the first ISNet load takes ~9 s while iOS compiles it for the Neural Engine, later loads are fast.
- Files: `src/engine/{CoreMLModel.h,CoreMLModel.mm,AiDenoiser.h,AiDenoiser.cpp,AiSegmenter.cpp}`, `cmake/CoreMLModels.cmake`, `scripts/{coreml-convert.py,coreml-requirements.txt}`, `CMakeLists.txt`, `.github/workflows/ios.yml`.

## The DNG's own tone map (Apple ProRAW) and Camera Look under AgX (2026-12-25)

- Purpose: ProRAW stores Apple's local tone mapping (DNG 1.6 ProfileGainTableMap) on top of a BaselineExposure (+3.95 EV on the iPhone 18 Pro sample); without it the decode is about 4 stops dark and Photon's auto exposure is only a global stand-in. Camera Look did nothing under AgX when no AgX curve had been fitted.
- Algorithm (DNG 1.6 spec): linear Rec.2020 decode × 2^BaselineExposure → RIMM (linear ProPhoto, D50, Bradford) for the table input `clamp(w · (R, G, B, min, max), 0, 1)` → gain from the bilinearly interpolated tables (pixel-centred positions in the unrotated raw image, edges replicated, index = input × MapPointsN, linear between entries) → RGB × gain, sRGB-encoded back into the 16-bit decode.
- Placement: every develop decode (`photon::raw::applyDngProfile` after `dcraw_make_mem_image`: RawEngine load / processed image / Classic denoise source / AI mask decode, export, library previews, thumbnails, AI denoise inputs). Not HDR merges and panoramas (scene-linear frames). Such decodes take base exposure 0.
- Camera Look: the file's ProfileToneCurve (32 knots evenly spaced in sRGB-encoded input) replaces the JPEG fit. AgX: when the AgX fit is missing or rejected, `agxToneFromSceneTone` derives it: knots evenly spaced in AgX's encoded output, each one's scene value found by bisection on AgX of a neutral grey (AgX is NaN in its deepest toe, treated as 0), paired with the scene look's value. Cached looks get it on load.
- Caches: `photon::raw::decodeTag(path)` ("|gtm1" for files with a gain table map, empty otherwise) keys AI denoise products, AI mask rasters and camera looks, so other photos keep their caches.
- Measured: 48 MP in 0.35 s on 12 threads (2.5 s on one core), within 1/65535 of a direct per-pixel reference; tone map + tone curve match the embedded camera JPEG of the sample within ~2/255 mean level (sky 144.9 vs 144.7, shadows 21.8 vs 22.3).
- Files: `src/engine/{DngProfile.h,DngProfile.cpp,RawDecode.h,CameraLook.h,CameraLook.cpp,RawEngine.cpp,AiDenoiser.cpp,AiSegmenter.cpp}`, `src/managers/{ExportManager,PreviewManager,ThumbnailProvider}.cpp`, `tests/auto/{tst_DngProfile,tst_RawEngine}.cpp`, `CMakeLists.txt`, `tests/CMakeLists.txt`.

## Mobile library, albums, landscape and transitions (2026-12-29)

- Purpose: on Android and iOS the library was only the import days; phones in landscape and tablets had no layout of their own; views changed without motion.
- Library: the albums home (`PhoneAlbumsView`) has All photos, sorted by import date, shot date (EXIF, read in the library scan) or name, and user albums (create, rename, delete; import into one, move a selection there). A photo imported into an album also shows in All photos and its import day. The last sort is kept in `AppState.librarySort` / `librarySortAscending` (`library/sort`, `library/sortAscending`) on every platform.
- Selection: a horizontal `DragHandler` over the grid (`swipeSelect`) selects or deselects the range between the first and the current photo (the first photo's state decides which; a hold-picked photo always selects), auto-scrolling within 72 px of the grid's edges.
- Tablets: `AppState.tablet` (Android / iOS, shorter screen side at least 600 logical px) takes `window.phoneLayout`, with the slider lists by default (`phoneRuler` off).
- Landscape (`window.sideSheet`: phone layout, wider than tall): the sheet stands beside the photo and the tools form a column at the right edge; the ruler is vertical (`RulerScrubber.vertical`); an entry with tabs opens them as rows nested under its chip (`PhoneAdjustPanel`).
- Transitions (`AppContent` mainStack): push / pop slide with a scrim, the photo opens from its thumbnail and flies back to it; durations go through `Theme.ms` (shortened with `AppState.reduceMotion`). iOS edge swipe: a 20 px `DragHandler` at the album's left edge drives `edgeBack` (0..1) directly; released past a third or flicked faster than 600 px/s it goes back, else springs back; the grid stops taking the touch over while it runs.
- Fixes: the library scan's 512 KB iOS worker stack (test with that stack size), the Templates album menu's zero height, scene-mapped swipe-select press position, theme-tinted menu icons (`ColorMask`), the More menu opening above its button.
- Files: `content/views/{AppContent,LibraryView,PhoneAlbumsView}.qml`, `content/components/{PhoneAdjustPanel,RulerScrubber,PhotoContextMenu,CropPanel,AlbumNameDialog,AlbumPicker,PopupEnter,PopupExit}.qml`, `content/theme/Theme.qml`, `src/managers/{AppStateManager.*,FileScanner.*,LibraryAlbums.h}`, `src/platform/{Motion.*,IosMotion.mm}` (system Reduce Motion), `tests/auto/tst_AppStateManager.cpp`.
