# Changelog

All notable changes to Photon. Each release's section is published as its GitHub release notes.

## [Unreleased]

## [v0.9.3] - 2026-12-29

Android and iOS are still a preview, being tested and subject to change.

### Added

- **All photos and albums on Android and iOS:** besides the import days, the albums home has the whole library, sorted by import date, shot date or name, and albums you create, rename and delete. Photos can be imported straight into an album or moved there from a selection.
- **Swipe across photos to select them** on Android and iOS, as in iOS Photos: hold a photo and drag, or drag once selecting.
- **Tablets use the phone interface**, with the slider lists instead of the ruler by default (Settings > Editing).
- **Landscape on phones and tablets:** the photo turns with the device, the tools stand at the right edge and the ruler runs vertically. An entry with tabs (HSL, Color Grading, Detail) shows them nested under it.
- **Transitions** between views, sheets, the selection and the photos on Android and iOS (shorter with Reduce Motion).
- **Swipe from the left edge of an album back to the albums home** on iOS; the album follows the finger.
- **The Library keeps its last sort** (property and direction) across launches, on every platform.

### Fixed

- **iOS: the app did not open** with a large library: the library scan overflowed the worker thread's stack.
- **The album menu (Rename, Delete)** opened below the screen on Android and iOS.
- **Swiping to the next photo while one was loading** moved the photo under its placeholder.
- **The folder icons in the photo menu** were black instead of following the theme, and the More menu now opens above its button.
- **The crop ruler and its reset button** were not centred on phones.

## [v0.9.2] - 2026-12-26

### Fixed

- **Bulk edit, paste settings, rotate and flip lost their change on the photo open in Develop** when used from the Library: its next edit saved the old values back. That photo now takes the change through Develop, as an undoable step.

## [v0.9.1] - 2026-12-25

### Highlights

- **Apple ProRAW opens the way the iPhone rendered it:** Photon applies the local tone mapping Apple stores in the file, and Camera Look uses Apple's own tone curve.

### Added

- **Apple's tone map for ProRAW** (the DNG's ProfileGainTableMap with its BaselineExposure), on every platform and in every view: Develop, export, library previews and thumbnails, AI denoise and AI masks. Existing ProRAW edits open with brighter shadows, and their AI denoise and AI masks are computed once more.
- **Camera Look for ProRAW** uses the profile's own tone curve instead of fitting the embedded JPEG.

### Fixed

- **Camera Look did nothing with the AgX profile** on ProRAW and on photos whose AgX fit was rejected: the AgX look is now derived from the photo's look whenever it has none.

## [v0.9.0] - 2026-12-25

### Highlights

- **Apple ProRAW from iPhone 15 Pro and later opens on every platform.**
- **AI on the iPhone's Neural Engine:** AI denoise is 2-3× faster and the AI masks are quicker on iPhone and iPad. Android and iOS are still a preview, being tested and subject to change.

### Added

- **Apple ProRAW from iPhone 15 Pro and later** (iOS 17+, JPEG XL compressed DNG, lossless or lossy) opens on every platform. Older ProRAW and other DNGs worked already.
- **AI denoise and the AI masks use the Neural Engine on iPhone and iPad** (Core ML), falling back to the GPU or the CPU when Core ML cannot run them. The first Subject mask after installing takes a few seconds longer while iOS prepares the model.

### Fixed

- **iPhone: opening or denoising a 48 MP ProRAW could close the app** (out of memory): previews decode at half size, and the JPEG XL copy is freed right after decoding.

## [v0.8.1] - 2026-12-21

### Added

- **The Android APK and the iOS IPA are attached to each release**, next to the Windows installer and the Linux AppImage. Android and iOS are a preview, still being tested and subject to change. The IPA is unsigned: sign it while sideloading (Sideloadly, AltStore).

## [v0.8.0] - 2026-12-20

### Highlights

