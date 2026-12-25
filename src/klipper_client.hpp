#pragma once
#include <chrono>
#include <filesystem>
#include <functional>
#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

#include "file_descriptor.hpp"

namespace shaketune {

class KlipperClient {
public:
    explicit KlipperClient(const std::filesystem::path& socket_file);

    nlohmann::json request(std::string_view method, const nlohmann::json& parameters);
    void run_gcode(std::string_view script);
    void subscribe_to_console(std::function<void(std::string_view)> on_console_line);
    void set_silence_limit(std::chrono::milliseconds limit);

private:
    void send(const nlohmann::json& message);
    nlohmann::json receive();
    void report_console_line(const nlohmann::json& message) const;

    FileDescriptor socket_;
    ReadinessWaiter waiter_;
    std::string received_;
    int last_request_id_ = 0;
    std::chrono::milliseconds silence_limit_ = std::chrono::seconds(60);
    std::function<void(std::string_view)> on_console_line_;
};

}
