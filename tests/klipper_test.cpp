#include <doctest/doctest.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <functional>
#include <nlohmann/json.hpp>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <thread>
#include <utility>
#include <vector>

#include "file_descriptor.hpp"
#include "klipper_client.hpp"
#include "resonance_test.hpp"

namespace {

class FakeKlipper {
public:
    explicit FakeKlipper(std::function<std::vector<nlohmann::json>(const nlohmann::json&)> answer)
        : answer_(std::move(answer)), listener_(::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0)) {
        std::filesystem::remove(socket_file());
        sockaddr_un address{};
        address.sun_family = AF_UNIX;
        std::ranges::copy(socket_file().string(), address.sun_path);
        REQUIRE(::bind(listener_.get(), reinterpret_cast<const sockaddr*>(&address),
                       sizeof(address)) == 0);
        REQUIRE(::listen(listener_.get(), 1) == 0);
        server_ = std::jthread([this] { serve(); });
    }

    static std::filesystem::path socket_file() {
        return std::filesystem::temp_directory_path() / "shaketune_test_klippy.sock";
    }

private:
    void serve() {
        const shaketune::FileDescriptor connection(::accept(listener_.get(), nullptr, nullptr));
        std::string received;
        std::array<char, 4096> chunk;
        ssize_t count = 0;
        while ((count = ::recv(connection.get(), chunk.data(), chunk.size(), 0)) > 0) {
            received.append(chunk.data(), static_cast<std::size_t>(count));
            const std::size_t end = received.find('\x03');
            if (end == std::string::npos) {
                continue;
            }
            const std::vector<nlohmann::json> answers =
                answer_(nlohmann::json::parse(received.substr(0, end)));
            received.erase(0, end + 1);
            if (answers.empty()) {
                return;
            }
            for (const nlohmann::json& answer : answers) {
                send_in_two_parts(connection, answer.dump() + '\x03');
            }
        }
    }

    static void send_in_two_parts(const shaketune::FileDescriptor& connection,
                                  const std::string& text) {
        const std::size_t half = text.size() / 2;
        ::send(connection.get(), text.data(), half, MSG_NOSIGNAL);
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        ::send(connection.get(), text.data() + half, text.size() - half, MSG_NOSIGNAL);
    }

    std::function<std::vector<nlohmann::json>(const nlohmann::json&)> answer_;
    shaketune::FileDescriptor listener_;
    std::jthread server_;
};

nlohmann::json success(const nlohmann::json& request, const nlohmann::json& result) {
    return {{"id", request["id"]}, {"result", result}};
}

nlohmann::json console_line(std::string_view text) {
    return {{"console_output", true}, {"params", {{"response", text}}}};
}

}

TEST_CASE("the toolhead state is queried") {
    const FakeKlipper server([](const nlohmann::json& request) {
        return std::vector<nlohmann::json>{success(
            request, {{"status",
                       {{"toolhead", {{"homed_axes", "xyz"}, {"square_corner_velocity", 7.5}}}}}})};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    const shaketune::ToolheadState toolhead = shaketune::query_toolhead(klipper);
    CHECK(toolhead.homed_axes == "xyz");
    CHECK(toolhead.square_corner_velocity == 7.5);
}

TEST_CASE("errors of Klipper are passed on") {
    const FakeKlipper server([](const nlohmann::json& request) {
        return std::vector<nlohmann::json>{
            {{"id", request["id"]}, {"error", {{"message", "Must home axis first"}}}}};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    CHECK_THROWS_WITH_AS(klipper.run_gcode("G1 X10"), "Klipper: Must home axis first",
                         std::runtime_error);
}

TEST_CASE("a printer that is not ready is refused") {
    const FakeKlipper server([](const nlohmann::json& request) {
        return std::vector<nlohmann::json>{
            success(request, {{"state", "shutdown"}, {"state_message", "Timer too close"}})};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    CHECK_THROWS_WITH_AS(shaketune::require_printer_ready(klipper),
                         "the printer is not ready: Timer too close", std::runtime_error);
}

TEST_CASE("a lost connection is an error") {
    const FakeKlipper server([](const nlohmann::json&) { return std::vector<nlohmann::json>{}; });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    CHECK_THROWS_WITH_AS(klipper.run_gcode("M400"), "Klipper closed the connection",
                         std::runtime_error);
}

TEST_CASE("a silent Klipper is given up on") {
    const FakeKlipper server([](const nlohmann::json&) {
        return std::vector<nlohmann::json>{console_line("still here")};
    });
    shaketune::KlipperClient klipper(FakeKlipper::socket_file());
    klipper.set_silence_limit(std::chrono::milliseconds(50));
    CHECK_THROWS_WITH_AS(klipper.run_gcode("M400"), "Klipper does not answer", std::runtime_error);
}

TEST_CASE("a missing Klipper is an error") {
    std::filesystem::remove(FakeKlipper::socket_file());
    CHECK_THROWS_AS(shaketune::KlipperClient{FakeKlipper::socket_file()}, std::system_error);
}

TEST_CASE("a resonance test returns the recording once it is written") {
    const std::filesystem::path recording_file = "/tmp/raw_data_x_shaketune_unit_test.csv";
    std::jthread slow_writer;
    std::string script;
    std::vector<std::string> progress;
    {
        const FakeKlipper server([&](const nlohmann::json& request) {
            if (request["method"] != "gcode/script") {
                return std::vector<nlohmann::json>{success(request, nlohmann::json::object())};
            }
            script = request["params"]["script"];
            slow_writer = std::jthread([&recording_file] {
                std::ofstream output(recording_file);
                output << "first half, ";
                output.flush();
                std::this_thread::sleep_for(std::chrono::milliseconds(200));
                output << "second half";
            });
            return std::vector<nlohmann::json>{
                console_line("// Testing frequency 5 Hz"),
                console_line("// Writing raw accelerometer data to " + recording_file.string() +
                             " file"),
                success(request, nlohmann::json::object())};
        });
        shaketune::KlipperClient klipper(FakeKlipper::socket_file());
        const shaketune::ResonanceTestSettings settings{.axis = "x",
                                                        .recording_name = "unit_test",
                                                        .start_frequency_hz = {},
                                                        .end_frequency_hz = 60.5,
                                                        .hertz_per_second = {},
                                                        .acceleration_per_hertz = {}};
        const std::filesystem::path announced = shaketune::run_resonance_test(
            klipper, settings, [&progress](std::string_view line) { progress.emplace_back(line); });
        CHECK(announced == recording_file);
        CHECK(std::filesystem::file_size(recording_file) ==
              std::string_view("first half, second half").size());
    }
    CHECK(script == "TEST_RESONANCES AXIS=x OUTPUT=raw_data NAME=unit_test FREQ_END=60.5");
    CHECK(progress.size() == 2);
    std::filesystem::remove(recording_file);
}
