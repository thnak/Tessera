// SPDX-License-Identifier: MIT

// ADR-087 amendment 1 as an optimize pass (ADR-097 slice 1): which `.map` lists are windowed.
// Lowering marks every top-level list `windowing = "auto"` (or `"on"` from the parent's
// `windowing` attribute); this pass clears the mark on a list whose rows cannot be windowed safely
// and reports why in a missed remark that is promoted to a `TESSERA_WINDOWING_INELIGIBLE` warning.

#pragma once

#include "optimize_windowing_selectors.hpp"
#include "tessera/compiler/ir/optimize/pass.hpp"

#include <memory>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir::optimize::internal {

// The sibling-sensitive selectors of every project stylesheet, in sheet order. Independent of the
// module, so every pass preserves it.
struct SiblingSensitiveSelectorsAnalysis {
    static constexpr std::string_view kName = "sibling-sensitive-selectors";
    using Result = std::vector<SiblingSensitive>;
    static Result compute(const IrModule& module, const ProjectInputs& inputs);
};

[[nodiscard]] std::unique_ptr<Pass> make_windowing_pass();

} // namespace tessera::compiler::ir::optimize::internal
