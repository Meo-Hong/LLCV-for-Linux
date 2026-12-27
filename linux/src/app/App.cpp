#include "app/App.h"

#include "app/AppInfo.h"
#include "app/ModeSelection.h"
#include "capture/UvcDescriptors.h"
#include "diagnostics/DiagnosticReport.h"
#include "diagnostics/Logger.h"
#include "input/Shortcuts.h"
#include "platform/Clock.h"
#include "platform/Paths.h"
#include "platform/PngImage.h"
#include "platform/Strings.h"
#include "recording/RecordingStorage.h"
#include "settings/SettingsStore.h"
#include "ui/Text.h"
#include "video/GlApi.h"

#include <backends/imgui_impl_opengl3.h>

#include <sys/utsname.h>
#include <time.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <system_error>
#include <utility>

namespace llcv::app {
namespace {

using diagnostics::Log;
using platform::Format;
using ui::T;

std::string JoinFormatNames(const std::vector<std::string>& names) {
    constexpr size_t kShownNames = 3;
    std::string text;
    for (size_t i = 0; i < names.size() && i < kShownNames; ++i) text += (i ? ", " : "") + names[i];
    if (names.size() > kShownNames) text += ", …";
    return text;
}

std::string UnsupportedFormatNotice(const capture::CaptureDevice& device, int width, int height) {
    if (device.modes.empty()) {
        const auto names = capture::UnsupportedFormatNames(device);
        if (names.empty()) return {};
        return Format(T("This device offers only pixel formats LLCV cannot use (%s). Select another device."),
                      JoinFormatNames(names).c_str());
    }
    if (!capture::FormatsAt(device, width, height).empty()) return {};
    const auto names = capture::UnsupportedFormatsAt(device, width, height);
    if (names.empty()) return {};
    return Format(T("At this resolution the device offers only pixel formats LLCV cannot use (%s). "
                    "Select another resolution."),
                  JoinFormatNames(names).c_str());
}

constexpr int kSettingsWidth = 1000;
constexpr int kSettingsHeight = 680;
constexpr uint64_t kCursorHideMs = 2000;
constexpr uint64_t kVolumeHudMs = 1500;
constexpr uint64_t kFadeMs = 300;
constexpr uint64_t kNoSignalMs = 1500;
constexpr uint64_t kVideoReopenMs = 5000;

struct ClipboardPng {
    std::vector<uint8_t> data;
};

const void* SDLCALL ProvideClipboard(void* userdata, const char* mimeType, size_t* size) {
    auto* png = static_cast<ClipboardPng*>(userdata);
    if (!png || !mimeType || std::strcmp(mimeType, "image/png") != 0) {
        *size = 0;
        return nullptr;
    }
    *size = png->data.size();
    return png->data.data();
}

void SDLCALL ReleaseClipboard(void* userdata) {
    delete static_cast<ClipboardPng*>(userdata);
}

const char* BackendHint(settings::DisplayBackend backend) {
    switch (backend) {
    case settings::DisplayBackend::Wayland: return "wayland";
    case settings::DisplayBackend::X11: return "x11";
    case settings::DisplayBackend::Auto: break;
    }
    return nullptr;
}

unsigned long long U(uint64_t value) {
    return static_cast<unsigned long long>(value);
}

double FramesToMs(uint64_t frames) {
    return static_cast<double>(frames) * 1000.0 / audio::AudioEngine::kSampleRate;
}

std::string Ms(double value) {
    return value < 0.0 ? std::string("-") : Format("%.2f ms", value);
}

float FadeAlpha(uint64_t now, uint64_t until) {
    if (now < until) return 1.0f;
    if (now >= until + kFadeMs) return 0.0f;
    return 1.0f - static_cast<float>(now - until) / static_cast<float>(kFadeMs);
}

std::string StartErrorText(recording::StartError error) {
    switch (error) {
    case recording::StartError::Busy: return T("The previous recording is still being finalized.");
    case recording::StartError::Unavailable:
        return T("This build has no recording support. Rebuild LLCV with the FFmpeg development files installed.");
    case recording::StartError::UnsupportedFormat: return T("This input format cannot be recorded.");
    case recording::StartError::HdrInput:
        return T("HDR input cannot be recorded. Recording supports SDR video only.");
    case recording::StartError::StorageUnavailable: return T("The recording folder is unavailable.");
    case recording::StartError::DiskFull: return T("Not enough free space in the recording folder.");
    case recording::StartError::None: break;
    }
    return {};
}

std::string FailureText(recording::Failure failure) {
    switch (failure) {
    case recording::Failure::DiskFull: return T("Recording stopped: not enough disk space.");
    case recording::Failure::WriteFailed: return T("Recording stopped: the file could not be written.");
    case recording::Failure::Overload:
        return T("Recording stopped: encoding or writing could not keep up. Lower the recording resolution or frame "
                 "limit.");
    case recording::Failure::EncoderFailed: return T("Recording stopped: the encoder reported an error.");
    case recording::Failure::StorageUnavailable: return T("The recording folder is unavailable.");
    case recording::Failure::FinalizeFailed: return T("The recording file could not be finalized.");
    case recording::Failure::ConversionTooSlow:
        return T("Recording did not start: RGB conversion is too slow for this resolution and frame rate. Lower the "
                 "recording resolution or frame limit.");
    case recording::Failure::None: break;
    }
    return T("Recording could not be completed.");
}

const char* CodecName(recording::Codec codec) {
    switch (codec) {
    case recording::Codec::Hevc: return "HEVC";
    case recording::Codec::Av1: return "AV1";
    case recording::Codec::H264: break;
    }
    return "H.264";
}

std::string Elapsed(uint64_t milliseconds) {
    const unsigned long long seconds = milliseconds / 1000;
    return Format("%02llu:%02llu:%02llu", seconds / 3600, seconds / 60 % 60, seconds % 60);
}

}

App::~App() {
    Shutdown();
}

int App::Run(const LaunchOptions& options) {
    forceSdr_ = options.forceSdr;
    settingsPath_ = platform::SettingsFilePath();
    settings_ = settings::LoadSettings(settingsPath_);
    diagnostics::Logger::Instance().SetFileLogging(settings_.saveLog);
    Log("LLCV %s starting, settings %s", kVersion, settingsPath_.c_str());

    if (!InitializeSdl(options.backend.value_or(settings_.displayBackend))) return 1;
    if (!SDL_SetCurrentThreadPriority(SDL_THREAD_PRIORITY_HIGH)) {
        Log("[thread] render thread priority unchanged: %s", SDL_GetError());
    }
    ApplyLanguage();
    if (!InitializeWindow()) return 1;
    InitializeImGui();
    capture_.SetRawFrameSink(&recorder_);
    audio_.SetCaptureTap(&recorder_);
    screenshotDirectoryText_ = platform::ScreenshotDirectory().string();
    kernelRelease_ = capture::KernelRelease();
    logDirectoryText_ = platform::LogDirectory().string();
    RefreshDevices();

    const bool reviewStartup = settings_.startupSettingsVersion != kVersion;
    bool started = false;
    if (settings_.skipStartupSettings && !options.forceSettings && !reviewStartup) {
        std::string error;
        started = StartSession(error);
        if (!started) {
            errorMessage_ = error;
            Log("[session] start failed: %s", error.c_str());
        }
    }
    if (!started) {
        if (reviewStartup) {
            if (settings_.skipStartupSettings) Log("[settings] showing settings once after updating to %s", kVersion);
            settings_.startupSettingsVersion = kVersion;
            SaveSettings();
        }
        EnterSettings();
    }

    MainLoop();
    StopSession();
    SaveSettings();
    Shutdown();
    return 0;
}

bool App::InitializeSdl(settings::DisplayBackend backend) {
    SDL_SetAppMetadata(kAppName, kVersion, kAppId);
    SDL_SetHint(SDL_HINT_APP_ID, kAppId);
    SDL_SetHint(SDL_HINT_VIDEO_ALLOW_SCREENSAVER, "1");
    const char* hint = BackendHint(backend);
    if (hint) SDL_SetHint(SDL_HINT_VIDEO_DRIVER, hint);
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        Log("[sdl] video init failed (%s): %s", hint ? hint : "auto", SDL_GetError());
        if (!hint) return false;
        SDL_ResetHint(SDL_HINT_VIDEO_DRIVER);
        if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
            Log("[sdl] video init failed: %s", SDL_GetError());
            return false;
        }
    }
    sdlInitialized_ = true;
    if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) Log("[sdl] audio init failed: %s", SDL_GetError());
    const char* driver = SDL_GetCurrentVideoDriver();
    videoDriver_ = driver ? driver : "";
    const char* audioDriver = SDL_GetCurrentAudioDriver();
    const int version = SDL_GetVersion();
    Log("[sdl] SDL %d.%d.%d, video %s, audio %s", SDL_VERSIONNUM_MAJOR(version), SDL_VERSIONNUM_MINOR(version),
        SDL_VERSIONNUM_MICRO(version), videoDriver_.c_str(), audioDriver ? audioDriver : "none");
    frameEvent_ = SDL_RegisterEvents(1);
    return frameEvent_ != 0;
}

bool App::CreateGlWindow(int colorBits, bool gles, std::string& error) {
    SDL_GL_ResetAttributes();
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, gles ? 0 : 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, gles ? SDL_GL_CONTEXT_PROFILE_ES : SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 0);
    SDL_GL_SetAttribute(SDL_GL_RED_SIZE, colorBits);
    SDL_GL_SetAttribute(SDL_GL_GREEN_SIZE, colorBits);
    SDL_GL_SetAttribute(SDL_GL_BLUE_SIZE, colorBits);
    SDL_GL_SetAttribute(SDL_GL_ALPHA_SIZE, 0);

    const SDL_WindowFlags flags =
        SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | SDL_WINDOW_HIDDEN;
    window_ = SDL_CreateWindow(kAppName, kSettingsWidth, kSettingsHeight, flags);
    if (!window_) {
        error = std::string("window: ") + SDL_GetError();
        return false;
    }
    glContext_ = SDL_GL_CreateContext(window_);
    if (!glContext_) {
        error = std::string(gles ? "OpenGL ES 3.0 context: " : "OpenGL 3.3 context: ") + SDL_GetError();
        return false;
    }
    SDL_GL_MakeCurrent(window_, glContext_);
    int red = 0;
    SDL_GL_GetAttribute(SDL_GL_RED_SIZE, &red);
    framebufferBits_ = red > 0 ? red : 8;
    if (framebufferBits_ < colorBits) {
        error = Format("requested %d-bit color, got %d-bit", colorBits, framebufferBits_);
        return false;
    }
    return true;
}

void App::DestroyGlWindow() {
    if (glContext_) {
        SDL_GL_DestroyContext(glContext_);
        glContext_ = nullptr;
    }
    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }
}

bool App::InitializeWindow() {
    const bool deepColor = !forceSdr_ && video::HdrOutput::Compiled() && IsWayland() &&
                           settings_.hdrOutput != settings::HdrOutputMode::ToneMap;
    std::string error;
    bool created = false;
    for (const bool gles : {false, true}) {
        if (deepColor) {
            created = CreateGlWindow(10, gles, error);
            if (!created) {
                Log("[gl] 10-bit framebuffer unavailable (%s); using 8-bit", error.c_str());
                DestroyGlWindow();
                error.clear();
            }
        }
        if (!created) created = CreateGlWindow(8, gles, error);
        if (created) {
            glEs_ = gles;
            error.clear();
            break;
        }
        Log("[gl] %s", error.c_str());
        DestroyGlWindow();
    }
    if (created) {
        std::string missing;
        if (!video::LoadGlApi(missing)) error = "OpenGL function missing: " + missing;
    }
    if (error.empty() && !renderer_.Initialize(error, glEs_)) error = "renderer: " + error;
    if (!error.empty()) {
        Log("[gl] %s", error.c_str());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, kAppName, error.c_str(), window_);
        return false;
    }
    rendererInitialized_ = true;
    Log("[gl] %s / %s / %s, %d-bit framebuffer", reinterpret_cast<const char*>(video::gl.GetString(GL_VENDOR)),
        reinterpret_cast<const char*>(video::gl.GetString(GL_RENDERER)),
        reinterpret_cast<const char*>(video::gl.GetString(GL_VERSION)), framebufferBits_);
    if (IsWayland() && !forceSdr_) hdrOutput_.Initialize(window_);

    std::vector<uint8_t> pixels;
    int width = 0;
    int height = 0;
    const auto icon = platform::FindAppIcon();
    if (!icon.empty() && platform::LoadPngRgba(icon, pixels, width, height)) {
        if (SDL_Surface* surface = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels.data(), width * 4)) {
            SDL_SetWindowIcon(window_, surface);
            SDL_DestroySurface(surface);
        }
    }
    return true;
}

void App::InitializeImGui() {
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.LogFilename = nullptr;
    platform_.Initialize(window_);
    ImGui_ImplOpenGL3_Init(glEs_ ? "#version 300 es" : "#version 330 core");
    fonts_ = ui::LoadFonts();
    imguiInitialized_ = true;
    ApplyStyle();
}

void App::Shutdown() {
    recorder_.Stop();
    if (!recorder_.WaitIdle(15000)) Log("[recording] still finalizing at shutdown");
    capture_.Stop();
    audio_.Stop();
    capture_.SetRawFrameSink(nullptr);
    audio_.SetCaptureTap(nullptr);
    sleepInhibitor_.Release();
    hdrOutput_.Shutdown();
    if (imguiInitialized_) {
        ImGui_ImplOpenGL3_Shutdown();
        platform_.Shutdown();
        ImGui::DestroyContext();
        imguiInitialized_ = false;
    }
    if (rendererInitialized_) {
        interpolator_.Reset();
        renderer_.Shutdown();
        rendererInitialized_ = false;
    }
    DestroyGlWindow();
    if (sdlInitialized_) {
        SDL_Quit();
        sdlInitialized_ = false;
    }
}

void App::MainLoop() {
    while (running_) {
        SDL_Event event;
        if (SDL_WaitEventTimeout(&event, WaitTimeoutMs())) {
            HandleEvent(event);
            while (SDL_PollEvent(&event)) HandleEvent(event);
        }
        Update();
        if (!running_) break;
        if (newVideoFrame_ || redrawFrames_ > 0) {
            RenderFrame();
            if (redrawFrames_ > 0) --redrawFrames_;
        }
        if (pendingStyle_) {
            pendingStyle_ = false;
            ApplyStyle();
            redrawFrames_ = std::max(redrawFrames_, 3);
        }
        if (pendingMenuCommand_ != ui::MenuCommand::None) {
            const ui::MenuCommand command = pendingMenuCommand_;
            pendingMenuCommand_ = ui::MenuCommand::None;
            ExecuteMenuCommand(command);
            redrawFrames_ = std::max(redrawFrames_, 2);
        }
        if (pendingExit_ != ExitRequest::None) {
            const ExitRequest request = pendingExit_;
            pendingExit_ = ExitRequest::None;
            PerformExit(request);
            redrawFrames_ = std::max(redrawFrames_, 3);
        }
        if (pendingStart_) {
            pendingStart_ = false;
            std::string error;
            if (!StartSession(error)) {
                errorMessage_ = error;
                Log("[session] start failed: %s", error.c_str());
            }
            redrawFrames_ = std::max(redrawFrames_, 3);
        }
    }
}

int App::WaitTimeoutMs() const {
    if (newVideoFrame_ || redrawFrames_ > 0) return 0;
    const uint64_t now = platform::MonotonicMs();
    if (now < volumeHudUntilMs_ + kFadeMs || now < toastUntilMs_ + kFadeMs) return 16;
    if (screen_ == Screen::Settings) return 500;
    if (diagnosticsVisible_ || audioOsdVisible_ || screen_ == Screen::AudioOnly) return 100;
    return 250;
}

