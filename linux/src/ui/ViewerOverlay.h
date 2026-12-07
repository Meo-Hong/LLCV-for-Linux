#pragma once

#include "input/Shortcuts.h"
#include "recording/Recorder.h"
#include "settings/AppSettings.h"
#include "ui/HdrSupport.h"
#include "ui/Theme.h"

#include <cstdint>
#include <string>
#include <vector>

namespace llcv::ui {

struct DiagnosticsLine {
    std::string label;
    std::string value;
};

struct AudioMeterState {
    int master = 100;
    int left = 100;
    int right = 100;
    bool boost = false;
    bool available = false;
    bool muted = false;
    bool playbackMuted = false;
    bool muteToggled = false;
    bool unmute = false;
    ImVec2 controlsMin{0.0f, 0.0f};
    ImVec2 controlsMax{0.0f, 0.0f};
    int peakLeft = 0;
    int peakRight = 0;
    uint64_t clipEvents = 0;
    bool clipActive = false;
    std::string captureName;
    std::string outputName;
    std::string status;
};

void DrawDiagnostics(const std::vector<DiagnosticsLine>& lines, const input::Bindings& shortcuts, const FontSet& fonts,
                     float scale);
void DrawVolumeHud(int volume, bool muted, settings::VolumeHudPosition position, float alpha, float scale,
                   float topLeftBottom = 0.0f);
struct FpsBadgeRates {
    int detected = 0;
    int submitted = 0;
};

FpsBadgeRates FpsBadgeDisplayRates(int detectedTenths, double submittedFps, bool generated);
float DrawFpsBadge(FpsBadgeRates rates, const FontSet& fonts, float scale);
void DrawToast(const std::string& text, bool error, float alpha, float scale);
void DrawCenterNotice(const std::string& title, const std::string& detail, const FontSet& fonts, float scale);
bool DrawAudioOsd(AudioMeterState& state, const input::Bindings& shortcuts, const FontSet& fonts, float scale);
bool DrawAudioOnlyView(AudioMeterState& state, const input::Bindings& shortcuts, const FontSet& fonts, float scale);
void DrawHelp(bool* open, bool audioOnly, const HdrSupport& hdr, const input::Bindings& shortcuts, const FontSet& fonts,
              float scale);
void DrawMuteIndicator(float scale);
void DrawRecordingIndicator(const recording::Status& status, float scale);

enum class ConfirmResult { None, Confirm, Cancel };
ConfirmResult DrawRecordingConfirm(bool settings, const input::Bindings& shortcuts, const FontSet& fonts, float scale);

enum class MenuCommand {
    None,
    Fullscreen,
    RestoreSize,
    Borderless,
    ScalingSmooth,
    ScalingSharp,
    Upscaling,
    Interpolation,
    PresentImmediate,
    PresentVSync,
    Diagnostics,
    FpsBadge,
    AudioOsd,
    VolumeUp,
    VolumeDown,
    BackgroundMute,
    Mute,
    Recording,
    RecordingPause,
    OpenRecordings,
    OpenLastRecording,
    Screenshot,
    OpenScreenshots,
    OpenLogs,
    Settings,
    Help,
    Quit,
};

struct MenuState {
    bool audioOnly = false;
    bool fullscreen = false;
    bool borderless = false;
    bool sharp = false;
    bool upscaling = false;
    bool interpolation = false;
    bool interpolationAvailable = false;
    bool vsync = false;
    bool diagnostics = false;
    bool fpsBadge = false;
    bool audioOsd = false;
    bool backgroundMute = false;
    bool playbackMuted = false;
    bool recording = false;
    bool recordingPaused = false;
    bool recordingBusy = false;
    bool lastRecording = false;
    int volume = 100;
};

MenuCommand DrawMenuBar(const MenuState& state, const input::Bindings& shortcuts, float scale);

}
