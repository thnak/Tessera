// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/expr.hpp"
#include "tessera/compiler/ir/node.hpp"

#include <algorithm>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// A literal, or a template with no holes: what the build can write down.
[[nodiscard]] inline bool is_literal_value(const ir::Expr& value) {
    if (value.kind == ir::ExprKind::Literal) {
        return true;
    }
    return value.kind == ir::ExprKind::Template &&
           std::ranges::none_of(value.parts,
                                [](const ir::TemplatePart& part) { return part.expr != nullptr; });
}

// The inline style name an expression-valued `strokeDasharray`/`strokeDashoffset` of a `Path` is
// written to (`-attr-stroke-dashoffset`, ranking below every stylesheet rule), or empty when
// `prop` of `node` is not one. Every pass that walks dynamic values asks this, so that they agree.
// Header-only: the binding analysis links without the emitters.
[[nodiscard]] inline std::string_view
dynamic_path_attribute(const ir::Node& node, std::string_view prop, const ir::Expr* value) {
    if (node.kind != ir::NodeKind::Path || value == nullptr || is_literal_value(*value)) {
        return {};
    }
    if (prop == "strokeDashoffset") {
        return "-attr-stroke-dashoffset";
    }
    return prop == "strokeDasharray" ? "-attr-stroke-dasharray" : std::string_view{};
}

} // namespace tessera::compiler::codegen::internal
