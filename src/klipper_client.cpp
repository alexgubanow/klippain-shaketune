#include "klipper_client.hpp"

#include <fmt/format.h>
#include <sys/socket.h>
#include <sys/un.h>

#include <algorithm>
#include <array>
#include <cerrno>
#include <stdexcept>
#include <utility>

namespace shaketune {
namespace {

constexpr char kMessageEnd = '\x03';
constexpr const char* kConsoleMessageKey = "console_output";

int create_socket() {
    const int descriptor = ::socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (descriptor < 0) {
        throw_system_error("cannot create a socket");
    }
    return descriptor;
}

sockaddr_un socket_address(const std::filesystem::path& socket_file) {
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    const std::string path = socket_file.string();
    if (path.size() >= sizeof(address.sun_path)) {
        throw std::runtime_error(fmt::format("the socket path is too long: {}", path));
    }
    std::ranges::copy(path, address.sun_path);
    return address;
}

}

KlipperClient::KlipperClient(const std::filesystem::path& socket_file)
    : socket_(create_socket()), waiter_(socket_) {
    const sockaddr_un address = socket_address(socket_file);
    if (::connect(socket_.get(), reinterpret_cast<const sockaddr*>(&address), sizeof(address)) !=
        0) {
        throw_system_error(
            fmt::format("cannot connect to Klipper at {}", socket_file.string()).c_str());
    }
}

nlohmann::json KlipperClient::request(std::string_view method, const nlohmann::json& parameters) {
    const int id = ++last_request_id_;
    send({{"id", id}, {"method", method}, {"params", parameters}});
    while (true) {
        const nlohmann::json message = receive();
        if (message.contains(kConsoleMessageKey)) {
            report_console_line(message);
        } else if (message.value("id", 0) == id) {
            if (message.contains("error")) {
                throw std::runtime_error(
                    fmt::format("Klipper: {}", message["error"].value("message", "unknown error")));
            }
            return message.at("result");
        }
    }
}

void KlipperClient::run_gcode(std::string_view script) {
    request("gcode/script", {{"script", script}});
}

void KlipperClient::subscribe_to_console(std::function<void(std::string_view)> on_console_line) {
    on_console_line_ = std::move(on_console_line);
    request("gcode/subscribe_output", {{"response_template", {{kConsoleMessageKey, true}}}});
}

void KlipperClient::set_silence_limit(std::chrono::milliseconds limit) {
    silence_limit_ = limit;
}

void KlipperClient::send(const nlohmann::json& message) {
    const std::string text = message.dump() + kMessageEnd;
    std::string_view unsent = text;
    while (!unsent.empty()) {
        const ssize_t sent_count =
            ::send(socket_.get(), unsent.data(), unsent.size(), MSG_NOSIGNAL);
        if (sent_count >= 0) {
            unsent.remove_prefix(static_cast<std::size_t>(sent_count));
        } else if (errno != EINTR) {
            throw_system_error("cannot send to Klipper");
        }
    }
}

nlohmann::json KlipperClient::receive() {
    std::array<char, 65536> chunk;
    std::size_t message_end = received_.find(kMessageEnd);
    while (message_end == std::string::npos) {
        if (!waiter_.wait_until_readable(silence_limit_)) {
            throw std::runtime_error("Klipper does not answer");
        }
        const ssize_t received_count = ::recv(socket_.get(), chunk.data(), chunk.size(), 0);
        if (received_count == 0) {
            throw std::runtime_error("Klipper closed the connection");
        }
        if (received_count < 0) {
            if (errno == EINTR) {
                continue;
            }
            throw_system_error("cannot receive from Klipper");
        }
        const std::size_t search_start = received_.size();
        received_.append(chunk.data(), static_cast<std::size_t>(received_count));
        message_end = received_.find(kMessageEnd, search_start);
    }
    const nlohmann::json message = nlohmann::json::parse(
        received_.begin(), received_.begin() + static_cast<std::ptrdiff_t>(message_end));
    received_.erase(0, message_end + 1);
    return message;
}

void KlipperClient::report_console_line(const nlohmann::json& message) const {
    if (on_console_line_) {
        on_console_line_(message.at("params").at("response").get<std::string>());
    }
}

}
