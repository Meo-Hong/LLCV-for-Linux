%global sdl3_version 3.4.18
%global imgui_version 1.92.2b
%global app_id io.github.meo_hong.LLCV
%global ncnn_version 20261020

%if 0%{?fedora}
%bcond_with bundled_sdl3
%bcond_without recording
%else
%bcond_without bundled_sdl3
%bcond_with recording
%endif

%ifarch x86_64
%bcond_without interpolation
%else
%bcond_with interpolation
%endif

Name:           llcv
Version:        2.6.0
Release:        1
Summary:        Low-latency viewer for USB HDMI capture devices

License:        GPL-3.0-or-later AND MIT AND OFL-1.1 AND Apache-2.0%{?with_bundled_sdl3: AND Zlib}%{?with_interpolation: AND BSD-3-Clause AND BSD-2-Clause}
URL:            https://github.com/Meo-Hong/LLCV-for-Linux
Source0:        llcv-%{version}.tar.gz
%if %{with bundled_sdl3}
Source1:        https://github.com/libsdl-org/SDL/releases/download/release-%{sdl3_version}/SDL3-%{sdl3_version}.tar.gz
%endif
%if %{with interpolation}
Source2:        https://github.com/Tencent/ncnn/releases/download/%{ncnn_version}/ncnn-%{ncnn_version}-full-source.zip
%endif

BuildRequires:  cmake >= 3.22
BuildRequires:  gcc-c++
BuildRequires:  make
BuildRequires:  pkgconfig(libturbojpeg)
BuildRequires:  pkgconfig(libpng)
BuildRequires:  pkgconfig(wayland-client)
BuildRequires:  pkgconfig(wayland-scanner)
BuildRequires:  wayland-protocols-devel
BuildRequires:  pkgconfig(dbus-1)
%if %{with interpolation}
BuildRequires:  vulkan-headers
BuildRequires:  patch
%endif
%if %{with recording}
BuildRequires:  pkgconfig(libavcodec)
BuildRequires:  pkgconfig(libavformat)
BuildRequires:  pkgconfig(libavutil)
BuildRequires:  pkgconfig(libswscale)
%endif
%if %{with bundled_sdl3}
BuildRequires:  pkgconfig(alsa)
BuildRequires:  pkgconfig(egl)
BuildRequires:  pkgconfig(gl)
BuildRequires:  pkgconfig(libdecor-0)
BuildRequires:  pkgconfig(libpipewire-0.3)
BuildRequires:  pkgconfig(libpulse)
BuildRequires:  pkgconfig(wayland-cursor)
BuildRequires:  pkgconfig(wayland-egl)
BuildRequires:  pkgconfig(x11)
BuildRequires:  pkgconfig(xcursor)
BuildRequires:  pkgconfig(xext)
BuildRequires:  pkgconfig(xfixes)
BuildRequires:  pkgconfig(xi)
BuildRequires:  pkgconfig(xkbcommon)
BuildRequires:  pkgconfig(xrandr)
%if 0%{?rhel} && 0%{?rhel} < 10
BuildRequires:  pkgconfig(xscrnsaver)
%endif
BuildRequires:  pkgconfig(xtst)
%else
BuildRequires:  pkgconfig(sdl3) >= 3.2
%endif

Requires:       hicolor-icon-theme
Requires:       libglvnd-egl
Requires:       libglvnd-glx
Recommends:     pipewire
%if %{with interpolation}
Recommends:     vulkan-loader
%endif
%if %{with bundled_sdl3}
Recommends:     libdecor
%endif
Suggests:       v4l-utils

Provides:       bundled(imgui) = %{imgui_version}
%if %{with bundled_sdl3}
Provides:       bundled(SDL3) = %{sdl3_version}
%endif
%if %{with interpolation}
Provides:       bundled(ncnn) = %{ncnn_version}
Provides:       bundled(glslang)
%endif

%description
LLCV shows video and audio from UVC (V4L2) HDMI capture devices such as the
AVerMedia Live Gamer ULTRA S GC553Pro with minimal delay. Only the newest
captured frame is presented, using OpenGL for color conversion and scaling, and
capture audio is played through PipeWire with a small drift-corrected buffer.

Features include NV12, YUY2, MJPEG, BGR24 and P010 (HDR10) capture modes, HDR10
passthrough on Wayland compositors with color management, HDR to SDR tone
mapping everywhere else, an audio-only mode, PNG screenshots, MP4 recording of
SDR video through FFmpeg (Fedora builds) and a live diagnostics overlay. P010
capture needs Linux 7.1 or newer.

On x86_64, optional RIFE frame interpolation (F7) doubles 1920x1080 SDR video
at 24 to 60 fps with the Practical-RIFE 4.25 model on a Vulkan GPU, through a
built-in ncnn.

