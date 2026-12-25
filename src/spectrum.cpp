// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)
// Ported from Klipper (klippy/extras/shaper_calibrate.py, shaper_defs.py),
// Copyright (C) 2020-2026 Dmitry Butyugin <dmbutyugin@google.com>

#include "spectrum.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <complex>
#include <numeric>
#include <span>
#include <stdexcept>

#include <pocketfft_hdronly.h>

namespace shaketune {
namespace {

constexpr double kWindowSeconds = 0.5;
constexpr double kKaiserBeta = 6.0;
constexpr double kMinFrequency = 5.0;

std::vector<double> kaiser_window(std::size_t size) {
    std::vector<double> window(size);
    for (std::size_t i = 0; i < size; ++i) {
        const double r = 2.0 * static_cast<double>(i) / static_cast<double>(size - 1) - 1.0;
        window[i] = std::cyl_bessel_i(0.0, kKaiserBeta * std::sqrt(std::max(0.0, 1.0 - r * r))) /
                    std::cyl_bessel_i(0.0, kKaiserBeta);
    }
    return window;
}

}  // namespace

Spectrum compute_spectrum(const Capture& capture) {
    const std::size_t count = capture.time.size();
    if (count < 2 || !(capture.time.back() > capture.time.front()))
        throw std::runtime_error("the recording has no usable samples");
    const double rate = static_cast<double>(count) / (capture.time.back() - capture.time.front());
    const double wanted = rate * kWindowSeconds - 1.0;
    if (wanted < 1.0) throw std::runtime_error("the sampling rate is too low");
    const std::size_t size = std::size_t{1} << std::bit_width(static_cast<std::size_t>(wanted));
    if (count <= size) throw std::runtime_error("the recording is too short");

    const std::size_t step = size / 2;
    const std::size_t segments = (count - step) / step;
    const std::size_t bins = size / 2 + 1;
    const auto window = kaiser_window(size);
    const double scale =
        1.0 / (rate * std::inner_product(window.begin(), window.end(), window.begin(), 0.0));

    Spectrum out;
    out.frequency.resize(bins);
    for (std::size_t i = 0; i < bins; ++i)
        out.frequency[i] = static_cast<double>(i) * rate / static_cast<double>(size);
    out.sum.assign(bins, 0.0);
    out.spectrogram.power.assign(segments * bins, 0.0);
    for (std::size_t s = 0; s < segments; ++s)
        out.spectrogram.time.push_back((static_cast<double>(s * step) + static_cast<double>(step)) / rate);

    std::vector<double> buffer(size);
    std::vector<std::complex<double>> transformed(bins);
    for (std::size_t a = 0; a < 3; ++a) {
        auto& psd = out.axis[a];
        psd.assign(bins, 0.0);
        for (std::size_t s = 0; s < segments; ++s) {
            const auto segment = std::span(capture.accel[a]).subspan(s * step, size);
            const double mean = std::reduce(segment.begin(), segment.end()) / static_cast<double>(size);
            for (std::size_t i = 0; i < size; ++i) buffer[i] = window[i] * (segment[i] - mean);
            pocketfft::r2c({size}, {sizeof(double)}, {sizeof(std::complex<double>)}, 0, pocketfft::FORWARD,
                           buffer.data(), transformed.data(), 1.0);
            for (std::size_t i = 0; i < bins; ++i) {
                const double one_sided = i == 0 || i == bins - 1 ? 1.0 : 2.0;
                const double re = transformed[i].real();
                const double im = transformed[i].imag();
                const double power = (re * re + im * im) * scale * one_sided;
                out.spectrogram.power[s * bins + i] += power;
                psd[i] += power / static_cast<double>(segments);
            }
        }
        for (std::size_t i = 0; i < bins; ++i) out.sum[i] += psd[i];
    }
    return out;
}

void Spectrum::normalize_to_frequencies() {
    const auto normalize = [this](std::vector<double>& psd) {
        for (std::size_t i = 0; i < psd.size(); ++i) {
            const double f = frequency[i] + 0.1;
            psd[i] /= f;
            if (frequency[i] < 2.0 * kMinFrequency)
                psd[i] *= std::exp(1.0 - std::pow(2.0 * kMinFrequency / f, 2));
        }
    };
    normalize(sum);
    for (auto& psd : axis) normalize(psd);
}

void Spectrum::truncate(double max_frequency) {
    const auto old_bins = frequency.size();
    const auto bins = static_cast<std::size_t>(
        std::upper_bound(frequency.begin(), frequency.end(), max_frequency) - frequency.begin());
    frequency.resize(bins);
    sum.resize(bins);
    for (auto& psd : axis) psd.resize(bins);
    auto& power = spectrogram.power;
    for (std::size_t s = 0; s < spectrogram.time.size(); ++s)
        std::copy_n(power.begin() + static_cast<std::ptrdiff_t>(s * old_bins), bins,
                    power.begin() + static_cast<std::ptrdiff_t>(s * bins));
    power.resize(spectrogram.time.size() * bins);
}

}  // namespace shaketune
