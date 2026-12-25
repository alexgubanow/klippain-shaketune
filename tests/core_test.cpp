// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

// The expected values come from Klipper f80637c and Shake&Tune v6.0.0 (Python), run on the same signal.

#define DOCTEST_CONFIG_IMPLEMENT_WITH_MAIN
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

#include "json.hpp"

namespace {

using namespace shaketune;

/// 20 s sweep from 5 to 125 Hz over two resonances, rounded to 6 decimals like Klipper's CSV files.
Capture reference_signal() {
    constexpr double rate = 1600.0;
    const auto gain = [](double f, double f0, double zeta) {
        const double r = f / f0;
        return 1.0 / std::sqrt(std::pow(1.0 - r * r, 2) + std::pow(2.0 * zeta * r, 2));
    };
    const auto rounded = [](double v) { return std::round(v * 1e6) / 1e6; };
    Capture c;
    for (int i = 0; i < 32000; ++i) {
        const double t = i / rate;
        const double f = 5.0 + 6.0 * t;
        const double x = 75.0 * f * std::sin(2.0 * std::numbers::pi * (5.0 * t + 3.0 * t * t)) *
                         (gain(f, 52.0, 0.06) + 0.4 * gain(f, 88.0, 0.05));
        c.time.push_back(rounded(t));
        c.accel[0].push_back(rounded(x));
        c.accel[1].push_back(rounded(0.1 * x));
        c.accel[2].push_back(rounded(9800.0 + 40.0 * std::sin(2.0 * std::numbers::pi * 33.0 * t)));
    }
    return c;
}

bool near(double value, double expected, double tolerance) { return std::abs(value - expected) <= tolerance; }

const std::string kHeader = "#time,accel_x,accel_y,accel_z\n";

Capture load(std::string_view text) {
    const auto file = std::filesystem::temp_directory_path() / "shaketune_core_test.csv";
    std::ofstream(file, std::ios::binary) << text;
    return load_csv(file);
}

}  // namespace

TEST_CASE("the shaper analysis gives the results of Klipper and Shake&Tune") {
    ShaperReport r;
    r.spectrum = compute_spectrum(reference_signal());
    r.spectrum.normalize_to_frequencies();
    r.resonance = find_resonance(r.spectrum.sum, r.spectrum.frequency);
    CHECK(near(r.resonance.frequency, 51.6, 0.05));
    REQUIRE(r.resonance.damping_ratio);
    CHECK(near(*r.resonance.damping_ratio, 0.048, 0.0005));

    r.options.damping_ratio = *r.resonance.damping_ratio;
    r.recommendation = recommend_shaper(r.spectrum, r.options);
    struct Expected { std::string_view name; double frequency, vibrations, smoothing, max_accel; };
    constexpr std::array<Expected, 5> expected{{{"zv", 66.8, 22.5984, 0.03970, 17192.83},
                                                {"mzv", 52.8, 0.7708, 0.07368, 8142.84},
                                                {"ei", 67.6, 1.0811, 0.07215, 8316.17},
                                                {"2hump_ei", 81.4, 0.0423, 0.08487, 7070.03},
                                                {"3hump_ei", 102.2, 0.0415, 0.08439, 7110.22}}};
    const auto& shapers = r.recommendation.shapers;
    REQUIRE(shapers.size() == expected.size());
    for (std::size_t i = 0; i < expected.size(); ++i) {
        CAPTURE(i);
        CHECK(shapers[i].name == expected[i].name);
        CHECK(near(shapers[i].frequency, expected[i].frequency, 1e-6));
        CHECK(near(shapers[i].vibrations * 100.0, expected[i].vibrations, 6e-5));
        CHECK(near(shapers[i].smoothing, expected[i].smoothing, 6e-6));
        CHECK(near(shapers[i].max_accel, expected[i].max_accel, 6e-3));
    }
    CHECK(shapers[r.recommendation.best].name == "mzv");
    REQUIRE(r.recommendation.performance);
    CHECK(shapers[*r.recommendation.performance].name == "ei");

    r.peaks = detect_peaks(r.spectrum.sum, 0.05 * std::ranges::max(r.spectrum.sum));
    REQUIRE(r.peaks.size() == 2);
    CHECK(near(r.spectrum.frequency[r.peaks[0]], 51.6, 0.05));
    CHECK(near(r.spectrum.frequency[r.peaks[1]], 87.5, 0.05));

    std::stringstream stream;
    write_json(stream, r);
    const auto json = nlohmann::json::parse(stream);
    CHECK(json["best"] == "mzv");
    CHECK(json["performance"] == "ei");
    CHECK(json["shapers"].size() == 5);
    CHECK(json["spectrogram"]["power"].size() == r.spectrum.spectrogram.time.size());
    CHECK(json["spectrogram"]["power"][0].size() == r.spectrum.frequency.size());
}

TEST_CASE("CSV files are read, and wrong ones refused") {
    const auto c = load(kHeader + "1.5,-2,3e2,0.25\r\n2.0,1,2,3");
    REQUIRE(c.time.size() == 2);
    CHECK(c.time[0] == 1.5);
    CHECK(c.accel[0][0] == -2.0);
    CHECK(c.accel[1][0] == 300.0);
    CHECK(c.accel[2][1] == 3.0);
    CHECK_THROWS_AS(load("freq,psd_x,psd_y,psd_z,psd_xyz\n1,2,3,4,5\n"), std::runtime_error);
    CHECK_THROWS_AS(load(kHeader + "1,2,3\n"), std::runtime_error);
    CHECK_THROWS_AS(load(kHeader + "1,2,3,x\n"), std::runtime_error);
    CHECK_THROWS_AS(load(kHeader + "1,2,3,4,5\n"), std::runtime_error);
}

TEST_CASE("recordings that cannot be analysed are refused") {
    CHECK_THROWS_AS(compute_spectrum(load(kHeader)), std::runtime_error);
    CHECK_THROWS_AS(compute_spectrum(load(kHeader + "1,0,0,0\n2,0,0,0\n")), std::runtime_error);
    Capture still;
    for (int i = 0; i < 20000; ++i) {
        still.time.push_back(i / 1600.0);
        for (auto& axis : still.accel) axis.push_back(1.0);
    }
    CHECK_THROWS_AS(recommend_shaper(compute_spectrum(still), {}), std::runtime_error);
}
