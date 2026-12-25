# Photon

---

[![Build and Release](https://github.com/skipperoo/Photon/actions/workflows/build.yml/badge.svg)](https://github.com/skipperoo/Photon/actions/workflows/build.yml)

## What is this and who is this for?

Photon is an open source RAW image editor, focused on ease of use and performance. It runs on Linux and Windows, with Android and iPhone/iPad apps in preview.
I'm an occasional photographer and lately I've been using the mobile version of Lightroom to edit my photos as it is free and has all the features I need, but unfortunately it does not run on Linux.

If you are looking for a modern, quick photo editor that also does the heavy lifting (AI denoise, AI masks, local adjustments, HDR and panoramas), this might be for you.

![Photon's Develop view](website/site/assets/shots/develop.webp)

## Download

Get the latest release from [GitHub releases](https://github.com/skipperoo/Photon/releases/latest):

| Platform | File | Needs |
| --- | --- | --- |
| Linux | `Photon-x86_64.AppImage` | 64-bit PC, Vulkan GPU |
| Windows | `Photon-<version>-win64.msi` | Windows 10 or 11, Vulkan GPU |
| Android (preview) | `Photon-arm64-v8a.apk` | Android 9+, 64-bit ARM |
| iPhone and iPad (preview) | `Photon-iOS-unsigned.ipa` | iOS 17+, [sideloaded](#installing-on-iphone-and-ipad) (iloader works on Linux) |

> [!NOTE]
> The Android and iOS apps are still under testing and may change between releases.

On Linux, make the AppImage executable (`chmod +x Photon-x86_64.AppImage`) and run it. On Android, allow installs from your browser when asked.

### Installing on iPhone and iPad

Photon isn't on the App Store, so the IPA is sideloaded: a tool on your computer signs it with your own Apple Account (a free one works) and installs it.

1. Install [iloader](https://github.com/nab138/iloader) (Linux, Windows, macOS; on Linux it needs `usbmuxd`), [Sideloadly](https://sideloadly.io) or [AltStore](https://altstore.io) (AltServer) on your computer. For Sideloadly and AltStore on Windows, also install iTunes and iCloud from Apple's website.
2. Connect the iPhone with a cable and trust the computer.
3. iloader: sign in with your Apple Account and import the IPA. Sideloadly: drag `Photon-iOS-unsigned.ipa` onto it, enter your Apple Account and click Start. AltStore: install AltStore from AltServer's menu, then add the IPA in AltStore › My Apps › +.
4. On the iPhone, turn on Settings › Privacy & Security › Developer Mode (it restarts), then trust your account in Settings › General › VPN & Device Management.

With a free account the app must be re-signed every 7 days (AltStore does it on its own over Wi-Fi; with iloader or Sideloadly, install again: your library stays), and you can have 3 sideloaded apps at a time.

## Features

**Editing**

- RAW decoding with LibRaw: most cameras, Bayer and X-Trans, plus DNG, HEIC/HEIF, JPEG and TIFF
- Apple ProRAW (iPhone 15 Pro and later: JPEG XL compressed DNGs), with the tone map Apple stores in the file and Apple's tone curve as the Camera Look
- GPU-accelerated preview (Vulkan / Metal through Qt RHI): sliders update while you drag
- Non-destructive editing: JSON sidecars next to your photos, full undo/redo history per photo
- Linear Rec.2020 working space, Normal and AgX tone profiles, Camera Look (the camera's own rendering, fitted from the embedded JPEG) under both
- White balance in Kelvin with a picker, exposure, contrast, highlights, shadows, whites, blacks
- Tone curve, 8-band HSL, colour grading (shadows/midtones/highlights), calibration, vibrance and saturation
- Sharpening, clarity, structure, dehaze, film grain and vignette
- AI denoise (RawNIND, Bayer and linear models) and a classic denoiser
- Local adjustments: brush, linear and radial gradients, colour and luminance ranges, AI Subject and Object masks
- Spot removal: heal, clone and content-aware fill
- Crop, straighten, rotate and flip; lens corrections from lensfun (distortion, colour fringing, vignetting)
- HDR merge and panorama stitching into an editable DNG

**Library and output**

- Ratings and filters, virtual copies, copy and paste of edits, bulk edits across a selection
- Presets library with folders and import/export
- Export to JPEG or TIFF (8 or 16 bit, sRGB or Adobe RGB)
- Edit video: an MP4 of the edit applied group by group
- Live histogram (RGB / luma) and EXIF metadata

**Platforms**

- Linux and Windows desktop app, with a background mode (tray icon, starts at login)
- Remote mode: the whole editor in a browser on a tablet, phone or another computer on your network
- Android and iPhone/iPad apps with a phone layout (albums, a full-screen photo, a ruler for every slider) and a tablet layout; AI runs on the Neural Engine on recent iPhones and iPads
- Themes (light/dark, accents) and alternative app icons

## Current state

Not having much experience with both Qt6 and how RAW images work, I used both Gemini and Copilot to kickstart the project, shrinking down months of full time research and work.

> [!NOTE]
> From the first day of development I wanted to implement things as fast as possible to get a working application and start editing my photos on Linux, for this reason I skipped chores and code hygiene practices, but now I will slow down to clean up the project and fix all the little things and inconsistencies that annoy me.

## Building from source

### Prerequisites

- CMake 3.16+
- Qt 6.8+ (Quick, ShaderTools, RHI; WebSockets for remote mode)
- LibRaw, OpenCV, lcms2
- A Vulkan-capable GPU
- Optional, each with a `-DPHOTON_ENABLE_…=OFF` switch: FFmpeg (edit video), libheif (HEIC), libjxl (ProRAW), OpenSSL (remote mode)
- The first configure downloads ncnn and the AI models, so it needs network access (`-DPHOTON_ENABLE_AI_DENOISE=OFF` builds without them)

### Build

To build Photon:

```bash
mkdir -p build && cd build
cmake -DCMAKE_BUILD_TYPE=Release ..
make -j$(nproc)

# To run it
./Photon
```

Android and iOS builds have their own scripts (`android/build.sh`, `ios/build-deps.sh` and `ios/build.sh`); see [AGENTS.md](AGENTS.md) for every option.

## Remote mode

Settings › Remote Access lets you use Photon from a browser on another device (an iPad, a phone) on the same network.

> [!WARNING]
> Remote mode is for your local network only. Never expose its port to the internet: no port forwarding, no public address. To use Photon away from home, connect your device to your network through a VPN (WireGuard, Tailscale, your router's VPN) and open the local address. Photon listens on IPv4 only.

## Credits

- [RapidRaw](https://github.com/CyberTimon/RapidRAW) - Inspired the UI and the workflow of the application
- [Darktable](https://github.com/darktable-org/darktable) - Helped building and polishing some of the logic.
- [lensfun](https://github.com/lensfun/lensfun) - Lens profiles
- [RawNIND](https://github.com/trougnouf/nind-denoise) - AI denoise model; [ISNet](https://github.com/xuebinqin/DIS) and [EfficientViT-SAM](https://github.com/mit-han-lab/efficientvit) - AI masks

## Why another editing tool?

I've always used Lightroom to edit my photos and I never found a valid alternative: tools like Rawtherapee and Darktable are for sure very capable and powerful, but I find them unnecessary complex to perform simple edits.
Searching for alternatives on GitHub I found RapidRaw, a very promising editor with a stunning UI and some very powerful capabilities. I gave it a shot and I really liked it, especially the UX that allowed me to quickly edit my last shooting session. However, while the editing workflow is exceptional, I found the performance disappointing, even on a laptop with a dedicated GPU: the preview takes a lot of time to render, the adjustment are applied slowly and the overall experience is laggy.
For these reasons I decided to start this journey, choosing to use QT6 and C++, which I think it's a better tool for implementing an high performance photo editor.
