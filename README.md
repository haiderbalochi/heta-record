# Heta Record

**Heta Record** is a lightweight, native desktop screen and window recorder built in **C++17**, **Qt 6 Widgets**, and **FFmpeg** for **Linux Mint 22 (Ubuntu 24.04)** and **Windows 10/11 (64-bit)**.

Designed specifically to remain responsive on low-resource PCs (~4 GB RAM, dual-core CPUs, and integrated graphics such as Intel HD 3000), Heta Record avoids Electron, Chromium, and heavy background runtimes while providing genuine native capture, independent audio routing, and post-recording Lanczos resolution upscaling.

---

## Key Features

- **Native Capture Backends**
  - **Linux (X11):** Display capture via `XShm` + `XRandR` (multi-monitor aware, cursor overlay via `XFixes`) and isolated application window capture via `XComposite` backing pixmaps (records only the target window, handles resize, minimize, and close safely).
  - **Linux (Wayland):** Native `org.freedesktop.portal.ScreenCast` over `QtDBus` + `PipeWire` video stream capture.
  - **Windows 10/11 x64:** Native DXGI Desktop Duplication multi-monitor display capture (with automatic GDI `BitBlt` fallback) and Win32/GDI/DWM window capture (`PrintWindow` with `PW_RENDERFULLCONTENT` + `DWMWA_CLOAKED` filtering).
- **Independent Dual-Bus Audio Capture**
  - **Desktop Audio:** PulseAudio/PipeWire monitor capture on Linux; WASAPI loopback on Windows.
  - **Window Audio (App-Specific):** PipeWire per-application node-info linking on Linux; WASAPI Process Loopback (`VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK`) on Windows 10 Build 20348+ and Windows 11.
  - **4 Independent Modes:** Window Audio ON / Desktop OFF, Window OFF / Desktop ON, Both ON, or Both OFF, with independent volume sliders and live dB level meters.
  - **Honest Capability Reporting:** When the underlying session or OS version cannot isolate application audio (e.g., pure PulseAudio without PipeWire, or Windows 10 builds earlier than 20348), Heta Record reports the limitation clearly and offers Desktop Audio instead.
- **Resolutions, Smart Presets & Low-End PC Friendly Defaults**
  - **Recording Resolutions:** `360p (640x360)`, `480p (854x480 Default)`, `720p HD (1280x720)`, and `1080p Full HD (1920x1080)` with any frame rate (`15`, `20`, `24`, `30`, or `60 FPS`), selectable independently regardless of hardware with real-time workload estimation.
  - **Optional Performance Presets:** *Low-End (480p @ 24 FPS / 360p @ 20 FPS)*, *Balanced (720p @ 30 FPS)*, *High Quality (1080p @ 30 FPS)*, and *High FPS (720p / 1080p @ 60 FPS)* — all remaining freely editable manually.
  - **Encoding Quality & Hardware Detection:** H.264 (`libx264` with configurable preset + CRF or target bitrate, or detected hardware encoders such as NVENC, Intel QSV, AMD AMF, or Windows Media Foundation with automatic `libx264` fallback).
  - Aspect-ratio-preserving scaling (never stretches video; adapts cleanly if a window resizes), monotonic CFR-snapped timestamps, bounded frame queues, optional Capture Diagnostic Mode, and real capture/encoding FPS reporting.
- **Post-Recording Enhancement & Export**
  - Completion screen showing preview, resolution, duration, size, and filename.
  - Optional post-recording enhancement to **720p HD** or **1080p Full HD** using FFmpeg deblocking (`deblock=filter=weak`), **Lanczos** resampling, optional halo-free mild sharpening (`cas` / `unsharp`), and optional lightweight denoising (`hqdn3d`) while preserving aspect ratio, audio sync, and the original file.
  - Export dialog with folder selection, disk space validation, permission checks, and remembered export directory.
- **Recordings Library & Themes**
  - Dedicated library tab with thumbnails, metadata, built-in lightweight video preview player, system player launch, rename, delete confirmation, re-export, and re-enhance.
  - Instant **Dark Theme** and **Light Theme** switching persisted across restarts.

---

## Project Architecture

