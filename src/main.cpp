#include <fmt/chrono.h>
#include <fmt/format.h>

#include <CLI/CLI.hpp>
#include <chrono>
#include <cstdlib>
#include <ctime>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "klipper_client.hpp"
#include "recording.hpp"
#include "resonance_test.hpp"
#include "shaper_graph.hpp"
#include "shaper_report.hpp"

namespace {

struct SharedArguments {
    std::optional<double> square_corner_velocity;
    std::optional<double> max_smoothing;
    double max_frequency_hz = 200.0;
    shaketune::GraphTheme theme = shaketune::GraphTheme::Dark;
};

struct AnalyzeArguments {
    SharedArguments shared;
    std::filesystem::path recording_file;
    std::filesystem::path graph_file;
    std::filesystem::path json_file;
};

struct MeasureArguments {
    SharedArguments shared;
    std::string axes = "xy";
    std::filesystem::path klipper_socket;
    std::filesystem::path output_directory;
    bool keep_recordings = false;
    shaketune::ResonanceTestSettings test;
};

std::filesystem::path printer_data_directory() {
    const char* const home = std::getenv("HOME");
    return std::filesystem::path(home ? home : ".") / "printer_data";
}

std::string local_timestamp() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
    ::localtime_r(&now, &local);
    return fmt::format("{:%Y%m%d_%H%M%S}", local);
}

shaketune::ShaperReport analyze_file(const std::filesystem::path& recording_file,
                                     const SharedArguments& arguments,
                                     double default_square_corner_velocity) {
    const shaketune::ShaperAnalysisSettings settings{
        .square_corner_velocity =
            arguments.square_corner_velocity.value_or(default_square_corner_velocity),
        .max_smoothing = arguments.max_smoothing,
        .max_frequency_hz = arguments.max_frequency_hz};
    return shaketune::analyze_shaper(shaketune::load_klipper_csv(recording_file), settings);
}

void analyze(const AnalyzeArguments& arguments) {
    constexpr double kKlipperDefaultSquareCornerVelocity = 5.0;
    const shaketune::ShaperReport report = analyze_file(arguments.recording_file, arguments.shared,
                                                        kKlipperDefaultSquareCornerVelocity);
    std::cout << shaketune::describe(report);
    if (!arguments.json_file.empty()) {
        shaketune::save_json(arguments.json_file, report);
    }
    if (!arguments.graph_file.empty()) {
        shaketune::save_shaper_graph(
            arguments.graph_file, report,
            fmt::format("Input shaper calibration: {}", arguments.recording_file.stem().string()),
            arguments.shared.theme);
    }
}

void measure(const MeasureArguments& arguments) {
    shaketune::KlipperClient klipper(arguments.klipper_socket);
    shaketune::require_printer_ready(klipper);
    const shaketune::ToolheadState toolhead = shaketune::query_toolhead(klipper);
    if (toolhead.homed_axes != "xyz") {
        throw std::runtime_error("home the printer first");
    }
    std::filesystem::create_directories(arguments.output_directory);

    for (const char axis_letter : arguments.axes) {
        const std::string timestamp = local_timestamp();
        shaketune::ResonanceTestSettings test = arguments.test;
        test.axis = axis_letter;
        test.recording_name = fmt::format("shaketune_{}", timestamp);
        const std::filesystem::path recording_file = shaketune::run_resonance_test(
            klipper, test, [](std::string_view line) { std::cout << line << std::endl; });

        const shaketune::ShaperReport report =
            analyze_file(recording_file, arguments.shared, toolhead.square_corner_velocity);
        const std::filesystem::path graph_file =
            arguments.output_directory /
            fmt::format("inputshaper_{}_axis_{}.png", timestamp, axis_letter);
        shaketune::save_shaper_graph(
            graph_file, report,
            fmt::format("Input shaper calibration: axis {}, {}", axis_letter, timestamp),
            arguments.shared.theme);
        if (!arguments.keep_recordings) {
            std::filesystem::remove(recording_file);
        }
        std::cout << shaketune::describe(report) << graph_file.string() << std::endl;
    }
}

void add_shared_options(CLI::App& command, SharedArguments& arguments) {
    const std::map<std::string, shaketune::GraphTheme> themes{
        {"dark", shaketune::GraphTheme::Dark}, {"light", shaketune::GraphTheme::Light}};
    command.add_option("--scv", arguments.square_corner_velocity, "Square corner velocity [mm/s]")
        ->check(CLI::PositiveNumber);
    command.add_option("--max-smoothing", arguments.max_smoothing, "Largest smoothing allowed")
        ->check(CLI::PositiveNumber);
    command.add_option("--max-freq", arguments.max_frequency_hz, "Highest frequency shown [Hz]")
        ->check(CLI::PositiveNumber)
        ->capture_default_str();
    command.add_option("--theme", arguments.theme, "Look of the graph: dark or light")
        ->transform(CLI::CheckedTransformer(themes));
}

void add_analyze_command(CLI::App& app, AnalyzeArguments& arguments) {
    CLI::App& command = *app.add_subcommand("shaper", "Find the best input shaper in a recording");
    command.add_option("recording", arguments.recording_file, "Klipper raw_data CSV file")
        ->required()
        ->check(CLI::ExistingFile);
    command.add_option("--graph", arguments.graph_file, "Graph to write: .png, .svg or .pdf");
    command.add_option("--json", arguments.json_file, "Results to write as JSON");
    add_shared_options(command, arguments.shared);
    command.callback([&arguments] { analyze(arguments); });
}

void add_measure_command(CLI::App& app, MeasureArguments& arguments) {
    arguments.klipper_socket = printer_data_directory() / "comms" / "klippy.sock";
    arguments.output_directory =
        printer_data_directory() / "config" / "ShakeTune_results" / "input_shaper";
    CLI::App& command =
        *app.add_subcommand("measure-shaper", "Shake the printer and find the best input shapers");
    command.add_option("--axis", arguments.axes, "x, y or xy")
        ->check(CLI::IsMember({"x", "y", "xy"}))
        ->capture_default_str();
    command.add_option("--socket", arguments.klipper_socket, "API socket of Klipper")
        ->capture_default_str();
    command.add_option("--output-dir", arguments.output_directory, "Folder for the graphs")
        ->capture_default_str();
    command.add_flag("--keep-recordings", arguments.keep_recordings, "Keep the raw CSV files");
    command
        .add_option("--freq-start", arguments.test.start_frequency_hz,
                    "First frequency tested [Hz]")
        ->check(CLI::PositiveNumber);
    command.add_option("--freq-end", arguments.test.end_frequency_hz, "Last frequency tested [Hz]")
        ->check(CLI::PositiveNumber);
    command.add_option("--hz-per-sec", arguments.test.hertz_per_second, "Speed of the sweep")
        ->check(CLI::PositiveNumber);
    command
        .add_option("--accel-per-hz", arguments.test.acceleration_per_hertz, "Strength of the test")
        ->check(CLI::PositiveNumber);
    add_shared_options(command, arguments.shared);
    command.callback([&arguments] { measure(arguments); });
}

}

int main(int argc, char** argv) {
    CLI::App app{"Shake&Tune: 3D printer analysis tools"};
    app.require_subcommand(1);
    AnalyzeArguments analyze_arguments;
    MeasureArguments measure_arguments;
    add_analyze_command(app, analyze_arguments);
    add_measure_command(app, measure_arguments);
    try {
        app.parse(argc, argv);
        return EXIT_SUCCESS;
    } catch (const CLI::ParseError& error) {
        return app.exit(error);
    } catch (const std::exception& error) {
        std::cerr << "error: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
