#pragma once

#include "audio/AudioEngine.h"
#include "capture/FrameMailbox.h"
#include "capture/V4l2Capture.h"
#include "capture/V4l2Devices.h"
#include "diagnostics/CaptureFrameRateMonitor.h"
#include "diagnostics/DiagnosticReport.h"
#include "platform/SleepInhibitor.h"
#include "recording/EncoderSupport.h"
#include "recording/Recorder.h"
#include "screenshot/Screenshot.h"
#include "settings/AppSettings.h"
#include "ui/HdrSupport.h"
#include "ui/ImGuiPlatform.h"
#include "ui/SettingsScreen.h"
#include "ui/Theme.h"
#include "ui/ViewerOverlay.h"
#include "video/FrameInterpolator.h"
#include "video/HdrOutput.h"
#include "video/VideoRenderer.h"

#include <SDL3/SDL.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <future>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace llcv::app {

struct LaunchOptions {
    std::optional<settings::DisplayBackend> backend;
    bool forceSettings = false;
    bool forceSdr = false;
};

class App {
public:
    App() = default;
    ~App();
    App(const App&) = delete;
    App& operator=(const App&) = delete;

    int Run(const LaunchOptions& options);

private:
    enum class Screen { Settings, Video, AudioOnly };
    enum class ExitRequest { None, Quit, Settings };

    bool InitializeSdl(settings::DisplayBackend backend);
    bool InitializeWindow();
    bool CreateGlWindow(int colorBits, bool gles, std::string& error);
    void DestroyGlWindow();
    void InitializeImGui();
    void Shutdown();
    void MainLoop();
    int WaitTimeoutMs() const;

    void HandleEvent(const SDL_Event& event);
    bool CaptureShortcutKey(const SDL_KeyboardEvent& key);
    void HandleKey(const SDL_KeyboardEvent& key);
    void HandleWheel(const SDL_MouseWheelEvent& wheel);
    void HandleAudioDeviceRemoved(const SDL_AudioDeviceEvent& event);
    void Update();
    void UpdateStatistics(uint64_t nowMs);
    void UpdateCursor(uint64_t nowMs);
    void UpdateSleepPrevention();

    void RenderFrame();
    void DrawSettings();
    void DrawVideoOverlays();
    void DrawAudioOnly();
    void DrawCommonOverlays();
    void DrawMenu();
    void ExecuteMenuCommand(ui::MenuCommand command);
    std::vector<ui::DiagnosticsLine> BuildDiagnostics() const;
    ui::AudioMeterState BuildAudioState() const;
    void ApplyAudioState(const ui::AudioMeterState& state);
    ui::SettingsContext BuildSettingsContext();

