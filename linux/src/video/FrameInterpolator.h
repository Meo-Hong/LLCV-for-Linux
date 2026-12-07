#pragma once

#include "video/GlApi.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>

namespace llcv::video {

enum class InterpolationStatus { Off, Pending, Active, Late, Unsupported, Failed, Busy };

struct InterpolationStats {
    uint64_t inputs = 0;
    uint64_t presented = 0;
    uint64_t generated = 0;
    uint64_t late = 0;
    uint64_t busy = 0;
    uint64_t pairs = 0;
    uint64_t gpuJobs = 0;
    double gpuMsSum = 0.0;
    double gpuMsMax = 0.0;
    uint64_t hudJobs = 0;
    uint64_t hudActive = 0;
};

inline constexpr int kInterpolationWidth = 1920;
inline constexpr int kInterpolationHeight = 1080;
inline constexpr int kInterpolationMinFps = 24;
inline constexpr int kInterpolationMaxFps = 60;

constexpr bool InterpolationRateSupported(double fps) {
    return fps >= kInterpolationMinFps - 0.5 && fps <= kInterpolationMaxFps + 0.5;
}

class InterpolationNotices {
public:
    std::optional<InterpolationStatus> Observe(bool enabled, InterpolationStatus frame, uint64_t intent) {
        if (!enabled) {
            const bool was = enabled_;
            *this = {};
            return was ? std::optional{InterpolationStatus::Off} : std::nullopt;
        }
        if (!enabled_ || intent_ != intent) {
            *this = {};
            enabled_ = true;
            intent_ = intent;
        }
        if (frame == InterpolationStatus::Active) {
            if (problem_) {
                if (++recovered_ >= 3) {
                    problem_.reset();
                    recovered_ = 0;
                    ready_ = true;
                }
                return std::nullopt;
            }
            if (!ready_) {
                ready_ = true;
                return InterpolationStatus::Active;
            }
            return std::nullopt;
        }
        recovered_ = 0;
        if (frame == InterpolationStatus::Failed || frame == InterpolationStatus::Unsupported) {
            if (problem_ != frame) {
                problem_ = frame;
                return frame;
            }
            return std::nullopt;
        }
        if (frame == InterpolationStatus::Late || frame == InterpolationStatus::Busy) return std::nullopt;
        if (!ready_ && !pending_ && !problem_) {
            pending_ = true;
            return InterpolationStatus::Pending;
        }
        return std::nullopt;
    }

private:
    bool enabled_ = false;
    bool ready_ = false;
    bool pending_ = false;
    unsigned recovered_ = 0;
    uint64_t intent_ = 0;
    std::optional<InterpolationStatus> problem_;
};

class FrameInterpolator {
public:
    FrameInterpolator();
    ~FrameInterpolator();
    FrameInterpolator(const FrameInterpolator&) = delete;
    FrameInterpolator& operator=(const FrameInterpolator&) = delete;

    static bool Built();
    static bool ModelsAvailable();

    void Configure(bool hud, bool chroma);
    void Reset();
    GLuint Submit(GLuint source, int width, int height, double fps, int64_t arrivalUs, uint64_t intent,
                  int64_t slotUs = 0);
    void NotePresented();
    void DiscardPair();
    void MarkPassthrough();
    void ScheduleOriginal(double fps);
    void ScheduleOriginalAt(int64_t atUs);
    void WaitOriginal();
    void MarkUnsupported();
    void MarkOff();

    InterpolationStatus Status() const { return status_; }
    const std::string& Detail() const { return detail_; }
    InterpolationStats Stats() const;
    std::string DeviceName() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    InterpolationStatus status_ = InterpolationStatus::Off;
    std::string detail_;
};

}
