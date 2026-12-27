# LLCV for Linux

> [한국어](README.ko.md)

LLCV shows video and audio from USB (UVC/V4L2) HDMI capture devices with low
latency. This is a Linux rewrite, by Meo-hong, of the Windows LLCV 2.6.0 viewer
by [seria-aa](https://github.com/seria-aa/LowLatencyCaptureViewer). The
reference device is the AVerMedia Live Gamer ULTRA S GC553Pro. The reference
desktop is Ubuntu 26.04 (GNOME, Wayland).

> **Maintained separately from the original LLCV.** The Linux port is
> developed, released and supported by Meo-hong in
> [Meo-Hong/LLCV-for-Linux](https://github.com/Meo-Hong/LLCV-for-Linux). It is
> not an official release of the original project, and the original author
> does not maintain it. Report Linux problems in
> [this repository's issues](https://github.com/Meo-Hong/LLCV-for-Linux/issues),
> not in the original repository.

## What's new in 2.6.0

- **HDR10 (P010) frame interpolation**: RIFE now interpolates P010 video. With
  HDR output the originals stay 10-bit, and generated frames are made from
  8-bit PQ RGB, with the unchanged parts restored to the original's 10-bit
  values. See [Frame interpolation](#frame-interpolation).
- **Auto-detect FPS for HDR10**: P010 is captured at 60 Hz without the 120 Hz
  check and interpolated 30 → 60 or 60 → 120 fps. See
  [Auto-detect FPS](#auto-detect-fps).
- **Less RIFE GPU memory**: the previous and current frames are kept as RGBA8
  and the final synthesis runs directly in the Vulkan bridge.
- **Reopen a silent capture device**: when no video arrives for more than
  5 seconds during playback, the same device is reopened once. Not while
  recording.

Full list: [release notes](release-notes/v2.6.0.md). 2.5.6 added
[forced frame rates](#forced-frame-rates) in the list, a notice when no audio
arrives and a capture start retry ([2.5.6 notes](release-notes/v2.5.6.md)). 2.5.2 added
[Auto-detect FPS](#auto-detect-fps) for RIFE frame interpolation and the
source → shown FPS counter ([2.5.2 notes](release-notes/v2.5.2.md)). 2.5.1 added the
[FPS counter](#fps-counter) (F), picture changes in Tab and steadier
interpolation ([2.5.1 notes](release-notes/v2.5.1.md)). 2.4.0 added
[RIFE frame interpolation](#frame-interpolation) (F7) and the MP4 length index
([2.4.0 notes](release-notes/v2.4.0.md)). 2.2.1 added CMAA2
correction, HDR10 upscaling and the report ZIP ([2.2.1 notes](release-notes/v2.2.1.md)).
2.1.9 added RGB and UYVY
input ([2.1.9 notes](release-notes/v2.1.9.md)). 2.1.7 added
[CMAA2 → NIS upscaling](#upscaling) (F6), a separate SDR color range and strict
explicit frame rates ([2.1.7 notes](release-notes/v2.1.7.md)). 2.1.4 made F2 open the
default settings page and fixed lost packets at the end of a recording
([2.1.4 notes](release-notes/v2.1.4.md)). 2.1.3 added [recording](#recording)
(F9), [playback mute](#playback-mute) (M), unlisted 30 fps requests and
fullscreen video size and position ([2.1.3 notes](release-notes/v2.1.3.md),
[2.1.3.1 notes](release-notes/v2.1.3.1.md)).

| Area | Windows build | Linux build |
| --- | --- | --- |
| Video capture | DirectShow | V4L2 memory-mapped buffers, latest frame first |
| Presentation | D3D11 / DXGI | OpenGL 3.3 (EGL on Wayland, GLX on X11), or OpenGL ES 3.0 |
| Color conversion | D3D11 Video Processor | GLSL shaders, BT.601/709/2020, limited/full range |
| Upscaling | CMAA2 → NIS or NVIDIA VSR | CMAA2 → NIS (OpenGL 4.3 compute shaders) |
| Frame interpolation | RIFE Vulkan or NVIDIA VFG | RIFE Vulkan (ncnn) with OpenGL shared textures, x86_64 |
| HDR10 | P010 + DXGI HDR10 | P010 + Wayland `wp_color_management_v1`, or tone mapping |
| MJPEG | Media Foundation | libjpeg-turbo (decoded to YUV planes) |
| Audio | WASAPI / ASIO | SDL3 audio on PipeWire |
| UI | Win32 + Direct2D | Dear ImGui 1.92 (bundled), Pretendard font; Korean, English, Japanese, Spanish and Brazilian Portuguese |
| Settings | `%LOCALAPPDATA%` | `~/.config/llcv/settings.ini` |
| Logs | `%LOCALAPPDATA%` | `~/.local/state/llcv/logs/` |
| Screenshots | Pictures | `$XDG_PICTURES_DIR/LLCV/` |
| Recording | Media Foundation | FFmpeg: NVENC, VA-API, x264, x265, SVT-AV1 |
| Recordings | Videos | `$XDG_VIDEOS_DIR/LLCV/` |
| Updates | In-app update check | APT repository (`.deb`) |

Not available on Linux: NVIDIA VSR (CMAA2 → NIS is available), NVIDIA VFG frame
interpolation (RIFE Vulkan is available), the playback GPU choice (the GPU
that runs the display is used), WASAPI Exclusive, ASIO, console LPCM 5.1,
the exclusive fullscreen and Compatibility (Blt) presentation modes (see
[Fullscreen](#fullscreen)), window edge snapping and rounded corners (the
compositor or window manager handles them), and the in-app update check (the
package manager handles updates).

## Install

Download the file for your system from
[Releases](https://github.com/Meo-Hong/LLCV-for-Linux/releases/latest).

| File | Install on | Command |
| --- | --- | --- |
| `llcv_2.6.0_amd64.deb` | Ubuntu 22.04 to 26.04, Debian 12 and 13, Linux Mint, Pop!_OS, Zorin OS, elementary OS, LMDE, Kali | `sudo apt install ./llcv_2.6.0_amd64.deb` |
| `llcv_2.6.0_arm64.deb` | Raspberry Pi OS 64-bit, Debian 12 and 13 (arm64) | `sudo apt install ./llcv_2.6.0_arm64.deb` |
| `llcv_2.6.0_raspberrypi-32bit_armhf.deb` | Raspberry Pi OS 32-bit (trixie) | `sudo apt install ./llcv_2.6.0_raspberrypi-32bit_armhf.deb` |
| `llcv-2.6.0-1.x86_64.rpm` | Fedora, Nobara, RHEL, Rocky Linux, AlmaLinux 9 and 10 | `sudo dnf install ./llcv-2.6.0-1.x86_64.rpm` |
| `llcv-2.6.0-1-x86_64.pkg.tar.zst` | Arch Linux, Manjaro, EndeavourOS | `sudo pacman -U ./llcv-2.6.0-1-x86_64.pkg.tar.zst` |

- Installing a `.deb` also registers the LLCV APT repository, so later
  versions arrive through `apt upgrade` or Software Updater. For `.rpm` and
  Arch, download the new file from Releases.
- `SHA256SUMS` on the release page checks the downloads:
  `sha256sum -c SHA256SUMS --ignore-missing`.
- The notice "Download is performed unsandboxed as root" when installing from
  your home folder is harmless.
- Remove with `sudo apt remove llcv` (`sudo apt purge llcv` also removes the
  repository entry), `sudo dnf remove llcv` or `sudo pacman -R llcv`.

## Supported systems

| Distribution | File | HDR output | Tested |
| --- | --- | --- | --- |
| Ubuntu 26.04 | amd64 `.deb` | yes (GNOME 48 or newer) | **runs on real hardware**, APT updates work |
| Ubuntu 24.04, Linux Mint 22, Pop!_OS 24.04, Zorin OS 18 | amd64 `.deb` | no (GNOME 46) | build, install check |
| Ubuntu 22.04, Linux Mint 21, Pop!_OS 22.04, Zorin OS 17, elementary OS 7 | amd64 `.deb` | no (GNOME 42) | build, install check, recording check (container) |
| Debian 13, Kali | amd64 `.deb` | yes (GNOME 48 / KDE Plasma 6) | install check |
| Debian 12, LMDE 6 | amd64 `.deb` | no (GNOME 43) | install check |
| Raspberry Pi OS 64-bit (bookworm, trixie) | arm64 `.deb` | no | build |
| Raspberry Pi OS 32-bit (trixie) | armhf `.deb` | no | build |
| Fedora 43 or newer, Nobara | `.rpm` | yes (GNOME 48 or newer / KDE Plasma 6) | build, install check, recording check (Fedora 44, container) |
| RHEL, Rocky Linux, AlmaLinux 9 and 10 | `.rpm` | no (GNOME 40 / 47) | build, install check |
| Arch Linux, Manjaro, EndeavourOS | `.pkg.tar.zst` | yes (GNOME 48 or newer / KDE Plasma 6) | build |

"Install check" means the package manager accepted the package and its
dependencies; the app itself was not run on that system. On RHEL, Rocky Linux
and AlmaLinux 9, enable the CRB repository first
(`sudo dnf config-manager --set-enabled crb`); it holds libjpeg-turbo. HDR output needs a
Wayland session. Raspberry Pi OS 32-bit needs a Raspberry Pi 2 or newer; Pi
Zero and Pi 1 are not supported, and Raspberry Pi OS bookworm 32-bit is not
supported.

| GPU | Driver | Presentation | HDR10 passthrough (Wayland) | Tested |
| --- | --- | --- | --- | --- |
| NVIDIA | proprietary | OpenGL 3.3 | when the driver offers a 10-bit EGL buffer | **real hardware (GeForce RTX 2070)** |
| AMD | Mesa | OpenGL 3.3 | yes | not yet |
| Intel | Mesa | OpenGL 3.3 | yes | not yet |
| Raspberry Pi 4/5 | Mesa v3d | OpenGL ES 3.0 | no (the Pi desktop has no color management) | not yet |

When desktop OpenGL 3.3 is not available, LLCV switches to OpenGL ES 3.0
automatically. On a Raspberry Pi, MJPEG is decoded by the CPU, so prefer NV12
or YUY2 at 1080p; 4K MJPEG is too heavy for a Pi 4.

The HDR path does not depend on the driver's own color-management support.
LLCV tags its window with `wp_color_management_v1` itself, so the compositor
does the HDR work. The driver only has to provide a 10-bit buffer. Without
one, Auto mode tone maps to SDR.

NVIDIA on Wayland needs the EGL Wayland platform library. Debian and Ubuntu
ship it in `libnvidia-egl-wayland1`. Arch ships it in `egl-wayland`, which
`nvidia-utils` already depends on. Fedora and EL ship it in `egl-wayland`
(RPM Fusion or the NVIDIA repository installs it with the driver).

When HDR is not available, the app says so and gives the reason. The reason
appears in Settings → Video → HDR, in the F1 help, in the Tab diagnostics,
and in a message when an HDR session starts. HDR signals are then shown as
SDR.

### Capture modes (GC553Pro)

| Resolution | NV12 (uncompressed) | MJPEG | P010 (HDR) |
| --- | --- | --- | --- |
| 1920 × 1080 | up to 120 fps | 240 fps | up to 60 fps |
| 2560 × 1440 | up to 60 fps | 120 / 144 fps | up to 30 fps |
| 3840 × 2160 | up to 30 fps | 60 fps | not offered |

The frame rate list in the settings comes from the device for the selected
resolution and format. P010 needs Linux 7.1 or newer (see [HDR](#hdr)).

### Explicit frame rates

**Auto (recommended)** picks the highest uncompressed rate. When the pixel
format is Auto as well, LLCV compares the uncompressed formats only up to
60 fps, picks the faster one (NV12 on a tie) and opens its highest rate. For
example, NV12 up to 10 fps and YUYV up to 60 fps starts with YUYV, while
NV12 at 60 fps and YUYV at 120 fps starts with NV12. When no uncompressed
format reaches 60 fps and MJPEG is faster, the settings show **Higher FPS
available with MJPEG (N fps) under Pixel format.**

When a specific rate is selected, LLCV asks the driver for exactly that rate:

- If the device does not list it for the selected resolution and format (for
  example after changing the resolution), the list shows it as
  **(unsupported)**, a warning appears and Start stays off until another rate
  is chosen. LLCV never switches to a nearby rate by itself.
- If the driver applies a different rate on Start, startup stops with a notice.
- While playing, the Tab diagnostics add **above requested N** next to the
  input rate when the device delivers well above the requested rate for
  several seconds. The log records the same.

### Forced frame rates

When the device does not list 40 or 30 fps for the selected resolution and
format, the frame-rate list ends with **40 fps (forced)** and
**30 fps (forced)**, shown in the accent color. When the device lists the
rate, choose the ordinary entry.

- It is a direct request, not a support confirmation. Support depends on the
  device, resolution and pixel format.
- On **Start**, LLCV checks that the driver actually set that rate. If the
  driver rejects it or sets another rate, LLCV does not fall back to another
  rate; startup stops with a notice to select **Auto** or a listed rate.
- It does not interpolate frames, lock a game to 40 fps, or replace VRR. A
  40 fps game can also be viewed with 120 fps capture, so the forced rate is
  not required for it. It does not convert 60 fps to 30 fps in software
  either.
- Check the measured input rate under **Actual FPS** in the Tab diagnostics.
- **40 fps capture** turned on in an earlier version becomes
  **40 fps (forced)**, and **Allow unlisted FPS** with 30 fps selected becomes
  **30 fps (forced)**. **Allow unlisted FPS** without 30 fps selected is
  turned off.

## SDR color range

**Video → Display** has two color options:

- **Color matrix** (Auto / BT.709 / BT.601) chooses how YUV is converted to RGB.
- **SDR color range** (Auto / Limited / Full) chooses whether black and white
  sit at 16-235 or 0-255. Auto uses the range the driver reports, or the format
  default (Full for RGB input). Choose Limited or Full only when blacks look crushed or washed out.

Both apply to playback, screenshots and recording. P010 and HDR input keep
their own range. Settings from earlier versions (one combined color option)
are split into the two options automatically.

## Upscaling

**Video → Display → Upscaling** offers **Off** (default) and **CMAA2 → NIS**.
When it is on and the video is enlarged by more than 1× and up to 2× per axis
(for example 1080p in a 1440p window, or 1080p fullscreen on a 4K monitor),
LLCV runs:

1. **CMAA2** (Intel Conservative Morphological Anti-Aliasing 2) on
   linear-light SDR video, smoothing jagged edges without blurring flat areas
   or straight edges. **CMAA2 correction** chooses **High** (default, more
   edge smoothing) or **Preserve** (CMAA2's extra-sharpness variant, keeps
   more of the original text and thin lines).
2. **NIS** (NVIDIA Image Scaling 1.0.3) to enlarge and sharpen. **NIS
   sharpness** goes from 0.00 to 1.00; the default is 0.15.

With HDR10 output, LLCV skips CMAA2 and runs NIS in its PQ mode on the HDR
image. Each output channel is then kept within 2 % (at least half a 10-bit
step) of a bilinear sample of the original image, so NIS cannot darken or
erode fine contours. The CMAA2 correction setting is kept for SDR.

- **F6** (or **Alt → View → CMAA2 → NIS upscaling**) turns it on and off
  without changing the sharpness. A notice shows the result: on, off, or why it
  is bypassed.
- It is display only. Recordings and screenshots keep the capture image, and
  the overlays are drawn afterwards.
- Native size, downscaling and enlargement beyond 2× use the normal path. HDR
  input shown on an SDR display is tone mapped first and then gets the SDR
  path. The Tab diagnostics show the current state under **Upscaling**.
- It needs OpenGL compute shaders (OpenGL 4.3, or 3.3 with the compute,
  image load/store and storage buffer extensions). Without them, or with
  OpenGL ES, the option reports that it is unavailable and the normal path is
  used. On a GeForce RTX 2070, 1080p to 1440p takes about 1 ms per frame.
- The Linux shaders are ports of the shaders the Windows build embeds. The
  CMAA2 port was compared with the original HLSL compiled for OpenGL and gave
  identical results; see [third_party/upscaling/NOTICE.txt](third_party/upscaling/NOTICE.txt).
  One difference: the Linux NIS shader fixes a sign error in the SDK that made
  the left and top edges sample the opposite edge of the image.

## Frame interpolation

**Settings → Video → Frame interpolation (F7) → Use RIFE Vulkan frame
interpolation** turns on RIFE 4.25 Fast. LLCV then shows a generated frame
between every two captured frames, so motion looks smoother. The game does not
run faster and input response does not improve: each original frame is shown
about half a frame later than without interpolation.

- **Requirements.** 1920 × 1080 input at 24 to 60 fps (SDR or HDR10 P010),
  Immediate presentation, and an OpenGL driver with `GL_EXT_memory_object_fd`
  and `GL_EXT_semaphore_fd` on the same GPU as a Vulkan driver. The NVIDIA
  driver and Mesa's radeonsi (AMD) and iris (Intel) drivers list them; only
  NVIDIA has been tested. VSync and the audio-only mode are not interpolated.
  The amd64 `.deb`, the `.rpm` and the Arch package include it; the Raspberry
  Pi packages do not.
- **HDR10.** With HDR output, the PQ RGB picture that goes to the display is
  converted to 8 bits for RIFE. Originals stay 10-bit. In a generated frame,
  every part that matches the current frame (within one 8-bit step) is
  restored to the original's 10-bit value, so banding can only show in
  gradients that move. With SDR tone mapping, the tone-mapped SDR picture is
  interpolated as is.
- **Capture.** While interpolation is on, playback opens the capture at
  1920 × 1080 with the selected pixel format. **Capture rate while
  interpolating** offers **Same as Frame rate** (the default; 40 fps (forced)
  and explicit rates from 24 to 60 fps are kept, other choices use Auto),
  **Auto** (the highest listed rate from 24 to 60 fps), **Auto-detect FPS**
  (see below) and the rates the device lists. The saved video settings do not
  change. If the device has no
  such mode, the saved settings are used and nothing is interpolated.
- **Timing.** When a frame arrives, the GPU computes the frame between it and
  the previous one. If that is ready within half a frame time (16.7 ms at
  30 fps, 8.3 ms at 60 fps), LLCV shows it and then the new frame half a frame
  later. Otherwise only the new frame is shown and counted as late. A job
  whose deadline has already passed when it starts only updates the RIFE
  history. Late frames and frames skipped while the previous job is still
  running show no notice; Tab shows their counts. On a
  GeForce RTX 2070 one frame takes about 10 ms, so 30 fps becomes 60 fps on
  screen while 60 fps input is shown without generated frames.
- **HUD protection** (**Luma and color edges**, the default, **Luma edges** or
  **Off**) keeps fixed elements such as hearts, text and score counters from
  warping.
- **F7** (or **Alt → View → RIFE frame interpolation**) turns it off and on
  during playback without reconnecting the capture device. The choice is kept
  for the next start, and the settings check box stays on.
- It is display only. Recordings and screenshots keep the captured frames.
  [Upscaling](#upscaling) applies to the generated frames as well.
- The Tab diagnostics show **Frame interpolation** with the generated, late
  and busy counts and the GPU time per frame.
- If RIFE cannot start (no Vulkan driver, OpenGL and Vulkan on different GPUs,
  missing extensions), a notice gives the reason and the original frames are
  shown. Loading the model takes 1 to 4 seconds the first time; the original
  frames keep playing meanwhile, and a load that takes over 10 seconds is given
  up. After a failure, F7 off and on (or a new playback) retries on a fresh
  Vulkan device.

### Auto-detect FPS

With **Capture rate while interpolating → Auto-detect FPS**, LLCV works out the
game's own frame rate from how often the captured picture repeats:

1. Playback opens 1920 × 1080 at 120 Hz (60 Hz if the device has no 120 Hz
   mode) in an uncompressed format; MJPEG cannot be used. P010 (HDR10) opens at
   60 Hz without the 120 Hz check; without a 60 Hz mode, the highest rate from
   24 to 60 fps is interpolated without FPS detection.
2. At 120 Hz it compares consecutive pictures. When a 30 or 60 fps pattern has
   held for 1.2 seconds, the capture is reopened at 60 Hz. 120 fps games, 40
   fps games and unclear patterns stay at 120 Hz and play their original frames.
3. At 60 Hz each frame is compared in full with the previous picture (a few
   isolated one-step color differences count as capture noise). A steady
   repeat pattern locks within about a third of a second:
   - **30 fps game**: the generated midpoint takes the first capture of each new
     picture, and the picture itself follows 16.7 ms later, so 30 fps becomes
     an even 60 fps. On a GeForce RTX 2070 the midpoint is ready in about
     10 ms, well inside its 15.7 ms deadline.
   - **60 fps game**: interpolated to 120 fps like the fixed 60 fps mode,
     which needs a GPU that finishes a frame within about 7 ms (an RTX 2070
     does not, so it shows the original frames).
   - **Other patterns**: original frames; Tab shows why.
4. A capture gap of at least 0.35 seconds (for example an HDMI signal change)
   makes LLCV check again at 120 Hz. USB capture devices do not report signal
   changes, so a game that switches between 60 and 120 fps without a gap is not
   noticed. The capture is never reopened while recording; the change waits
   until the recording is saved.

Tab shows **RIFE · auto-detect** with the capture rate and the detected
conversion (`30→60 fps`, `60→120 fps`) or the reason originals are shown. The
FPS counter shows the detected game FPS.

Tests (2.5.2): a test program checked the repeat detection (a 30 fps pattern at
60 Hz locks to midpoint then original, 60 fps locks as native, 40 fps-like
patterns and uneven delivery do not lock), the 120 Hz check (30 fps asks for
60 Hz, 120 fps stays, a gap at 60 Hz asks for 120 Hz), the FPS counter labels
and the setting; both builds compile without warnings. With the GC553Pro the
app opened 1080p at 120 Hz and, with an idle HDMI source delivering about
12 frames per second, correctly stayed at 120 Hz. Switching to 60 Hz and
30 → 60 interpolation have not yet been checked with a real 30 fps game.

The model is Practical-RIFE 4.25 (MIT), converted to ncnn by the Windows LLCV
project and copied unchanged from its 2.4.0 package. It runs on ncnn 20261020
(BSD 3-Clause) with the Windows LLCV patch and its bundled glslang, linked into
`llcv`; see [third_party/frame-interpolation/NOTICE.txt](third_party/frame-interpolation/NOTICE.txt).
NVIDIA VFG, the other method of the Windows build, needs NVIDIA's Windows
runtime and is not available.

### Tests (2.4.0)

| Environment | What was checked | Result |
| --- | --- | --- |
| Ubuntu 26.04, GeForce RTX 2070 (NVIDIA 595) | Test program: synthetic 1080p frames with a moving square, 30 fps, through the OpenGL ↔ Vulkan sharing | Each generated frame puts the square halfway between the originals (x 397 to 561 between 300 and 500); colors and orientation kept; 12 ms per frame |
| Ubuntu 26.04, RTX 2070, GC553Pro NV12 1080p | App at 30 fps, HUD protection off | 400 of 400 pairs generated, none late, 10.2 ms per frame |
| Ubuntu 26.04, RTX 2070, GC553Pro NV12 1080p | App at 60 fps | Every pair late (9.4 ms against 8.3 ms); original frames shown |
| Ubuntu 26.04, RTX 2070, GC553Pro NV12 1080p | Packaged `.deb` (built on Ubuntu 22.04) at 30 fps, HUD protection luma and color | 549 of 549 pairs generated, 10.4 ms average, 11.3 ms maximum |
| Ubuntu 26.04, Mesa 26 llvmpipe | Packaged `.deb` with interpolation on | Notice that OpenGL lacks `GL_EXT_memory_object_fd`; original frames shown |
| Ubuntu 22.04, 24.04 and 26.04, Debian 12 and 13 containers | One amd64 `.deb` (built on Ubuntu 22.04) installed and run | Passed |
| AlmaLinux 9 (with CRB) and 10, Fedora 44 containers | `.rpm` built on AlmaLinux 9: install and run | Passed; the same build generated 513 of 516 pairs on the RTX 2070 |
| Arch Linux container | `.pkg.tar.zst` build, install and run | Passed |
| Ubuntu 26.04, GC553Pro | Build without interpolation (`LLCV_FRAME_INTERPOLATION=OFF`, as for the ARM packages) with the RIFE setting on | Plays with the saved capture settings |
| Recording test program: FFmpeg 7.1.1 (as in the `.deb`) with NVENC, and FFmpeg 8 with x264 | H.264 and AAC, normal stop, plus a copy taken during recording | Finished files end with a full index (`ftyp free mdat moov`); the copies still play their completed fragments |

Not checked yet: AMD and Intel GPUs, X11, laptops with two GPUs, the new
settings controls operated by hand, and the 2.4.0 ARM packages (built in CI).

## Recording

**F9** records the playing video and capture audio to MP4. Press it again to
stop and finish the file. The options are under **Settings → Recording**.

- **Input.** NV12, YUY2, UYVY, MJPEG, BGR24, BGR32 and RGB24 SDR video with 16-bit stereo capture
  audio. HDR input (P010 or Force HDR10) is not recorded. MJPEG is decoded a
  second time for the recording, which uses more CPU.
- **RGB input** is recorded as BT.709 Limited 4:2:0, not lossless RGB. Before
  the file is created, the recording thread times the RGB conversion; if it
  takes more than 75 % of the frame time on average, or longer than one frame
  in any sample, recording does not start and asks for a lower recording
  resolution or frame limit. The selected frame rate is never lowered on its
  own. This short check does not guarantee the rate under changing load.
- **Codec and encoder.** H.264, HEVC or AV1. **Automatic hardware** tries
  NVIDIA NVENC, then VA-API (AMD, Intel). **CPU** uses x264, x265 or SVT-AV1
  from the system FFmpeg. Opening the Recording page checks which encoders
  work and greys out the rest. An unsupported combination reports an error
  instead of switching codec or falling back to the CPU.
- **Defaults.** H.264, automatic hardware, quality mode (constant QP 23),
  1080p and 60 fps limits, AAC 192 kbps, recording volume 100 % and no
  splitting. The limits never raise the source size or rate, and they do not
  change playback.
- **Quality.** Smaller files (QP 26), balanced (QP 23) or higher quality
  (QP 20); AV1 uses an equivalent quantizer. Target bitrate mode offers
  2 to 100 Mbps.
- **Recording volume** (0 to 100 %) is separate from playback volume and
  playback mute. 0 % records silence.
- **Automatic splitting** by duration (15, 30, 60 or 120 minutes) or size (1,
  2, 4, 8 or 16 GiB). A new file starts at the next keyframe, so a part can run
  slightly past the limit.
- **Files.** Recordings go to `$XDG_VIDEOS_DIR/LLCV/` (usually `~/Videos/LLCV`)
  as `LLCV_YYYYMMDD_HHMMSS.mp4`; later parts end in `_part02`, `_part03` and so
  on. Another folder can be chosen on the Recording page. The files are
  written as fragmented MP4, so parts already written usually survive a crash.
  The last seconds are not guaranteed. When a recording or a split part ends
  normally, a complete sample index is added at the end (hybrid MP4, FFmpeg 7.1
  or newer, which the `.deb` packages include), so programs that read only the
  MP4 header, such as file managers, show the length. Interrupted files stay
  fragmented; with an older system FFmpeg every file does.
- **Pause and resume** are in the menu bar (**Alt → Recording**). Paused time
  is left out of the file while playback continues.
- A corner indicator shows the recording time and size. The indicator, the
  other overlays, playback volume and playback mute are not recorded.
- Opening settings or quitting during a recording asks first, then stops the
  recording and saves it. Low disk space, write errors and an encoder that
  cannot keep up stop the recording with a notice; playback continues.

The `.deb` packages contain their own minimal FFmpeg 7.1.1, so they work on
every supported release: H.264 can be recorded on the CPU (x264), while HEVC
and AV1 need NVENC or VA-API. The Raspberry Pi OS 32-bit package has no x264
(the distribution's static x264 cannot be linked there), so recording is not
available on it. The Fedora `.rpm` and the Arch package use the
system FFmpeg (4.4 or newer when building). The RHEL, Rocky Linux and
AlmaLinux `.rpm` is built without FFmpeg and shows recording as unavailable.

### Tests (2.1.7)

| Environment | What was checked | Result |
| --- | --- | --- |
| Ubuntu 26.04, GeForce RTX 2070 (NVIDIA 595), and Mesa llvmpipe | CMAA2 → NIS test program on synthetic images at 1.2×, 1.33×, 1.5×, 1.7× and 2×, odd sizes, 1080p to 1440p and 4K | Flat images unchanged (within 0.3/255), gradients stay monotonic, jagged edges smoothed, no invalid values; both drivers made the same CMAA2 decisions. 1.0 ms (1440p) and 1.5 ms (4K) per frame on the RTX 2070 |
| Mesa llvmpipe | CMAA2 port against the original CMAA2 HLSL compiled to GLSL (glslang + SPIRV-Cross), each pass swapped in turn | Identical results |
| Ubuntu 26.04, GC553Pro | Full app with upscaling on: NV12 640 × 480 → 960 × 720, YUY2 720 × 480 → 960 × 640 | Active; downscaled views reported as bypassed |
| Ubuntu 26.04, GC553Pro | 45 fps selected (not listed), 60 fps selected | 45 fps refused with a notice; 60 fps confirmed by the driver |
| Ubuntu 26.04, GC553Pro | Settings from 2.1.4 with the settings screen skipped, old combined color option `bt601-full` | Settings shown once, then direct start; split into BT.601 and Full |
| Ubuntu 26.04, RTX 2070 | NVENC and x264 recording of 1080p 60 fps with the asynchronous free-space check | Saved, no dropped frames, free space reported |
| Ubuntu 22.04, 24.04 and 26.04, Debian 12 and 13 containers | One amd64 `.deb` (built on 22.04) installed and run on each | Passed |
| Ubuntu 22.04 container, Mesa 23.2 llvmpipe, GC553Pro passed through | Packaged `llcv` with upscaling on, NV12 640 × 480 → 960 × 720 | Active |
| AlmaLinux 9 (with CRB) and 10, Fedora 44 containers | `.rpm` built on AlmaLinux 9: install and run | Passed |
| Arch Linux container | `.pkg.tar.zst` build, install and run | Passed |
| arm64 and armhf `.deb` | Cross build | Passed; install checks run in CI under QEMU |

Not checked yet: upscaling on AMD and Intel GPUs and on X11, the new settings
controls operated by hand, and the 2.1.7 packages on systems other than those
in the CI install checks.

### Recording tests (2.1.3)

Before the 2.1.3 release, and again for 2.1.3.1, recording was checked with test programs that link
the same recording, capture and settings code as the app. Containers have no
GPU, so they used the CPU encoders.

| Environment | What was checked | Result |
| --- | --- | --- |
| Ubuntu 26.04, GeForce RTX 2070, FFmpeg 8.0 | H.264 and HEVC (NVENC and CPU), AV1 (CPU); quality and bitrate modes; NV12, YUY2, MJPEG and BGR24 input; pause; 1440p 120 fps limited to 1080p 60 fps; recording volume 0 %; no audio; 1-minute splitting | All files saved and decoded. Paused time left out; the second part starts at a keyframe |
| Ubuntu 26.04, GC553Pro | NV12 1080p 60 fps and MJPEG 240 fps capture (device test screen, no HDMI source) | 60 fps recorded with no dropped frames; color range and matrix kept |
| Ubuntu 26.04, GC553Pro | Direct 30 fps request on modes without 30 fps | Stopped with a notice when the driver applied 59.94 fps; 29.97 fps accepted |
| Ubuntu 26.04 | Settings from 2.0.5 (F9 or M already used), saving and loading the new options | Existing keys kept; Recording and Mute got free keys |
| Ubuntu 22.04 container, FFmpeg 4.4 | `.deb` build, install, run; x264 recording in both modes | Passed |
| Fedora 44 container, `ffmpeg-free` 8.1 | `.rpm` build, install, run; SVT-AV1 recording | Passed. x264 and x265 are not in `ffmpeg-free` |
| Fedora 44 container with RPM Fusion FFmpeg (Nobara setup) | Same `.rpm`; x264, x265 and SVT-AV1 in both modes | Passed |
| Build without FFmpeg (RHEL family) | Compile | Passed |
| 2.1.3.1: Ubuntu 22.04, 24.04 and 26.04, Debian 12 and 13 containers | One amd64 `.deb` (built on 22.04) installed and run on each | Passed. FFmpeg and x264 are linked statically; only libva comes from the system |
| 2.1.3.1: Ubuntu 26.04, GeForce RTX 2070, FFmpeg 7.1.1 built into the `.deb` | NVENC H.264 and HEVC, x264 recording | Passed, no dropped frames |
| 2.1.3.1: arm64 and armhf `.deb` | Cross build | Passed with no FFmpeg dependency (armhf has VA-API only, without x264 and NVENC); install checks run in CI under QEMU |

Not checked yet: VA-API encoding on AMD and Intel, NVENC on other
distributions, sound level and A/V sync with a live HDMI source, and the
recording UI (Recording page, indicator, confirm dialog), which was built but
not operated in these tests. The hardware tone-mapping requests (see [HDR](#hdr))
were not checked on a real device either: the GC553Pro has no such control, so
only the HID report layout was compared with the Windows build.

## Playback mute

**M** mutes playback without changing the volume. The speaker button in the
audio OSD (F3) and in the audio-only view, and **Alt → Audio → Mute playback**,
do the same. While the audio OSD is hidden, a translucent speaker icon stays at
the top right of the video.

- Recordings keep their sound.
- Turning the mouse wheel, or volume up/down in the menu, unmutes playback.
- Mute is cleared when LLCV quits, and it works independently of **Mute
  automatically in background**.

## Audio controls and the audio-only view

- Double-click the master, left or right volume control in the audio OSD (F3)
  or the audio-only view to reset it to 100 %. This also unmutes playback.
- Turn the mouse wheel over the left or right control to change only that
  channel; over the master control or anywhere else it changes the master volume.
- Volumes above 100 % (with **Allow volume boost** on) are shown in orange.
- Drag inside the audio-only view, outside the controls, to move the window.
  Its size keeps the aspect ratio. **Window → Borderless window** also hides
  the title bar of the audio-only view; drag its edges to resize it.

## Building from source

```sh
git clone https://github.com/Meo-Hong/LLCV-for-Linux.git
cd LLCV-for-Linux/linux
./tools/install-build-deps.sh
./tools/build-package.sh
```

The scripts detect the distribution, install the build dependencies, and
build a `.deb`, `.rpm` or Arch package. The last command prints the install
command for your system. [BUILDING.md](BUILDING.md) covers the rest:

- which package each distribution uses
- manual builds for the Debian, Fedora/RHEL and Arch families
- Docker builds for other releases and for the Raspberry Pi (ARM)
- builds without packaging, CMake options, and build troubleshooting

## HDR

1. **Capture.** HDR10 arrives as P010 (10-bit). The GC553Pro offers P010 up to
   2560 × 1440 at 30 fps, and 1080p at 60 fps. Linux 7.0 and older kernels do
   not recognize P010 in `uvcvideo` (`Unknown video format 30313050-…` in the
   kernel log). Use Linux 7.1 or newer, or a uvcvideo DKMS module with P010
   support. The settings screen warns when the device offers P010 but the
   kernel hides it.
2. **HDR displays (Wayland).** With GNOME 48 or newer, or KDE Plasma 6, and HDR
   turned on in the display settings, Auto mode passes HDR10 through
   unchanged.
3. **SDR displays and X11.** HDR10 is tone mapped to SDR with the same curve
   as the Windows build's HDR screenshots. The reference white is adjustable;
   the default is 203 nit.

Screenshots of HDR input are always saved as SDR PNGs.

**Video → HDR → HDR chroma placement** stays on **Auto** unless color edges of
P010 input look shifted; **Left** and **Top-left** are compatibility overrides
for devices that place the chroma samples differently.

At each start LLCV asks a supported capture device to tone map HDR to SDR
itself for 8-bit YUV formats (NV12, YUY2, UYVY, MJPEG), and to pass HDR through
for P010 or **Force HDR10**, like the Windows build. RGB input sends no
request, as in Windows 2.1.9. This covers AVerMedia
devices with the AVerMedia UVC extension control and the Elgato HD60 S+, HD60 X
and HD60 X Rev.2. The packages install a udev rule that lets the logged-in user
reach the Elgato HID interface; reconnect the device once after installing. The GC553Pro has no such control, so nothing is
sent to it. A request the device accepts does not prove the input encoding;
the diagnostic log shows the result in `[capture-hdr]` lines.

If a 10-bit buffer misbehaves with a driver, start with `llcv --sdr`, or use the
"Start without HDR" launcher action. Then choose **HDR presentation → Always SDR
tone mapping**.

## Wayland and X11

LLCV uses Wayland by default. To use X11 (XWayland), do one of these:

- Select **App → Display backend → X11**. The change applies on the next launch.
- Start with `llcv --x11`.
- Use the "Start in X11 mode" action of the desktop launcher.

On Wayland the compositor places windows. Because of this, the startup monitor
setting applies only to fullscreen, and the last window position is not
restored. X11 mode restores both, but has no HDR output.

## Fullscreen

**Window → Fullscreen video size** chooses **Fit to screen** (default) or
**Original size**, which shows the capture 1:1 and shrinks it only when it is
larger than the screen. **Window → Fullscreen video position** places the video
in the center, at an edge or in a corner when it does not fill the screen, for
example 16:9 video on an ultrawide monitor. Margins stay black, and the video
is never cropped.

When the capture resolution matches the monitor (for example 2560 × 1440 on a
1440p monitor), playback starts in fullscreen, and **F5** uses fullscreen too,
because that is the only way to show those pixels 1:1. Otherwise F5 restores a
1:1 window and says so when it has to shrink the window to fit the monitor.

**Window → Keep relative window size when moving monitors** (off by default)
keeps a similar share of the screen when the window moves to a monitor with a
different size. Press F5 afterwards for exact 1:1 again.

The Windows build's exclusive fullscreen mode has no Linux counterpart. Wayland
compositors can show a fullscreen window directly, without composition, and on
X11 SDL asks the compositor to leave fullscreen windows uncomposited.

## Sleep prevention

**App → Power → Prevent sleep during playback** is on by default.

- During video playback, the display and the system stay awake.
- In audio-only mode, the display can turn off; only automatic suspend is
  blocked.
- The request is released when playback stops or the capture device
  disconnects. The settings screen does not block the screen saver or display
  power-off.
- System power settings are not changed.

SDL keeps the display on through Wayland idle-inhibit or the screen-saver
D-Bus interface. Automatic suspend is blocked through the desktop portal
(`org.freedesktop.portal.Inhibit`), so `xdg-desktop-portal` must be running
(GNOME, KDE Plasma and most desktops). Without a portal, the diagnostic log
says so.

## FPS counter

Press **F** (or **Alt → View → FPS counter**) during video playback to show a
small counter in the top-left corner with the source FPS: how often the
picture itself changes per second, so a 30 fps game captured at 60 fps shows
`30 FPS`. While [frame interpolation](#frame-interpolation) shows generated
frames, the counter shows the source and the frames shown per second, for
example `30 → 60`. With Auto-detect FPS it shows the detected rate. A static
picture shows `— FPS`. Press F again to hide it. LLCV remembers the choice,
also after a restart.

The Tab diagnostics replace the counter while they are open and bring it back
when they close. Their **Actual FPS** line shows the capture input, the frames
shown and **Changes**, an estimate of how often the picture itself changes per
second (for example about 30 for a 30 fps game captured at 60 fps). It compares
a fixed set of rows in each frame (up to 64 brightness and 32 color rows) with
a small tolerance, is measured only while Tab or the counter is shown, and
shows a dash for the first second, after a gap in the capture or for frames
dropped before they were read.

### Tests (2.5.1)

| Environment | What was checked | Result |
| --- | --- | --- |
| Test program | FPS shortcut and setting: save and reload, an old profile that already uses F, label expansion | Passed (F stays unassigned when taken; other custom keys kept) |
| Test program | Picture change estimate on synthetic NV12 frames | Static 0.0, a change every 2nd frame at 60 fps 30.0, every frame 60.0, small noise 0.0, a capture gap shows a dash |
| Ubuntu 26.04, GC553Pro NV12 1080p60 | Live capture with Tab sampling on and off | 60.0 for a 60 fps picture; nothing measured while Tab is closed |
| Ubuntu 26.04, RTX 2070, GC553Pro | Packaged `.deb` (built on Ubuntu 22.04), RIFE at 30 fps, HUD protection luma and color, FPS counter on | 529 of 529 pairs on time, 9.8 ms average |
| Ubuntu 22.04 and 26.04 containers | `.deb` install and run | Passed |

## Menu bar

Press and release **Alt** during playback to show the menu bar. It holds the
View, Audio, Recording, Tools, Settings and Help commands, so you can use them
without remembering the function keys. **Recording → Open last recording**
opens the most recent file in the default player.

Settings opened during playback (F2 or the menu) start on the Video page, or
Audio in audio-only mode. They have a **Cancel** button that
discards the changes and resumes playback with the previous settings. Press Alt or the Exit key (default Esc) again,
or click outside the menu, to close it.

## Shortcuts

The keys below are the defaults. They can be changed under
**Settings → Guide & logs**.

| Default key | Action |
| --- | --- |
| Alt | Show or hide the menu bar |
| F1 | App information and shortcuts |
| F2 | Stop playback and open settings (Video page; Audio in audio-only mode) |
| F3 | Audio meters and volume |
| F5 | Restore the 1:1 source size (fullscreen when the capture matches the monitor) |
| F11 / Alt+Enter | Fullscreen |
| F12 | PNG screenshot at the capture resolution |
| Tab | Live diagnostics |
| Esc | Leave fullscreen, or exit |
| F9 | Start or stop recording |
| M | Mute or unmute playback |
| F6 | Turn CMAA2 → NIS upscaling on or off |
| F7 | Turn RIFE frame interpolation on or off |
| F | Show or hide the FPS counter (video mode) |
| Mouse wheel | Volume ±5% (also unmutes) |
| Double-click | Toggle fullscreen |

### Changing shortcuts

1. Open **Settings → Guide & logs**, then click the key button beside an
   action.
2. Press a key, optionally with **Ctrl**, **Alt** or **Shift**. Click the same
   button again to cancel.
3. Choose **Start**. The new keys are saved with the other settings.

All shortcuts can be changed, including **Leave fullscreen / exit** (Esc).
Only **Show / hide FPS only** can be left empty: press Backspace while
choosing its key. Duplicate keys, modifier-only keys, Super (Windows key)
combinations and reserved combinations such as Alt+F4, Alt+Tab,
Ctrl+Alt+Delete and Ctrl+Alt+F1 to F12 cannot be assigned. **Reset defaults**
restores all of them. Alt (menu bar) and Alt+Enter (fullscreen) stay fixed.

When a profile from an earlier version already uses F9, M, F6 or F7 for another
action, that key is kept, and the new action gets an unused function key
instead. When it already uses F, Show / hide FPS only stays unassigned. Check
the assigned keys under **Guide & logs**.

Keys are matched by their physical position, so they keep working when a
Korean or other input method is active. The help window, menu bar, overlays
and settings show the assigned keys.

## Troubleshooting

- **Reporting a problem.** Turn on **Save diagnostic log** under **Settings →
  Guide & logs**, reproduce the problem, then click **Create report ZIP** in
  the same card. The ZIP goes to `~/.local/state/llcv/reports/` and holds the
  recent logs, `settings.ini`, versions, the device list and current errors.
  The home folder, the recording folder and USB serial numbers are masked, and
  nothing is uploaded. Read it before attaching it to an issue.
- **No picture.** Close OBS and any other application that uses the capture
  device. When no video arrives for 1.5 seconds during playback, **Waiting for
  signal** appears; after 5 seconds the same device is reopened once (never
  while recording). A frozen picture whose frames still arrive is not
  reopened.
- **Only 60 fps in the list.** The device offers higher rates only at some
  resolutions. Choose 1920 × 1080 for 120 fps (NV12), or 2560 × 1440 with
  MJPEG for 120 or 144 fps. The source must send a matching signal, and VSync
  presentation is limited to the monitor's refresh rate.
- **4K 60 fps.** The GC553Pro offers 4K 60 fps only as MJPEG. Uncompressed
  NV12 is limited to 4K 30 fps, and P010 to 1440p 30 fps.
- **Washed-out colors with an HDR source.** The source is sending HDR while an
  8-bit format is captured. Select P010, use **Force HDR10**, or turn off HDR
  on the source.
- **No sound.** Check **Audio → Capture audio device**. Auto mode selects the
  audio device of the same USB device as the video. When video plays but the
  capture audio device sends no data for 10 seconds, or stops for 5 seconds
  or more, a **No audio input** notice appears and Tab adds **no audio data**
  to the capture audio line.
- **Crackling audio.** Raise the PCM buffer target in 5 ms steps.
- **40 fps (forced) will not start.** The driver rejected 40 fps for this
  device, resolution or format, or set another rate. Read the error and the
  `40 fps request` line in the diagnostic log, then choose another resolution
  or format, or select **Auto** or a listed rate.
- **Recording is unavailable or greyed out.** The package was built without
  FFmpeg (RHEL family), or no encoder works for the chosen codec. With the
  `.deb` packages, CPU recording is H.264 only. For hardware
  encoding install the VA-API driver (`intel-media-va-driver` for Intel,
  `mesa-va-drivers` for AMD) or the NVIDIA driver, or choose **CPU**. The
  diagnostic log lists the result of each encoder check. Fedora's default
  `ffmpeg-free` has no x264 or x265, so CPU H.264 and HEVC are unavailable
  there; SVT-AV1 and the hardware encoders still work. Switching to the RPM
  Fusion FFmpeg (`sudo dnf swap ffmpeg-free ffmpeg --allowerasing`) adds them,
  and Nobara ships it already. On AMD, Fedora also needs
  `mesa-va-drivers-freeworld` from RPM Fusion for H.264 and HEVC.
- **Recording stops with "could not keep up".** Lower **Resolution limit** or
  **Frame-rate limit**, or use a hardware encoder.
- **30 fps (forced) will not start.** The driver rejected 30 fps or applied
  another rate. Read the `Direct 30 fps request` line in the diagnostic log,
  then select **Auto** or a listed rate.
- **A shortcut does not work.** Click the viewer to focus LLCV, then check
  the keys under **Settings → Guide & logs**. Video-only actions do nothing in
  audio-only mode. If you forget the settings key, open settings from the
  menu bar (**Alt**) or start `llcv --settings`, then choose
  **Reset defaults**.
- **Permission denied on /dev/video\*.** Log in at the local seat, or add your
  user to the `video` group.

## Updates

The `.deb` packages register the APT repository
`https://meo-hong.github.io/LLCV-for-Linux/` (suite `stable`), signed with the
"LLCV Archive Signing Key <busimh001@gmail.com>". New versions then arrive with
the regular system updates. Each release is built by GitHub Actions from a
`linux-v*` tag, which also publishes the files on the Releases page. See
[packaging/README.md](packaging/README.md) for the release process.

## License

GPL-3.0-or-later. The original Windows LLCV is by seria-aa; the Linux port is
by Meo-hong. Dear ImGui is MIT licensed. Pretendard and the Noto Sans JP kanji
subset are licensed under the SIL Open Font License 1.1. The NVIDIA Image
Scaling shader is MIT licensed and the CMAA2 shader port is Apache-2.0
licensed (see [third_party/upscaling/NOTICE.txt](third_party/upscaling/NOTICE.txt)).
