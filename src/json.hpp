// Shake&Tune: 3D printer analysis tools
// Licensed under the GNU General Public License v3.0 (GPL-3.0)

#pragma once

#include <iosfwd>

#include "report.hpp"

namespace shaketune {

/// Everything the graph needs. The spectrogram is one row per point in time.
void write_json(std::ostream& out, const ShaperReport& report);

}  // namespace shaketune