void App::HandleEvent(const SDL_Event& event) {
    if (event.type == frameEvent_) {
        framePending_.store(false, std::memory_order_release);
        newVideoFrame_ = true;
        return;
    }
    if ((event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP) && CaptureShortcutKey(event.key)) {
        redrawFrames_ = std::max(redrawFrames_, 2);
        return;
    }
    if (imguiInitialized_) platform_.ProcessEvent(event);
    redrawFrames_ = std::max(redrawFrames_, 2);

    switch (event.type) {
    case SDL_EVENT_QUIT:
        running_ = false;
        break;
    case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
        RequestQuit();
        break;
    case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        pendingStyle_ = true;
        if (screen_ == Screen::Video && settings_.pixelPerfect && !fullscreen_) ApplyVideoWindowSize(true);
        break;
    case SDL_EVENT_WINDOW_FOCUS_GAINED:
        focused_ = true;
        UpdateBackgroundMute();
        break;
    case SDL_EVENT_WINDOW_FOCUS_LOST:
        focused_ = false;
        altTapPending_ = false;
        settingsScreen_.CancelShortcutCapture();
        UpdateBackgroundMute();
        break;
    case SDL_EVENT_WINDOW_MOVED:
    case SDL_EVENT_WINDOW_RESIZED:
        RememberWindowGeometry();
        break;
    case SDL_EVENT_WINDOW_ENTER_FULLSCREEN:
        fullscreen_ = true;
        break;
    case SDL_EVENT_WINDOW_LEAVE_FULLSCREEN:
        fullscreen_ = false;
        ApplyWindowConstraints();
        break;
    case SDL_EVENT_KEY_DOWN:
        if (event.key.key == SDLK_LALT || event.key.key == SDLK_RALT) {
            if (!event.key.repeat) altTapPending_ = true;
        } else {
            altTapPending_ = false;
        }
        HandleKey(event.key);
        break;
    case SDL_EVENT_KEY_UP:
        if ((event.key.key == SDLK_LALT || event.key.key == SDLK_RALT) && altTapPending_ &&
            screen_ != Screen::Settings) {
            menuVisible_ = !menuVisible_;
            lastMouseMoveMs_ = platform::MonotonicMs();
        }
        altTapPending_ = false;
        break;
    case SDL_EVENT_MOUSE_MOTION:
        lastMouseMoveMs_ = platform::MonotonicMs();
        if (cursorHidden_) {
            SDL_ShowCursor();
            cursorHidden_ = false;
        }
        break;
    case SDL_EVENT_MOUSE_WHEEL:
        HandleWheel(event.wheel);
        break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
        altTapPending_ = false;
        if (menuVisible_ && !ImGui::GetIO().WantCaptureMouse) {
            menuVisible_ = false;
            break;
        }
        if (event.button.button == SDL_BUTTON_LEFT && event.button.clicks == 2 && screen_ == Screen::Video &&
            !ImGui::GetIO().WantCaptureMouse) {
            SetFullscreen(!fullscreen_);
        }
        break;
    case SDL_EVENT_AUDIO_DEVICE_ADDED:
        audioDevicesChanged_ = true;
        break;
    case SDL_EVENT_AUDIO_DEVICE_REMOVED:
        audioDevicesChanged_ = true;
        HandleAudioDeviceRemoved(event.adevice);
        break;
    case SDL_EVENT_DISPLAY_ADDED:
    case SDL_EVENT_DISPLAY_REMOVED:
        RefreshDisplays();
        break;
    case SDL_EVENT_WINDOW_DISPLAY_CHANGED:
        RefreshPreferredColor();
        UpdateHdrState();
        FollowDisplayChange();
        break;
    default:
        break;
    }
}

bool App::CaptureShortcutKey(const SDL_KeyboardEvent& key) {
    if (shortcutKeyToRelease_ != SDL_SCANCODE_UNKNOWN && key.scancode == shortcutKeyToRelease_) {
        if (!key.down || key.repeat) {
            if (!key.down) shortcutKeyToRelease_ = SDL_SCANCODE_UNKNOWN;
            return true;
        }
        shortcutKeyToRelease_ = SDL_SCANCODE_UNKNOWN;
    }
    if (screen_ != Screen::Settings || !settingsScreen_.CapturingShortcut()) return false;
    if (!key.down || key.repeat || input::IsModifierKey(key.scancode)) return true;
    if (settingsScreen_.CaptureShortcut(settings_, input::FromKeyEvent(key))) shortcutKeyToRelease_ = key.scancode;
    return true;
}

void App::HandleKey(const SDL_KeyboardEvent& key) {
    if (key.repeat || screen_ == Screen::Settings) return;
    const auto action = input::FindAction(settings_.shortcuts, input::FromKeyEvent(key));
    if (confirmExit_ != ExitRequest::None) {
        if (action == input::Action::Exit) confirmExit_ = ExitRequest::None;
        return;
    }
    if ((key.key == SDLK_RETURN || key.key == SDLK_KP_ENTER) && (key.mod & SDL_KMOD_ALT)) {
        SetFullscreen(!fullscreen_);
        return;
    }
    if (!action) return;
    switch (*action) {
    case input::Action::Help:
        helpVisible_ = !helpVisible_;
        break;
    case input::Action::Settings:
        RequestSettings();
        break;
    case input::Action::AudioOsd:
        if (screen_ == Screen::Video) audioOsdVisible_ = !audioOsdVisible_;
        break;
    case input::Action::PixelPerfect:
        RestoreOneToOne();
        break;
    case input::Action::Fullscreen:
        SetFullscreen(!fullscreen_);
        break;
    case input::Action::Screenshot:
        if (screen_ == Screen::Video) RequestScreenshot();
        break;
    case input::Action::Diagnostics:
        ToggleDiagnostics();
        break;
    case input::Action::FpsOverlay:
        ToggleFpsBadge();
        break;
    case input::Action::Exit:
        if (menuVisible_) {
            menuVisible_ = false;
        } else if (helpVisible_) {
            helpVisible_ = false;
        } else if (fullscreen_) {
            SetFullscreen(false);
        } else {
            RequestQuit();
        }
        break;
    case input::Action::Recording:
        ToggleRecording();
        break;
    case input::Action::Mute:
        ToggleMute();
        break;
    case input::Action::Upscaling:
        if (screen_ == Screen::Video) ToggleUpscaling();
        break;
    case input::Action::FrameInterpolation:
        if (screen_ == Screen::Video) ToggleInterpolation();
        break;
    default:
        break;
    }
}

void App::HandleWheel(const SDL_MouseWheelEvent& wheel) {
    if (screen_ == Screen::Settings) return;
    const bool overUi = screen_ == Screen::AudioOnly ? ImGui::IsAnyItemHovered() : ImGui::GetIO().WantCaptureMouse;
    if (overUi) return;
    wheelAccumulator_ += wheel.y;
    while (wheelAccumulator_ >= 1.0f) {
        ChangeVolume(5);
        wheelAccumulator_ -= 1.0f;
    }
    while (wheelAccumulator_ <= -1.0f) {
        ChangeVolume(-5);
        wheelAccumulator_ += 1.0f;
    }
}

void App::HandleAudioDeviceRemoved(const SDL_AudioDeviceEvent& event) {
    if (!audio_.Running() || !audio_.OwnsDevice(event.which)) return;
    Log("[audio] device %u removed during playback", static_cast<unsigned>(event.which));
    audio_.Stop();
    audioError_ = T("Audio device disconnected · it is restored automatically when it returns");
    ShowToast(audioError_, true);
    audioRetryMs_ = platform::MonotonicMs() + 1000;
}

void App::Update() {
    const uint64_t now = platform::MonotonicMs();
    PollScreenshots();
    PollReport();
    PollFreeBytes();
    PollRecording();
    {
        std::lock_guard<std::mutex> lock(folderMutex_);
        if (chosenFolder_) {
            settings_.recording.folder = *chosenFolder_;
            chosenFolder_.reset();
            redrawFrames_ = std::max(redrawFrames_, 1);
        }
        if (!folderError_.empty()) {
            errorMessage_ = Format(T("The folder dialog is unavailable: %s"), folderError_.c_str());
            folderError_.clear();
            redrawFrames_ = std::max(redrawFrames_, 1);
        }
    }

    if (audioDevicesChanged_) {
        audioDevicesChanged_ = false;
        RefreshAudioDevices();
        if (screen_ != Screen::Settings && audioWanted_ && !audio_.Running()) audioRetryMs_ = now;
    }
    if (screen_ != Screen::Settings && audioWanted_ && !audio_.Running() && audioRetryMs_ != 0 &&
        now >= audioRetryMs_) {
        std::string error;
        if (StartAudio(error)) {
            audioError_.clear();
            audioRetryMs_ = 0;
            ShowToast(T("Audio restored."));
        } else {
            audioError_ = error;
            audioRetryMs_ = now + 2000;
        }
        redrawFrames_ = std::max(redrawFrames_, 1);
    }

    if (screen_ == Screen::Video) {
        const auto state = capture_.State();
        if (state != lastCaptureState_) {
            lastCaptureState_ = state;
            UpdateSleepPrevention();
            redrawFrames_ = std::max(redrawFrames_, 1);
        }
        const uint64_t lastFrameMs = capture_.Counters().lastFrameNs.load(std::memory_order_acquire) / 1000000ull;
        const bool noSignal = lastFrameMs == 0 ? now - sessionStartMs_ > kNoSignalMs : now - lastFrameMs > kNoSignalMs;
        if (noSignal != noSignalShown_) {
            noSignalShown_ = noSignal;
            redrawFrames_ = std::max(redrawFrames_, 1);
        }
        if (state == capture::CaptureState::Streaming && lastFrameMs != 0 && now > lastFrameMs &&
            now - lastFrameMs >= kVideoReopenMs && !videoRecoveryUsed_ && !recorder_.Busy()) {
            videoRecoveryUsed_ = true;
            ReopenVideoInput(now - lastFrameMs);
        }
        const bool audioMissing = !noSignalShown_ && audio_.CaptureMissing(now);
        if (audioMissing != captureAudioMissing_) {
            captureAudioMissing_ = audioMissing;
            if (audioMissing) {
                Log("[audio] no capture audio packets; continuing video");
                ShowToast(T("No audio input · check Audio → Capture audio device"), true);
            }
            redrawFrames_ = std::max(redrawFrames_, 1);
        }
    }

    if (hdrOutput_.TakePreferredChanged()) {
        RefreshPreferredColor();
        UpdateHdrState();
        redrawFrames_ = std::max(redrawFrames_, 1);
    }

    UpdateAutoCapture();
    capture_.SetContentSession(screen_ == Screen::Video && (diagnosticsVisible_ || FpsBadgeVisible()) ? contentSession_
                                                                                                         : 0);
    UpdateStatistics(now);
    UpdateCursor(now);

    const bool animating = now < volumeHudUntilMs_ + kFadeMs || now < toastUntilMs_ + kFadeMs;
    const bool liveOverlay =
        screen_ != Screen::Settings && (diagnosticsVisible_ || audioOsdVisible_ || screen_ == Screen::AudioOnly);
    const bool recordingShown = screen_ == Screen::Video && recorder_.Busy();
    const bool slowOverlay = recordingShown || FpsBadgeVisible();
    if (animating || (liveOverlay && now - lastRenderMs_ >= 100) || (slowOverlay && now - lastRenderMs_ >= 500)) {
        redrawFrames_ = std::max(redrawFrames_, 1);
    }
}

void App::UpdateStatistics(uint64_t now) {
    if (statsWindowStartMs_ == 0) {
        statsWindowStartMs_ = now;
        return;
    }
    const uint64_t elapsed = now - statsWindowStartMs_;
    if (elapsed < 500) return;
    const auto& counters = capture_.Counters();
    const uint64_t captured = counters.frames.load(std::memory_order_relaxed);
    const uint64_t processingNs = counters.processingNsTotal.load(std::memory_order_relaxed);
    const uint64_t processingSamples = counters.processingSamples.load(std::memory_order_relaxed);
    if (captured < statsCapturedBase_) statsCapturedBase_ = 0;
    if (processingSamples < statsProcessingSamplesBase_) {
        statsProcessingSamplesBase_ = 0;
        statsProcessingNsBase_ = 0;
    }
    const double seconds = static_cast<double>(elapsed) / 1000.0;
    inputFps_ = static_cast<double>(captured - statsCapturedBase_) / seconds;
    presentFps_ = static_cast<double>(presentedFrames_ - statsPresentedBase_) / seconds;
    averageLatencyMs_ = latencySamples_ ? latencySumMs_ / static_cast<double>(latencySamples_) : -1.0;
    const uint64_t samples = processingSamples - statsProcessingSamplesBase_;
    averageProcessingMs_ =
        samples ? static_cast<double>(processingNs - statsProcessingNsBase_) / 1.0e6 / static_cast<double>(samples)
                : -1.0;
    const bool streaming = screen_ == Screen::Video && capture_.State() == capture::CaptureState::Streaming;
    const auto observed = frameRateMonitor_.Observe(now, captured, streaming ? RequestedFps() : 0);
    frameRateOverdelivery_ = observed.overdelivery;
    if (observed.event != diagnostics::CaptureFrameRateMonitor::Event::None) {
        Log("[video-rate] %s requested=%d measured-input=%.2f fps",
            observed.overdelivery ? "sustained-overdelivery" : "delivery-recovered", RequestedFps(),
            observed.measuredFps);
    }
    statsCapturedBase_ = captured;
    statsPresentedBase_ = presentedFrames_;
    statsProcessingNsBase_ = processingNs;
    statsProcessingSamplesBase_ = processingSamples;
    latencySumMs_ = 0.0;
    latencySamples_ = 0;
    statsWindowStartMs_ = now;
}

void App::UpdateSleepPrevention() {
    const bool playing = screen_ == Screen::AudioOnly ||
                         (screen_ == Screen::Video && capture_.State() == capture::CaptureState::Streaming);
    if (!settings_.preventSleep || !playing) {
        sleepInhibitor_.Release();
        return;
    }
    sleepInhibitor_.Acquire(screen_ == Screen::Video,
                            T("LLCV capture playback is active."));
}

void App::UpdateCursor(uint64_t now) {
    const bool autoHide = screen_ == Screen::Video && fullscreen_ &&
                          settings_.fullscreenCursor == settings::FullscreenCursor::AutoHide && !helpVisible_ &&
                          !audioOsdVisible_ && !menuVisible_ && confirmExit_ == ExitRequest::None;
    if (autoHide && !cursorHidden_ && now - lastMouseMoveMs_ > kCursorHideMs) {
        SDL_HideCursor();
        cursorHidden_ = true;
    } else if (!autoHide && cursorHidden_) {
        SDL_ShowCursor();
        cursorHidden_ = false;
    }
}