    void RefreshDevices();
    void RefreshAudioDevices();
    void RefreshDisplays();
    std::string ResolveCaptureAudio(const capture::CaptureDevice* device) const;
    bool StartSession(std::string& error);
    void StopSession();
    void EnterSettings();
    bool StartAudio(std::string& error);
    void ConfigureSessionWindow();
    bool ApplyVideoWindowSize(bool useSavedSize);
    bool CaptureMatchesDisplay() const;
    void RestoreOneToOne();
    void RememberWindowDisplay();
    void FollowDisplayChange();
    void OpenLastRecording();
    void OpenReleaseNotes();
    static SDL_HitTestResult SDLCALL AudioOnlyHitTest(SDL_Window* window, const SDL_Point* point, void* data);
    void ApplyWindowConstraints();
    void PositionOnPreferredDisplay();
    void SetFullscreen(bool fullscreen);
    void ApplySwapInterval();
    int RequestedFps() const;
    void RefreshPreferredColor();
    void UpdateHdrState();
    ui::HdrSupport EvaluateHdrSupport(const capture::CaptureDevice* device) const;
    ui::HdrSupport SessionHdrSupport() const;
    void ApplyLanguage();
    void ApplyStyle();
    void ApplyVolume();
    void UpdateBackgroundMute();
    void ChangeVolume(int delta);
    void RememberWindowGeometry();
    void RequestQuit();
    void RequestSettings();
    void PerformExit(ExitRequest request);
    void DrawRecordingConfirm();
    void ToggleRecording();
    void StartRecording();
    void StopRecording();
    void ToggleRecordingPause();
    void PollRecording();
    bool RecordingActive() const;
    void ToggleMute();
    void ToggleDiagnostics();
    void RestartContentSampling();
    ui::FpsBadgeRates BadgeRates(uint64_t nowMs);
    std::string InterpolationStatsText() const;
    int AutoSourceFps() const;
    void ToggleFpsBadge();
    bool FpsBadgeVisible() const;
    void ToggleUpscaling();
    void ToggleInterpolation();
    bool UsesInterpolationCapture() const;
    bool UsesAutoContentCapture() const;
    void ReopenVideoInput(uint64_t missingMs);
    capture::CaptureConfig CaptureConfigFor(const std::string& devicePath, bool capture40) const;
    bool OpenAutoCapture(const capture::CaptureDevice& device);
    bool StartCapture(const capture::CaptureConfig& config, std::string& error);
    void UpdateAutoCapture();
    struct AutoContentInput {
        int64_t captureUs = 0;
        uint64_t sequence = 0;
        bool comparable = false;
        bool same = false;
    };
    struct InterpolatedFrame {
        GLuint generated = 0;
        bool replacesOriginal = false;
        bool nativePaced = false;
        int64_t slotUs = 0;
        int64_t originalAtUs = 0;
        int sourceFps = 0;
        int captureFps = 0;
    };
    InterpolatedFrame InterpolateFrame(int64_t arrivalUs, const AutoContentInput& input);
    void ReportInterpolation();
    std::string InterpolationText() const;
    void ReportUpscaling();
    std::string UpscalingText() const;
    void SetPlaybackMuted(bool muted);
    void ChooseRecordingFolder();
    static void SDLCALL OnRecordingFolderChosen(void* userdata, const char* const* files, int filter);
    void ApplyPlacement();
    void RequestScreenshot();
    void PollScreenshots();
    void CreateReport();
    void PollReport();
    void PollFreeBytes();
    std::string ReportSummary() const;
    std::optional<uint64_t> RecordingFreeBytes(const std::filesystem::path& directory);
    void CopyPngToClipboard(std::vector<uint8_t> png);
    void ShowToast(std::string text, bool error = false);
    void OpenFolder(const std::filesystem::path& path);
    void SaveSettings();
    void NotifyFrame();
    bool IsWayland() const;

    settings::AppSettings settings_;
    std::filesystem::path settingsPath_;
    SDL_Window* window_ = nullptr;
    SDL_GLContext glContext_ = nullptr;
    bool sdlInitialized_ = false;
    bool imguiInitialized_ = false;
    bool rendererInitialized_ = false;
    uint32_t frameEvent_ = 0;
    std::string videoDriver_;
    std::string logDirectoryText_;
    std::string screenshotDirectoryText_;
    uint64_t lastRenderMs_ = 0;
    std::string kernelRelease_;
    int framebufferBits_ = 8;
    bool glEs_ = false;
    bool forceSdr_ = false;

    ui::ImGuiPlatform platform_;
    ui::FontSet fonts_;
    ui::SettingsScreen settingsScreen_;
    float scale_ = 1.0f;

    recording::Recorder recorder_;
    recording::EncoderProbe encoderProbe_;
    video::VideoRenderer renderer_;
    video::FrameInterpolator interpolator_;
    video::InterpolationNotices interpolationNotices_;
    double interpolationFps_ = 0.0;
    std::string interpolationIssue_;
    bool immediateSwap_ = false;
    uint64_t interpolationIntent_ = 0;
    bool autoContent_ = false;
    bool startupRetried_ = false;
    bool videoRecoveryUsed_ = false;
    capture::CaptureConfig captureConfig_;
    int autoRate_ = 0;
    int autoFallback_ = 0;
    int autoRejected_ = 0;
    video::Vfg120Cadence autoCadence_;
    video::Vfg120ImmediatePacing autoPacing_;
    video::Vfg120Cadence::Plan autoPlan_;
    uint64_t autoPlanIntent_ = 0;
    bool autoEligible_ = false;
    uint64_t autoObservedMs_ = 0;
    int autoSourceFps_ = 0;
    std::string autoReason_;
    bool interpolationCapture_ = false;
    bool interpolationCapture40_ = false;
    video::HdrOutput hdrOutput_;
    video::PreferredColor preferredColor_;
    bool hdrActive_ = false;
    capture::FrameMailbox mailbox_;
    capture::V4l2Capture capture_;
    audio::AudioEngine audio_;
    screenshot::Service screenshots_;
    platform::SleepInhibitor sleepInhibitor_;

