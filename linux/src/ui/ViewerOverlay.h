#pragma once

#include "input/Shortcuts.h"
#include "recording/Recorder.h"
#include "settings/AppSettings.h"
#include "ui/HdrSupport.h"
#include "ui/Theme.h"

#include <algorithm>
#include <cstdint>
#include <cstdlib>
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

class FpsBadgeCadence {
public:
    void Reset() { *this = {}; }

    FpsBadgeRates Prepare(uint64_t nowUs, int detectedTenths, int sourceFps, uint32_t session, uint64_t intent) {
        const FpsBadgeRates original = FpsBadgeDisplayRates(detectedTenths, 0, false);
        if (sourceFps <= 0 || std::abs(detectedTenths - sourceFps * 10) > std::max(5, sourceFps / 2)) {
            Reset();
            return original;
        }
        if (sourceFps != sourceFps_ || session != session_ || intent != intent_ ||
            (started_ && nowUs - lastPresentUs_ > 150'000)) {
            Reset();
            sourceFps_ = sourceFps;
            session_ = session;
            intent_ = intent;
        }
        return measured_ > 0 ? FpsBadgeDisplayRates(sourceFps * 10, measured_, true) : original;
    }

    void Presented(uint64_t nowUs, bool generated) {
        if (!sourceFps_) return;
        if (!started_ || nowUs - lastPresentUs_ > 150'000) {
            started_ = true;
            startUs_ = lastPresentUs_ = nowUs;
            count_ = 0;
            generated_ = false;
            measured_ = 0;
            return;
        }
        lastPresentUs_ = nowUs;
        ++count_;
        generated_ |= generated;
        const uint64_t elapsed = nowUs - startUs_;
        if (elapsed < 500'000) return;
        measured_ = generated_ ? count_ * 1'000'000.0 / static_cast<double>(elapsed) : 0;
        startUs_ = nowUs;
        count_ = 0;
        generated_ = false;
    }

private:
    int sourceFps_ = 0;
    uint32_t session_ = 0;
    uint64_t intent_ = 0;
    uint64_t startUs_ = 0;
    uint64_t lastPresentUs_ = 0;
    unsigned count_ = 0;
    double measured_ = 0;
    bool started_ = false;
    bool generated_ = false;
};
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