void App::RenderFrame() {
    int width = 0;
    int height = 0;
    SDL_GetWindowSizeInPixels(window_, &width, &height);
    ApplyPlacement();

    uint64_t frameCaptureNs = 0;
    int64_t frameReadyUs = 0;
    AutoContentInput autoInput;
    if (newVideoFrame_) {
        newVideoFrame_ = false;
        if (screen_ == Screen::Video) {
            if (const capture::VideoFrame* frame = mailbox_.AcquireLatest()) {
                renderer_.Upload(*frame);
                frameCaptureNs = frame->captureNs;
                frameReadyUs = static_cast<int64_t>(frame->readyNs / 1000);
                autoInput = {static_cast<int64_t>(frame->captureNs / 1000), frame->contentSequence,
                             frame->contentComparable, frame->contentSame};
            }
        }
    }

    ImGui_ImplOpenGL3_NewFrame();
    platform_.NewFrame();
    ImGui::NewFrame();
    switch (screen_) {
    case Screen::Settings: DrawSettings(); break;
    case Screen::Video: DrawVideoOverlays(); break;
    case Screen::AudioOnly: DrawAudioOnly(); break;
    }
    ImGui::Render();

    const bool sharp = settings_.scalingMode == settings::ScalingMode::Sharp;
    renderer_.SetUpscaling(settings_.upscaling, static_cast<float>(settings_.nisSharpnessPercent) / 100.0f,
                           settings_.cmaaPreserve);
    bool originalShown = true;
    bool delayOriginal = false;
    if (screen_ == Screen::Video) {
        const InterpolatedFrame interpolated =
            frameCaptureNs ? InterpolateFrame(frameReadyUs, autoInput) : InterpolatedFrame{};
        const bool hdr = hdrActive_;
        if (hdr) {
            renderer_.BeginUiLayer(width, height);
            ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            renderer_.EndUiLayer();
        }
        const auto drawVideo = [&](GLuint generated) {
            if (hdr) {
                renderer_.ComposeHdr(width, height, sharp, generated);
            } else {
                renderer_.Draw(width, height, sharp, generated);
                ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
            }
        };
        if (interpolated.generated) {
            drawVideo(interpolated.generated);
            const int64_t presentUs = static_cast<int64_t>(platform::MonotonicNs() / 1000);
            const bool admitted = !interpolated.slotUs ||
                                  video::AdmitVfg120Midpoint(frameReadyUs, presentUs, true, interpolated.slotUs) ==
                                      video::Vfg120Admission::Midpoint;
            if (admitted) {
                SDL_GL_SwapWindow(window_);
                ++presentedFrames_;
                interpolator_.NotePresented();
                if (fpsBadgeSampling_) fpsBadgeCadence_.Presented(static_cast<uint64_t>(presentUs), true);
                if (interpolated.replacesOriginal) {
                    autoPacing_.Generated(frameReadyUs, presentUs, interpolated.sourceFps,
                                          interpolated.captureFps);
                    originalShown = false;
                } else if (interpolated.nativePaced) {
                    interpolator_.ScheduleOriginalAt(
                        video::AutoOriginalTargetUs(frameReadyUs, presentUs, interpolated.slotUs));
                    delayOriginal = true;
                } else {
                    interpolator_.ScheduleOriginal(interpolationFps_);
                    delayOriginal = true;
                }
            } else {
                autoPacing_.Reset();
            }
        }
        if (originalShown) {
            if (interpolated.originalAtUs) {
                interpolator_.ScheduleOriginalAt(interpolated.originalAtUs);
                delayOriginal = true;
            }
            drawVideo(0);
        }
    } else {
        const ImVec4 background = ui::ToVec4(ui::CurrentPalette().background);
        renderer_.Clear(width, height, background.x, background.y, background.z);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    }
    if (originalShown && delayOriginal) {
        video::gl.Flush();
        interpolator_.WaitOriginal();
    }
    if (originalShown) SDL_GL_SwapWindow(window_);
    lastRenderMs_ = platform::MonotonicMs();
    if (screen_ == Screen::Video) {
        ReportUpscaling();
        if (frameCaptureNs) ReportInterpolation();
    }

    if (frameCaptureNs && originalShown) {
        ++presentedFrames_;
        const uint64_t now = platform::MonotonicNs();
        if (fpsBadgeSampling_) fpsBadgeCadence_.Presented(now / 1000, false);
        if (now > frameCaptureNs) {
            latencySumMs_ += static_cast<double>(now - frameCaptureNs) / 1.0e6;
            ++latencySamples_;
        }
    }
}

void App::DrawSettings() {
    const ui::SettingsContext context = BuildSettingsContext();
    const ui::SettingsAction action = settingsScreen_.Draw(settings_, context);
    if (settingsScreen_.TakeRecordingPageOpened()) encoderProbe_.Start();
    switch (action) {
    case ui::SettingsAction::Start:
        settingsBeforeEdit_.reset();
        pendingStart_ = true;
        break;
    case ui::SettingsAction::Quit:
        running_ = false;
        break;
    case ui::SettingsAction::RefreshDevices:
        RefreshDevices();
        break;
    case ui::SettingsAction::ThemeChanged:
        pendingStyle_ = true;
        break;
    case ui::SettingsAction::LanguageChanged:
        ApplyLanguage();
        break;
    case ui::SettingsAction::LogToggled:
        diagnostics::Logger::Instance().SetFileLogging(settings_.saveLog);
        break;
    case ui::SettingsAction::OpenLogFolder:
        OpenFolder(platform::LogDirectory());
        break;
    case ui::SettingsAction::OpenScreenshotFolder:
        OpenFolder(platform::ScreenshotDirectory());
        break;
    case ui::SettingsAction::OpenRecordingFolder:
        OpenFolder(recording::RecordingDirectory(settings_.recording));
        break;
    case ui::SettingsAction::ChooseRecordingFolder:
        ChooseRecordingFolder();
        break;
    case ui::SettingsAction::OpenLastRecording:
        OpenLastRecording();
        break;
    case ui::SettingsAction::OpenReleaseNotes:
        OpenReleaseNotes();
        break;
    case ui::SettingsAction::CreateReport:
        CreateReport();
        break;
    case ui::SettingsAction::Cancel:
        if (settingsBeforeEdit_) {
            const bool themeChanged = settings_.lightTheme != settingsBeforeEdit_->lightTheme;
            settings_ = *settingsBeforeEdit_;
            settingsBeforeEdit_.reset();
            ApplyLanguage();
            diagnostics::Logger::Instance().SetFileLogging(settings_.saveLog);
            if (themeChanged) pendingStyle_ = true;
            pendingStart_ = true;
        }
        break;
    case ui::SettingsAction::None:
        break;
    }
}

void App::DrawVideoOverlays() {
    if (capture_.State() == capture::CaptureState::Reconnecting) {
        ui::DrawCenterNotice(T("Capture device disconnected"),
                             T("Playback resumes automatically when the device reconnects."),
                             fonts_, scale_);
    } else if (noSignalShown_) {
        ui::DrawCenterNotice(T("Waiting for signal"),
                             T("Check the HDMI source and the capture device. HDR output must be off."),
                             fonts_, scale_);
    }
    if (audioOsdVisible_) {
        ui::AudioMeterState state = BuildAudioState();
        if (ui::DrawAudioOsd(state, settings_.shortcuts, fonts_, scale_)) ApplyAudioState(state);
    } else if (playbackMuted_) {
        ui::DrawMuteIndicator(scale_);
    }
    if (recorder_.Busy()) ui::DrawRecordingIndicator(recorder_.GetStatus(), scale_);
    DrawCommonOverlays();
}

void App::DrawAudioOnly() {
    ui::AudioMeterState state = BuildAudioState();
    const bool changed = ui::DrawAudioOnlyView(state, settings_.shortcuts, fonts_, scale_);
    audioOnlyControls_ = {state.controlsMin.x, state.controlsMin.y, state.controlsMax.x, state.controlsMax.y};
    if (changed) ApplyAudioState(state);
    DrawCommonOverlays();
}

void App::DrawCommonOverlays() {
    const uint64_t now = platform::MonotonicMs();
    float topLeftBottom = 0.0f;
    const bool wasSampling = fpsBadgeSampling_;
    fpsBadgeSampling_ = FpsBadgeVisible();
    if (diagnosticsVisible_) {
        ui::DrawDiagnostics(BuildDiagnostics(), settings_.shortcuts, fonts_, scale_);
    } else if (fpsBadgeSampling_) {
        topLeftBottom = ui::DrawFpsBadge(BadgeRates(now), fonts_, scale_);
    }
    if (wasSampling && !fpsBadgeSampling_) fpsBadgeCadence_.Reset();
    const float hudAlpha = FadeAlpha(now, volumeHudUntilMs_);
    if (hudAlpha > 0.0f) {
        ui::DrawVolumeHud(settings_.volumePercent, playbackMuted_ || (settings_.muteWhenBackground && !focused_),
                          settings_.volumeHudPosition, hudAlpha, scale_, topLeftBottom);
    }
    const float toastAlpha = FadeAlpha(now, toastUntilMs_);
    if (toastAlpha > 0.0f) ui::DrawToast(toastText_, toastError_, toastAlpha, scale_);
    if (helpVisible_) {
        ui::DrawHelp(&helpVisible_, screen_ == Screen::AudioOnly, SessionHdrSupport(), settings_.shortcuts, fonts_,
                     scale_);
    }
    if (menuVisible_) DrawMenu();
    if (confirmExit_ != ExitRequest::None) DrawRecordingConfirm();
}

std::vector<ui::DiagnosticsLine> App::BuildDiagnostics() const {
    std::vector<ui::DiagnosticsLine> lines;
    lines.push_back({T("Path"),
                     Format("V4L2 · %s · %s%s", glEs_ ? "OpenGL ES" : "OpenGL", videoDriver_.c_str(),
                            fullscreen_ ? T(" · fullscreen") : "")});
    if (screen_ == Screen::Video && activeMode_) {
        const auto negotiated = capture_.Negotiated();
        const auto& color = negotiated.color;
        lines.push_back({T("Device"), activeDeviceName_});
        lines.push_back({T("Input"),
                         Format("%d × %d @ %s fps · %s · %s %s (%s)", negotiated.width, negotiated.height,
                                capture::FormatRate(negotiated.rate).c_str(),
                                capture::PixelFormatName(negotiated.format), video::MatrixName(color.matrix),
                                video::RangeName(color.range),
                                video::SourceName(color.matrixSource, color.rangeSource))});
        const auto rect = renderer_.LastVideoRect();
        const double ratio = negotiated.width ? static_cast<double>(rect.width) / negotiated.width : 0.0;
        lines.push_back({T("Display"),
                         Format("%d × %d · %.2fx · %s · %s", rect.width, rect.height, ratio,
                                settings_.presentationMode == settings::PresentationMode::Immediate
                                    ? T("Immediate")
                                    : "VSync",
                                settings_.scalingMode == settings::ScalingMode::Sharp
                                    ? T("Sharp")
                                    : T("Smooth"))});
        std::string actualFps = Format(T("Input %.1f · Present %.1f"), inputFps_, presentFps_);
        const int changes = capture_.ContentRateTenths(platform::MonotonicMs());
        actualFps += changes >= 0 ? Format(T(" · Changes ~%.1f"), changes / 10.0) : std::string(T(" · Changes —"));
        if (frameRateOverdelivery_) actualFps += Format(T(" · above requested %d"), RequestedFps());
        lines.push_back({T("Actual FPS"), actualFps});
        lines.push_back({T("Upscaling"), UpscalingText()});
        lines.push_back({T("Frame interpolation"), InterpolationText()});
        lines.push_back({T("App latency"),
                         Format(T("capture→present %s · copy/decode %s (not total HDMI latency)"),
                                Ms(averageLatencyMs_).c_str(), Ms(averageProcessingMs_).c_str())});
        const auto& counters = capture_.Counters();
        lines.push_back({T("Frames"),
                         Format(T("Input %llu · Presented %llu · Replaced %llu"),
                                U(counters.frames.load()), U(presentedFrames_),
                                U(counters.replaced.load() + counters.skippedInQueue.load()))});
        std::string hdrText;
        if (color.transfer == video::Transfer::Pq) {
            hdrText = hdrActive_
                          ? Format(T("HDR10 input · HDR10 passthrough (%d-bit buffer)"),
                                   framebufferBits_)
                          : Format(T("HDR10 input · SDR tone mapping (%d nit white)"),
                                   settings_.sdrWhiteNits);
        } else {
            hdrText = T("SDR input");
        }
        const ui::HdrSupport support = SessionHdrSupport();
        if (color.transfer == video::Transfer::Pq && !hdrActive_ && !support.output) {
            hdrText += T(" · HDR output not supported");
        } else if (color.transfer != video::Transfer::Pq && !support.input) {
            hdrText += T(" · HDR input not supported");
        }
        if (preferredColor_.known) {
            hdrText += preferredColor_.hdr ? T(" · display HDR")
                                           : T(" · display SDR");
        }
        lines.push_back({"HDR", hdrText});
        lines.push_back({T("Frame loss"),
                         Format(T("Driver dropped %llu · corrupt %llu · %d buffers"),
                                U(counters.driverDropped.load()), U(counters.corrupt.load()), negotiated.bufferCount)});
    }

    const audio::AudioStatus status = audio_.Status();
    if (status.running) {
        lines.push_back({T("Audio output"),
                         Format("SDL3 %s · %s", status.driver.c_str(), status.outputName.c_str())});
        lines.push_back({T("Capture audio"),
                         Format(T("%s · packet %.2f ms"), status.captureName.c_str(),
                                FramesToMs(status.lastCapturePacketFrames)) +
                             (captureAudioMissing_ ? T(" · no audio data") : "")});
        lines.push_back({T("Device buffer"),
                         Format(T("output %.2f ms · input %.2f ms"),
                                FramesToMs(static_cast<uint64_t>(std::max(status.outputDeviceFrames, 0))),
                                FramesToMs(static_cast<uint64_t>(std::max(status.captureDeviceFrames, 0))))});
        lines.push_back({T("App PCM queue"),
                         Format(T("current %.2f ms · target %.2f ms · observed min %.2f ms%s"),
                                FramesToMs(status.ringFrames + status.resamplerFrames), FramesToMs(status.targetFrames),
                                FramesToMs(status.minimumQueueFrames),
                                status.prefilling ? T(" · buffering") : "")});
        lines.push_back({T("Clock drift"),
                         status.driftCorrection
                             ? Format(T("Auto · applied %+d ppm"), status.appliedPpm)
                             : std::string(T("Off · unaltered PCM"))});
        lines.push_back({T("Audio errors"),
                         Format(T("underrun %llu (missing %.2f ms) · overrun %llu · latency trims %llu"),
                                U(status.underrunEvents), FramesToMs(status.underrunFrames), U(status.overrunEvents),
                                U(status.trimEvents))});
    } else {
        std::string text = audioWanted_
                               ? (audioError_.empty() ? std::string(T("Waiting")) : audioError_)
                               : std::string(T("Disabled"));
        lines.push_back({T("Audio"), text});
    }
    lines.push_back({T("Volume"),
                     Format("%d%% · L %d%% · R %d%%%s%s", settings_.volumePercent, settings_.leftVolumePercent,
                            settings_.rightVolumePercent, playbackMuted_ ? T(" · playback muted") : "",
                            settings_.muteWhenBackground && !focused_ ? T(" · muted in background")
                                                                      : "")});
    const recording::Status recordingStatus = recorder_.GetStatus();
    if (recordingStatus.phase != recording::Phase::Idle) {
        std::string text;
        switch (recordingStatus.phase) {
        case recording::Phase::Starting: text = T("Preparing"); break;
        case recording::Phase::Finalizing: text = T("Finalizing"); break;
        default:
            text = Format("%s%s · %s · %s · %d × %d @ %.2f fps · %.1f MB", recordingStatus.paused ? T("Paused · ") : "",
                          Elapsed(recordingStatus.elapsedMs).c_str(), CodecName(settings_.recording.codec),
                          recordingStatus.encoder.c_str(), recordingStatus.width, recordingStatus.height,
                          recordingStatus.fps, static_cast<double>(recordingStatus.bytes) / (1024.0 * 1024.0));
            if (recordingStatus.droppedFrames > 0) {
                text += Format(T(" · dropped %llu"), U(recordingStatus.droppedFrames));
            }
            break;
        }
        lines.push_back({T("Recording"), text});
    }
    return lines;
}

