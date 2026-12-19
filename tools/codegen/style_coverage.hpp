// SPDX-License-Identifier: MIT
//
// Style coverage (ADR-088 slice 1): for every element a component's template describes and every
// rule of the project's stylesheets, would the build be able to decide the match ahead of time? The
// answer is one of six classes. This is analysis only; nothing in the generated code or the engine
// follows it. It exists to size ADR-088 on real projects before any baking is built: how many
// elements are fully static, and which constructs (a dynamic className, an attribute selector, a
// sibling combinator, ...) keep the rest on the run-time engine.
//
// What the analysis can see is the IR template: each node's kind, its `className` when it is a
// literal, and its ancestors inside the component. It cannot see where the component is mounted, so
// a rule that needs an ancestor the template does not have is `context`.

#pragma once

#include "tessera/compiler/ir/module.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>

namespace tessera::compiler::codegen::cli {

enum class RuleClass : std::uint8_t {
    StaticTrue,  // matches whatever the dynamic inputs are
    StaticFalse, // cannot match this element
    State,       // matches only in some interaction states (:hover, :focus, ...)
    Env,         // under @media / @container: depends on the environment
    Context,     // needs an ancestor outside the component, or an @scope
    Dynamic,     // depends on something the template does not fix
    Count,
};

[[nodiscard]] const char* rule_class_name(RuleClass value) noexcept;

struct StyleCoverage {
    std::size_t elements = 0;   // scene elements across every component template
    std::size_t rules = 0;      // style rules across every sheet
    std::size_t resolvable = 0; // elements with no Context and no Dynamic pair and a static class
    std::size_t pairs[static_cast<std::size_t>(RuleClass::Count)] = {};
    // Why a pair was Context or Dynamic (or an element has a dynamic class), by reason text.
    std::map<std::string, std::size_t> reasons;
};

[[nodiscard]] StyleCoverage
analyze_style_coverage(const ir::IrModule& module,
                       std::span<const ui::style::PreparedStyleSheet> sheets);

// The report as plain text, deterministic (reasons sorted by count then text).
[[nodiscard]] std::string format_style_coverage(const StyleCoverage& coverage);

} // namespace tessera::compiler::codegen::cli
