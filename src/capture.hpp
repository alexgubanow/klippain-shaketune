// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#pragma once

#include <array>
#include <filesystem>
#include <vector>

namespace shaketune {

/// Raw accelerometer recording: seconds and mm/s^2.
struct Capture {
    std::vector<double> time;
    std::array<std::vector<double>, 3> accel;
};

/// Reads a Klipper raw_data CSV (#time,accel_x,accel_y,accel_z). Throws std::runtime_error.
Capture load_csv(const std::filesystem::path& file);

}  // namespace shaketune
