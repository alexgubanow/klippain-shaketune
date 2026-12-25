// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)
// Ported from Klipper (klippy/extras/shaper_calibrate.py, shaper_defs.py),
// Copyright (C) 2020-2026 Dmitry Butyugin <dmbutyugin@google.com>

#pragma once

#include <optional>
#include <string_view>
#include <vector>

#include "spectrum.hpp"

namespace shaketune {

inline constexpr double kDefaultDampingRatio = 0.1;

struct ShaperFit {
    std::string_view name;
    double frequency = 0.0;
    double vibrations = 0.0;  ///< Remaining share, 0 to 1.
    double smoothing = 0.0;
    double score = 0.0;
    double max_accel = 0.0;
    std::vector<double> response;  ///< Remaining vibrations at each Spectrum::frequency.
};

struct FitOptions {
    double damping_ratio = kDefaultDampingRatio;
    double square_corner_velocity = 5.0;
    std::optional<double> max_smoothing;
    double max_frequency = 200.0;
};

struct Recommendation {
    std::vector<ShaperFit> shapers;            ///< One per type: zv, mzv, ei, 2hump_ei, 3hump_ei.
    std::size_t best = 0;                      ///< Klipper's choice, the low-vibration one.
    std::optional<std::size_t> performance;    ///< Faster one with under 5 % vibrations, if any.
};

/// Expects a spectrum that went through normalize_to_frequencies().
Recommendation recommend_shaper(const Spectrum& spectrum, const FitOptions& options);

}  // namespace shaketune