%prep
%autosetup -n llcv-%{version}
%if %{with bundled_sdl3}
mkdir -p third_party/sdl3
tar -xzf %{SOURCE1} -C third_party/sdl3
%endif
cp -p third_party/imgui/LICENSE.txt imgui-LICENSE.txt
cp -p third_party/pretendard/LICENSE.txt Pretendard-LICENSE.txt
cp -p third_party/noto-sans-jp/LICENSE.txt NotoSansJP-LICENSE.txt
cp -p third_party/upscaling/nis/licence.txt NIS-LICENSE.txt
cp -p third_party/upscaling/cmaa2/license.txt CMAA2-LICENSE.txt
cp -p third_party/upscaling/NOTICE.txt upscaling-NOTICE.txt
%if %{with interpolation}
mkdir -p third_party/ncnn
cp -p %{SOURCE2} third_party/ncnn/
cp -p third_party/frame-interpolation/RIFE-MODEL-LICENSE.txt RIFE-MODEL-LICENSE.txt
cp -p third_party/frame-interpolation/NCNN-LICENSE.txt NCNN-LICENSE.txt
cp -p third_party/frame-interpolation/GLSLANG-LICENSE.txt GLSLANG-LICENSE.txt
cp -p third_party/frame-interpolation/NOTICE.txt frame-interpolation-NOTICE.txt
%endif

%build
%if %{with interpolation}
tools/build-ncnn-static.sh "$PWD/obj-ncnn"
%endif
%cmake \
    -DLLCV_SOURCE_TREE_DATA=OFF \
    -DLLCV_SDL3=%{?with_bundled_sdl3:BUNDLED}%{!?with_bundled_sdl3:SYSTEM} \
    -DLLCV_WAYLAND_COLOR_MANAGEMENT=ON \
    -DLLCV_SLEEP_INHIBIT=ON \
    -DLLCV_RECORDING=%{?with_recording:ON}%{!?with_recording:OFF} \
    -DLLCV_FRAME_INTERPOLATION=%{?with_interpolation:ON -Dncnn_DIR=$PWD/obj-ncnn/prefix/lib/cmake/ncnn}%{!?with_interpolation:OFF}
%cmake_build

%install
%cmake_install

