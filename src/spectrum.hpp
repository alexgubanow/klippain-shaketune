#pragma once
#include <array>
#include <vector>

#include "recording.hpp"

namespace shaketune {

struct Spectrogram {
    std::vector<double> segment_time_seconds;
    std::vector<double> power_by_segment_and_frequency;
};

struct Spectrum {
    std::vector<double> frequency_hz;
    std::array<std::vector<double>, 3> density_xyz;
    std::vector<double> density_sum;
    Spectrogram spectrogram;

    void normalize_to_frequencies();
    void drop_frequencies_above(double max_frequency_hz);
};

Spectrum compute_welch_spectrum(const AccelerometerRecording& recording);

}
