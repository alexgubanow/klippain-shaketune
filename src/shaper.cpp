// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)
// Ported from Klipper (klippy/extras/shaper_calibrate.py, shaper_defs.py),
// Copyright (C) 2020-2026 Dmitry Butyugin <dmbutyugin@google.com>

#include "shaper.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <span>
#include <stdexcept>

namespace shaketune {
namespace {

using std::numbers::pi;
using std::numbers::sqrt2;

constexpr double kVibrationReduction = 20.0;
constexpr double kMaxShaperFrequency = 150.0;
constexpr double kFrequencyStep = 0.2;
constexpr double kTargetSmoothing = 0.12;
constexpr double kPerformanceVibrations = 0.05;
constexpr std::array kTestDampingRatios{0.075, 0.1, 0.15};

/// Up to five impulses: amplitudes and times.
struct Shaper {
    std::size_t size = 0;
    std::array<double, 5> a{};
    std::array<double, 5> t{};
    double total() const {
        double sum = 0.0;
        for (std::size_t i = 0; i < size; ++i) sum += a[i];
        return sum;
    }
};

Shaper zv(double frequency, double damping) {
    const double df = std::sqrt(1.0 - damping * damping);
    return {2, {1.0, std::exp(-damping * pi / df)}, {0.0, 0.5 / (frequency * df)}};
}

/// Klipper's default mzv: n = 3, t = 0.75, for which its equations have this closed solution.
Shaper mzv(double frequency, double damping) {
    const double df = std::sqrt(1.0 - damping * damping);
    const double k = std::exp(-0.75 * damping * pi / df);
    const double period = 1.0 / (frequency * df);
    const double outer = 1.0 - 1.0 / sqrt2;
    const double inner = sqrt2 - 1.0;
    const double sum = 2.0 * outer + inner;
    return {3, {outer / sum, inner / sum * k, outer / sum * k * k}, {0.0, 0.375 * period, 0.75 * period}};
}

Shaper ei(double frequency, double d) {
    constexpr double v = 1.0 / kVibrationReduction;
    const double period = 1.0 / (frequency * std::sqrt(1.0 - d * d));
    const double a1 = (0.24968 + 0.24961 * v) + ((0.80008 + 1.23328 * v) + (0.49599 + 3.17316 * v) * d) * d;
    const double a3 = (0.25149 + 0.21474 * v) + ((-0.83249 + 1.41498 * v) + (0.85181 - 4.90094 * v) * d) * d;
    const double t2 = 0.4999 + (((0.46159 + 8.57843 * v) * v) +
                                (((4.26169 - 108.644 * v) * v) + ((1.75601 + 336.989 * v) * v) * d) * d) * d;
    return {3, {a1, 1.0 - a1 - a3, a3}, {0.0, t2 * period, period}};
}

using Cubic = std::array<double, 4>;
struct Impulse { Cubic t, a; };

Shaper expand(double frequency, double d, std::span<const Impulse> impulses) {
    const auto at = [d](const Cubic& c) { return ((c[3] * d + c[2]) * d + c[1]) * d + c[0]; };
    Shaper shaper{impulses.size(), {}, {}};
    for (std::size_t i = 0; i < impulses.size(); ++i) {
        shaper.t[i] = at(impulses[i].t) / frequency;
        shaper.a[i] = at(impulses[i].a);
    }
    return shaper;
}

Shaper two_hump_ei(double frequency, double damping) {
    static constexpr std::array<Impulse, 4> impulses{{
        {{0.0, 0.0, 0.0, 0.0}, {0.16054, 0.76699, 2.26560, -1.22750}},
        {{0.49890, 0.16270, -0.54262, 6.16180}, {0.33911, 0.45081, -2.58080, 1.73650}},
        {{0.99748, 0.18382, -1.58270, 8.17120}, {0.34089, -0.61533, -0.68765, 0.42261}},
        {{1.49920, -0.09297, -0.28338, 1.85710}, {0.15997, -0.60246, 1.00280, -0.93145}},
    }};
    return expand(frequency, damping, impulses);
}

Shaper three_hump_ei(double frequency, double damping) {
    static constexpr std::array<Impulse, 5> impulses{{
        {{0.0, 0.0, 0.0, 0.0}, {0.11275, 0.76632, 3.29160, -1.44380}},
        {{0.49974, 0.23834, 0.44559, 12.4720}, {0.23698, 0.61164, -2.57850, 4.85220}},
        {{0.99849, 0.29808, -2.36460, 23.3990}, {0.30008, -0.19062, -2.14560, 0.13744}},
        {{1.49870, 0.10306, -2.01390, 17.0320}, {0.23775, -0.73297, 0.46885, -2.08650}},
        {{1.99960, -0.28231, 0.61536, 5.40450}, {0.11244, -0.45439, 0.96382, -1.46000}},
    }};
    return expand(frequency, damping, impulses);
}

struct Definition {
    std::string_view name;
    double min_frequency;
    Shaper (*make)(double frequency, double damping);
};
constexpr std::array<Definition, 5> kDefinitions{{{"zv", 21.0, zv},
                                                  {"mzv", 23.0, mzv},
                                                  {"ei", 29.0, ei},
                                                  {"2hump_ei", 39.0, two_hump_ei},
                                                  {"3hump_ei", 48.0, three_hump_ei}}};

double smoothing(const Shaper& s, double accel, double scv) {
    const double total = s.total();
    const double half_accel = accel * 0.5;
    double shift = 0.0;
    for (std::size_t i = 0; i < s.size; ++i) shift += s.a[i] * s.t[i];
    shift /= total;
    double offset_90 = 0.0;
    double offset_180 = 0.0;
    for (std::size_t i = 0; i < s.size; ++i) {
        const double dt = s.t[i] - shift;
        if (dt >= 0.0) offset_90 += s.a[i] * (scv + half_accel * dt) * dt;
        offset_180 += s.a[i] * half_accel * dt * dt;
    }
    return std::max(offset_90 * sqrt2, offset_180) / total;
}

double max_accel(const Shaper& s, double scv) {
    const auto fits = [&](double accel) { return smoothing(s, accel, scv) <= kTargetSmoothing; };
    if (!fits(1e-9)) return 0.0;
    double left = 1.0;
    double right = 1.0;
    while (!fits(left)) {
        right = left;
        left *= 0.5;
    }
    if (left == right)
        while (fits(right)) right *= 2.0;
    while (right - left > 1e-8) {
        const double middle = (left + right) * 0.5;
        (fits(middle) ? left : right) = middle;
    }
    return left;
}

/// Share of a vibration at this frequency that the shaper lets through.
double response(const Shaper& s, double total, double damping, double frequency) {
    const double omega = 2.0 * pi * frequency;
    const double omega_d = omega * std::sqrt(1.0 - damping * damping);
    double sine = 0.0;
    double cosine = 0.0;
    for (std::size_t i = 0; i < s.size; ++i) {
        const double w = s.a[i] * std::exp(-damping * omega * (s.t[s.size - 1] - s.t[i]));
        sine += w * std::sin(omega_d * s.t[i]);
        cosine += w * std::cos(omega_d * s.t[i]);
    }
    return std::sqrt(sine * sine + cosine * cosine) / total;
}

/// The bins that count: the shaper cannot reduce what is already below the threshold.
struct Signal {
    std::vector<double> frequency, power;
    double threshold = 0.0;
    double all = 0.0;
};

Signal significant_part(const Spectrum& spectrum, double max_frequency) {
    Signal out;
    const auto bins = static_cast<std::size_t>(
        std::ranges::upper_bound(spectrum.frequency, max_frequency) - spectrum.frequency.begin());
    const auto psd = std::span(spectrum.sum).first(bins);
    if (psd.empty()) throw std::runtime_error("the spectrum is empty");
    out.threshold = std::ranges::max(psd) / kVibrationReduction;
    for (std::size_t i = 0; i < bins; ++i) {
        if (!(psd[i] > out.threshold)) continue;
        out.frequency.push_back(spectrum.frequency[i]);
        out.power.push_back(psd[i]);
        out.all += psd[i] - out.threshold;
    }
    if (!(out.all > 0.0)) throw std::runtime_error("the recording has no vibrations to analyse");
    return out;
}

double remaining_vibrations(const Shaper& s, const Signal& signal) {
    // The exact damping ratio of the printer is unknown: take the worst of the tested ones
    const double total = s.total();
    double worst = 0.0;
    for (const double damping : kTestDampingRatios) {
        double remaining = 0.0;
        for (std::size_t i = 0; i < signal.power.size(); ++i)
            remaining += std::max(
                response(s, total, damping, signal.frequency[i]) * signal.power[i] - signal.threshold, 0.0);
        worst = std::max(worst, remaining / signal.all);
    }
    return worst;
}

/// All the tested frequencies from high to low; the selected one is returned.
ShaperFit fit(const Definition& definition, const Signal& signal, const FitOptions& options,
              std::vector<ShaperFit>& tested) {
    const auto steps =
        static_cast<std::size_t>(std::ceil((kMaxShaperFrequency - definition.min_frequency) / kFrequencyStep));
    std::size_t best = 0;
    for (std::size_t i = steps; i-- > 0;) {
        const double frequency = definition.min_frequency + static_cast<double>(i) * kFrequencyStep;
        const Shaper shaper = definition.make(frequency, options.damping_ratio);
        const double smooth = smoothing(shaper, 5000.0, options.square_corner_velocity);
        if (options.max_smoothing && smooth > *options.max_smoothing && !tested.empty()) return tested[best];
        const double vibrations = remaining_vibrations(shaper, signal);
        // Klipper's empirical score: low vibrations, but not at any cost in smoothing
        const double score = smooth * (std::pow(vibrations, 1.5) + vibrations * 0.2 + 0.01);
        tested.push_back({definition.name, frequency, vibrations, smooth, score,
                          max_accel(shaper, options.square_corner_velocity), {}});
        if (vibrations < tested[best].vibrations) best = tested.size() - 1;
    }
    std::size_t selected = best;
    for (std::size_t i = tested.size(); i-- > 0;)
        if (tested[i].vibrations < tested[best].vibrations * 1.1 + 0.0005 && tested[i].score < tested[selected].score)
            selected = i;
    return tested[selected];
}

bool improves(const ShaperFit& candidate, const ShaperFit& current) {
    return candidate.score * 1.2 < current.score ||
           (candidate.score * 1.05 < current.score && candidate.smoothing * 1.1 < current.smoothing);
}

}  // namespace

Recommendation recommend_shaper(const Spectrum& spectrum, const FitOptions& options) {
    const Signal signal = significant_part(spectrum, std::max(options.max_frequency, kMaxShaperFrequency));
    Recommendation out;
    for (std::size_t d = 0; d < kDefinitions.size(); ++d) {
        std::vector<ShaperFit> tested;
        ShaperFit shaper = fit(kDefinitions[d], signal, options, tested);
        if (d == 0 || improves(shaper, out.shapers[out.best])) out.best = d;
        // Klipper compares every tested frequency with the best shaper so far, and moves to it
        const ShaperFit* best = out.best == d ? &shaper : &out.shapers[out.best];
        double vibrations = best->vibrations;
        double smooth = best->smoothing;
        for (std::size_t i = tested.size(); i-- > 0;) {
            if (tested[i].vibrations < vibrations && tested[i].smoothing < smooth) {
                shaper = tested[i];
                vibrations = shaper.vibrations;
                smooth = shaper.smoothing;
                out.best = d;
            }
        }
        out.shapers.push_back(std::move(shaper));
    }
    if (out.best == 0) {
        for (std::size_t i = 1; i < out.shapers.size(); ++i) {
            if (out.shapers[i].vibrations * 1.1 < out.shapers[0].vibrations) {
                out.best = i;
                break;
            }
        }
    }

    double fastest = 0.0;
    std::optional<std::size_t> performance;
    for (std::size_t i = 0; i < out.shapers.size(); ++i) {
        if (out.shapers[i].max_accel > fastest && out.shapers[i].vibrations < kPerformanceVibrations) {
            fastest = out.shapers[i].max_accel;
            performance = i;
        }
    }
    if (performance && *performance != out.best && fastest >= out.shapers[out.best].max_accel)
        out.performance = performance;

    for (std::size_t d = 0; d < kDefinitions.size(); ++d) {
        ShaperFit& fitted = out.shapers[d];
        const Shaper shaper = kDefinitions[d].make(fitted.frequency, options.damping_ratio);
        const double total = shaper.total();
        for (const double frequency : spectrum.frequency) {
            double worst = 0.0;
            for (const double damping : kTestDampingRatios)
                worst = std::max(worst, response(shaper, total, damping, frequency));
            fitted.response.push_back(worst);
        }
    }
    return out;
}

}  // namespace shaketune
