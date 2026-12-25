// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)
// Ported from Shake&Tune, Copyright (C) 2024 Félix Boisselier <felix@fboisselier.fr>

#include "peaks.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <numeric>

namespace shaketune {

Resonance find_resonance(std::span<const double> psd, std::span<const double> frequency) {
    const auto top = static_cast<std::size_t>(std::ranges::max_element(psd) - psd.begin());
    const double half = psd[top] / std::numbers::sqrt2;
    Resonance result{frequency[top], std::nullopt};

    std::size_t below = top;
    while (below > 0 && psd[below] > half) --below;
    std::size_t above = top;
    while (above + 1 < psd.size() && psd[above] > half) ++above;
    if (psd[below] > half || psd[above] > half || below == above) return result;

    const auto crossing = [&](std::size_t i) {
        return frequency[i] + (half - psd[i]) * (frequency[i + 1] - frequency[i]) / (psd[i + 1] - psd[i]);
    };
    const double width = (crossing(above - 1) - crossing(below)) / result.frequency;
    const double w2 = width * width;
    const double inner = 1.0 / (4.0 + 4.0 * w2 - w2 * w2);
    if (inner < 0.0) return result;
    const double squared = 0.5 - std::sqrt(inner);
    if (squared >= 0.0) result.damping_ratio = std::sqrt(squared);
    return result;
}

std::vector<std::size_t> detect_peaks(std::span<const double> data, double threshold, std::size_t window,
                                      std::size_t vicinity) {
    if (data.size() < window) return {};
    const auto mean = [&](std::size_t first) {
        const auto part = data.subspan(first, window);
        return std::accumulate(part.begin(), part.end(), 0.0) / static_cast<double>(window);
    };
    std::vector<double> smooth(window / 2, mean(0));
    for (std::size_t i = 0; i + window <= data.size(); ++i) smooth.push_back(mean(i));

    std::vector<std::size_t> peaks;
    for (std::size_t i = 1; i + 1 < smooth.size(); ++i) {
        if (!(smooth[i - 1] < smooth[i] && smooth[i] > smooth[i + 1] && smooth[i] > threshold)) continue;
        // Back to the unsmoothed curve
        const std::size_t first = i > vicinity ? i - vicinity : 0;
        const auto near = data.subspan(first, std::min(data.size(), i + vicinity + 1) - first);
        peaks.push_back(first + static_cast<std::size_t>(std::ranges::max_element(near) - near.begin()));
    }
    return peaks;
}

}  // namespace shaketune