    std::vector<capture::CaptureDevice> captureDevices_;
    std::vector<audio::AudioDeviceEntry> recordingDevices_;
    std::vector<audio::AudioDeviceEntry> playbackDevices_;
    std::vector<ui::DisplayEntry> displays_;

    Screen screen_ = Screen::Settings;
    bool running_ = true;
    bool pendingStart_ = false;
    bool pendingStyle_ = false;
    bool audioDevicesChanged_ = false;
    int redrawFrames_ = 3;
    bool newVideoFrame_ = false;
    std::atomic<bool> framePending_{false};
    std::string errorMessage_;
    std::string settingsSaveError_;

    std::optional<capture::ResolvedMode> activeMode_;
    std::string activeDeviceName_;
    std::optional<capture::CaptureDevice> activeDevice_;
    std::string captureAudioName_;
    std::string audioError_;
    std::future<diagnostics::ReportResult> reportJob_;
    std::string reportStatus_;
    std::future<std::pair<std::filesystem::path, std::optional<uint64_t>>> freeBytesJob_;
    std::optional<uint64_t> freeBytes_;
    std::filesystem::path freeBytesDirectory_;
    uint64_t freeBytesCheckedMs_ = 0;
    bool audioWanted_ = false;
    uint64_t audioRetryMs_ = 0;
    uint64_t sessionStartMs_ = 0;

    bool fullscreen_ = false;
    bool focused_ = true;
    bool diagnosticsVisible_ = false;
    uint32_t contentSession_ = 0;
    ui::FpsBadgeCadence fpsBadgeCadence_;
    int fpsBadgeSourceFps_ = 0;
    bool fpsBadgeSampling_ = false;
    bool audioOsdVisible_ = false;
    bool helpVisible_ = false;
    bool menuVisible_ = false;
    bool altTapPending_ = false;
    SDL_Scancode shortcutKeyToRelease_ = SDL_SCANCODE_UNKNOWN;
    ui::MenuCommand pendingMenuCommand_ = ui::MenuCommand::None;
    bool playbackMuted_ = false;
    ExitRequest confirmExit_ = ExitRequest::None;
    ExitRequest pendingExit_ = ExitRequest::None;
    std::string lastRecordingText_;
    std::filesystem::path lastRecordingPath_;
    std::optional<settings::AppSettings> settingsBeforeEdit_;
    SDL_DisplayID windowDisplay_ = 0;
    SDL_Rect windowDisplayBounds_{0, 0, 0, 0};
    std::array<float, 4> audioOnlyControls_{0.0f, 0.0f, 0.0f, 0.0f};
    std::mutex folderMutex_;
    std::optional<std::string> chosenFolder_;
    std::string folderError_;
    bool cursorHidden_ = false;
    uint64_t lastMouseMoveMs_ = 0;
    float wheelAccumulator_ = 0.0f;
    uint64_t volumeHudUntilMs_ = 0;
    std::string toastText_;
    bool toastError_ = false;
    uint64_t toastUntilMs_ = 0;
    bool noSignalShown_ = false;
    bool captureAudioMissing_ = false;
    capture::CaptureState lastCaptureState_ = capture::CaptureState::Stopped;

    uint64_t presentedFrames_ = 0;
    uint64_t statsWindowStartMs_ = 0;
    uint64_t statsCapturedBase_ = 0;
    uint64_t statsPresentedBase_ = 0;
    uint64_t statsProcessingNsBase_ = 0;
    uint64_t statsProcessingSamplesBase_ = 0;
    double latencySumMs_ = 0.0;
    uint64_t latencySamples_ = 0;
    double inputFps_ = 0.0;
    diagnostics::CaptureFrameRateMonitor frameRateMonitor_;
    bool frameRateOverdelivery_ = false;
    bool upscalingToastPending_ = false;
    bool upscalingFailureShown_ = false;
    video::UpscaleState reportedUpscaleState_ = video::UpscaleState::Off;
    double presentFps_ = 0.0;
    double averageLatencyMs_ = -1.0;
    double averageProcessingMs_ = -1.0;
};

}
