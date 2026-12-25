#include "resonance_test.hpp"

#include <fmt/format.h>

#include <chrono>
#include <stdexcept>

#include "finished_file_watcher.hpp"

namespace shaketune {
namespace {

constexpr const char* kKlipperRecordingDirectory = "/tmp";
constexpr std::string_view kRecordingAnnouncementStart = "Writing raw accelerometer data to ";
constexpr std::string_view kRecordingAnnouncementEnd = " file";
constexpr std::chrono::minutes kRecordingWriteLimit{5};

std::string test_command(const ResonanceTestSettings& settings) {
    std::string command = fmt::format("TEST_RESONANCES AXIS={} OUTPUT=raw_data NAME={}",
                                      settings.axis, settings.recording_name);
    if (settings.start_frequency_hz) {
        command += fmt::format(" FREQ_START={}", *settings.start_frequency_hz);
    }
    if (settings.end_frequency_hz) {
        command += fmt::format(" FREQ_END={}", *settings.end_frequency_hz);
    }
    if (settings.hertz_per_second) {
        command += fmt::format(" HZ_PER_SEC={}", *settings.hertz_per_second);
    }
    if (settings.acceleration_per_hertz) {
        command += fmt::format(" ACCEL_PER_HZ={}", *settings.acceleration_per_hertz);
    }
    return command;
}

std::optional<std::filesystem::path> announced_recording(std::string_view console_line) {
    const std::size_t announcement = console_line.find(kRecordingAnnouncementStart);
    if (announcement == std::string_view::npos) {
        return std::nullopt;
    }
    const std::string_view rest =
        console_line.substr(announcement + kRecordingAnnouncementStart.size());
    return std::filesystem::path(rest.substr(0, rest.rfind(kRecordingAnnouncementEnd)));
}

}

void require_printer_ready(KlipperClient& klipper) {
    const nlohmann::json info =
        klipper.request("info", {{"client_info", {{"program", "shaketune"}}}});
    if (info.at("state") != "ready") {
        throw std::runtime_error(fmt::format("the printer is not ready: {}",
                                             info.at("state_message").get<std::string>()));
    }
}

ToolheadState query_toolhead(KlipperClient& klipper) {
    const nlohmann::json response = klipper.request(
        "objects/query", {{"objects", {{"toolhead", {"homed_axes", "square_corner_velocity"}}}}});
    const nlohmann::json& toolhead = response.at("status").at("toolhead");
    return {.homed_axes = toolhead.at("homed_axes").get<std::string>(),
            .square_corner_velocity = toolhead.at("square_corner_velocity").get<double>()};
}

std::filesystem::path run_resonance_test(KlipperClient& klipper,
                                         const ResonanceTestSettings& settings,
                                         const std::function<void(std::string_view)>& on_progress) {
    std::optional<std::filesystem::path> recording;
    klipper.subscribe_to_console([&recording, &on_progress](std::string_view line) {
        if (!recording) {
            recording = announced_recording(line);
        }
        on_progress(line);
    });
    FinishedFileWatcher watcher(kKlipperRecordingDirectory);
    klipper.run_gcode(test_command(settings));
    if (!recording) {
        throw std::runtime_error("Klipper did not say where it saved the recording");
    }
    watcher.wait_until_written(*recording, kRecordingWriteLimit);
    klipper.subscribe_to_console({});
    return *recording;
}

}
