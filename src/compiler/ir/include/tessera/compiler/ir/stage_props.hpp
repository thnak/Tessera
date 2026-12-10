// SPDX-License-Identifier: MIT

#pragma once

#include <string_view>

// ADR-126: the props of the Stage root element that belong to the Stage catalog (src/stage/
// stage_elements.json); every other prop of a `Stage` node is a box prop (className, id, aria-*,
// ...). Generated C++ and the evaluator hookup keep the first group in the element tree and leave
// the second to the 2D scene node. The IR links no catalog, so the names are listed here and a test
// (stage_ir_tests) keeps the list equal to the catalog.

namespace tessera::compiler::ir {

inline constexpr std::string_view kStageRootProps[] = {"alt",     "description",   "minTier",
                                                       "maxTier", "preferredTier", "background"};

[[nodiscard]] constexpr bool is_stage_root_prop(std::string_view name) noexcept {
    for (const std::string_view prop : kStageRootProps) {
        if (prop == name) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::compiler::ir
