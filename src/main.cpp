// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#include <algorithm>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>

#include <CLI/CLI.hpp>
#include <fmt/format.h>

#include "graph.hpp"
#include "json.hpp"

namespace {

struct Arguments {
    std::filesystem::path input, json, graph;
    std::string theme = "dark";
    double scv = 5.0;
    double max_frequency = 200.0;
    std::optional<double> max_smoothing;
};

void run(const Arguments& args) {
    using namespace shaketune;
    ShaperReport report;
    report.spectrum = compute_spectrum(load_csv(args.input));
    report.spectrum.normalize_to_frequencies();
    report.resonance = find_resonance(report.spectrum.sum, report.spectrum.frequency);
    report.options = {report.resonance.damping_ratio.value_or(kDefaultDampingRatio), args.scv,
                      args.max_smoothing, args.max_frequency};
    report.recommendation = recommend_shaper(report.spectrum, report.options);

    const auto bins = report.spectrum.frequency.size();
    report.spectrum.truncate(args.max_frequency);
    if (report.spectrum.frequency.size() < bins)
        for (auto& shaper : report.recommendation.shapers) shaper.response.resize(report.spectrum.frequency.size());
    const auto& psd = report.spectrum.sum;
    report.peaks = detect_peaks(psd, 0.05 * *std::max_element(psd.begin(), psd.end()));

    std::cout << fmt::format("Main resonance {:.1f} Hz, damping ratio {:.3f}{}\n", report.resonance.frequency,
                             report.options.damping_ratio,
                             report.resonance.damping_ratio ? "" : " (default, not measurable)");
    const auto& shapers = report.recommendation.shapers;
    for (const auto& s : shapers)
        std::cout << fmt::format("{:<9} {:6.1f} Hz  vibrations {:5.1f} %  smoothing {:.3f}  max_accel {:.0f}\n",
                                 s.name, s.frequency, s.vibrations * 100.0, s.smoothing, s.max_accel);
    const auto& best = shapers[report.recommendation.best];
    if (const auto fast = report.recommendation.performance) {
        std::cout << fmt::format("For performance: {} @ {:.1f} Hz\n", shapers[*fast].name, shapers[*fast].frequency);
        std::cout << fmt::format("For low vibrations: {} @ {:.1f} Hz\n", best.name, best.frequency);
    } else {
        std::cout << fmt::format("Best shaper: {} @ {:.1f} Hz\n", best.name, best.frequency);
    }

    if (!args.json.empty()) {
        std::ofstream out(args.json, std::ios::binary);
        write_json(out, report);
        out.close();
        if (!out) throw std::runtime_error(fmt::format("cannot write {}", args.json.string()));
    }
    if (!args.graph.empty())
        save_graph(args.graph, report,
                   {fmt::format("Input shaper calibration: {}", args.input.stem().string()), args.theme == "light"});
}

}  // namespace

int main(int argc, char** argv) {
    CLI::App app{"Shake&Tune: 3D printer analysis tools"};
    app.require_subcommand(1);
    Arguments args;
    auto& shaper = *app.add_subcommand("shaper", "Find the best input shaper for a resonance test");
    shaper.add_option("recording", args.input, "Klipper raw_data CSV file")->required()->check(CLI::ExistingFile);
    shaper.add_option("--scv", args.scv, "Square corner velocity [mm/s]")->check(CLI::PositiveNumber)->capture_default_str();
    shaper.add_option("--max-smoothing", args.max_smoothing, "Largest smoothing allowed")->check(CLI::PositiveNumber);
    shaper.add_option("--max-freq", args.max_frequency, "Highest frequency shown [Hz]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    shaper.add_option("--graph", args.graph, "Graph to write: .png, .svg or .pdf");
    shaper.add_option("--theme", args.theme, "Look of the graph")
        ->check(CLI::IsMember({"dark", "light"}))
        ->capture_default_str();
    shaper.add_option("--json", args.json, "Results to write as JSON");
    CLI11_PARSE(app, argc, argv);

    try {
        run(args);
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return 1;
    }
}
