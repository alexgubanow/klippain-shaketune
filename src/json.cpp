// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#include "json.hpp"

#include <ostream>
#include <span>
#include <string>

#include <nlohmann/json.hpp>

namespace shaketune {

void write_json(std::ostream& out, const ShaperReport& report) {
    using Json = nlohmann::ordered_json;
    const auto& [spectrum, resonance, peaks, options, recommendation] = report;
    const auto& shapers = recommendation.shapers;

    Json json{
        {"type", "input_shaper"},
        {"scv", options.square_corner_velocity},
        {"max_smoothing", options.max_smoothing ? Json(*options.max_smoothing) : Json()},
        {"resonance",
         {{"frequency", resonance.frequency},
          {"damping_ratio", options.damping_ratio},
          {"damping_measured", resonance.damping_ratio.has_value()}}},
        {"best", shapers[recommendation.best].name},
        {"performance", recommendation.performance ? Json(shapers[*recommendation.performance].name) : Json()},
        {"frequency", spectrum.frequency},
        {"psd",
         {{"sum", spectrum.sum}, {"x", spectrum.axis[0]}, {"y", spectrum.axis[1]}, {"z", spectrum.axis[2]}}},
        {"peaks", Json::array()},
        {"shapers", Json::array()},
    };
    for (const auto i : peaks)
        json["peaks"].push_back({{"frequency", spectrum.frequency[i]}, {"psd", spectrum.sum[i]}});
    for (const auto& s : shapers)
        json["shapers"].push_back({{"name", s.name},
                                   {"frequency", s.frequency},
                                   {"vibrations", s.vibrations},
                                   {"smoothing", s.smoothing},
                                   {"max_accel", s.max_accel},
                                   {"response", s.response}});
    auto rows = Json::array();
    const auto bins = spectrum.frequency.size();
    const auto power = std::span(spectrum.spectrogram.power);
    for (std::size_t row = 0; row < spectrum.spectrogram.time.size(); ++row)
        rows.push_back(power.subspan(row * bins, bins));
    json["spectrogram"] = {{"time", spectrum.spectrogram.time}, {"power", std::move(rows)}};
    out << json << '\n';
}

}  // namespace shaketune