%files
%license LICENSE imgui-LICENSE.txt Pretendard-LICENSE.txt NotoSansJP-LICENSE.txt NIS-LICENSE.txt CMAA2-LICENSE.txt upscaling-NOTICE.txt
%if %{with interpolation}
%license RIFE-MODEL-LICENSE.txt NCNN-LICENSE.txt GLSLANG-LICENSE.txt frame-interpolation-NOTICE.txt
%endif
%doc README.md README.ko.md
%{_bindir}/llcv
%{_datadir}/applications/%{app_id}.desktop
%{_datadir}/metainfo/%{app_id}.metainfo.xml
%{_datadir}/icons/hicolor/*/apps/%{app_id}.png
%{_datadir}/llcv/
%{_mandir}/man1/llcv.1*
%{_prefix}/lib/udev/rules.d/70-llcv-elgato-hid.rules

%changelog
* Sun Dec 27 2026 Meohong <busimh001@gmail.com> - 2.6.0-1
- Follow the Windows LLCV 2.5.7 and 2.6.0 updates.
- RIFE interpolates HDR10 (P010); generated HDR frames restore unchanged
  pixels to 10 bits.
- Auto-detect FPS for P010 at 60 Hz.
- Lower RIFE GPU memory: packed RGBA8 endpoints, synthesis in the bridge.
- Reopen the capture device once after 5 s without video.

* Sun Dec 20 2026 Meohong <busimh001@gmail.com> - 2.5.6-1
- Follow the Windows LLCV 2.5.3 to 2.5.6 updates.
- Forced 40 and 30 fps are frame-rate list entries; the More popup is gone.
- Notice when the capture audio device sends no data while video plays.
- Reopen the capture device once after a temporary start error.
- Auto format compares uncompressed rates up to 60 fps; MJPEG hint.
- Auto-detect FPS: originals for still pictures, faster resume, finer
  original pacing for 60->120.
- Fix a stale "30 -> 120" FPS counter and F5 needing two presses.

* Mon Dec 07 2026 Meohong <busimh001@gmail.com> - 2.5.2-1
- Follow the Windows LLCV 2.5.2 update for RIFE Vulkan.
- Auto-detect FPS while interpolating: 120 Hz check, 60 Hz capture for 30
  and 60 fps games with 30->60 and 60->120 interpolation, originals for 120
  fps games; rechecked after a capture gap, never while recording.
- The F counter shows the source FPS and "source -> shown" with generated
  frames.

* Sat Dec 05 2026 Meohong <busimh001@gmail.com> - 2.5.1-1
- Follow the Windows LLCV 2.4.1 to 2.5.1 updates (NVIDIA VFG items do not
  apply).
- FPS counter on F, remembered across restarts; the shortcut can be cleared.
- Tab diagnostics estimate how often the picture changes per second.
- RIFE: history-only jobs past the deadline, no notices for late or busy
  frames, a 10 second startup limit, a new Vulkan device on retry and the
  corrected HUD protection synchronization.

* Sat Nov 21 2026 Meohong <busimh001@gmail.com> - 2.4.0-1
- Follow the Windows LLCV 2.3.0 to 2.4.0 updates with RIFE Vulkan frame
  interpolation; NVIDIA VFG and the playback GPU choice are Windows only.
- RIFE frame interpolation (x86_64, off by default, F7) doubles 1920x1080
  SDR video at 24 to 60 fps in Immediate presentation, with HUD protection
  for fixed screen elements.
- Capture uses 1920x1080 at Frame rate, Auto or a chosen 24-60 fps rate
  while interpolating. P010 HDR is not interpolated.
- Recordings that end normally get a complete MP4 index (hybrid MP4, FFmpeg
  7.1 or newer).

* Mon Nov 02 2026 Meohong <busimh001@gmail.com> - 2.2.1-1
- Follow the Windows LLCV 2.2.0 and 2.2.1 updates.
- CMAA2 High/Preserve correction for SDR upscaling.
- HDR10 output upscaling with NIS and an original-image contour bound.
- Diagnostic report ZIP under Guide & logs, with masked paths and serials.
- Screenshot settings moved to App, plus a Release notes button.

* Fri Oct 30 2026 Meohong <busimh001@gmail.com> - 2.1.9-1
- Follow the Windows LLCV 2.1.8 and 2.1.9 updates.
- UYVY capture for playback, screenshots and recording.
- 32-bit RGB (BGR32) and RGB24 capture besides BGR24, selected manually,
  with the SDR color range applied; recorded as BT.709 Limited 4:2:0 after
  a conversion-speed check.
- CMAA2 skips a frame that overflows its work buffers; NIS keeps scaling.
- Devices with only unsupported pixel formats are listed with a notice.

* Mon Oct 26 2026 Meohong <busimh001@gmail.com> - 2.1.7-1
- Follow the Windows LLCV 2.1.5 to 2.1.7 updates.
- Optional CMAA2 -> NIS display upscaling for SDR video (F6).
- SDR color range separate from the color matrix.
- Explicit frame rates are never replaced by another rate.
- Settings shown once after an update; free space checked off the encoder
  thread.

* Thu Oct 22 2026 Meohong <busimh001@gmail.com> - 2.1.4-1
- Follow the Windows LLCV 2.1.4 update.
- F2 opens the default settings page (Video, or Audio in audio-only mode).
- Fix possible loss of the last video and audio packets when a recording
  stops.
- Invalid numbers in settings.ini fall back to the defaults.

* Mon Oct 19 2026 Meohong <busimh001@gmail.com> - 2.1.3.1-1
- Version kept in step with the .deb fix release (the .deb packages now
  contain a static FFmpeg). No change to the RPM build.

* Mon Oct 19 2026 Meohong <busimh001@gmail.com> - 2.1.3-1
- Follow the Windows LLCV 2.1.0 to 2.1.3 updates.
- MP4 recording (F9) of NV12, YUY2, MJPEG and BGR24 SDR video with stereo
  AAC audio through FFmpeg: H.264, HEVC or AV1 on NVENC, VA-API or CPU
  encoders, quality or bitrate control, resolution/frame-rate limits,
  separate recording volume, pause/resume and automatic splitting. Built on
  Fedora; RHEL-family builds have no FFmpeg and show recording as
  unavailable.
- Playback mute (M) from the audio OSD, the audio-only view or the menu, with
  a corner icon while the audio OSD is hidden; recordings keep their sound.
- Optional direct 30 fps request when the driver does not list it.
- Fullscreen video size (fit or original) and position settings.
- The window position is no longer saved while the window is minimized.
- More Windows features: HDR chroma placement, hardware HDR-to-SDR requests
  for AVerMedia UVC-extension and Elgato HD60 S+/X devices, fullscreen when
  the capture matches the monitor, relative window size across monitors,
  volume reset by double-click, per-channel wheel, a movable audio-only view,
  Open last recording and Cancel in settings.

* Wed Oct 14 2026 Meohong <busimh001@gmail.com> - 2.0.5-1
- Follow the Windows LLCV 2.0.5 update.
- Customizable keyboard shortcuts with Ctrl/Alt/Shift combinations and
  Reset defaults; help, menu and overlays show the assigned keys.

* Wed Oct 14 2026 Meohong <busimh001@gmail.com> - 2.0.4-1
- Follow the Windows LLCV 2.0.3 and 2.0.4 updates.
- Optional 40 fps capture, confirmed against the rate the driver reports,
  without falling back to another rate.
- Prevent sleep during playback (on by default) through SDL and the desktop
  portal; audio-only lets the display turn off.
- A failed settings save keeps the previous file and shows a notice.

* Sat Oct 10 2026 Meohong <busimh001@gmail.com> - 2.0.2-1
- First RPM package of the Linux port: V4L2 capture, OpenGL presentation,
  SDL3 audio on PipeWire, HDR10 passthrough and tone mapping.
- SDL3 3.4.18 is linked statically on RHEL, Rocky and AlmaLinux, which do not
  ship SDL3.