ui::AudioMeterState App::BuildAudioState() const {
    ui::AudioMeterState state;
    state.master = settings_.volumePercent;
    state.left = settings_.leftVolumePercent;
    state.right = settings_.rightVolumePercent;
    state.boost = settings_.allowVolumeBoost;
    state.available = audio_.Running();
    state.muted = settings_.muteWhenBackground && !focused_;
    state.playbackMuted = playbackMuted_;
    state.peakLeft = audio_.PeakLeft();
    state.peakRight = audio_.PeakRight();
    state.clipEvents = audio_.ClipEvents();
    const uint64_t lastClip = audio_.LastClipMs();
    state.clipActive = lastClip != 0 && platform::MonotonicMs() - lastClip < 1500;
    const audio::AudioStatus status = audio_.Status();
    state.captureName = status.running ? status.captureName : captureAudioName_;
    if (status.running) {
        state.outputName = status.outputName;
    } else {
        state.outputName = settings_.audioOutputDevice.empty() ? T("System default output")
                                                               : settings_.audioOutputDevice;
    }
    state.status = audioError_;
    return state;
}

void App::ApplyAudioState(const ui::AudioMeterState& state) {
    settings_.volumePercent = state.master;
    settings_.leftVolumePercent = state.left;
    settings_.rightVolumePercent = state.right;
    ApplyVolume();
    if (state.muteToggled) {
        ToggleMute();
    } else if (state.unmute && playbackMuted_) {
        SetPlaybackMuted(false);
    }
}

ui::SettingsContext App::BuildSettingsContext() {
    ui::SettingsContext context;
    context.captureDevices = &captureDevices_;
    context.recordingDevices = &recordingDevices_;
    context.playbackDevices = &playbackDevices_;
    context.displays = &displays_;
    context.videoDriver = videoDriver_;
    const char* audioDriver = SDL_GetCurrentAudioDriver();
    context.audioDriver = audioDriver ? audioDriver : "";
    context.errorMessage = errorMessage_;
    if (!settingsSaveError_.empty()) {
        if (!context.errorMessage.empty()) context.errorMessage += "\n";
        context.errorMessage += settingsSaveError_;
    }
    context.logDirectory = logDirectoryText_;
    context.screenshotDirectory = screenshotDirectoryText_;
    context.recordingAvailable = recording::RecordingAvailable();
    context.encoders = encoderProbe_.Snapshot();
    const std::filesystem::path recordingDirectory = recording::RecordingDirectory(settings_.recording);
    context.recordingDirectory = recordingDirectory.string();
    context.recordingFreeBytes = RecordingFreeBytes(recordingDirectory);
    context.recordingFreeBytesPending = freeBytesJob_.valid();
    context.reportStatus = reportStatus_;
    context.reportBusy = reportJob_.valid();
    context.lastRecording = lastRecordingText_;
    context.canCancel = settingsBeforeEdit_.has_value();
    context.fonts = fonts_;
    context.scale = scale_;
    context.framebufferBits = framebufferBits_;
    context.upscalingSupported = renderer_.UpscalingSupported();
    context.interpolationBuilt = video::FrameInterpolator::Built();
    context.interpolationModels = video::FrameInterpolator::ModelsAvailable();
    context.upscalingIssue = renderer_.UpscalingIssue();

    const capture::CaptureDevice* device = capture::SelectDevice(captureDevices_, settings_.captureDevice);
    context.hdr = EvaluateHdrSupport(device);
    if (device) {
        context.autoCaptureAudio =
            audio::MatchCaptureAudioDevice(recordingDevices_, device->usbProduct, device->card);
    }
    const std::string audioName = ResolveCaptureAudio(device);
    if (settings_.audioOnly) {
        context.canStart = !audioName.empty();
        context.startSummary = context.canStart
                                   ? Format(T("Audio only · %s"), audioName.c_str())
                                   : std::string(T("Select a capture audio device."));
    } else if (!device) {
        context.startSummary = T("No capture device.");
    } else if (const auto mode = capture::ResolveMode(*device, RequestFromSettings(settings_))) {
        context.canStart = true;
        context.startSummary =
            Format("%s · %d × %d · %s · %s fps%s · %s", device->Name().c_str(), mode->width, mode->height,
                   capture::PixelFormatName(mode->format), capture::FormatRate(mode->rate).c_str(),
                   mode->directRequest ? T(" (direct request)") : "",
                   audioName.empty() ? T("no audio")
                                     : T("with audio"));
    } else if (SelectedFpsUnavailable(*device, settings_)) {
        context.startSummary = T("Selected FPS unavailable: select another rate.");
    } else if (const std::string notice =
                   UnsupportedFormatNotice(*device, settings_.videoWidth, settings_.videoHeight);
               !notice.empty()) {
        context.formatNotice = notice;
        context.startSummary = notice;
    } else {
        context.startSummary = T("The device does not support the selected mode.");
    }
    return context;
}

void App::RefreshDevices() {
    captureDevices_ = capture::EnumerateCaptureDevices();
    RefreshAudioDevices();
    RefreshDisplays();
    Log("[devices] %zu capture, %zu recording, %zu playback, %zu displays", captureDevices_.size(),
        recordingDevices_.size(), playbackDevices_.size(), displays_.size());
}

void App::RefreshAudioDevices() {
    recordingDevices_ = audio::RecordingDevices();
    playbackDevices_ = audio::PlaybackDevices();
}

void App::RefreshDisplays() {
    displays_.clear();
    int count = 0;
    if (SDL_DisplayID* ids = SDL_GetDisplays(&count)) {
        for (int i = 0; i < count; ++i) {
            const char* name = SDL_GetDisplayName(ids[i]);
            displays_.push_back({ids[i], name && *name ? std::string(name) : Format("Display %d", i + 1)});
        }
        SDL_free(ids);
    }
}

std::string App::ResolveCaptureAudio(const capture::CaptureDevice* device) const {
    if (settings_.captureAudioDevice == settings::kCaptureAudioDisabled) return {};
    if (!settings_.captureAudioDevice.empty()) {
        return audio::HasDevice(recordingDevices_, settings_.captureAudioDevice) ? settings_.captureAudioDevice
                                                                                 : std::string{};
    }
    if (!device) return {};
    return audio::MatchCaptureAudioDevice(recordingDevices_, device->usbProduct, device->card);
}

bool App::StartSession(std::string& error) {
    errorMessage_.clear();
    RefreshDevices();
    const capture::CaptureDevice* device = capture::SelectDevice(captureDevices_, settings_.captureDevice);
    activeMode_.reset();
    if (!settings_.audioOnly) {
        if (!device) {
            error = T("No capture device was found. Check the USB connection.");
            return false;
        }
        interpolationCapture_ = false;
        interpolationCapture40_ = false;
        autoContent_ = false;
        autoFallback_ = 0;
        autoRejected_ = 0;
        if (UsesAutoContentCapture()) {
            if (auto mode = ResolveAutoContentMode(*device, settings_, 120)) {
                activeMode_ = mode;
                autoRate_ = 120;
                autoFallback_ = ResolveAutoContentMode(*device, settings_, 60) ? 60 : 0;
            } else if ((mode = ResolveAutoContentMode(*device, settings_, 60))) {
                activeMode_ = mode;
                autoRate_ = 60;
                autoRejected_ = 120;
            }
            if (activeMode_) {
                interpolationCapture_ = true;
                autoContent_ = true;
                Log("[hdmi-auto] opening capture at %d fps", autoRate_);
            }
        }
        if (!activeMode_ && UsesInterpolationCapture()) {
            bool capture40 = false;
            if (auto mode = ResolveInterpolationMode(*device, settings_, capture40)) {
                activeMode_ = mode;
                interpolationCapture_ = true;
                interpolationCapture40_ = capture40;
            } else {
                Log("[interpolation] no 1920x1080 mode at 24-60 fps for this format; using the saved capture settings");
            }
        }
        if (!activeMode_) activeMode_ = capture::ResolveMode(*device, RequestFromSettings(settings_));
        if (activeMode_ && activeMode_->format == capture::PixelFormat::P010 &&
            !renderer_.SupportsSixteenBitTextures()) {
            error = Format(T("HDR input not supported: %s"),
                           EvaluateHdrSupport(device).inputText.c_str());
            activeMode_.reset();
            return false;
        }
        if (!activeMode_) {
            if (settings_.pixelFormat == settings::PixelFormatChoice::P010 &&
                !device->Supports(capture::PixelFormat::P010)) {
                error = Format(T("HDR input not supported: %s"),
                               EvaluateHdrSupport(device).inputText.c_str());
            } else if (SelectedFpsUnavailable(*device, settings_)) {
                error = Format(T("The device does not list %.2f fps for the selected resolution and format. "
                                 "A different rate is not used automatically. Select Auto or another supported "
                                 "rate."),
                               settings_.frameRateMilli / 1000.0);
            } else if (const std::string notice =
                           UnsupportedFormatNotice(*device, settings_.videoWidth, settings_.videoHeight);
                       !notice.empty()) {
                error = notice;
            } else {
                error = T("The device does not support the selected resolution and format.");
            }
            return false;
        }
    }
    captureAudioName_ = ResolveCaptureAudio(device);
    audioWanted_ = !captureAudioName_.empty();
    if (settings_.audioOnly && !audioWanted_) {
        error = T("No capture audio device was found. Select one under Audio → Capture audio device.");
        return false;
    }

    if (activeMode_) {
        const auto configure = [&](bool capture40) { return CaptureConfigFor(device->id, capture40); };
        switch (settings_.hdrChromaLocation) {
        case settings::HdrChromaLocation::Left: renderer_.SetP010ChromaSiting(video::ChromaSiting::Left); break;
        case settings::HdrChromaLocation::TopLeft: renderer_.SetP010ChromaSiting(video::ChromaSiting::TopLeft); break;
        case settings::HdrChromaLocation::Auto: renderer_.SetP010ChromaSiting(video::ChromaSiting::Center); break;
        }
        std::string captureError;
        startupRetried_ = false;
        videoRecoveryUsed_ = false;
        bool started =
            StartCapture(configure(interpolationCapture_ ? interpolationCapture40_ : settings_.capture40Fps), captureError);
        if (!started && autoContent_ && autoFallback_) {
            Log("[hdmi-auto] %d fps capture rejected (%s); restoring %d fps", autoRate_, captureError.c_str(),
                autoFallback_);
            autoRejected_ = autoRate_;
            autoRate_ = std::exchange(autoFallback_, 0);
            activeMode_ = ResolveAutoContentMode(*device, settings_, autoRate_);
            if (activeMode_) {
                captureError.clear();
                started = StartCapture(configure(false), captureError);
            }
        }
        if (!started && interpolationCapture_) {
            autoContent_ = false;
            Log("[interpolation] 1920x1080 capture failed (%s); retrying with the saved capture settings",
                captureError.c_str());
            interpolationCapture_ = false;
            activeMode_ = capture::ResolveMode(*device, RequestFromSettings(settings_));
            if (activeMode_) {
                captureError.clear();
                started = StartCapture(configure(settings_.capture40Fps), captureError);
            }
        }
        if (!started && !activeMode_) {
            error = T("The device does not support the selected resolution and format.");
            return false;
        }
        if (!started) {
            error = std::string(T("Could not start capture: ")) + captureError;
            if (settings_.capture40Fps || activeMode_->directRequest) {
                error += T("\n\nThe selected forced rate may not be supported. Select Auto or a listed rate under "
                           "Video → Frame rate, then try again.");
            } else if (activeMode_->exactRate) {
                error += Format(T("\n\nRequested capture rate: %s fps. A different rate is not used automatically. "
                                  "Select Auto or another supported rate to retry. The diagnostic log shows the failed "
                                  "step."),
                                capture::FormatRate(activeMode_->rate).c_str());
            }
            return false;
        }
        activeDeviceName_ = device->Name();
        activeDevice_ = *device;
    } else {
        activeDeviceName_.clear();
        activeDevice_.reset();
    }

    audioError_.clear();
    audioRetryMs_ = 0;
    if (audioWanted_) {
        std::string audioError;
        if (!StartAudio(audioError)) {
            if (settings_.audioOnly) {
                capture_.Stop();
                error = std::string(T("Could not start audio: ")) + audioError;
                return false;
            }
            audioError_ = audioError;
            audioRetryMs_ = platform::MonotonicMs() + 2000;
            ShowToast(std::string(T("Could not start audio: ")) + audioError, true);
        }
    } else if (!settings_.audioOnly && settings_.captureAudioDevice != settings::kCaptureAudioDisabled) {
        ShowToast(T("No capture audio device was found; playing video only."),
                  true);
    }

    renderer_.Reset();
    newVideoFrame_ = false;
    presentedFrames_ = 0;
    fpsBadgeCadence_.Reset();
    fpsBadgeSourceFps_ = 0;
    RestartContentSampling();
    statsWindowStartMs_ = 0;
    statsCapturedBase_ = 0;
    statsPresentedBase_ = 0;
    statsProcessingNsBase_ = 0;
    statsProcessingSamplesBase_ = 0;
    latencySumMs_ = 0.0;
    latencySamples_ = 0;
    inputFps_ = 0.0;
    presentFps_ = 0.0;
    frameRateMonitor_.Reset();
    frameRateOverdelivery_ = false;
    averageLatencyMs_ = -1.0;
    averageProcessingMs_ = -1.0;
    sessionStartMs_ = platform::MonotonicMs();
    ++interpolationIntent_;
    lastMouseMoveMs_ = sessionStartMs_;
    noSignalShown_ = false;
    captureAudioMissing_ = false;
    lastCaptureState_ = capture_.State();
    helpVisible_ = false;
    screen_ = settings_.audioOnly ? Screen::AudioOnly : Screen::Video;
    ConfigureSessionWindow();
    ApplySwapInterval();
    RefreshPreferredColor();
    UpdateHdrState();
    if (activeMode_ && capture_.Negotiated().color.transfer == video::Transfer::Pq && !hdrActive_) {
        const ui::HdrSupport support = SessionHdrSupport();
        if (!support.output) {
            ShowToast(Format(T("HDR output not supported: %s · showing as SDR."),
                             support.outputText.c_str()),
                      true);
        }
    } else if (toastUntilMs_ < platform::MonotonicMs()) {
        ShowToast(T("Press Alt to show the menu."));
    }
    UpdateBackgroundMute();
    UpdateSleepPrevention();
    SaveSettings();
    if (activeMode_) {
        Log("[session] video %s %dx%d %s @ %s fps, audio '%s'", activeDeviceName_.c_str(), activeMode_->width,
            activeMode_->height, capture::PixelFormatName(activeMode_->format),
            capture::FormatRate(activeMode_->rate).c_str(), captureAudioName_.c_str());
    } else {
        Log("[session] audio only '%s'", captureAudioName_.c_str());
    }
    return true;
}

void App::StopSession() {
    if (screen_ == Screen::Settings) return;
    if (recorder_.Busy()) {
        recorder_.Stop();
        if (!recorder_.WaitIdle(15000)) Log("[recording] finalizing is taking longer than expected");
        PollRecording();
    }
    confirmExit_ = ExitRequest::None;
    sleepInhibitor_.Release();
    capture_.Stop();
    audio_.Stop();
    audioWanted_ = false;
    audioRetryMs_ = 0;
    hdrOutput_.Disable();
    hdrActive_ = false;
    renderer_.Configure(video::OutputMode::Sdr, static_cast<float>(settings_.sdrWhiteNits));
    renderer_.Reset();
    interpolator_.Reset();
    interpolationNotices_ = {};
    interpolationCapture_ = false;
    autoContent_ = false;
    autoCadence_.Reset();
    autoPacing_.Reset();
    autoObservedMs_ = 0;
    autoReason_.clear();
    mailbox_.Reset();
    newVideoFrame_ = false;
    framePending_.store(false, std::memory_order_release);
    if (fullscreen_) SetFullscreen(false);
    if (cursorHidden_) {
        SDL_ShowCursor();
        cursorHidden_ = false;
    }
    audioOsdVisible_ = false;
    helpVisible_ = false;
    menuVisible_ = false;
    SaveSettings();
    Log("[session] stopped");
}

