#pragma once

#include "input/Shortcuts.h"
#include "recording/RecordingOptions.h"
#include "video/VideoColor.h"

#include <string>

namespace llcv::settings {

enum class UiLanguage { Auto, Korean, English, Japanese, Spanish, Portuguese };
enum class DisplayBackend { Auto, Wayland, X11 };
enum class PixelFormatChoice { Auto, Nv12, Yuyv, Mjpeg, Bgr24, P010, Uyvy, Bgr32, Rgb24 };
enum class PresentationMode { Immediate, VSync };
enum class ScalingMode { Smooth, Sharp };
enum class DriftCorrection { Off, Auto };
enum class VolumeHudPosition { TopLeft, TopRight, BottomLeft, BottomRight };
enum class FullscreenCursor { AutoHide, AlwaysVisible };
enum class HdrOutputMode { Auto, ToneMap, Hdr };
enum class FullscreenVideoSize { Fit, Original };
enum class HdrChromaLocation { Auto, Left, TopLeft };
enum class RifeHud { Off, Luma, LumaChroma };
enum class FullscreenVideoPosition { Center, TopLeft, Top, TopRight, Left, Right, BottomLeft, Bottom, BottomRight };

inline constexpr const char* kCaptureAudioDisabled = "none";
inline constexpr int kAutoContentFrameRate = -2;
inline constexpr int kForced30FpsChoice = -30;
inline constexpr int kForced40FpsChoice = -40;
inline constexpr int kDeviceFrameOptions[] = {128, 256, 512, 1024};
inline constexpr int kPcmTargetOptions[] = {10, 15, 20, 25, 30, 40};
inline constexpr int kSdrWhiteOptions[] = {100, 160, 203, 250, 300};

struct AppSettings {
    input::Bindings shortcuts = input::kDefaultBindings;
    UiLanguage uiLanguage = UiLanguage::Auto;
    bool lightTheme = false;
    DisplayBackend displayBackend = DisplayBackend::Auto;
    bool skipStartupSettings = false;
    std::string startupSettingsVersion;
    bool saveLog = false;
    bool preventSleep = true;

    std::string captureDevice;
    int videoWidth = 1920;
    int videoHeight = 1080;
    PixelFormatChoice pixelFormat = PixelFormatChoice::Auto;
    int frameRateMilli = 0;
    bool capture40Fps = false;
    bool allowUnlistedFps = false;
    PresentationMode presentationMode = PresentationMode::Immediate;
    ScalingMode scalingMode = ScalingMode::Smooth;
    video::MatrixOverride colorMatrix = video::MatrixOverride::Auto;
    video::RangeOverride sdrRange = video::RangeOverride::Auto;
    bool upscaling = false;
    int nisSharpnessPercent = 15;
    bool cmaaPreserve = false;
    bool interpolation = false;
    bool interpolationPlayback = true;
    RifeHud rifeHud = RifeHud::LumaChroma;
    int rifeFrameRateMilli = -1;
    video::HdrInput hdrInput = video::HdrInput::Auto;
    HdrOutputMode hdrOutput = HdrOutputMode::Auto;
    HdrChromaLocation hdrChromaLocation = HdrChromaLocation::Auto;
    int sdrWhiteNits = 203;
    bool screenshotClipboard = false;
    bool showFpsBadge = false;

    std::string captureAudioDevice;
    std::string audioOutputDevice;
    int audioDeviceFrames = 256;
    int pcmQueueTargetMs = 25;
    DriftCorrection driftCorrection = DriftCorrection::Auto;
    int volumePercent = 100;
    int leftVolumePercent = 100;
    int rightVolumePercent = 100;
    bool allowVolumeBoost = false;
    bool muteWhenBackground = false;
    VolumeHudPosition volumeHudPosition = VolumeHudPosition::TopLeft;
    bool audioOnly = false;
    int audioOnlyWidth = 420;
    int audioOnlyHeight = 280;

    bool pixelPerfect = true;
    bool borderlessWindow = false;
    bool keepRelativeWindowSize = false;
    bool startFullscreen = false;
    FullscreenCursor fullscreenCursor = FullscreenCursor::AutoHide;
    FullscreenVideoSize fullscreenVideoSize = FullscreenVideoSize::Fit;
    FullscreenVideoPosition fullscreenVideoPosition = FullscreenVideoPosition::Center;
    std::string preferredDisplay;
    int windowWidth = 0;
    int windowHeight = 0;
    bool hasWindowPosition = false;
    int windowX = 0;
    int windowY = 0;

    recording::Options recording;
};

}
