// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)
// Ported from Shake&Tune, Copyright (C) 2024 Félix Boisselier <felix@fboisselier.fr>

#pragma once

#include <optional>
#include <span>
#include <vector>

namespace shaketune {

struct Resonance {
    double frequency;
    std::optional<double> damping_ratio;  ///< Empty if the curve has no clear half-power width.
};

/// Highest peak and its damping ratio by the half-power bandwidth method.
Resonance find_resonance(std::span<const double> psd, std::span<const double> frequency);

/// Indices of the peaks that are above the threshold once the curve is smoothed.
std::vector<std::size_t> detect_peaks(std::span<const double> data, double threshold,
                                      std::size_t window = 5, std::size_t vicinity = 3);

}  // namespace shaketune
