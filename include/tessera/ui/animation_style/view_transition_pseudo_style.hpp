// SPDX-License-Identifier: MIT

#pragma once

// Developer `::view-transition-*` rules (docs/specs/view-transitions-v1.md section 5 and
// docs/specs/element-transitions-v1.md section 4.4): which pseudo-element a selector addresses,
// and the computed style of that pseudo-element. The pseudo-elements are not scene nodes; this
// resolver matches the compiled stylesheet's selectors against one pseudo name directly and
// cascades the allowed properties over the registry's initial values. Any declaration outside the
// allowed property set is reported in `unsupported_properties` and dropped.

#include "tessera/ui/animation/view_transition_pseudo.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {
class CompiledStyleSheet;
struct ComplexSelector;
struct CompoundSelector;
} // namespace tessera::ui::style

namespace tessera::ui::animation {

enum class ViewTransitionPseudoKind : std::uint8_t {
    Overlay,   // ::view-transition
    Group,     // ::view-transition-group(<name>)
    ImagePair, // ::view-transition-image-pair(<name>)
    Old,       // ::view-transition-old(<name>)
    New,       // ::view-transition-new(<name>)
};

// The pseudo-element and optional argument (`root`, or a shared name; empty for Overlay).
// `name` is owned, not a view into the parsed selector: the parser returns a value that must
// outlive the SelectorParseResult it was matched against (a string overload's parsed storage is
// destroyed before the caller ever sees the result).
struct ViewTransitionPseudoSelector {
    ViewTransitionPseudoKind kind = ViewTransitionPseudoKind::Overlay;
    std::string name;
    bool operator==(const ViewTransitionPseudoSelector&) const = default;
};

[[nodiscard]] std::string_view
view_transition_pseudo_kind_name(ViewTransitionPseudoKind kind) noexcept;
// The selector text (`::view-transition-group(card)`, `::view-transition-old(root)`); `name` empty
// for Overlay. Deterministic and allocation-free apart from the returned string.
[[nodiscard]] std::string view_transition_pseudo_text(ViewTransitionPseudoKind kind,
                                                      std::string_view name);
// The pseudo-element a selector's subject addresses, when the complex selector is a bare
// `::view-transition*` pseudo (no tag/id/class/attribute/other pseudo). Null otherwise.
[[nodiscard]] std::optional<ViewTransitionPseudoSelector>
parse_view_transition_pseudo_selector(const style::ComplexSelector& selector);
[[nodiscard]] std::optional<ViewTransitionPseudoSelector>
parse_view_transition_pseudo_selector(std::string_view selector);

struct ViewTransitionPseudoStyle {
    // The cascade result with the registry's initial values attached; custom properties declared
    // on the pseudo-element are preserved (`--vt-from-x`, ...).
    style::ComputedStyle style;
    // Disallowed properties encountered on matching rules, in rule order, deduplicated.
    std::vector<std::string> unsupported_properties;
    bool has_rule = false;
};

// Per-group `--vt-from-*` / `--vt-to-*` custom properties (element-transitions-v1 section 4.4),
// set on `::view-transition-group(<name>)`. Absent values are omitted; a present value wins over
// a developer declaration of the same custom property only when the developer did not set it.
struct ViewTransitionGroupVars {
    std::optional<float> from_x;
    std::optional<float> from_y;
    std::optional<float> from_w;
    std::optional<float> from_h;
    std::optional<float> to_x;
    std::optional<float> to_y;
    std::optional<float> to_w;
    std::optional<float> to_h;
};

// Computes the pseudo-element's style from the compiled sheet. `name` is `root` or a shared name;
// Overlay ignores it. Allowed properties: `animation*`, `opacity`, `transform`, `clip-path`,
// `z-index` and custom properties (`--*`); `width` and `height` only on Group.
[[nodiscard]] ViewTransitionPseudoStyle
compute_view_transition_pseudo_style(const style::CompiledStyleSheet& sheet,
                                     ViewTransitionPseudoKind kind, std::string_view name,
                                     const ViewTransitionGroupVars* group_vars = nullptr);

// The compositor entry: also injects the `--vt-*` root custom properties from `vars` and samples
// developer `animation*` declarations against the sheet's `@keyframes` at `vars.elapsed_ms`
// (view-transitions-v1 section 5, element-transitions-v1 section 4.4). The sampled values
// override normal rules; the three-argument form above stays the static cascade alone.
[[nodiscard]] ViewTransitionPseudoStyle compute_view_transition_pseudo_style(
    const style::CompiledStyleSheet& sheet, ViewTransitionPseudoKind kind, std::string_view name,
    const ViewTransitionVars& vars, const ViewTransitionGroupVars* group_vars = nullptr);

// True when `property` may be declared on `kind` (element-transitions-v1 section 4.4).
[[nodiscard]] bool view_transition_pseudo_allows_property(ViewTransitionPseudoKind kind,
                                                          std::string_view property) noexcept;

} // namespace tessera::ui::animation