void App::EnterSettings() {
    screen_ = Screen::Settings;
    settingsScreen_.ResetRecordingPage();
    SDL_SetWindowHitTest(window_, nullptr, nullptr);
    if (fullscreen_) SetFullscreen(false);
    SDL_SetWindowAspectRatio(window_, 0.0f, 0.0f);
    SDL_SetWindowBordered(window_, true);
    SDL_SetWindowResizable(window_, true);
    SDL_SetWindowMinimumSize(window_, 760, 520);
    SDL_SetWindowSize(window_, kSettingsWidth, kSettingsHeight);
    SDL_SetWindowTitle(window_, T("LLCV Settings"));
    SDL_ShowWindow(window_);
    SDL_RaiseWindow(window_);
    ApplySwapInterval();
    UpdateBackgroundMute();
    RefreshDevices();
    RefreshPreferredColor();
    redrawFrames_ = std::max(redrawFrames_, 3);
}

bool App::StartAudio(std::string& error) {
    audio::AudioConfig config;
    config.captureDevice = captureAudioName_;
    config.outputDevice = settings_.audioOutputDevice;
    config.deviceFrames = settings_.audioDeviceFrames;
    config.targetMs = settings_.pcmQueueTargetMs;
    config.driftCorrection = settings_.driftCorrection == settings::DriftCorrection::Auto;
    ApplyVolume();
    UpdateBackgroundMute();
    audio_.SetPlaybackMuted(playbackMuted_);
    return audio_.Start(config, error);
}

void App::ConfigureSessionWindow() {
    SDL_SetWindowTitle(window_, kAppName);
    if (screen_ == Screen::AudioOnly) {
        const float aspect = std::clamp(static_cast<float>(settings_.audioOnlyWidth) /
                                            static_cast<float>(std::max(settings_.audioOnlyHeight, 1)),
                                        0.5f, 4.0f);
        SDL_SetWindowAspectRatio(window_, 0.0f, 0.0f);
        SDL_SetWindowBordered(window_, !settings_.borderlessWindow);
        SDL_SetWindowResizable(window_, true);
        SDL_SetWindowMinimumSize(window_, 320, 220);
        SDL_SetWindowSize(window_, settings_.audioOnlyWidth, settings_.audioOnlyHeight);
        SDL_SetWindowAspectRatio(window_, aspect, aspect);
        SDL_SetWindowHitTest(window_, &App::AudioOnlyHitTest, this);
        SDL_ShowWindow(window_);
        SDL_RaiseWindow(window_);
        return;
    }
    SDL_SetWindowHitTest(window_, nullptr, nullptr);
    SDL_SetWindowMinimumSize(window_, 160, 90);
    SDL_SetWindowBordered(window_, !settings_.borderlessWindow);
    SDL_ShowWindow(window_);
    SDL_SyncWindow(window_);
    PositionOnPreferredDisplay();
    ApplyVideoWindowSize(true);
    SDL_RaiseWindow(window_);
    if (settings_.startFullscreen || CaptureMatchesDisplay()) SetFullscreen(true);
    RememberWindowDisplay();
}

bool App::ApplyVideoWindowSize(bool useSavedSize) {
    if (!activeMode_ || !window_) return true;
    const float density = std::max(SDL_GetWindowPixelDensity(window_), 0.25f);
    float width = static_cast<float>(activeMode_->width) / density;
    float height = static_cast<float>(activeMode_->height) / density;
    if (useSavedSize && !settings_.pixelPerfect && settings_.windowWidth > 0) {
        width = static_cast<float>(settings_.windowWidth);
        height = width * static_cast<float>(activeMode_->height) / static_cast<float>(activeMode_->width);
    }

    SDL_Rect usable{0, 0, 0, 0};
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window_);
    if (!display || !SDL_GetDisplayUsableBounds(display, &usable) || usable.w <= 0 || usable.h <= 0) {
        usable.w = 3840;
        usable.h = 2160;
    }
    const float decoration = settings_.borderlessWindow ? 0.0f : 48.0f;
    const float maximumWidth = static_cast<float>(usable.w);
    const float maximumHeight = std::max(90.0f, static_cast<float>(usable.h) - decoration);
    const float fit = std::min({1.0f, maximumWidth / width, maximumHeight / height});
    const int finalWidth = std::max(160, static_cast<int>(std::lround(width * fit)));
    const int finalHeight = std::max(90, static_cast<int>(std::lround(height * fit)));

    SDL_SetWindowResizable(window_, true);
    SDL_SetWindowAspectRatio(window_, 0.0f, 0.0f);
    SDL_SetWindowSize(window_, finalWidth, finalHeight);
    ApplyWindowConstraints();
    return fit >= 0.999f;
}

void App::ApplyWindowConstraints() {
    if (screen_ != Screen::Video || !activeMode_ || fullscreen_ || !window_) return;
    const float aspect = static_cast<float>(activeMode_->width) / static_cast<float>(activeMode_->height);
    if (settings_.pixelPerfect) {
        SDL_SetWindowAspectRatio(window_, 0.0f, 0.0f);
        SDL_SetWindowResizable(window_, false);
    } else {
        SDL_SetWindowResizable(window_, true);
        SDL_SetWindowAspectRatio(window_, aspect, aspect);
    }
}

void App::PositionOnPreferredDisplay() {
    if (!settings_.preferredDisplay.empty()) {
        for (const auto& display : displays_) {
            if (display.name != settings_.preferredDisplay) continue;
            SDL_SetWindowPosition(window_, SDL_WINDOWPOS_CENTERED_DISPLAY(display.id),
                                  SDL_WINDOWPOS_CENTERED_DISPLAY(display.id));
            return;
        }
    }
    if (settings_.hasWindowPosition && !IsWayland()) {
        SDL_SetWindowPosition(window_, settings_.windowX, settings_.windowY);
    }
}

void App::SetFullscreen(bool fullscreen) {
    if (!window_ || (fullscreen && screen_ == Screen::Settings)) return;
    if (fullscreen) {
        SDL_SetWindowAspectRatio(window_, 0.0f, 0.0f);
        SDL_SetWindowResizable(window_, true);
    }
    SDL_SetWindowFullscreen(window_, fullscreen);
    fullscreen_ = fullscreen;
    lastMouseMoveMs_ = platform::MonotonicMs();
    if (!fullscreen) ApplyWindowConstraints();
}

bool App::UsesAutoContentCapture() const {
    return UsesInterpolationCapture() && settings_.rifeFrameRateMilli == settings::kAutoContentFrameRate &&
           settings_.pixelFormat != settings::PixelFormatChoice::Mjpeg;
}

capture::CaptureConfig App::CaptureConfigFor(const std::string& devicePath, bool capture40) const {
    capture::CaptureConfig config;
    config.devicePath = devicePath;
    config.format = activeMode_->format;
    config.fourcc = activeMode_->fourcc;
    config.width = activeMode_->width;
    config.height = activeMode_->height;
    config.rate = activeMode_->rate;
    config.capture40Fps = capture40;
    config.directRate = activeMode_->directRequest;
    config.exactRate = activeMode_->exactRate;
    config.colorMatrix = settings_.colorMatrix;
    config.sdrRange = settings_.sdrRange;
    config.hdrInput = settings_.hdrInput;
    config.autoContent = autoContent_;
    config.rejectedRate = autoRejected_;
    return config;
}

bool App::StartCapture(const capture::CaptureConfig& config, std::string& error) {
    captureConfig_ = config;
    if (capture_.Start(config, mailbox_, [this] { NotifyFrame(); }, error)) return true;
    if (startupRetried_ || !capture_.LastStartRetryable()) return false;
    startupRetried_ = true;
    Log("[capture] initial device failure (%s); reopening the same device once", error.c_str());
    SDL_Delay(250);
    error.clear();
    return capture_.Start(config, mailbox_, [this] { NotifyFrame(); }, error);
}

void App::ReopenVideoInput(uint64_t missingMs) {
    Log("[capture] no video for %llu ms; reopening the same device once", static_cast<unsigned long long>(missingMs));
    capture::CaptureConfig config = captureConfig_;
    config.afterSignalLoss = true;
    capture_.Stop();
    interpolator_.Reset();
    ++interpolationIntent_;
    autoCadence_.Reset();
    autoPacing_.Reset();
    newVideoFrame_ = false;
    std::string error;
    if (capture_.Start(config, mailbox_, [this] { NotifyFrame(); }, error)) {
        redrawFrames_ = std::max(redrawFrames_, 1);
        return;
    }
    Log("[capture] reopening after missing video failed: %s", error.c_str());
    StopSession();
    errorMessage_ = T("The capture device stopped sending video and could not be reopened.");
    EnterSettings();
}

bool App::OpenAutoCapture(const capture::CaptureDevice& device) {
    activeMode_ = ResolveAutoContentMode(device, settings_, autoRate_);
    if (!activeMode_) return false;
    std::string error;
    captureConfig_ = CaptureConfigFor(device.id, false);
    if (capture_.Start(captureConfig_, mailbox_, [this] { NotifyFrame(); }, error)) return true;
    Log("[hdmi-auto] %d fps capture failed: %s", autoRate_, error.c_str());
    return false;
}

void App::UpdateAutoCapture() {
    if (!autoContent_ || screen_ != Screen::Video) return;
    const int rate = capture_.RequestedAutoRate(static_cast<int64_t>(platform::MonotonicNs() / 1000));
    if (!rate || rate == autoRate_ || recorder_.Busy()) return;
    const capture::CaptureDevice* device = capture::SelectDevice(captureDevices_, settings_.captureDevice);
    if (!device || !ResolveAutoContentMode(*device, settings_, rate)) return;
    Log("[hdmi-auto] reconfigure capture at %d fps", rate);
    capture_.Stop();
    autoFallback_ = autoRate_;
    autoRate_ = rate;
    autoRejected_ = 0;
    bool opened = OpenAutoCapture(*device);
    if (!opened && autoFallback_) {
        autoRejected_ = autoRate_;
        autoRate_ = std::exchange(autoFallback_, 0);
        Log("[hdmi-auto] capture rejected; restoring %d fps", autoRate_);
        opened = OpenAutoCapture(*device);
    }
    interpolator_.Reset();
    ++interpolationIntent_;
    autoCadence_.Reset();
    autoPacing_.Reset();
    newVideoFrame_ = false;
    if (opened) {
        redrawFrames_ = std::max(redrawFrames_, 1);
        return;
    }
    StopSession();
    errorMessage_ = T("The capture device could not be reopened at the detected frame rate.");
    EnterSettings();
}

void App::ApplySwapInterval() {
    const bool immediate =
        screen_ == Screen::Video && settings_.presentationMode == settings::PresentationMode::Immediate;
    const bool applied = SDL_GL_SetSwapInterval(immediate ? 0 : 1);
    if (!applied) Log("[gl] swap interval failed: %s", SDL_GetError());
    immediateSwap_ = immediate && applied;
}

int App::RequestedFps() const {
    if (!interpolationCapture_ || !activeMode_) return RequestedCaptureFps(settings_);
    return interpolationCapture40_ ? 40 : static_cast<int>(std::lround(activeMode_->rate.Fps()));
}

void App::RefreshPreferredColor() {
    if (!hdrOutput_.Supported()) return;
    preferredColor_ = hdrOutput_.QueryPreferred();
    Log("[hdr] preferred: known %d, hdr %d, tf %u, max %u, reference %u, target max %u", preferredColor_.known,
        preferredColor_.hdr, preferredColor_.transfer, preferredColor_.maxLuminance,
        preferredColor_.referenceLuminance, preferredColor_.targetMaxLuminance);
}

ui::HdrSupport App::EvaluateHdrSupport(const capture::CaptureDevice* device) const {
    ui::HdrSupport support;
    if (!device) {
        support.inputText = T("No capture device.");
    } else if (device->Supports(capture::PixelFormat::P010) && !renderer_.SupportsSixteenBitTextures()) {
        support.inputText = T("The graphics driver (OpenGL ES) lacks 16-bit textures (EXT_texture_norm16), so P010 cannot be shown.");
    } else if (device->Supports(capture::PixelFormat::P010)) {
        support.input = true;
        support.inputText = T("P010 (10-bit HDR10) is available · select P010 as the pixel format.");
    } else if (device->advertisesP010) {
        support.inputText = Format(T("The device offers P010 (HDR10), but uvcvideo in kernel %s does not recognize it. "
                                     "Linux 7.1 or newer, or a P010 DKMS module, is required."),
                                   kernelRelease_.c_str());
    } else {
        support.inputText = T("The device offers no 10-bit HDR format. 8-bit HDR signals can use 'Force HDR10'.");
    }

    if (forceSdr_) {
        support.outputText = T("HDR output is off because LLCV was started with --sdr.");
    } else if (!video::HdrOutput::Compiled()) {
        support.outputText = T("This build lacks Wayland color management.");
    } else if (!IsWayland()) {
        support.outputText = T("HDR output is unavailable on X11. Run on Wayland.");
    } else if (!hdrOutput_.Connected()) {
        support.outputText = T("The compositor lacks Wayland color management (wp_color_management_v1). "
                               "GNOME 48 or newer, or KDE Plasma 6, is required.");
    } else if (!hdrOutput_.Supported()) {
        support.outputText = T("The compositor does not support PQ/BT.2020 HDR10.");
    } else if (framebufferBits_ < 10) {
        support.outputText = T("The graphics driver provides no 10-bit framebuffer. "
                               "'Always HDR output' sends 8-bit HDR instead.");
    } else if (preferredColor_.known && !preferredColor_.hdr) {
        support.output = true;
        support.outputText = T("Supported · HDR is off on this display. Turn it on in the display settings.");
    } else {
        support.output = true;
        support.outputText = Format(T("Supported · %d-bit framebuffer · Wayland color management"),
                                    framebufferBits_);
    }
    return support;
}

ui::HdrSupport App::SessionHdrSupport() const {
    return EvaluateHdrSupport(activeDevice_ ? &*activeDevice_ : nullptr);
}

void App::UpdateHdrState() {
    bool wanted = false;
    const bool sourcePq = screen_ == Screen::Video && activeMode_ &&
                          capture_.Negotiated().color.transfer == video::Transfer::Pq;
    if (sourcePq && hdrOutput_.Supported()) {
        switch (settings_.hdrOutput) {
        case settings::HdrOutputMode::Auto: wanted = framebufferBits_ >= 10 && preferredColor_.hdr; break;
        case settings::HdrOutputMode::Hdr: wanted = true; break;
        case settings::HdrOutputMode::ToneMap: break;
        }
    }
    if (wanted && !hdrActive_) {
        hdrActive_ = hdrOutput_.Enable();
        if (!hdrActive_) ShowToast(T("HDR output failed; using SDR tone mapping."), true);
    } else if (!wanted && hdrActive_) {
        hdrOutput_.Disable();
        hdrActive_ = false;
    }
    renderer_.Configure(hdrActive_ ? video::OutputMode::Pq : video::OutputMode::Sdr,
                        static_cast<float>(settings_.sdrWhiteNits));
    redrawFrames_ = std::max(redrawFrames_, 1);
}

