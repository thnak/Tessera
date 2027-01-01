// SPDX-License-Identifier: MIT

#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/animation/animation_style.hpp"
#include "tessera/ui/animation/keyframes.hpp"
#include "tessera/ui/animation_style/view_transition_pseudo_style.hpp"
#include "tessera/ui/style/selector/selector.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::animation {
namespace {

std::string_view trim(std::string_view text) {
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front())) != 0) {
        text.remove_prefix(1);
    }
    while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back())) != 0) {
        text.remove_suffix(1);
    }
    return text;
}

std::optional<ViewTransitionPseudoKind> kind_of_pseudo_name(std::string_view name) {
    if (name == "view-transition") {
        return ViewTransitionPseudoKind::Overlay;
    }
    if (name == "view-transition-group") {
        return ViewTransitionPseudoKind::Group;
    }
    if (name == "view-transition-image-pair") {
        return ViewTransitionPseudoKind::ImagePair;
    }
    if (name == "view-transition-old") {
        return ViewTransitionPseudoKind::Old;
    }
    if (name == "view-transition-new") {
        return ViewTransitionPseudoKind::New;
    }
    return std::nullopt;
}

bool is_custom_property(std::string_view property) {
    return property.size() >= 2 && property[0] == '-' && property[1] == '-';
}

// A cheap text test before a selector is parsed. The compositor resolves several pseudo-elements
// for every composed frame, and parsing each rule of a large sheet for each of them cost more than
// the frame itself. A name can only be spelled otherwise with a CSS escape.
bool may_name_view_transition_pseudo(std::string_view selector) {
    return selector.find("::") != std::string_view::npos &&
           (selector.find("view-transition") != std::string_view::npos ||
            selector.find('\\') != std::string_view::npos);
}

bool declarations_match(const ViewTransitionPseudoSelector& selector,
                        const style::SelectorList& list) {
    for (const style::ComplexSelector& complex : list.selectors) {
        const std::optional<ViewTransitionPseudoSelector> subject =
            parse_view_transition_pseudo_selector(complex);
        if (subject && *subject == selector) {
            return true;
        }
    }
    return false;
}

} // namespace

std::string_view view_transition_pseudo_kind_name(ViewTransitionPseudoKind kind) noexcept {
    switch (kind) {
    case ViewTransitionPseudoKind::Overlay:
        return "::view-transition";
    case ViewTransitionPseudoKind::Group:
        return "::view-transition-group";
    case ViewTransitionPseudoKind::ImagePair:
        return "::view-transition-image-pair";
    case ViewTransitionPseudoKind::Old:
        return "::view-transition-old";
    case ViewTransitionPseudoKind::New:
        return "::view-transition-new";
    }
    return "::view-transition";
}

std::string view_transition_pseudo_text(ViewTransitionPseudoKind kind, std::string_view name) {
    std::string text(view_transition_pseudo_kind_name(kind));
    if (kind != ViewTransitionPseudoKind::Overlay) {
        text += '(';
        text += name;
        text += ')';
    }
    return text;
}

std::optional<ViewTransitionPseudoSelector>
parse_view_transition_pseudo_selector(const style::ComplexSelector& selector) {
    if (selector.compounds.size() != 1 || !selector.combinators.empty()) {
        return std::nullopt;
    }
    const style::CompoundSelector& compound = selector.compounds.front();
    if (compound.tag != style::Symbol::None || compound.id != style::Symbol::None ||
        !compound.classes.empty() || !compound.attributes.empty() || compound.pseudos.size() != 1) {
        return std::nullopt;
    }
    const style::PseudoClass& pseudo = compound.pseudos.front();
    if (!pseudo.pseudo_element) {
        return std::nullopt;
    }
    const std::optional<ViewTransitionPseudoKind> kind = kind_of_pseudo_name(pseudo.name);
    if (!kind) {
        return std::nullopt;
    }
    const std::string_view name = trim(pseudo.argument);
    if (*kind == ViewTransitionPseudoKind::Overlay) {
        if (!name.empty()) {
            return std::nullopt;
        }
        return ViewTransitionPseudoSelector{*kind, {}};
    }
    if (name.empty()) {
        return std::nullopt;
    }
    return ViewTransitionPseudoSelector{*kind, std::string(name)};
}

std::optional<ViewTransitionPseudoSelector>
parse_view_transition_pseudo_selector(std::string_view selector) {
    const style::SelectorParseResult parsed = style::parse_selector_list(selector);
    if (!parsed.ok || parsed.list.selectors.size() != 1) {
        return std::nullopt;
    }
    const std::optional<ViewTransitionPseudoSelector> result =
        parse_view_transition_pseudo_selector(parsed.list.selectors.front());
    if (!result) {
        return std::nullopt;
    }
    // `PseudoClass` stores an empty argument for both a bare pseudo and `()`; the overlay
    // pseudo-element is only spelled bare, so reject a parenthesized form here.
    if (result->kind == ViewTransitionPseudoKind::Overlay &&
        trim(selector).find('(') != std::string_view::npos) {
        return std::nullopt;
    }
    return result;
}

