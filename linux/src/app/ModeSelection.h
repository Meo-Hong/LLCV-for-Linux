#pragma once

#include "capture/V4l2Devices.h"
#include "settings/AppSettings.h"

#include <optional>

namespace llcv::app {

std::optional<capture::PixelFormat> FormatFromChoice(settings::PixelFormatChoice choice);
settings::PixelFormatChoice ChoiceFromFormat(capture::PixelFormat format);
capture::ModeRequest RequestFromSettings(const settings::AppSettings& settings);
bool SelectedFpsUnavailable(const capture::CaptureDevice& device, const settings::AppSettings& settings);
int RequestedCaptureFps(const settings::AppSettings& settings);
int OrdinaryRateChoice(const settings::AppSettings& settings);
void ApplyOrdinaryRateChoice(settings::AppSettings& settings, int choice);
int FasterMjpegRateMilli(const capture::CaptureDevice& device, const settings::AppSettings& settings);
int InterpolationFrameRateMilli(const settings::AppSettings& settings);
std::optional<capture::ResolvedMode> ResolveInterpolationMode(const capture::CaptureDevice& device,
                                                             const settings::AppSettings& settings, bool& capture40);
std::optional<capture::ResolvedMode> ResolveAutoContentMode(const capture::CaptureDevice& device,
                                                           const settings::AppSettings& settings, int rate);

}