- **Photon on Android and iPhone / iPad (preview).** The same editor, with a layout made for phones: albums, a full-screen photo, and a ruler for every slider. **Android and iOS are still being tested and may change in the next releases.**
- **HEIC / HEIF photos** (the iPhone camera's format) open on every platform, wide-gamut colours included.

### Added

- **Android and iOS / iPadOS apps (preview).** Import photos from the gallery, Photos or Files into Photon's library; albums by import date; the phone Develop layout with a top bar, tool row and sheets; ruler sliders with haptics; gestures to zoom and compare; exports and edit videos saved to the gallery / Photos; AI denoise and AI masks on the device (smaller models and tiles on 4 GB phones). Tablets and wide windows get the desktop layout.
- **App icon picker** in Settings on Android and iOS (dark and light variants).
- **Reset** next to Undo / Redo on phones (undoable).
- **Remove from library** on phones: deletes Photon's copy and its edits after a confirmation; the original in the gallery / Photos stays.
- **HEIC / HEIF:** ImageIO on Apple, the system decoder on Android, libheif on Linux and Windows (`-DPHOTON_ENABLE_HEIF=OFF` builds without it).

### Changed

- **Edit videos render about 3× faster**, developing frames at the video's size instead of the photo's.
- On 4 GB devices the AI denoise models load only when a result has to be computed, one at a time, and are released after it; zooming shows a full-resolution tile of the visible area instead of decoding the whole photo again.

### Fixed

- **iPhone: AI denoise was killed at about 88%** (out of memory).
- **Phones: zooming and panning could crash** the app on 4 GB devices.
- **iOS: edit videos failed with the hardware encoder**; Android 10 refused edit videos saved under Pictures (they now go to Movies/Photon).

## [v0.7.3] - 2026-12-18

### Highlights

- **Panoramas from large sets.** Stitch dozens of photos in several rows and columns in a few minutes, with cleaner seams, and see a preview before you create it.
- **Bulk edit:** set any sliders to the same values on all the selected photos at once.
- **Folders on network drives no longer freeze the window.**

### Added

- **Bulk edit** in the photo menu (Library and Develop): a dialog with every Develop slider, Denoise included. Move a slider to include it; Apply sets the included values on every selected photo, whatever they had before.
- **Panorama dialog:** a quick preview when it opens, "Even out exposure", progress for the preview and the final stitch, and Stop / Cancel. Photos are expected in shooting order, each overlapping the next; rows and columns can go in any direction.
- **Preview rendering progress** in the Library's top bar.

### Changed

- **Panorama stitching** matches each photo with its neighbours instead of every other photo, aligns more precisely, places seams where the photos agree (no more broken lines through nearby buildings), and blends on the GPU when it fits, on several threads otherwise. A 50-photo set that never finished now takes minutes.
- The background service starts on the Welcome screen; Continue session opens the last folder.
- Buttons centre their icon and text together.
- Scrollbars stay slim whatever the system's Qt style.

### Fixed

- **Rating a photo out of the rating filter in Develop** left no photo selected and sent the filmstrip back to the start. The next photo in the filter now opens.
- **The mouse wheel could not reach the end of the filmstrip** after photos were removed from it.
- **The rating filter's first button showed "…"**; it now reads "None".
- **Opening a folder on a network mount froze the window** while it was scanned.
- The Linux build failed with the older LibRaw on Ubuntu 22.04 (v0.7.2 was not published because of it).

## [v0.7.1] - 2026-12-09

### Highlights

- **Masks and local adjustments.** Paint with a brush, draw linear and radial gradients, or pick a colour or luminance range, then adjust just that area. **AI masks** select the subject in one click, or any object you click on.
- **Spot removal:** heal, clone or content-aware fill to remove dust and distractions.
- **Virtual copies:** edit the same photo several ways without duplicating the RAW file.
- **Background mode.** Photon can run in the tray and start at login, so remote access is always ready. It restarts by itself after a crash and reopens where you left off.
- **Apple Pencil pressure** in remote mode, with adjustable sensitivity.

### Added

- **Masks** in Develop: brush (with pressure, erase, feather, flow and edge-aware refinement), linear and radial gradients, colour and luminance ranges. Each mask carries its own slider adjustments, in the preview, the export and the histogram. In brush mode Ctrl+Z removes the last stroke.
- **AI masks:** Subject selects the main subject automatically; Object selects what you click. The models run on your computer.
- **Spot removal** with heal, clone and content-aware fill; the source is found automatically.
- **Virtual copies:** "Create virtual copy" in the photo menu adds a copy with its own edits, rating and preview, using the same RAW file. Copies export as `name-copy1`, and "Remove virtual copy" deletes one.
- **Background mode:** `photon --server` runs hidden with a tray icon and remote access on. **Settings › Background & startup** turns on starting at login and shows the service's status, its last crash and Start / Stop / Restart. On the command line: `--install-service`, `--remove-service`, `--stop-service`, `--service-status`. After 5 crashes in 5 minutes it stops trying.
- **Only one Photon runs at a time:** opening Photon again shows the window that is already running.
- **Photon reopens the last photo** you were working on.
- **Remote pen pressure** (Apple Pencil) for the brush, with **Settings › Pen** to turn it off or pick a sensitivity (Low, Normal, High, Very high).
- **New folder in the remote folder picker**, for opening or exporting into a folder that does not exist yet.
- The edit video shows masks and spot removal as their own steps.

### Changed

- **Library and filmstrip thumbnails show your edits**, crop and rotation included, instead of the camera's embedded preview.
- The Export panel scrolls on small screens, such as phones in remote mode.

### Fixed

- **Crop "Original" behaved like Free.** It now keeps the photo's own aspect ratio.
- **Remote login hung after the computer restarted Photon** until the page was refreshed.
- **A full-strength dot appeared at the end of a pen stroke** when the pen stopped before lifting.
- **Progress bars had a thick fill on a thin track** on KDE.
- **A crash when switching photos** while a mask was shown.

## [v0.6.4] - 2026-11-30

### Highlights

- **White balance picker.** Click the pipette next to White Balance, then click something that should be neutral grey or white. A loupe follows the cursor with the magnified pixels, their colour and hex code, and the Temperature and Tint a click would set. Esc cancels.
- **The Temperature slider shows the camera's own white balance** (for example 5330 K) instead of a fixed 5500 K for every photo.
- **Edits are safer:** a crash while saving can no longer wipe a photo's edits, and exports never overwrite another file.

### Added

- **White balance picker** in Develop › Light, with a loupe showing the 10 × 10 pixels under the cursor, their dominant colour and what a click would set. Works in remote mode too.

### Changed

- **The RAW Temperature slider starts at the temperature the camera recorded.** Edits made before this keep exactly their look.
- **Exports never overwrite.** Exporting a photo again, a RAW+JPEG pair with the same name, or exporting into the photo's own folder now saves as `name (2).jpg` instead of replacing a file. HDR merges and panoramas keep earlier results the same way.
- **Export shows each photo's progress:** the photo's name, its step (Decoding, AI denoise, Developing, Saving) and its own bar, above the overall bar. A message at the end says how many were exported, or how many failed and why.
- **Remote mode is for your local network only.** It now listens on IPv4 only; Settings and the README say to reach it from outside through a VPN and never to expose the port.
- **Lens correction is exact at any zoom** and matches the export: it is applied to the photo itself instead of the screen.

### Fixed

- **A crash while saving could wipe a photo's edits.** Edits are now saved atomically. A damaged edits file is kept as `.bad`, and Photon tells you instead of silently starting over.
- **Failed exports were reported as done** (full disk, a folder you cannot write to).
- **Zoomed in with lens correction, the image warped and the edges streaked.**
- **Remote downloads stopped after 15 seconds**, so large videos and "download several" zips failed.
- **Cancelling an export froze the window** until the current photo was done.
- **Wrong remote passwords from many addresses were not limited**, and each attempt briefly froze the window.
- **Library previews ignored RAW temperature edits** and showed the camera's white balance.
- Faster preview: switching photos, panning, the AI denoise slider and white balance drags no longer stall the window on large photos.

## [v0.6.3] - 2026-11-21

### Highlights

- **Camera Look works on more photos.** On some photos, often night or low-key shots, the Camera Look slider did nothing even though the camera had applied its tone curve. These photos now get the camera's curve.
- **Ctrl, Alt and Shift on the remote screen**, each its own button and combinable.

### Changed

- **Remote toolbox modifiers:** Ctrl, Alt and Shift are now separate buttons. Turn on any combination; it applies to the next tap or click, and the toolbox shows it (e.g. `Ctrl+Shift`).
- **Develop always opens on a photo:** with nothing selected it opens the first photo of the folder instead of an empty view.

### Fixed

- **Camera Look did nothing on some photos.** When Photon's automatic exposure already matched the camera's mid-tones, the fitted curve was thrown away even though the camera's contrast (deeper shadows, brighter highlights) differed. Photos with no usable camera JPEG are now remembered instead of being refitted on every slider move, and the panel says the look is not available for them. Cached looks are refitted once.
- **Alt from the remote toolbox** now shows the sharpening mask while dragging Masking, Feather or Focus, as Alt does on the desktop.
- **Photon crashed when closed with a remote session active.**
- **The remote device kept showing the last screen after Photon was closed.** It now shows "Photon was closed" with a Reconnect link.

## [v0.6.2] - 2026-11-19

### Highlights

- **Photon fits every screen.** On an iPad in portrait, a phone or a narrow window, the photo now takes the full width on top and the adjustments slide up as a sheet below it (a third of the screen, drag to resize), with the panel icons as tabs. On an iPad in portrait a landscape photo gets about three times the room it had. Phones are supported for editing.
- **A tidier remote screen.** The remote tools collapse into one toolbox button you can drag anywhere; tap it and they fan out. A new Ctrl/Shift tool selects several photos with a tap.

### Added

- **Layouts by width** (phones below 640 px, tablets and small windows below 1024 px, wide from 1024 px), the same in a desktop window and on a streamed device:
  - **Develop:** on narrow screens the photo on top, the panel icons as a row of tabs and the panel as a sheet (⅓ of the height, drag the grabber to resize, double-click for ⅓). On wide screens the panel is 280 px below 1280 px.
  - **Focus mode:** Tab (or the toolbar button) hides the panels for a full view of the photo.
  - **Filmstrip:** shown and hidden from the toolbar; hidden by default on screens under 900 px tall.
  - **Histogram over the photo** on narrow screens (top right, hidden from the toolbar); the panels leave out the histogram and the camera info there, so the sheet starts with the adjustments.
  - **Top bar:** icons only below 1024 px.
  - **Library:** two photos per row on phones, with the name over the photo on small cards.
  - **Dialogs** fill the screen on phones.
- **Remote toolbox:** one round button (drag it anywhere; remembered per device). Tapped, its tools fan out: connection info, keyboard, panels (Tab) and **Ctrl/Shift for the next tap**, to pick photos one by one (Ctrl) or a range (Shift).
- **Presets:** the list scrolls by dragging; moving presets into folders by dragging is turned on with **Drag to rearrange** in the presets ⋯ menu (on by default on wide screens).

### Fixed

- **Keyboard shortcuts in remote mode** (ratings, arrows, B/Y, crop Enter/Esc, Tab) never worked.
- **The histogram stayed empty after opening a photo** until the first edit.
- **The remote screen was squeezed into a corner** on screens whose width in pixels is odd (some iPhones).
- **Remote mode on browsers without hardware H.264 decoding** could loop asking for keyframes; such browsers now get JPEG frames.
- **The iPhone's bottom bar:** the remote screen now reaches the bottom edge.
- **Upload on small phones** no longer scrolls sideways.

## [v0.6.1] - 2026-11-19

### Highlights

- **Remote mode is an order of magnitude faster on slow connections.** The screen now streams as H.264 video, encoded on the graphics card where available, instead of a JPEG per change: frames during scrolling and slider drags shrink from hundreds of KB to a few KB, and the frame rate on cellular goes from 5–6 to 25–30 fps. A sharp still follows a moment after you stop, so edits are judged at full quality.
- **Camera Look works with the AgX profile.**

### Changed

- **Remote mode streams video:** H.264 through FFmpeg (NVIDIA NVENC, AMD AMF, Intel Quick Sync or Apple VideoToolbox when present, otherwise x264), decoded in hardware by the browser (WebCodecs; iPadOS 16.4 or later), two frames in flight, a sharp JPEG still 250 ms after the screen settles. Browsers without H.264 decoding keep JPEG frames. The ⓘ readout shows which is in use.

### Fixed

- **Camera Look with AgX:** it did nothing with the AgX profile. AgX now has its own look, fitted on AgX's rendering, so at 100% both profiles land on the camera's rendering (cached looks are refitted once).
- **Home-screen icon** in remote mode: adding Photon to the iPad's Home Screen showed a screenshot instead of the logo when the certificate warning had been accepted rather than the certificate installed.
- **Photos per row** no longer goes past what fits (cells at least 200 px wide): very small cards lost their photo.

## [v0.6.0] - 2026-11-18

### Highlights

- **Edit from your iPad.** Remote mode streams the real Photon (running on your computer, with its GPU, AI denoise and folders) to a browser on another device: turn it on in Settings › Remote Access, open the address on the iPad, and edit with touch. Upload photos from the iPad straight into the open folder, and get exports back onto it (Save to Photos, AirDrop, Files).
- **Edit videos.** Export a short MP4 that plays your edit step by step, with a before/after slider at the end, ready for social media (Original, 4:5, 9:16, 16:9 and more, Full HD or 4K).
- **A real preset library.** Folders, favorites, presets that stay with one folder of photos, and import/export as `.json` or `.zip`.
- **Library photos per row** with a slider or Ctrl + scroll, and drag-to-scroll in the Develop panel and Settings.

### Added

- **Edit video:** with one photo selected, Export ▸ Format ▸ **Edit video (MP4)** ▸ Start Export opens a dialog with a playable preview of the clip.
  - **The clip:** it opens on the unedited photo, then applies each Develop group you used (Camera Look, Light, Tone Curve, …) one at a time. Each effect fades in while a label shows the group's name.
  - **Choose which edits appear one by one:** unchecked ones are applied together as **Tweaks** at the end.
  - **Ending:** a slow before/after slider across the photo. The line rests on the right, sweeps back to the left (the original) twice as fast, and after a second sweeps to the right again on the finished edit, which then holds for 3 seconds. The slider line can be hidden; the sweep stays.
  - **Label:** frosted glass, liquid glass, white or black; rounded rectangle or capsule; top, center or bottom; set in Instrument Sans.
  - **Aspect ratio:** Original, 4:5, 5:4, 16:9 or 9:16. Space around the photo is filled with a soft blurred extension of it, like on the iPhone.
  - **Resolution:** Full HD (1080p) or 4K. Crop, rotation and lens corrections apply from the first frame.
  - Videos are H.264 MP4 at near-lossless quality with standard colour tags, ready to share anywhere.
- **Preset library:**
  - **Folders:** organize presets into folders (one level). Create, rename and delete them, and move presets by dragging them onto a folder or with *Move to folder*.
  - **Favorites:** star a preset to pin it in a Favorites section at the top; the header star shows favorites only.
  - **Presets for this folder:** save a preset to *This folder* to keep it with the photos (in `.PhotonData/presets`). It only appears while that folder is open, so it does not clutter other projects. It can be copied or moved to all presets later.
  - **Import / export:** import `.json` presets or `.zip` collections, into all presets or into this folder. Export one preset as `.json`, or a folder, your favorites, all presets or this folder's presets as `.zip` with the folders kept. Names already in use get " (2)"; invalid files are skipped and counted.

- **Remote mode: use Photon from an iPad (or any browser):**
  - **Turn it on** in Settings › Remote Access: set a password, switch it on, and open one of the listed addresses on the device. Photon keeps running on the computer; its window shows that it is in use, with a **Use Photon here** button.
  - **The real Photon, streamed:** the whole app runs on the computer (GPU, AI denoise, your folders) and is drawn at the device's screen size and sharpness. Edits, presets and exports are the same as on the desktop.
  - **Touch:** tap to click, drag to drag, long-press for the right-click menu, two fingers to scroll; ⌨ opens the keyboard, a hardware keyboard works directly (Cmd works as Ctrl).
  - **Exports on the device:** an **Exports** button (top bar and Develop sidebar, only on the device) shows the folder's Export folder: view photos and videos, select several, **Share** (Save to Photos, AirDrop…) or **Download** (several as one zip).
  - **Secure:** HTTPS with Photon's own certificate (install it once on the device to remove the browser warning), a password with sign-in throttling, one device at a time. Add it to the Home Screen to run it full screen.
- **Drag to scroll** the Develop adjustments and Settings with the mouse or a finger, like the Library.
- **Upload from the device:** in remote mode, **Upload** (top bar and Develop sidebar, only on the device) adds photos from the iPad (Photos, Files, camera) to the open folder: RAW, JPEG and TIFF only, safe names, never overwriting (" (2)"). Each file shows its progress and can be cancelled; a green check or a red cross tells how it went; **Clear history** empties the list.
- **Photos per row** in the Library: a slider next to Filter (or Ctrl + mouse wheel / touchpad scroll over the grid) sets how many photos fit in a row; the photos resize to fill it. Remembered.
- **Crop Apply and Cancel buttons** at the bottom of the Crop panel, for tablets (Enter and Esc still work).
- Favorite presets show a **yellow star**.

### Fixed

- **Export progress** now advances while a video is being made, and the "export finished" event no longer repeats once more after each export.
- **Exports to a folder picked with the folder button** now go to that folder. The picker's address was used as-is, as a file:// URL.
- **Thumbnails for RAWs without a usable embedded preview** (panoramas made with earlier versions, some DNGs from other tools) are rendered from the photo itself instead of staying blank.
- **Dropdown menus** no longer show an empty first row when the first option is selected (seen with the KDE Breeze style). All dropdowns, including Settings and Export, now share Photon's own style.

### Build

- New dependency: **FFmpeg** (libavcodec, libavformat, libavutil, libswscale; with libx264 for the best quality). Fedora: `ffmpeg-devel` from RPM Fusion; Ubuntu: `libavcodec-dev libavformat-dev libavutil-dev libswscale-dev`; Windows: vcpkg `ffmpeg[x264]`. `-DPHOTON_ENABLE_VIDEO_EXPORT=OFF` builds without the edit video.
- The Instrument Sans typeface (SemiBold, SIL Open Font License) is bundled for the video's labels.
- New dependencies for remote mode: **Qt WebSockets** and **OpenSSL** (Fedora: `qt6-qtwebsockets-devel openssl-devel`; Ubuntu: the Qt WebSockets module and `libssl-dev`; Windows: the `qtwebsockets` Qt module and vcpkg `openssl`). `-DPHOTON_ENABLE_REMOTE=OFF` builds without it.

## [v0.5.1] - 2026-11-18

v0.5.1 is the first published release of this feature set: v0.5.0 was tagged but never released, because its Windows build failed.

### Highlights

- **AI denoise.** A neural network (RawNIND) removes luminance noise from RAW files (a Bayer model, and a linear model for X-Trans, Foveon, linear DNGs and other sensors), then a colour pass (chroma BM3D followed by a guided filter) cleans up colour noise. Both run once per photo in the background and are cached, so the **Noise Reduction** and **Color** sliders respond instantly. On a 24 MP photo it takes about 5–8 s on a mid-range GPU and about 25 s on the CPU.
- **Exports now match the preview.** Exports of photos that had used the History panel were rendered without any of their edits. That's fixed, along with several smaller differences between preview and export.
- **White balance up to 50,000 K** on a logarithmic temperature slider.
- **Light sliders matched to Reference.** Highlights, Shadows, Whites and Blacks were fitted to Reference's measured response on three photos. They're smooth from −100 to +100, always move in one direction, and lifts never clip.
- **Highlights and Shadows adapt locally** (edge-aware local tone mapping). Each slider moves whole regions, so texture keeps its contrast: no flat midtones or posterization, and no halos along edges.

### Added

- **Settings ▸ Denoise:**
  - **Engine:** AI (default) or Classic (BM3D). Bayer RAWs use RawNIND's Bayer model; every other RAW (Fujifilm X-Trans, Foveon, linear DNGs) uses its linear model. JPEG/TIFF files use Classic automatically: their noise has already been through the camera's processing and compression, which the AI models weren't trained on.
  - **AI denoise device:** Auto (the GPU when it gives the same result as the CPU and is faster), CPU, or a specific GPU. Takes effect without a restart.
- Detail ▸ Denoise is simplified to **Denoise**, **Noise Reduction** (luminance) and **Color** (chroma), with a progress bar while the AI runs.
- Results are cached per photo in `.PhotonData/denoise`, about 45 MB each for a 24 MP photo. Library previews reuse the cached result and never run the model.
- Bundled model: RawNIND UtNet2 by Benoit Brummer and Christophe De Vleeschouwer (UCLouvain), GPL-3.0 weights, as published by darktable-ai. Its licence and notice ship in `models/`.
- RAW temperature in Kelvin with a Planckian blue → amber track: 2000–50,000 K, with 5500 K at about a third of the track and 10,000 K at the middle.
- Click any slider's number to type a value.
- **16-bit TIFF export** (Export ▸ TIFF ▸ Bit depth).
- **Adobe RGB export:** Export ▸ Color space (sRGB / Adobe RGB). Exports embed the matching ICC profile.

### Changed

- **Light sliders** (Exposure, Contrast, Highlights, Shadows, Whites, Blacks, Clarity), measured on synthetic test images:
  - **Exposure:** no jump when crossing 0. Previously +0.01 EV darkened whites. Highlights now roll off smoothly towards white.
  - **Contrast:** an S-curve that pivots at mid-grey, in whole steps. Previously +Contrast darkened almost the whole photo.
  - **Shadows:** strongest in the deep shadows (~3 %), fading out by mid-grey. About −1.9 / +2.2 stops at ±100, so it really recovers dark areas, and lifted regions keep their local contrast.
  - **Highlights:** broad, from about 25 % brightness up to white, peaking around 57 %. About ±1 stop at ±100. Near-white areas darken with their surroundings (no white blobs).
  - **Whites:** + brightens progressively more towards the top and accelerates near +100 without blowing out. − pulls the brightest tones down progressively (about −0.55 stops at white).
  - **Blacks** is a black point: − crushes the darkest tones to black, + lifts the output black.
  - **Highlights and Shadows adapt locally:** they follow an edge-aware map of the photo's brightness, not each pixel's own value. Texture inside a region keeps its detail (fabric folds included), and the effect stops at edges without halos.
  - **No clipping from lifts:** Highlights, Shadows, Whites and Clarity lifts roll off towards white per pixel, so bright whites no longer blow out, including at the first step of the slider.
  - Deep shadows can now be lifted further (the noise-protection cap starts at 0.2 % brightness instead of 2 %).
  - **Clarity** only changes local detail, so flat areas stay untouched. It no longer clips whites, and it fades out in the deepest shadows.
  - Moving neighbouring sliders in opposite directions can no longer invert tones.
  - Existing edits that use these sliders will look somewhat different.
- The preview now renders from the full 16-bit image, so gradients don't band when sliders are pushed hard.
- **Highlight recovery:** RAWs are decoded with the sensor's full range. Before, the brightest ~1 % was clipped at decode. The usual brightness is restored with a soft highlight shoulder, so near-blown areas keep their detail and can be brought back with −Exposure / −Highlights / −Whites. Very bright tinted areas fade to white instead of keeping a colour cast. Photos look slightly different, with softer highlights.
- **Wide-gamut colour:** editing happens in Rec.2020, so colours outside sRGB (saturated flowers, neon, deep skies) are no longer clipped at decode. They're mapped into the output gamut only at the end, preserving hue and brightness, and an Adobe RGB export keeps them where Adobe RGB can. JPEG/TIFF files with an embedded profile (Adobe RGB, Display P3, …) keep their gamut too.
- **Clarity** now works like Reference: it adds local contrast at a larger scale (about 1–2 % of the image) in shadows and midtones, and −Clarity smooths midtones and highlights.
- **Classic denoise adapts to each photo:** it measures the photo's noise, and the slider scales from that: 50 removes the measured noise, 100 removes twice as much. Before, it assumed far more noise than real photos have and smeared detail into blocks. The Color slider works the same way on colour noise.
- **Camera Look** sits above Light in the Develop panel.
- **Export panel:** each setting (Format, Color space, Bit depth or Quality, Output folder) has its own full-width line, so switching format no longer moves the other controls.
- **Settings ▸ Clear Cache** deletes all generated data for the workspace (thumbnails, previews, camera looks, AI denoise results), not only thumbnails. Edits and ratings are kept.
- AI denoise results are cached at full 16-bit precision (about 63 MB per 24 MP photo, up from ~45 MB), so lifted shadows stay smooth.

### Fixed

- **Export ignored edits:** export, library previews, copy/paste settings and batch rotate/flip read the history marker instead of the current edit state. Exports came out unedited, and batch edits could wipe a photo's history.
- **Export now matches the preview:**
  - Clarity and the local-contrast radii are now the same in the preview (at any zoom) and in the export. The preview's radius used to shrink when zooming in, and the export measured local detail differently, so +Clarity darkened deep shadows more in the export.
  - The highlight reference is measured the same way as in the preview. Export always used 1.0 before, which changed Exposure and the Highlights/Shadows/Whites/Blacks/Clarity sliders.
  - Sharpness (with masking, feather and focus detect), Structure, Dehaze, Centrè, Film grain and Vignette are now applied on export.
  - Denoise, lens corrections and crop/rotation run before the edits, as in the preview, so Vignette and Centrè follow the cropped frame.
  - Lens vignetting correction no longer over-brightens corners.
- **Preview denoise:** the preview no longer denoises with Denoise switched off, and no longer adds extra smoothing on top of the finished Classic result.
- **Film grain** now looks the same at any zoom level and export size.
- **AI denoise** no longer brightens and saturates photos (more so with Color): results cached under the previous decode are recomputed.
- **Library previews** now include the Camera Look.
- **Crop/rotate** no longer snaps back to the original frame after denoising.
- **Ratings** survive edits, and the rating filter applies the chosen operator (=, >, ≥, <, ≤) correctly.
- **Crashes and hangs:**
  - AI denoise on the GPU could crash Photon the first time it compiled its shaders: two different copies of the shader compiler were mixed in the build. After such a crash Photon quietly used the CPU from then on.
  - Closing Photon while library previews were rendering could crash.
  - The AppImage bundled an outdated Vulkan library that crashed GPU denoise on current NVIDIA drivers. It now uses the system's. If GPU setup ever crashes, the next session falls back to the CPU automatically.

### Build

- New dependency: ncnn 20261020, fetched from a pinned source release during configure and built with Vulkan. The model is downloaded and converted with pnnx during configure, all verified by SHA-256, so **the first configure needs network access**.
- New options: `PHOTON_ENABLE_AI_DENOISE`, `PHOTON_BUNDLE_AI_MODEL` and `PHOTON_AI_MODEL_SOURCE_DIR`. Runtime overrides: `PHOTON_AI_MODEL_DIR` and `PHOTON_AI_DENOISE_DEVICE`.
- Qt ShaderTools is now a build-time dependency only. Photon no longer links `libQt6ShaderTools` at runtime.
- Windows: the test suite builds again (two test variables were named `near` and `far`, which the Windows headers define as macros).

## [v0.4.0] - 2026-10-13

Calibration panel, coloured sliders, before/after compare modes, parametric tone curve, history panel with process version, lensfun corrections, HDR merge and camera-look fitting (Phase 40).