void App::ApplyLanguage() {
    switch (settings_.uiLanguage) {
    case settings::UiLanguage::Korean: ui::SetLanguage(ui::Language::Korean); break;
    case settings::UiLanguage::English: ui::SetLanguage(ui::Language::English); break;
    case settings::UiLanguage::Japanese: ui::SetLanguage(ui::Language::Japanese); break;
    case settings::UiLanguage::Spanish: ui::SetLanguage(ui::Language::Spanish); break;
    case settings::UiLanguage::Portuguese: ui::SetLanguage(ui::Language::Portuguese); break;
    case settings::UiLanguage::Auto: ui::SetLanguage(ui::SystemLanguage()); break;
    }
    if (window_ && screen_ == Screen::Settings) {
        SDL_SetWindowTitle(window_, T("LLCV Settings"));
    }
}

void App::ApplyStyle() {
    float scale = window_ ? SDL_GetWindowDisplayScale(window_) : 1.0f;
    if (scale <= 0.0f) scale = 1.0f;
    scale_ = std::clamp(scale, 0.5f, 4.0f);
    ui::ApplyTheme(settings_.lightTheme, scale_);
}

void App::ApplyVolume() {
    const int maximum = settings_.allowVolumeBoost ? 200 : 100;
    settings_.volumePercent = std::clamp(settings_.volumePercent, 0, maximum);
    settings_.leftVolumePercent = std::clamp(settings_.leftVolumePercent, 0, 100);
    settings_.rightVolumePercent = std::clamp(settings_.rightVolumePercent, 0, 100);
    audio_.SetVolume(settings_.volumePercent, settings_.leftVolumePercent, settings_.rightVolumePercent);
}

void App::UpdateBackgroundMute() {
    audio_.SetBackgroundMuted(settings_.muteWhenBackground && !focused_ && screen_ != Screen::Settings);
}

void App::ChangeVolume(int delta) {
    const int maximum = settings_.allowVolumeBoost ? 200 : 100;
    int value = std::clamp(settings_.volumePercent + delta, 0, maximum);
    value = std::min(maximum, (value + 2) / 5 * 5);
    settings_.volumePercent = value;
    ApplyVolume();
    if (playbackMuted_) SetPlaybackMuted(false);
    volumeHudUntilMs_ = platform::MonotonicMs() + kVolumeHudMs;
}

void App::RememberWindowGeometry() {
    if (fullscreen_ || !window_) return;
    if (SDL_GetWindowFlags(window_) & (SDL_WINDOW_MINIMIZED | SDL_WINDOW_HIDDEN)) return;
    if (screen_ == Screen::AudioOnly) {
        int width = 0;
        int height = 0;
        if (SDL_GetWindowSize(window_, &width, &height) && width > 0 && height > 0) {
            settings_.audioOnlyWidth = width;
            settings_.audioOnlyHeight = height;
        }
        return;
    }
    if (screen_ != Screen::Video) return;
    if (!settings_.pixelPerfect) {
        int width = 0;
        int height = 0;
        if (SDL_GetWindowSize(window_, &width, &height) && width > 0 && height > 0) {
            settings_.windowWidth = width;
            settings_.windowHeight = height;
        }
    }
    if (!IsWayland()) {
        int x = 0;
        int y = 0;
        if (SDL_GetWindowPosition(window_, &x, &y)) {
            settings_.windowX = x;
            settings_.windowY = y;
            settings_.hasWindowPosition = true;
        }
    }
}

void App::RequestScreenshot() {
    std::vector<uint8_t> rgba;
    int width = 0;
    int height = 0;
    if (!renderer_.ReadImage(rgba, width, height)) {
        ShowToast(T("Screenshot failed · no video frame yet."), true);
        return;
    }
    screenshots_.Request(std::move(rgba), width, height, platform::ScreenshotDirectory(),
                         settings_.screenshotClipboard);
    ShowToast(T("Saving screenshot…"));
}

void App::PollScreenshots() {
    while (auto result = screenshots_.Poll()) {
        if (!result->ok) {
            Log("[screenshot] failed: %s", result->error.c_str());
            ShowToast(Format(T("Screenshot failed: %s"), result->error.c_str()), true);
            continue;
        }
        Log("[screenshot] saved %s", result->path.c_str());
        std::string message = Format(T("Screenshot saved: %s"), result->path.filename().c_str());
        if (renderer_.SourceIsPq()) message += T(" (HDR converted to SDR)");
        if (!result->png.empty()) {
            CopyPngToClipboard(std::move(result->png));
            message += T(" · copied to clipboard");
        }
        ShowToast(message);
    }
}

void App::CopyPngToClipboard(std::vector<uint8_t> png) {
    static const char* kMimeTypes[] = {"image/png"};
    auto* payload = new ClipboardPng{std::move(png)};
    if (!SDL_SetClipboardData(ProvideClipboard, ReleaseClipboard, payload, kMimeTypes, 1)) {
        Log("[screenshot] clipboard failed: %s", SDL_GetError());
    }
}

void App::ShowToast(std::string text, bool error) {
    toastText_ = std::move(text);
    toastError_ = error;
    toastUntilMs_ = platform::MonotonicMs() + (error ? 4000 : 2500);
    redrawFrames_ = std::max(redrawFrames_, 1);
}

