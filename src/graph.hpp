// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#pragma once

#include <filesystem>
#include <string>

#include "report.hpp"

namespace shaketune {

struct GraphOptions {
    std::string title;
    bool light = false;
};

/// Draws the report. The extension chooses the format: .png, .svg or .pdf.
/// Throws std::runtime_error. All use of CPlotPlot is behind this function.
void save_graph(const std::filesystem::path& file, const ShaperReport& report, const GraphOptions& options);

}  // namespace shaketune
