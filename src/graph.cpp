// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#include "graph.hpp"

#include <algorithm>
#include <cctype>
#include <span>
#include <stdexcept>
#include <vector>

#include <cplotplot/cplotplot.hpp>
#include <fmt/format.h>

namespace shaketune {
namespace {

namespace cp = cplotplot;

std::string upper(std::string_view text) {
    std::string out(text);
    std::ranges::transform(out, out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

double percentile(std::vector<double> values, double share) {
    const auto at = static_cast<std::ptrdiff_t>(share * static_cast<double>(values.size() - 1));
    std::ranges::nth_element(values, values.begin() + at);
    return values[static_cast<std::size_t>(at)];
}

void draw_psd(cp::Axes& axes, const ShaperReport& report) {
    const auto& [spectrum, resonance, peaks, options, recommendation] = report;
    const auto& best = recommendation.shapers[recommendation.best];
    const double top = std::ranges::max(spectrum.sum);
    axes.axhspan(0.0, 0.05 * top, {.color = cp::rgb(0x2CA02C), .opacity = 0.18});
    axes.axhspan(0.05 * top, 0.12 * top, {.color = cp::rgb(0xFF9F1C), .opacity = 0.18});
    axes.plot(spectrum.frequency, spectrum.axis[0], {.label = "X", .line_width_pt = 1.0});
    axes.plot(spectrum.frequency, spectrum.axis[1], {.label = "Y", .line_width_pt = 1.0});
    axes.plot(spectrum.frequency, spectrum.axis[2], {.label = "Z", .line_width_pt = 1.0});
    axes.plot(spectrum.frequency, spectrum.sum, {.label = "X+Y+Z", .line_width_pt = 1.8});
    std::vector<double> shaped(spectrum.sum);
    for (std::size_t i = 0; i < shaped.size(); ++i) shaped[i] *= best.response[i];
    axes.plot(spectrum.frequency, shaped, {.label = fmt::format("with {}", upper(best.name)), .line_width_pt = 1.8});
    std::vector<double> x, y;
    for (const auto i : peaks) {
        x.push_back(spectrum.frequency[i]);
        y.push_back(spectrum.sum[i]);
    }
    if (!x.empty()) axes.scatter(x, y, {.label = "Peaks", .marker = cp::Marker::Cross, .marker_size_pt = 7.0});
    axes.set_title(fmt::format("Frequency profile (ω₀ = {:.1f} Hz, ζ = {:.3f})", resonance.frequency,
                               options.damping_ratio));
    axes.set_ylabel("Power spectral density");
    axes.set_ylim(0.0, 1.08 * top);
    axes.legend();
}

void draw_responses(cp::Axes& axes, const ShaperReport& report) {
    std::vector<double> percent;
    for (const auto& shaper : report.recommendation.shapers) {
        percent.clear();
        for (const double v : shaper.response) percent.push_back(100.0 * v);
        const bool best = &shaper == &report.recommendation.shapers[report.recommendation.best];
        axes.plot(report.spectrum.frequency, percent,
                  {.label = upper(shaper.name), .line_width_pt = best ? 2.2 : 1.2,
                   .dash = best ? cp::Dash::solid() : cp::Dash::dashed()});
    }
    axes.set_title("Vibrations left by each shaper");
    axes.set_ylabel("Remaining (%)");
    axes.set_ylim(0.0, 125.0);  // room for the legend
    axes.set_yticks({0.0, 25.0, 50.0, 75.0, 100.0});
    axes.legend({.loc = cp::Loc::UpperCenter, .columns = 5});
}

void draw_spectrogram(cp::Axes& axes, const ShaperReport& report) {
    const auto& spectrum = report.spectrum;
    axes.pcolormesh(spectrum.frequency, spectrum.spectrogram.time, spectrum.spectrogram.power,
                    {.cmap = cp::Colormap::Inferno,
                     .scale = {.vmin = percentile(spectrum.spectrogram.power, 0.05), .scaling = cp::Scaling::Log}});
    for (std::size_t i = 0; i < report.peaks.size(); ++i)
        axes.axvline(spectrum.frequency[report.peaks[i]],
                     {.color = cp::rgb(0x00E5FF), .line_width_pt = 0.8, .dash = cp::Dash::dotted(),
                      .text = fmt::format("{:.1f} Hz", spectrum.frequency[report.peaks[i]])});
    axes.set_title("Spectrogram");
    axes.set_xlabel("Frequency (Hz)");
    axes.set_ylabel("Time (s)");
}

std::vector<cp::Readout> results(const ShaperReport& report) {
    const auto& [shapers, best, performance] = report.recommendation;
    std::vector<cp::Readout> out;
    const auto pick = [&](std::string name, const ShaperFit& s) {
        out.push_back({std::move(name), fmt::format("{} @ {:.1f} Hz", upper(s.name), s.frequency)});
    };
    if (performance) {
        pick("For performance", shapers[*performance]);
        pick("For low vibrations", shapers[best]);
    } else {
        pick("Best shaper", shapers[best]);
    }
    for (const auto& s : shapers)
        out.push_back({fmt::format("{}: {:.1f} % vibrations, smoothing {:.3f}", upper(s.name),
                                   100.0 * s.vibrations, s.smoothing),
                       fmt::format("{:.1f} Hz, {:.0f} mm/s²", s.frequency, s.max_accel)});
    return out;
}

}  // namespace

void save_graph(const std::filesystem::path& file, const ShaperReport& report, const GraphOptions& options) {
    cp::Figure figure({.width_mm = 270.0, .height_mm = 230.0,
                       .theme = options.light ? cp::themes::light() : cp::themes::dark()});
    figure.gridspec(3, 2, {.width_ratios = {2.6, 1.0}, .height_ratios = {3.0, 1.6, 2.4}});
    auto& spectrogram = figure.subplot({.row = 2});
    auto& psd = figure.subplot({.row = 0}, {.share_x = &spectrogram});
    auto& responses = figure.subplot({.row = 1}, {.share_x = &spectrogram});
    draw_psd(psd, report);
    draw_responses(responses, report);
    draw_spectrogram(spectrogram, report);
    figure.readout({.row = 0, .column = 1, .row_span = 2}, results(report));
    figure.suptitle(options.title);
    if (const auto saved = figure.save(file, {.dpi = 200.0}); !saved)
        throw std::runtime_error(fmt::format("cannot draw {}: {}", file.string(), saved.error().message));
}

}  // namespace shaketune
