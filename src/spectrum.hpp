// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)
// Ported from Klipper (klippy/extras/shaper_calibrate.py, shaper_defs.py),
// Copyright (C) 2020-2026 Dmitry Butyugin <dmbutyugin@google.com>

#pragma once

#include <array>
#include <vector>

#include "capture.hpp"

namespace shaketune {

struct Spectrogram {
    std::vector<double> time;    ///< Centre of each segment [s], from the start of the recording.
    std::vector<double> power;   ///< time.size() rows of frequency.size() values, X+Y+Z.
};

/// Power spectral density by Welch's method (Kaiser window, 50 % overlap, at least 0.5 s segments).
struct Spectrum {
    std::vector<double> frequency;
    std::array<std::vector<double>, 3> axis;
    std::vector<double> sum;
    Spectrogram spectrogram;  ///< The segments the PSD is the mean of.

    /// Divides by the frequency and fades out the lowest ones, like Klipper before a shaper fit.
    void normalize_to_frequencies();
    /// Drops everything above max_frequency.
    void truncate(double max_frequency);
};

Spectrum compute_spectrum(const Capture& capture);

}  // namespace shaketune