void App::PollFreeBytes() {
    if (!freeBytesJob_.valid() || freeBytesJob_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    auto [checked, bytes] = freeBytesJob_.get();
    if (checked == freeBytesDirectory_) freeBytes_ = bytes;
    if (screen_ == Screen::Settings) redrawFrames_ = std::max(redrawFrames_, 1);
}

std::optional<uint64_t> App::RecordingFreeBytes(const std::filesystem::path& directory) {
    constexpr uint64_t kRefreshMs = 2000;
    const uint64_t now = platform::MonotonicMs();
    if (directory != freeBytesDirectory_) {
        freeBytesDirectory_ = directory;
        freeBytes_.reset();
        freeBytesCheckedMs_ = 0;
    }
    if (!freeBytesJob_.valid() && (freeBytesCheckedMs_ == 0 || now - freeBytesCheckedMs_ >= kRefreshMs)) {
        freeBytesCheckedMs_ = now;
        freeBytesJob_ = std::async(std::launch::async,
                                   [directory] { return std::make_pair(directory, recording::FreeBytes(directory)); });
    }
    return freeBytes_;
}

std::string App::ReportSummary() const {
    const auto line = [](std::string& out, const char* label, const std::string& value) {
        out += label;
        out += ": ";
        out += value.empty() ? "-" : value;
        out += "\n";
    };
    const auto glText = [](GLenum name) {
        const auto* text = reinterpret_cast<const char*>(video::gl.GetString(name));
        return std::string(text ? text : "?");
    };
    std::string out = "LLCV for Linux diagnostic report\n\n";
    const time_t now = time(nullptr);
    char created[64] = {};
    tm local{};
    localtime_r(&now, &local);
    strftime(created, sizeof(created), "%Y-%m-%d %H:%M:%S %z", &local);
    line(out, "Created", created);
    line(out, "Version", Format("%s %s, recording %s", kAppName, app::kVersion,
                                recording::RecordingAvailable() ? "available" : "not built"));
    std::string distro;
    std::ifstream release("/etc/os-release");
    for (std::string text; std::getline(release, text);) {
        if (text.rfind("PRETTY_NAME=", 0) == 0) distro = text.substr(12);
    }
    utsname system{};
    const std::string kernel = uname(&system) == 0 ? Format("%s %s", system.release, system.machine) : "?";
    line(out, "System", distro + ", kernel " + kernel);
    const char* session = SDL_getenv("XDG_SESSION_TYPE");
    const char* desktop = SDL_getenv("XDG_CURRENT_DESKTOP");
    const char* audioDriver = SDL_GetCurrentAudioDriver();
    line(out, "Session", Format("%s, %s, SDL video %s, SDL audio %s", session ? session : "?",
                                desktop ? desktop : "?", videoDriver_.c_str(), audioDriver ? audioDriver : "?"));
    line(out, "OpenGL", Format("%s / %s / %s%s, %d-bit framebuffer", glText(GL_VENDOR).c_str(),
                               glText(GL_RENDERER).c_str(), glText(GL_VERSION).c_str(), glEs_ ? " (ES)" : "",
                               framebufferBits_));
    line(out, "Upscaling", UpscalingText());
    line(out, "Screen", screen_ == Screen::Settings ? "settings" : screen_ == Screen::Video ? "video" : "audio only");
    line(out, "Settings file", settingsPath_.string());

    out += "\nCapture devices:\n";
    if (captureDevices_.empty()) out += "- none\n";
    for (const auto& device : captureDevices_) {
        std::vector<std::string> formats;
        for (const auto& mode : device.modes) {
            const std::string name = capture::PixelFormatName(mode.format);
            if (std::find(formats.begin(), formats.end(), name) == formats.end()) formats.push_back(name);
        }
        std::string formatText;
        for (const auto& name : formats) formatText += (formatText.empty() ? "" : ", ") + name;
        std::string unsupported;
        for (const auto& name : capture::UnsupportedFormatNames(device)) {
            unsupported += (unsupported.empty() ? "" : ", ") + name;
        }
        out += Format("- %s, id %s, bus %s, %zu modes (%s)%s%s\n", device.DisplayName().c_str(), device.id.c_str(),
                      device.busInfo.c_str(), device.modes.size(), formatText.c_str(),
                      unsupported.empty() ? "" : ", unsupported: ", unsupported.c_str());
    }

    out += "\nSelection:\n";
    line(out, "Capture device", settings_.captureDevice.empty() ? std::string("auto") : settings_.captureDevice);
    const auto format = FormatFromChoice(settings_.pixelFormat);
    line(out, "Requested mode",
         Format("%dx%d, %s, %s fps%s", settings_.videoWidth, settings_.videoHeight,
                format ? capture::PixelFormatName(*format) : "auto",
                settings_.frameRateMilli > 0 ? Format("%.2f", settings_.frameRateMilli / 1000.0).c_str() : "auto",
                settings_.capture40Fps ? ", 40 fps capture" : ""));
    if (activeMode_) {
        line(out, "Active mode", Format("%dx%d, %s, %s fps", activeMode_->width, activeMode_->height,
                                        capture::PixelFormatName(activeMode_->format),
                                        capture::FormatRate(activeMode_->rate).c_str()));
    }
    line(out, "Capture audio", captureAudioName_.empty() ? settings_.captureAudioDevice : captureAudioName_);
    line(out, "Audio output", settings_.audioOutputDevice.empty() ? std::string("default") : settings_.audioOutputDevice);
    line(out, "Audio only", settings_.audioOnly ? "yes" : "no");

    out += "\nErrors:\n";
    line(out, "Last error", errorMessage_);
    line(out, "Audio", audioError_);
    line(out, "Settings save", settingsSaveError_);
    return out;
}

void App::CreateReport() {
    if (reportJob_.valid()) return;
    diagnostics::ReportInput input;
    input.directory = platform::StateDirectory() / "reports";
    input.settingsFile = settingsPath_;
    for (const char* name : {"llcv.log", "llcv.log.1"}) input.logs.push_back(platform::LogDirectory() / name);
    input.summary = ReportSummary();
    const std::string recordingFolder = recording::RecordingDirectory(settings_.recording).string();
    if (recordingFolder.size() > 1) input.masks.emplace_back(recordingFolder, "<recording folder>");
    const std::string home = platform::HomeDirectory().string();
    if (home.size() > 1) input.masks.emplace_back(home, "~");
    for (const char* pattern : {"/sys/class/video4linux", "/sys/class/sound"}) {
        std::error_code error;
        for (const auto& entry : std::filesystem::directory_iterator(pattern, error)) {
            std::ifstream file(entry.path() / "device" / ".." / "serial");
            std::string serial;
            std::getline(file, serial);
            serial = platform::Trim(serial);
            const bool repeated = serial.find_first_not_of(serial.empty() ? ' ' : serial.front()) == std::string::npos;
            if (serial.size() >= 6 && !repeated) input.masks.emplace_back(serial, "<serial>");
        }
    }
    reportStatus_ = T("Creating the report…");
    Log("[report] creating diagnostic report");
    reportJob_ = std::async(std::launch::async, [input] { return diagnostics::CreateReport(input); });
}

void App::PollReport() {
    if (!reportJob_.valid() || reportJob_.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const diagnostics::ReportResult result = reportJob_.get();
    if (!result.ok) {
        Log("[report] failed: %s", result.error.c_str());
        reportStatus_.clear();
        errorMessage_ = Format(T("The report could not be created: %s"), result.error.c_str());
        redrawFrames_ = std::max(redrawFrames_, 2);
        return;
    }
    Log("[report] saved %s (%d log files)", result.path.c_str(), result.logs);
    reportStatus_ = Format(T("Saved %s (%d log files). Read it before sharing."), result.path.filename().c_str(),
                           result.logs);
    OpenFolder(result.path.parent_path());
    redrawFrames_ = std::max(redrawFrames_, 2);
}

void App::OpenReleaseNotes() {
    const std::string version = app::kVersion;
    const bool plain = !version.empty() && version.find_first_not_of("0123456789.") == std::string::npos;
    const std::string url = plain ? std::string(app::kReleasesUrl) + "/tag/linux-v" + version : app::kReleasesUrl;
    if (SDL_OpenURL(url.c_str())) return;
    Log("[app] could not open %s: %s", url.c_str(), SDL_GetError());
    errorMessage_ = Format(T("Could not open the browser: %s"), url.c_str());
}

void App::OpenFolder(const std::filesystem::path& path) {
    platform::EnsureDirectory(path);
    if (SDL_OpenURL(platform::FileUrl(path).c_str())) return;
    const std::string message = Format(T("Could not open the folder: %s"), path.c_str());
    if (screen_ == Screen::Settings) {
        errorMessage_ = message;
    } else {
        ShowToast(message, true);
    }
}

void App::DrawMenu() {
    ui::MenuState state;
    state.audioOnly = screen_ == Screen::AudioOnly;
    state.fullscreen = fullscreen_;
    state.borderless = settings_.borderlessWindow;
    state.sharp = settings_.scalingMode == settings::ScalingMode::Sharp;
    state.upscaling = settings_.upscaling;
    state.interpolation = settings_.interpolation && settings_.interpolationPlayback;
    state.interpolationAvailable = settings_.interpolation && video::FrameInterpolator::Built();
    state.vsync = settings_.presentationMode == settings::PresentationMode::VSync;
    state.diagnostics = diagnosticsVisible_;
    state.fpsBadge = FpsBadgeVisible();
    state.audioOsd = audioOsdVisible_;
    state.backgroundMute = settings_.muteWhenBackground;
    state.playbackMuted = playbackMuted_;
    const recording::Status recordingStatus = recorder_.GetStatus();
    state.recording = recordingStatus.phase == recording::Phase::Recording;
    state.recordingPaused = state.recording && recordingStatus.paused;
    state.recordingBusy =
        recordingStatus.phase == recording::Phase::Starting || recordingStatus.phase == recording::Phase::Finalizing;
    state.lastRecording = !lastRecordingPath_.empty();
    state.volume = settings_.volumePercent;
    const ui::MenuCommand command = ui::DrawMenuBar(state, settings_.shortcuts, scale_);
    if (command != ui::MenuCommand::None) pendingMenuCommand_ = command;
}

void App::ExecuteMenuCommand(ui::MenuCommand command) {
    menuVisible_ = false;
    if (screen_ == Screen::Settings) return;
    switch (command) {
    case ui::MenuCommand::Fullscreen:
        SetFullscreen(!fullscreen_);
        break;
    case ui::MenuCommand::RestoreSize:
        RestoreOneToOne();
        break;
    case ui::MenuCommand::Borderless:
        settings_.borderlessWindow = !settings_.borderlessWindow;
        SDL_SetWindowBordered(window_, !settings_.borderlessWindow);
        break;
    case ui::MenuCommand::ScalingSmooth:
        settings_.scalingMode = settings::ScalingMode::Smooth;
        break;
    case ui::MenuCommand::ScalingSharp:
        settings_.scalingMode = settings::ScalingMode::Sharp;
        break;
    case ui::MenuCommand::Upscaling:
        ToggleUpscaling();
        break;
    case ui::MenuCommand::Interpolation:
        ToggleInterpolation();
        break;
    case ui::MenuCommand::PresentImmediate:
        settings_.presentationMode = settings::PresentationMode::Immediate;
        ApplySwapInterval();
        break;
    case ui::MenuCommand::PresentVSync:
        settings_.presentationMode = settings::PresentationMode::VSync;
        ApplySwapInterval();
        break;
    case ui::MenuCommand::Diagnostics:
        ToggleDiagnostics();
        break;
    case ui::MenuCommand::FpsBadge:
        ToggleFpsBadge();
        break;
    case ui::MenuCommand::AudioOsd:
        if (screen_ == Screen::Video) audioOsdVisible_ = !audioOsdVisible_;
        break;
    case ui::MenuCommand::VolumeUp:
        ChangeVolume(5);
        break;
    case ui::MenuCommand::VolumeDown:
        ChangeVolume(-5);
        break;
    case ui::MenuCommand::BackgroundMute:
        settings_.muteWhenBackground = !settings_.muteWhenBackground;
        UpdateBackgroundMute();
        break;
    case ui::MenuCommand::Mute:
        ToggleMute();
        break;
    case ui::MenuCommand::Recording:
        ToggleRecording();
        break;
    case ui::MenuCommand::RecordingPause:
        ToggleRecordingPause();
        break;
    case ui::MenuCommand::OpenRecordings:
        OpenFolder(recording::RecordingDirectory(settings_.recording));
        break;
    case ui::MenuCommand::OpenLastRecording:
        OpenLastRecording();
        break;
    case ui::MenuCommand::Screenshot:
        if (screen_ == Screen::Video) RequestScreenshot();
        break;
    case ui::MenuCommand::OpenScreenshots:
        OpenFolder(platform::ScreenshotDirectory());
        break;
    case ui::MenuCommand::OpenLogs:
        OpenFolder(platform::LogDirectory());
        break;
    case ui::MenuCommand::Settings:
        RequestSettings();
        break;
    case ui::MenuCommand::Help:
        helpVisible_ = true;
        break;
    case ui::MenuCommand::Quit:
        RequestQuit();
        break;
    case ui::MenuCommand::None:
        break;
    }
}

void App::SaveSettings() {
    if (settings::SaveSettings(settingsPath_, settings_)) {
        settingsSaveError_.clear();
        return;
    }
    Log("[settings] could not save %s", settingsPath_.c_str());
    settingsSaveError_ = Format(T("Settings could not be saved. The previous settings file is kept: %s"),
                                settingsPath_.c_str());
    if (screen_ != Screen::Settings) ShowToast(settingsSaveError_, true);
}

bool App::RecordingActive() const {
    const recording::Phase phase = recorder_.GetStatus().phase;
    return phase == recording::Phase::Starting || phase == recording::Phase::Recording;
}

void App::RequestQuit() {
    if (screen_ != Screen::Settings && RecordingActive()) {
        confirmExit_ = ExitRequest::Quit;
        menuVisible_ = false;
        helpVisible_ = false;
        redrawFrames_ = std::max(redrawFrames_, 2);
        return;
    }
    running_ = false;
}

void App::RequestSettings() {
    if (RecordingActive()) {
        confirmExit_ = ExitRequest::Settings;
        menuVisible_ = false;
        helpVisible_ = false;
        redrawFrames_ = std::max(redrawFrames_, 2);
        return;
    }
    PerformExit(ExitRequest::Settings);
}

void App::PerformExit(ExitRequest request) {
    confirmExit_ = ExitRequest::None;
    switch (request) {
    case ExitRequest::Quit:
        running_ = false;
        break;
    case ExitRequest::Settings:
        StopSession();
        settingsBeforeEdit_ = settings_;
        settingsScreen_.ShowDefaultPage(settings_.audioOnly);
        EnterSettings();
        break;
    case ExitRequest::None:
        break;
    }
}

void App::DrawRecordingConfirm() {
    switch (ui::DrawRecordingConfirm(confirmExit_ == ExitRequest::Settings, settings_.shortcuts, fonts_, scale_)) {
    case ui::ConfirmResult::Confirm:
        pendingExit_ = confirmExit_;
        confirmExit_ = ExitRequest::None;
        break;
    case ui::ConfirmResult::Cancel:
        confirmExit_ = ExitRequest::None;
        break;
    case ui::ConfirmResult::None:
        break;
    }
}

void App::ToggleRecording() {
    const recording::Phase phase = recorder_.GetStatus().phase;
    if (phase == recording::Phase::Recording) {
        StopRecording();
    } else if (phase == recording::Phase::Idle) {
        StartRecording();
    }
}

void App::StartRecording() {
    if (screen_ != Screen::Video || !activeMode_) {
        ShowToast(T("Recording is available in video mode."), true);
        return;
    }
    const capture::NegotiatedFormat negotiated = capture_.Negotiated();
    recording::StartRequest request;
    request.options = settings_.recording;
    request.video.format = negotiated.format;
    request.video.width = negotiated.width;
    request.video.height = negotiated.height;
    request.video.rate = negotiated.rate;
    request.video.color = negotiated.color;
    request.audio = audioWanted_;
    request.folder = recording::RecordingDirectory(settings_.recording);
    const recording::StartError error = recorder_.Start(request);
    if (error != recording::StartError::None) {
        Log("[recording] not started (%d)", static_cast<int>(error));
        ShowToast(StartErrorText(error), true);
        return;
    }
    ShowToast(input::ExpandKeyLabels(T("Recording started · press F9 again to stop"), settings_.shortcuts));
}

void App::StopRecording() {
    recorder_.Stop();
    ShowToast(T("Finalizing recording…"));
}

void App::ToggleRecordingPause() {
    const recording::Status status = recorder_.GetStatus();
    if (status.phase != recording::Phase::Recording) return;
    recorder_.SetPaused(!status.paused);
    ShowToast(status.paused ? T("Recording resumed.") : T("Recording paused. Playback continues."));
}

void App::PollRecording() {
    while (auto event = recorder_.PollEvent()) {
        std::string message;
        bool error = false;
        switch (event->kind) {
        case recording::Event::Kind::Saved:
            message = Format(T("Recording saved: %s"), event->path.filename().c_str());
            if (event->segments > 1) message += Format(T(" (%d files)"), event->segments);
            lastRecordingText_ = event->path.string();
            lastRecordingPath_ = event->path;
            break;
        case recording::Event::Kind::Failed:
            error = true;
            if (event->fileKept) {
                message = FailureText(event->failure) + " " + T("The part before the stop was saved.");
                lastRecordingText_ = event->path.string();
                lastRecordingPath_ = event->path;
            } else if (event->failure == recording::Failure::ConversionTooSlow && !event->detail.empty()) {
                message = Format(T("Recording did not start: RGB conversion takes %s per frame, too slow for this "
                                   "resolution and frame rate. Lower the recording resolution or frame limit."),
                                 event->detail.c_str());
            } else if (event->failure == recording::Failure::EncoderFailed && !event->detail.empty()) {
                message = Format(T("Recording could not start: %s"), event->detail.c_str());
            } else {
                message = FailureText(event->failure);
            }
            break;
        case recording::Event::Kind::Empty:
            error = event->failure != recording::Failure::None;
            message = error ? T("Nothing was recorded.") : T("Recording cancelled.");
            break;
        }
        Log("[recording] %s", message.c_str());
        ShowToast(message, error);
    }
}

void App::ToggleUpscaling() {
    settings_.upscaling = !settings_.upscaling;
    upscalingToastPending_ = true;
    redrawFrames_ = std::max(redrawFrames_, 1);
    Log("[upscaling] CMAA2 -> NIS %s (sharpness %.2f, CMAA2 %s)", settings_.upscaling ? "on" : "off",
        settings_.nisSharpnessPercent / 100.0, settings_.cmaaPreserve ? "preserve" : "high");
}

void App::ReportUpscaling() {
    const video::UpscaleState state = renderer_.LastUpscaleState();
    if (state != reportedUpscaleState_) {
        reportedUpscaleState_ = state;
        const auto rect = renderer_.LastVideoRect();
        static constexpr const char* kStateNames[] = {"off", "active", "active (HDR10 NIS + contour guard)",
                                                      "bypass (scale)", "unavailable"};
        Log("[upscaling] CMAA2 -> NIS %s, %dx%d -> %dx%d%s%s", kStateNames[static_cast<int>(state)],
            renderer_.ImageWidth(), renderer_.ImageHeight(), rect.width, rect.height,
            state == video::UpscaleState::Unavailable ? ": " : "",
            state == video::UpscaleState::Unavailable ? renderer_.UpscalingIssue().c_str() : "");
        if (state == video::UpscaleState::Unavailable && !upscalingToastPending_ && !upscalingFailureShown_) {
            upscalingFailureShown_ = true;
            ShowToast(T("CMAA2 → NIS unavailable · using the normal path"), true);
        }
    }
    if (!upscalingToastPending_) return;
    upscalingToastPending_ = false;
    const char* text = nullptr;
    bool error = false;
    switch (state) {
    case video::UpscaleState::Off: text = T("CMAA2 → NIS OFF · F6: on"); break;
    case video::UpscaleState::Active: text = T("CMAA2 → NIS ON · F6: off"); break;
    case video::UpscaleState::ActiveHdr: text = T("NIS (HDR10) ON · F6: off"); break;
    case video::UpscaleState::ScaleRange: text = T("CMAA2 → NIS bypass · enlargement up to 2x only"); break;
    case video::UpscaleState::Unavailable:
        text = T("CMAA2 → NIS unavailable · using the normal path");
        error = true;
        upscalingFailureShown_ = true;
        break;
    }
    ShowToast(input::ExpandKeyLabels(text, settings_.shortcuts), error);
    redrawFrames_ = std::max(redrawFrames_, 1);
}

std::string App::UpscalingText() const {
    const double sharpness = settings_.nisSharpnessPercent / 100.0;
    switch (renderer_.LastUpscaleState()) {
    case video::UpscaleState::Off:
        return settings_.upscaling ? std::string(T("CMAA2 → NIS · waiting for video")) : std::string(T("Off"));
    case video::UpscaleState::Active:
        return Format(T("CMAA2 (%s) → NIS · ON · sharpness %.2f"),
                      settings_.cmaaPreserve ? T("Preserve") : T("High"), sharpness);
    case video::UpscaleState::ActiveHdr: return Format(T("NIS (HDR10) · ON · sharpness %.2f"), sharpness);
    case video::UpscaleState::ScaleRange: return T("CMAA2 → NIS · bypass (enlargement up to 2x only)");
    case video::UpscaleState::Unavailable:
        return Format(T("CMAA2 → NIS · unavailable (%s)"), renderer_.UpscalingIssue().c_str());
    }
    return {};
}

void App::ToggleInterpolation() {
    if (!video::FrameInterpolator::Built()) {
        ShowToast(T("This build has no frame interpolation"), true);
        return;
    }
    if (!settings_.interpolation) {
        ShowToast(T("Turn on RIFE frame interpolation under Settings → Video first"), true);
        return;
    }
    settings_.interpolationPlayback = !settings_.interpolationPlayback;
    ++interpolationIntent_;
    redrawFrames_ = std::max(redrawFrames_, 1);
    Log("[interpolation] F7: %s", settings_.interpolationPlayback ? "on" : "off");
}

bool App::UsesInterpolationCapture() const {
    return settings_.interpolation && video::FrameInterpolator::Built() && video::FrameInterpolator::ModelsAvailable() &&
           !settings_.audioOnly && settings_.presentationMode == settings::PresentationMode::Immediate;
}

App::InterpolatedFrame App::InterpolateFrame(int64_t arrivalUs, const AutoContentInput& input) {
    using Slot = video::Vfg120Cadence::Slot;
    InterpolatedFrame result;
    fpsBadgeSourceFps_ = 0;
    const bool wanted = settings_.interpolation && settings_.interpolationPlayback &&
                        video::FrameInterpolator::Built() && !settings_.audioOnly;
    if (!wanted) {
        if (interpolator_.Status() != video::InterpolationStatus::Off) interpolator_.MarkOff();
        interpolationIssue_.clear();
        autoReason_.clear();
        autoCadence_.Reset();
        autoPacing_.Reset();
        autoObservedMs_ = 0;
        return result;
    }
    const auto negotiated = capture_.Negotiated();
    interpolationFps_ = negotiated.rate.Fps();
    const int captureFps = static_cast<int>(std::lround(interpolationFps_));
    const bool immediate = settings_.presentationMode == settings::PresentationMode::Immediate && immediateSwap_;
    const bool fullHd = renderer_.ImageWidth() == video::kInterpolationWidth &&
                        renderer_.ImageHeight() == video::kInterpolationHeight;
    const bool autoInput60 = autoContent_ && video::UseAutoContentPairing(60, captureFps);
    const bool eligible = autoInput60 && immediate && fullHd && renderer_.InterpolationEligible();
    if (eligible != autoEligible_ || autoPlanIntent_ != interpolationIntent_) {
        autoCadence_.Reset();
        autoPacing_.Reset();
    }
    autoEligible_ = eligible;
    autoPlanIntent_ = interpolationIntent_;
    autoPlan_ = {};
    if (eligible) {
        if (input.comparable) {
            autoPlan_ = autoCadence_.Observe(input.same, input.captureUs, input.sequence, captureFps);
        } else {
            autoCadence_.Reset();
        }
        result.originalAtUs = autoPacing_.Take(autoPlan_, arrivalUs);
        autoObservedMs_ = platform::MonotonicMs();
        autoSourceFps_ = autoPlan_.SourceFps();
    } else {
        autoPacing_.Reset();
        autoObservedMs_ = 0;
    }
    const bool nativeContent60 =
        eligible && autoPlan_.SourceFps() == 60 && autoPlan_.slot == Slot::Native;
    interpolator_.Configure(settings_.rifeHud != settings::RifeHud::Off,
                            settings_.rifeHud == settings::RifeHud::LumaChroma);
    if (eligible && !nativeContent60) {
        fpsBadgeSourceFps_ = autoPlan_.SourceFps();
        interpolationIssue_.clear();
        switch (autoPlan_.slot) {
        case Slot::Unlocked:
        case Slot::UnstableInput:
        case Slot::Native:
        case Slot::Hold:
            interpolator_.DiscardPair();
            interpolator_.MarkPassthrough();
            autoReason_ = autoPlan_.slot == Slot::UnstableInput ? T("unstable capture input, showing originals")
                                                                 : T("no stable frame cadence, showing originals");
            return result;
        case Slot::Still:
            interpolator_.DiscardPair();
            interpolator_.MarkPassthrough();
            autoReason_ = T("still picture, showing originals");
            return result;
        case Slot::Prime:
        case Slot::Seed:
            interpolator_.DiscardPair();
            [[fallthrough]];
        case Slot::Start: {
            autoReason_.clear();
            const int sourceFps = autoPlan_.InputFps();
            const int64_t slotUs = video::VfgAutoMidpointSlotUs(captureFps, sourceFps);
            result.generated = interpolator_.Submit(renderer_.InterpolationInput(), renderer_.ImageWidth(),
                                                    renderer_.ImageHeight(), sourceFps, arrivalUs,
                                                    interpolationIntent_, slotUs);
            if (result.generated) {
                result.replacesOriginal = true;
                result.slotUs = slotUs;
                result.sourceFps = sourceFps;
                result.captureFps = captureFps;
            }
            return result;
        }
        case Slot::Original:
            autoReason_.clear();
            return result;
        }
    }
    if (autoContent_ && video::Near120(captureFps)) {
        interpolationIssue_.clear();
        autoReason_ = T("120 Hz capture, showing originals");
        interpolator_.MarkPassthrough();
        return result;
    }
    autoReason_.clear();
    const std::string previousIssue = interpolationIssue_;
    if (settings_.presentationMode != settings::PresentationMode::Immediate) {
        interpolationIssue_ = T("needs Immediate presentation");
    } else if (!immediateSwap_) {
        interpolationIssue_ = T("the driver keeps VSync on");
    } else if (!fullHd || !video::InterpolationRateSupported(interpolationFps_)) {
        interpolationIssue_ = !interpolationCapture_ && UsesInterpolationCapture()
                                  ? T("restart playback (F2, then Start) to capture 1920 × 1080")
                                  : T("needs 1920 × 1080 at 24-60 fps");
    } else {
        interpolationIssue_.clear();
    }
    if (!interpolationIssue_.empty() && !previousIssue.empty() && interpolationIssue_ != previousIssue) {
        interpolationNotices_ = {};
    }
    if (!interpolationIssue_.empty()) {
        interpolator_.MarkUnsupported();
        return result;
    }
    const int64_t slotUs = nativeContent60 ? video::VfgAutoMidpointSlotUs(captureFps, 60) : 0;
    fpsBadgeSourceFps_ = nativeContent60 ? 60 : captureFps;
    result.generated = interpolator_.Submit(renderer_.InterpolationInput(), renderer_.ImageWidth(),
                                            renderer_.ImageHeight(), nativeContent60 ? 60.0 : interpolationFps_,
                                            arrivalUs, interpolationIntent_, slotUs);
    if (result.generated && nativeContent60) {
        result.nativePaced = true;
        result.slotUs = slotUs;
        result.sourceFps = 60;
        result.captureFps = captureFps;
    }
    return result;
}

void App::ReportInterpolation() {
    const bool wanted = settings_.interpolation && settings_.interpolationPlayback &&
                        video::FrameInterpolator::Built() && !settings_.audioOnly;
    const auto notice = interpolationNotices_.Observe(wanted, interpolator_.Status(), interpolationIntent_);
    if (!notice) return;
    std::string text;
    bool error = false;
    switch (*notice) {
    case video::InterpolationStatus::Off: text = T("RIFE frame interpolation OFF · F7: on"); break;
    case video::InterpolationStatus::Pending: text = T("RIFE frame interpolation · preparing"); break;
    case video::InterpolationStatus::Active: text = T("RIFE frame interpolation ON · F7: off"); break;
    case video::InterpolationStatus::Late:
    case video::InterpolationStatus::Busy: return;
    case video::InterpolationStatus::Unsupported:
        text = Format(T("RIFE frame interpolation not applied · %s"), interpolationIssue_.c_str());
        error = true;
        break;
    case video::InterpolationStatus::Failed:
        text = Format(T("RIFE frame interpolation unavailable · %s"), interpolator_.Detail().c_str());
        error = true;
        break;
    }
    ShowToast(input::ExpandKeyLabels(text, settings_.shortcuts), error);
    redrawFrames_ = std::max(redrawFrames_, 1);
}

std::string App::InterpolationText() const {
    if (!video::FrameInterpolator::Built()) return T("not in this build");
    if (!settings_.interpolation) return T("Off");
    if (!settings_.interpolationPlayback) return T("RIFE · off (F7)");
    if (autoContent_) {
        std::string text = Format(T("RIFE · auto-detect, %d Hz capture"), autoRate_);
        if (interpolator_.Status() == video::InterpolationStatus::Unsupported) {
            return text + " · " + Format(T("not applied (%s)"), interpolationIssue_.c_str());
        }
        if (interpolator_.Status() == video::InterpolationStatus::Failed) {
            return text + " · " + Format(T("unavailable (%s)"), interpolator_.Detail().c_str());
        }
        if (!autoReason_.empty()) return text + " · " + autoReason_;
        if (AutoSourceFps() == 30) text += " · 30→60 fps";
        if (AutoSourceFps() == 60) text += " · 60→120 fps";
        return text + " · " + InterpolationStatsText();
    }
    switch (interpolator_.Status()) {
    case video::InterpolationStatus::Off:
    case video::InterpolationStatus::Pending: return T("RIFE · preparing");
    case video::InterpolationStatus::Unsupported:
        return Format(T("RIFE · not applied (%s)"), interpolationIssue_.c_str());
    case video::InterpolationStatus::Failed:
        return Format(T("RIFE · unavailable (%s)"), interpolator_.Detail().c_str());
    case video::InterpolationStatus::Active:
    case video::InterpolationStatus::Late:
    case video::InterpolationStatus::Busy: break;
    }
    return "RIFE · " + InterpolationStatsText();
}

std::string App::InterpolationStatsText() const {
    const auto stats = interpolator_.Stats();
    const double gpu = stats.gpuJobs ? stats.gpuMsSum / static_cast<double>(stats.gpuJobs) : 0.0;
    return Format(T("generated %llu · late %llu · busy %llu · GPU %.1f ms (max %.1f)"),
                  static_cast<unsigned long long>(stats.generated), static_cast<unsigned long long>(stats.late),
                  static_cast<unsigned long long>(stats.busy), gpu, stats.gpuMsMax);
}

int App::AutoSourceFps() const {
    const uint64_t now = platform::MonotonicMs();
    return autoObservedMs_ && now - autoObservedMs_ <= 250 ? autoSourceFps_ : 0;
}

void App::ToggleDiagnostics() {
    const bool badgeWasVisible = FpsBadgeVisible();
    diagnosticsVisible_ = !diagnosticsVisible_;
    if (!diagnosticsVisible_) return;
    audio_.ResetMinimum();
    if (!badgeWasVisible) RestartContentSampling();
}

void App::RestartContentSampling() {
    if (++contentSession_ == 0) ++contentSession_;
}

ui::FpsBadgeRates App::BadgeRates(uint64_t nowMs) {
    const bool requested = settings_.interpolation && settings_.interpolationPlayback;
    int detected = capture_.ContentRateTenths(nowMs);
    if (const int source = AutoSourceFps(); requested && (source == 30 || source == 60 || source == 120)) {
        detected = source * 10;
    }
    return fpsBadgeCadence_.Prepare(platform::MonotonicNs() / 1000, detected, requested ? fpsBadgeSourceFps_ : 0,
                                    contentSession_, interpolationIntent_);
}

bool App::FpsBadgeVisible() const {
    return screen_ == Screen::Video && settings_.showFpsBadge && !diagnosticsVisible_;
}

void App::ToggleFpsBadge() {
    if (screen_ != Screen::Video) return;
    const bool visible = !FpsBadgeVisible();
    if (visible && !diagnosticsVisible_) RestartContentSampling();
    if (visible) diagnosticsVisible_ = false;
    redrawFrames_ = std::max(redrawFrames_, 1);
    if (settings_.showFpsBadge == visible) return;
    settings_.showFpsBadge = visible;
    SaveSettings();
}

void App::ToggleMute() {
    SetPlaybackMuted(!playbackMuted_);
    volumeHudUntilMs_ = platform::MonotonicMs() + kVolumeHudMs;
}

void App::SetPlaybackMuted(bool muted) {
    playbackMuted_ = muted;
    audio_.SetPlaybackMuted(muted);
    redrawFrames_ = std::max(redrawFrames_, 1);
}

void App::ChooseRecordingFolder() {
    std::filesystem::path start = recording::RecordingDirectory(settings_.recording);
    std::error_code error;
    while (!start.empty() && !std::filesystem::is_directory(start, error)) {
        const std::filesystem::path parent = start.parent_path();
        if (parent == start) break;
        start = parent;
    }
    const std::string location = start.string();
    SDL_ShowOpenFolderDialog(&App::OnRecordingFolderChosen, this, window_, location.empty() ? nullptr : location.c_str(),
                             false);
}

void SDLCALL App::OnRecordingFolderChosen(void* userdata, const char* const* files, int) {
    auto* app = static_cast<App*>(userdata);
    std::lock_guard<std::mutex> lock(app->folderMutex_);
    if (!files) {
        const char* error = SDL_GetError();
        app->folderError_ = error && *error ? error : "unknown error";
        return;
    }
    if (files[0] && *files[0]) app->chosenFolder_ = std::string(files[0]);
}

void App::ApplyPlacement() {
    video::Placement placement;
    placement.fullscreen = fullscreen_ && screen_ == Screen::Video;
    placement.originalSize = settings_.fullscreenVideoSize == settings::FullscreenVideoSize::Original;
    switch (settings_.fullscreenVideoPosition) {
    case settings::FullscreenVideoPosition::TopLeft: placement.horizontal = 0; placement.vertical = 0; break;
    case settings::FullscreenVideoPosition::Top: placement.vertical = 0; break;
    case settings::FullscreenVideoPosition::TopRight: placement.horizontal = 2; placement.vertical = 0; break;
    case settings::FullscreenVideoPosition::Left: placement.horizontal = 0; break;
    case settings::FullscreenVideoPosition::Right: placement.horizontal = 2; break;
    case settings::FullscreenVideoPosition::BottomLeft: placement.horizontal = 0; placement.vertical = 2; break;
    case settings::FullscreenVideoPosition::Bottom: placement.vertical = 2; break;
    case settings::FullscreenVideoPosition::BottomRight: placement.horizontal = 2; placement.vertical = 2; break;
    case settings::FullscreenVideoPosition::Center: break;
    }
    renderer_.SetPlacement(placement);
}

bool App::CaptureMatchesDisplay() const {
    if (!activeMode_ || !window_) return false;
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window_);
    const SDL_DisplayMode* mode = display ? SDL_GetDesktopDisplayMode(display) : nullptr;
    if (!mode) return false;
    const float density = mode->pixel_density > 0.0f ? mode->pixel_density : 1.0f;
    const int width = static_cast<int>(std::lround(mode->w * density));
    const int height = static_cast<int>(std::lround(mode->h * density));
    return width == activeMode_->width && height == activeMode_->height;
}

void App::RestoreOneToOne() {
    if (screen_ != Screen::Video || !activeMode_) return;
    if (CaptureMatchesDisplay()) {
        if (!fullscreen_) SetFullscreen(true);
        ShowToast(T("1:1 size · the capture matches this monitor, so fullscreen is used."));
        return;
    }
    if (fullscreen_) SetFullscreen(false);
    SDL_SyncWindow(window_);
    if (SDL_GetWindowFlags(window_) & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_MINIMIZED)) {
        SDL_RestoreWindow(window_);
        SDL_SyncWindow(window_);
    }
    if (!ApplyVideoWindowSize(false)) {
        ShowToast(T("A 1:1 window does not fit this monitor, so it was reduced to fit."), true);
    }
    RememberWindowDisplay();
}

