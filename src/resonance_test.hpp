#pragma once
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

#include "klipper_client.hpp"

namespace shaketune {

struct ResonanceTestSettings {
    std::string axis;
    std::string recording_name;
    std::optional<double> start_frequency_hz;
    std::optional<double> end_frequency_hz;
    std::optional<double> hertz_per_second;
    std::optional<double> acceleration_per_hertz;
};

struct ToolheadState {
    std::string homed_axes;
    double square_corner_velocity = 0.0;
};

void require_printer_ready(KlipperClient& klipper);

ToolheadState query_toolhead(KlipperClient& klipper);

std::filesystem::path run_resonance_test(KlipperClient& klipper,
                                         const ResonanceTestSettings& settings,
                                         const std::function<void(std::string_view)>& on_progress);

}
