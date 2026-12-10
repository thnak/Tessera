// SPDX-License-Identifier: MIT

// The text the Stage differential test compares (ADR-126 slice 1): the evaluator side (the
// codegen_stage_emit tool) and the compiled side (codegen_stage_runtime_tests) print a scene through this
// one function, so any difference between the two paths is a difference in the scene, not in the
// printing.

#pragma once

#include "tessera/stage/builder.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace stage_ir_report {

inline std::string report(std::string_view label, const tessera::stage::StageScene& scene,
                          const tessera::stage::StageDeclaration& declaration,
                          const std::vector<tessera::stage::Diagnostic>& diagnostics) {
    std::string out = "## " + std::string(label) + "\n";
    out += "alt=" + declaration.alt + "\n";
    out += "description=" + declaration.description + "\n";
    out += "tiers=" + std::to_string(static_cast<int>(declaration.tiers.min_tier)) + "," +
           std::to_string(static_cast<int>(declaration.tiers.max_tier)) + "," +
           std::to_string(static_cast<int>(declaration.tiers.preferred)) + "\n";
    out += "diagnostics=" + std::to_string(diagnostics.size()) + "\n";
    out += scene.dump();
    if (out.back() != '\n') {
        out += '\n';
    }
    return out;
}

struct ClockCase {
    const char* name;
    double elapsed;
    double delta;
    unsigned long long frame;
};

// The clocks both paths step through, in order.
inline constexpr ClockCase kClocks[] = {
    {"clock0", 0.0, 0.0, 0},
    {"clock1", 1.0, 1.0 / 60.0, 60},
    {"clock2", 2.5, 1.0 / 60.0, 150},
};

} // namespace stage_ir_report