```text
src/
  app/          Application entry point & QTranslator setup
  ui/           ThemeManager, IconHelper, MainWindow, pages/, dialogs/, widgets/
  recorder/     RecordingSession coordinator (capture + audio + encoder)
  capture/      ICaptureBackend, CaptureFactory, linux/ (X11 & Wayland), windows/ (Win32/DXGI)
  audio/        IAudioBackend, AudioMixer, AudioFactory, linux/ (Pulse/PipeWire), windows/ (WASAPI)
  encoder/      FFmpegEncoder (libavformat/libavcodec/swscale/swresample), HardwareEncoderDetector
  enhancement/  VideoEnhancer (libavfilter Lanczos + deblock + CAS/unsharp + hqdn3d)
  storage/      VideoProbe, StorageManager, RecordingLibrary
  settings/     AppSettings (persistent QSettings)
  utilities/    Logger, FormatUtils, DiskUtils, CaptureDiagnostics
packaging/
  linux/        .desktop entry & build_deb.sh -> HetaRecord-1.0.1-amd64.deb
  windows/      heta-record.rc & Inno Setup installer.iss -> HetaRecord-Setup-x64.exe
```

---

## Installation

### Linux Mint 22 / Ubuntu 24.04 (`.deb`)

```bash
sudo apt install ./HetaRecord-1.0.1-amd64.deb
```

Launch from your Applications menu (**Heta Record**) or terminal:

```bash
heta-record
```

### Windows 10 / 11 (`.exe`)

1. Run `HetaRecord-Setup-x64.exe`.
2. Follow the installation wizard (no administrator privileges required for per-user install).
3. Launch **Heta Record** from the Start Menu or Desktop shortcut.

---

## Building from Source

### Linux (Linux Mint 22 / Ubuntu 24.04)

Install build dependencies:

```bash
sudo apt update && sudo apt install -y \
  cmake ninja-build dpkg-dev \
  qt6-base-dev qt6-svg-dev \
  libavcodec-dev libavformat-dev libavutil-dev \
  libswscale-dev libswresample-dev libavfilter-dev \
  libx11-dev libxext-dev libxfixes-dev libxrandr-dev \
  libxcomposite-dev libxdamage-dev \
  libpulse-dev libpipewire-0.3-dev
```

Configure, build, and run tests:

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
ctest --test-dir build --output-on-failure
```

Build the `.deb` installer package:

```bash
chmod +x packaging/linux/build_deb.sh
./packaging/linux/build_deb.sh
# Outputs: HetaRecord-1.0.1-amd64.deb
```

### Windows 10 / 11 (MSVC + CMake + Inno Setup 6)

Prerequisites:
- Visual Studio 2022 (Desktop development with C++)
- Qt 6 (including `qtsvg`)
- FFmpeg shared dev SDK (e.g. `ffmpeg-n8.1-latest-win64-gpl-shared-8.1.zip` from FFmpeg-Builds extracted to `C:\ffmpeg`)
- Inno Setup 6 (`ISCC.exe`)

Build and package from an **x64 Native Tools Command Prompt**:

```bat
cmake -S . -B build-win -G Ninja -DCMAKE_BUILD_TYPE=Release -DFFMPEG_ROOT=C:\ffmpeg
cmake --build build-win
ctest --test-dir build-win --output-on-failure

mkdir dist-win64
copy build-win\heta-record.exe dist-win64\
copy C:\ffmpeg\bin\*.dll dist-win64\
windeployqt.exe --release --no-translations dist-win64\heta-record.exe
"C:\Program Files (x86)\Inno Setup 6\ISCC.exe" /DDistDir=dist-win64 packaging\windows\installer.iss
```

Automated native Linux and Windows builds are also configured in [`.github/workflows/build.yml`](.github/workflows/build.yml).

---

## Troubleshooting

- **Window Audio shows "Waiting for app audio stream..." on Linux:**
  Per-application audio capture uses PipeWire and attaches as soon as the selected application opens an audio playback stream. Ensure `pipewire` and `pipewire-pulse` are running (`pactl info` should show `PulseAudio (on PipeWire ...)`).
- **Window Audio unavailable on Windows 10:**
  WASAPI Process Loopback requires **Windows 10 Build 20348 or newer** (or Windows 11). On older Windows 10 builds, enable **Desktop Audio** instead.
- **High CPU usage on older dual-core PCs:**
  Keep **Low Resource Mode** enabled in **Settings -> Performance**, disable **Enable Live Preview** while recording games, and use **480p @ 24 or 30 FPS** with the `ultrafast` x264 preset.
- **Wayland shows a system picker instead of a window list:**
  Wayland compositors restrict arbitrary window enumeration for security. Use **Open Wayland System ScreenCast Picker** to authorize your window or display via `xdg-desktop-portal`.