bool view_transition_pseudo_allows_property(ViewTransitionPseudoKind kind,
                                            std::string_view property) noexcept {
    if (is_custom_property(property)) {
        return true;
    }
    if (property == "animation" || property.starts_with("animation-")) {
        return true;
    }
    if (property == "opacity" || property == "transform" || property == "clip-path" ||
        property == "z-index") {
        return true;
    }
    if (kind == ViewTransitionPseudoKind::Group && (property == "width" || property == "height")) {
        return true;
    }
    return false;
}

namespace {

std::string number_value(float value) {
    char buffer[32];
    const auto converted =
        std::to_chars(buffer, buffer + sizeof buffer, value, std::chars_format::fixed, 4);
    std::string text(buffer, converted.ptr);
    while (text.size() > 1 && text.back() == '0') {
        text.pop_back();
    }
    if (text.back() == '.') {
        text.pop_back();
    }
    if (text == "-0") {
        text = "0";
    }
    return text;
}

std::string px_value(float value) {
    return number_value(value) + "px";
}

std::uint64_t add_root_vars(style::CascadeTable& table, const ViewTransitionVars& vars,
                            std::uint64_t order) {
    const auto add = [&](std::string_view property, std::string value) {
        table.add(style::CascadeDeclaration{std::string(property), std::move(value), false,
                                            style::Origin::UserAgent, style::Specificity{0, 0, 0},
                                            order++, style::kUnlayeredLayer});
    };
    add("--vt-x", px_value(vars.x));
    add("--vt-y", px_value(vars.y));
    add("--vt-r", px_value(vars.r));
    add("--vt-w", px_value(vars.w));
    add("--vt-h", px_value(vars.h));
    add("--vt-duration", number_value(vars.duration_ms) + "ms");
    add("--vt-progress", number_value(vars.progress));
    return order;
}

std::uint64_t add_group_vars(style::CascadeTable& table, const ViewTransitionGroupVars& vars,
                             std::uint64_t order) {
    const auto add = [&](std::string_view property, const std::optional<float>& value) {
        if (!value) {
            return;
        }
        table.add(style::CascadeDeclaration{std::string(property), px_value(*value), false,
                                            style::Origin::UserAgent, style::Specificity{0, 0, 0},
                                            order++, style::kUnlayeredLayer});
    };
    add("--vt-from-x", vars.from_x);
    add("--vt-from-y", vars.from_y);
    add("--vt-from-w", vars.from_w);
    add("--vt-from-h", vars.from_h);
    add("--vt-to-x", vars.to_x);
    add("--vt-to-y", vars.to_y);
    add("--vt-to-w", vars.to_w);
    add("--vt-to-h", vars.to_h);
    return order;
}

void append_unsupported(ViewTransitionPseudoStyle& result, std::string property) {
    if (std::find(result.unsupported_properties.begin(), result.unsupported_properties.end(),
                  property) == result.unsupported_properties.end()) {
        result.unsupported_properties.push_back(std::move(property));
    }
}

// Keyframe steps can read the pseudo element's custom properties (the stylesheet-v1 sample
// `circle(0px at var(--vt-x) var(--vt-y))`): substitute them against `base` before sampling, since
// `sample_keyframes` interpolates the final values.
style::KeyframeBlock resolve_keyframe_vars(const style::CompiledStyleSheet& sheet,
                                           const style::KeyframeBlock& block,
                                           const style::ComputedStyle& base) {
    bool has_vars = false;
    for (const style::KeyframeStep& step : block.steps) {
        for (const style::Declaration& declaration : step.declarations) {
            has_vars = has_vars || declaration.value.find("var(") != std::string::npos;
        }
    }
    if (!has_vars) {
        return block;
    }
    style::KeyframeBlock resolved = block;
    for (std::size_t i = 0; i < resolved.steps.size(); ++i) {
        style::ComputedStyle probe = base;
        for (const style::Declaration& declaration : resolved.steps[i].declarations) {
            probe.set(declaration.property, declaration.value);
        }
        style::resolve_variables(probe, nullptr, nullptr, nullptr, &sheet.property_registrations());
        for (style::Declaration& declaration : resolved.steps[i].declarations) {
            if (const style::StyleValue value = probe.find(declaration.property)) {
                declaration.value = std::string(*value);
            }
        }
    }
    return resolved;
}

ViewTransitionPseudoStyle compute_impl(const style::CompiledStyleSheet& sheet,
                                       ViewTransitionPseudoKind kind, std::string_view name,
                                       const ViewTransitionGroupVars* group_vars,
                                       const ViewTransitionVars* root_vars) {
    ViewTransitionPseudoStyle result;
    const ViewTransitionPseudoSelector wanted{kind, std::string(trim(name))};
    style::CascadeTable table;
    std::uint64_t var_order = 0;
    if (root_vars != nullptr) {
        var_order = add_root_vars(table, *root_vars, var_order);
    }
    if (kind == ViewTransitionPseudoKind::Group && group_vars != nullptr) {
        var_order = add_group_vars(table, *group_vars, var_order);
    }
    std::vector<style::CascadeDeclaration> base_declarations;
    for (const style::CompiledRule& rule : sheet.rules()) {
        if (!may_name_view_transition_pseudo(rule.selector)) {
            continue;
        }
        const style::SelectorParseResult parsed = style::parse_selector_list(rule.selector);
        if (!parsed.ok || !declarations_match(wanted, parsed.list)) {
            continue;
        }
        result.has_rule = true;
        const style::Specificity specificity = style::specificity(parsed.list);
        std::uint64_t order = rule.source_order;
        for (const style::Declaration& declaration : rule.declarations) {
            if (!view_transition_pseudo_allows_property(kind, declaration.property)) {
                append_unsupported(result, declaration.property);
                continue;
            }
            base_declarations.push_back(style::CascadeDeclaration{
                declaration.property, declaration.value, declaration.important, rule.origin,
                specificity, order++, rule.layer});
        }
    }
    for (const style::CascadeDeclaration& declaration : base_declarations) {
        table.add(declaration);
    }
    result.style = sheet.registry().compute_with_initial(nullptr, table);
    if (root_vars == nullptr) {
        return result;
    }
    const AnimationParseResult animations = parse_style_animations(result.style);
    if (!animations.ok || animations.animations.empty()) {
        return result;
    }
    const double elapsed_seconds = root_vars->elapsed_ms * 0.001;
    style::CascadeTable animated;
    var_order = 0;
    var_order = add_root_vars(animated, *root_vars, var_order);
    if (kind == ViewTransitionPseudoKind::Group && group_vars != nullptr) {
        (void)add_group_vars(animated, *group_vars, var_order);
    }
    for (const style::CascadeDeclaration& declaration : base_declarations) {
        animated.add(declaration);
    }
    std::uint64_t order = 0x7fffffffU;
    bool sampled_any = false;
    for (const AnimationSpec& spec : animations.animations) {
        if (spec.name.empty() || spec.name == "none") {
            continue;
        }
        const style::KeyframeBlock* block = find_keyframes(sheet.keyframes(), spec.name);
        if (block == nullptr || block->steps.empty()) {
            continue;
        }
        const style::KeyframeBlock resolved_block =
            resolve_keyframe_vars(sheet, *block, result.style);
        KeyframeTiming timing;
        timing.duration = spec.duration;
        timing.delay = spec.delay;
        timing.iterations = spec.iterations;
        timing.direction = spec.direction;
        timing.fill = spec.fill;
        timing.easing = spec.easing;
        timing.composition = spec.composition;
        const std::vector<style::Declaration> sampled = sample_keyframes(
            resolved_block, timing, elapsed_seconds, &sheet.property_registrations());
        for (const style::Declaration& declaration : sampled) {
            if (!view_transition_pseudo_allows_property(kind, declaration.property)) {
                append_unsupported(result, declaration.property);
                continue;
            }
            animated.add(style::CascadeDeclaration{
                declaration.property, declaration.value, false, style::Origin::Inline,
                style::Specificity{0xFFFFU, 0, 0}, order++, style::kUnlayeredLayer});
            sampled_any = true;
        }
    }
    if (sampled_any) {
        result.style = sheet.registry().compute_with_initial(nullptr, animated);
    }
    return result;
}

} // namespace

ViewTransitionPseudoStyle
compute_view_transition_pseudo_style(const style::CompiledStyleSheet& sheet,
                                     ViewTransitionPseudoKind kind, std::string_view name,
                                     const ViewTransitionGroupVars* group_vars) {
    return compute_impl(sheet, kind, name, group_vars, nullptr);
}

ViewTransitionPseudoStyle compute_view_transition_pseudo_style(
    const style::CompiledStyleSheet& sheet, ViewTransitionPseudoKind kind, std::string_view name,
    const ViewTransitionVars& vars, const ViewTransitionGroupVars* group_vars) {
    return compute_impl(sheet, kind, name, group_vars, &vars);
}

} // namespace tessera::ui::animation
