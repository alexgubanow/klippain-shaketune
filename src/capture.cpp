// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#include "capture.hpp"

#include <charconv>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <fmt/format.h>

namespace shaketune {
namespace {

constexpr std::string_view kHeader = "#time,accel_x,accel_y,accel_z";

bool parse_row(std::string_view line, std::array<double, 4>& row) {
    const char* p = line.data();
    const char* const end = p + line.size();
    for (std::size_t i = 0; i < row.size(); ++i) {
        if (i > 0 && (p == end || *p++ != ',')) return false;
        const auto [next, error] = std::from_chars(p, end, row[i]);
        if (error != std::errc{}) return false;
        p = next;
    }
    return p == end || *p == '\r';
}

}  // namespace

Capture load_csv(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) throw std::runtime_error(fmt::format("cannot open {}", file.string()));

    std::string line;
    if (!std::getline(in, line) || !line.starts_with(kHeader))
        throw std::runtime_error(fmt::format("{} is not raw accelerometer data: expected the header '{}'",
                                             file.string(), kHeader));
    Capture capture;
    std::array<double, 4> row{};
    for (std::size_t number = 2; std::getline(in, line); ++number) {
        if (line.empty() || line == "\r") continue;
        if (!parse_row(line, row))
            throw std::runtime_error(fmt::format("{}:{}: malformed row", file.string(), number));
        capture.time.push_back(row[0]);
        for (std::size_t axis = 0; axis < 3; ++axis) capture.accel[axis].push_back(row[axis + 1]);
    }
    return capture;
}

}  // namespace shaketune