void App::RememberWindowDisplay() {
    if (!window_) return;
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window_);
    SDL_Rect bounds{0, 0, 0, 0};
    if (!display || !SDL_GetDisplayUsableBounds(display, &bounds) || bounds.w <= 0 || bounds.h <= 0) return;
    windowDisplay_ = display;
    windowDisplayBounds_ = bounds;
}

void App::FollowDisplayChange() {
    if (!window_) return;
    const SDL_DisplayID display = SDL_GetDisplayForWindow(window_);
    SDL_Rect bounds{0, 0, 0, 0};
    if (!display || !SDL_GetDisplayUsableBounds(display, &bounds) || bounds.w <= 0 || bounds.h <= 0) return;
    const bool moved = windowDisplay_ != 0 && display != windowDisplay_ && windowDisplayBounds_.w > 0 &&
                       windowDisplayBounds_.h > 0;
    if (moved && settings_.keepRelativeWindowSize && screen_ == Screen::Video && !fullscreen_ && activeMode_) {
        int width = 0;
        int height = 0;
        if (SDL_GetWindowSize(window_, &width, &height) && width > 0 && height > 0) {
            const double ratio = std::min(static_cast<double>(bounds.w) / windowDisplayBounds_.w,
                                          static_cast<double>(bounds.h) / windowDisplayBounds_.h);
            int newWidth = std::max(160, static_cast<int>(std::lround(width * ratio)));
            int newHeight = std::max(
                90, static_cast<int>(std::lround(static_cast<double>(newWidth) * activeMode_->height / activeMode_->width)));
            if (newWidth > bounds.w || newHeight > bounds.h) {
                const double fit = std::min(static_cast<double>(bounds.w) / newWidth, static_cast<double>(bounds.h) / newHeight);
                newWidth = std::max(160, static_cast<int>(newWidth * fit));
                newHeight = std::max(90, static_cast<int>(newHeight * fit));
            }
            SDL_SetWindowAspectRatio(window_, 0.0f, 0.0f);
            SDL_SetWindowSize(window_, newWidth, newHeight);
            ApplyWindowConstraints();
            Log("[window] display changed: %dx%d -> %dx%d (relative size)", width, height, newWidth, newHeight);
        }
    }
    windowDisplay_ = display;
    windowDisplayBounds_ = bounds;
}

void App::OpenLastRecording() {
    std::error_code error;
    if (lastRecordingPath_.empty() || !std::filesystem::exists(lastRecordingPath_, error)) {
        const std::string message = T("The last recording file no longer exists.");
        if (screen_ == Screen::Settings) {
            errorMessage_ = message;
        } else {
            ShowToast(message, true);
        }
        return;
    }
    if (SDL_OpenURL(platform::FileUrl(lastRecordingPath_).c_str())) return;
    const std::string message = Format(T("Could not open the file: %s"), lastRecordingPath_.c_str());
    if (screen_ == Screen::Settings) {
        errorMessage_ = message;
    } else {
        ShowToast(message, true);
    }
}

SDL_HitTestResult SDLCALL App::AudioOnlyHitTest(SDL_Window* window, const SDL_Point* point, void* data) {
    auto* app = static_cast<App*>(data);
    if (!app || app->screen_ != Screen::AudioOnly) return SDL_HITTEST_NORMAL;
    int width = 0;
    int height = 0;
    SDL_GetWindowSize(window, &width, &height);
    if (app->settings_.borderlessWindow) {
        constexpr int kEdge = 6;
        const bool left = point->x < kEdge;
        const bool right = point->x >= width - kEdge;
        const bool top = point->y < kEdge;
        const bool bottom = point->y >= height - kEdge;
        if (top && left) return SDL_HITTEST_RESIZE_TOPLEFT;
        if (top && right) return SDL_HITTEST_RESIZE_TOPRIGHT;
        if (bottom && left) return SDL_HITTEST_RESIZE_BOTTOMLEFT;
        if (bottom && right) return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
        if (top) return SDL_HITTEST_RESIZE_TOP;
        if (bottom) return SDL_HITTEST_RESIZE_BOTTOM;
        if (left) return SDL_HITTEST_RESIZE_LEFT;
        if (right) return SDL_HITTEST_RESIZE_RIGHT;
    }
    if (app->menuVisible_ || app->helpVisible_ || app->confirmExit_ != ExitRequest::None) return SDL_HITTEST_NORMAL;
    const float density = std::max(SDL_GetWindowPixelDensity(window), 0.25f);
    const float x = static_cast<float>(point->x) * density;
    const float y = static_cast<float>(point->y) * density;
    const auto& controls = app->audioOnlyControls_;
    if (x >= controls[0] && x < controls[2] && y >= controls[1] && y < controls[3]) return SDL_HITTEST_NORMAL;
    return SDL_HITTEST_DRAGGABLE;
}

void App::NotifyFrame() {
    if (framePending_.exchange(true, std::memory_order_acq_rel)) return;
    SDL_Event event{};
    event.type = frameEvent_;
    if (!SDL_PushEvent(&event)) framePending_.store(false, std::memory_order_release);
}

bool App::IsWayland() const {
    return videoDriver_ == "wayland";
}

}
