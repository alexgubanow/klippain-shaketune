// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#pragma once

#include <vector>

#include "peaks.hpp"
#include "shaper.hpp"
#include "spectrum.hpp"

namespace shaketune {

struct ShaperReport {
    Spectrum spectrum;
    Resonance resonance;
    std::vector<std::size_t> peaks;
    FitOptions options;
    Recommendation recommendation;
};

}  // namespace shaketune
