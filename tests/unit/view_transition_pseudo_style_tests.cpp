// SPDX-License-Identifier: MIT

// ADR-139 / element-transitions-v1 section 4.4: developer `::view-transition-*` selectors, the
// allowed property set, cascade of matching rules, per-group `--vt-from-*`/`--vt-to-*` custom
// properties and the `view-transition-name/fit/clip` CSS properties behind them.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation_style/view_transition_pseudo_style.hpp"
#include "tessera/ui/style/properties/property_registry.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

namespace {

using namespace tessera::ui::animation;
namespace style = tessera::ui::style;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

std::string value_of(const style::ComputedStyle& computed, std::string_view property) {
    const style::StyleValue value = computed.find(property);
    return value ? std::string(*value) : std::string("<absent>");
}

bool contains(const std::vector<std::string>& values, std::string_view wanted) {
    for (const std::string& value : values) {
        if (value == wanted) {
            return true;
        }
    }
    return false;
}

void test_selectors_and_allowed_properties() {
    const auto overlay = parse_view_transition_pseudo_selector("::view-transition");
    check(overlay && overlay->kind == ViewTransitionPseudoKind::Overlay && overlay->name.empty(),
          "overlay selector parses");
    const auto group = parse_view_transition_pseudo_selector("::view-transition-group(card)");
    check(group && group->kind == ViewTransitionPseudoKind::Group && group->name == "card",
          "group selector parses with the name");
    const auto old = parse_view_transition_pseudo_selector("::view-transition-old( root )");
    check(old && old->kind == ViewTransitionPseudoKind::Old && old->name == "root",
          "old selector trims the argument");
    const auto pair = parse_view_transition_pseudo_selector("::view-transition-image-pair(a)");
    check(pair && pair->kind == ViewTransitionPseudoKind::ImagePair, "image-pair selector parses");
    const auto fresh = parse_view_transition_pseudo_selector("::view-transition-new(b)");
    check(fresh && fresh->kind == ViewTransitionPseudoKind::New, "new selector parses");

    // Regression (issue #1891): the parsed selector owns its argument name. The string overload
    // used to return a view into its own temporary SelectorParseResult, so reading the name
    // after the call was a heap-use-after-free; the name must also survive a destroyed source.
    std::optional<ViewTransitionPseudoSelector> owned;
    {
        std::string temporary(32, 'x');
        temporary = "::view-transition-group(card)";
        owned = parse_view_transition_pseudo_selector(temporary);
    }
    check(owned && owned->kind == ViewTransitionPseudoKind::Group && owned->name == "card",
          "parsed name outlives the parsed selector and its source string");
    const style::SelectorParseResult parsed_selector =
        style::parse_selector_list("::view-transition-old(root)");
    std::optional<ViewTransitionPseudoSelector> from_complex;
    if (parsed_selector.ok && parsed_selector.list.selectors.size() == 1) {
        from_complex =
            parse_view_transition_pseudo_selector(parsed_selector.list.selectors.front());
    }
    check(from_complex && from_complex->kind == ViewTransitionPseudoKind::Old &&
              from_complex->name == "root",
          "complex-selector overload owns the name too");

    check(!parse_view_transition_pseudo_selector("::view-transition-group"),
          "a view-transition pseudo needs a name");
    check(!parse_view_transition_pseudo_selector("::view-transition()"), "empty name rejected");
    check(!parse_view_transition_pseudo_selector("::view-transition(card)"),
          "overlay takes no name");
    check(!parse_view_transition_pseudo_selector("::view-transition-old"), "old needs a name");
    check(!parse_view_transition_pseudo_selector(".card::view-transition-group(card)"),
          "tag/id/class decoration is not a pseudo-element selector");
    check(!parse_view_transition_pseudo_selector("::view-transition-group(card):hover"),
          "extra pseudo-class is not a bare pseudo");
    check(!parse_view_transition_pseudo_selector("::before"), "other pseudo-elements rejected");
    check(!parse_view_transition_pseudo_selector("div::view-transition"), "type selector rejected");

    check(view_transition_pseudo_text(ViewTransitionPseudoKind::Group, "card") ==
              "::view-transition-group(card)",
          "pseudo text round trip");
    check(view_transition_pseudo_text(ViewTransitionPseudoKind::Overlay, "") == "::view-transition",
          "overlay text has no parens");

    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Old, "opacity"),
          "opacity allowed");
    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::New, "transform"),
          "transform allowed");
    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Overlay, "clip-path"),
          "clip-path allowed");
    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "z-index"),
          "z-index allowed");
    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "animation"),
          "animation shorthand allowed");
    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "animation-name"),
          "animation longhand allowed");
    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "--vt-from-x"),
          "custom properties allowed");
    check(view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "width") &&
              view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "height"),
          "width and height allowed on group");
    check(!view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Old, "width") &&
              !view_transition_pseudo_allows_property(ViewTransitionPseudoKind::New, "height"),
          "width and height only on group");
    check(!view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "color"),
          "color disallowed");
    check(!view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group, "background"),
          "background disallowed");
    check(!view_transition_pseudo_allows_property(ViewTransitionPseudoKind::Group,
                                                  "view-transition-name"),
          "view-transition-name is not settable on a pseudo");
}

void test_pseudo_cascade_and_unsupported_properties() {
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "::view-transition { z-index: 0; color: red; }\n"
        "::view-transition-group(root) { animation: root 200ms linear; }\n"
        "::view-transition-old(root), ::view-transition-new(root) { z-index: 2; }\n"
        "::view-transition-group(card) { width: 200px; height: 100px; opacity: 0.5; "
        "transform: translateX(10px); clip-path: inset(0); color: red; }\n"
        "::view-transition-group(card) { width: 120px; background-color: blue; }\n"
        "::view-transition-old(card) { animation: none; opacity: 0.25; color: red; }\n"
        "::view-transition-new(card) { opacity: 0.75; }\n"
        "::view-transition-image-pair(card) { width: 5px; }\n");
    check(sheet.diagnostics().empty(), "the pseudo-element sheet compiles");

    const ViewTransitionPseudoStyle overlay =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Overlay, "");
    check(overlay.has_rule, "overlay matches its rule");
    check(value_of(overlay.style, "z-index") == "0", "overlay z-index cascades");
    check(contains(overlay.unsupported_properties, "color"),
          "unsupported overlay property reported");

    const ViewTransitionPseudoStyle root_old =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Old, "root");
    check(root_old.has_rule && value_of(root_old.style, "z-index") == "2",
          "old(root) matches the shared rule");
    const ViewTransitionPseudoStyle root_new =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::New, "root");
    check(root_new.has_rule && value_of(root_new.style, "z-index") == "2", "new(root) z-index");

    const ViewTransitionPseudoStyle group =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Group, "card");
    check(group.has_rule, "group(card) matches its rules");
    check(value_of(group.style, "width") == "120px", "later rule overrides width");
    check(value_of(group.style, "height") == "100px", "height from the first rule survives");
    check(value_of(group.style, "opacity") == "0.5", "developer opacity survives");
    check(value_of(group.style, "transform") == "translateX(10px)", "developer transform survives");
    check(value_of(group.style, "clip-path") == "inset(0)", "developer clip-path survives");
    check(contains(group.unsupported_properties, "color"), "group color is unsupported");
    check(contains(group.unsupported_properties, "background-color"),
          "group background-color is unsupported");
    check(group.unsupported_properties.size() == 2, "unsupported properties are deduplicated");

    const ViewTransitionPseudoStyle old_card =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Old, "card");
    check(old_card.has_rule && value_of(old_card.style, "opacity") == "0.25", "old(card) opacity");
    check(value_of(old_card.style, "animation-name") == "none" ||
              value_of(old_card.style, "animation-name") == "<absent>",
          "old(card) animation:none parses");
    check(contains(old_card.unsupported_properties, "color"), "color unsupported on old");
    check(!contains(old_card.unsupported_properties, "animation"), "animation is allowed on old");

    const ViewTransitionPseudoStyle new_card =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::New, "card");
    check(new_card.has_rule && value_of(new_card.style, "opacity") == "0.75", "new(card) opacity");

    const ViewTransitionPseudoStyle pair =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::ImagePair, "card");
    check(pair.has_rule, "image-pair(card) matches");
    check(contains(pair.unsupported_properties, "width"), "width unsupported on image-pair");

    const ViewTransitionPseudoStyle absent =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::New, "missing");
    check(!absent.has_rule, "a name with no rule reports has_rule false");
}

void test_group_vars_and_developer_override() {
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "::view-transition-group(card) { width: var(--vt-to-w); --vt-from-x: 9px; }\n"
        "::view-transition-old(card) { --vt-from-x: var(--vt-from-x); }\n");
    check(sheet.diagnostics().empty(), "group var sheet compiles");
    ViewTransitionGroupVars vars;
    vars.from_x = 10.0f;
    vars.from_y = 20.5f;
    vars.from_w = 100.0f;
    vars.from_h = 50.0f;
    vars.to_x = 110.0f;
    vars.to_w = 200.0f;
    const ViewTransitionPseudoStyle group =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Group, "card", &vars);
    check(value_of(group.style, "--vt-from-x") == "9px",
          "a developer custom property overrides the framework value");
    check(value_of(group.style, "--vt-from-y") == "20.5px", "from-y is injected");
    check(value_of(group.style, "--vt-from-h") == "50px", "from-h is injected");
    check(value_of(group.style, "--vt-to-x") == "110px", "to-x is injected");
    check(value_of(group.style, "--vt-to-w") == "200px", "to-w is injected");
    check(value_of(group.style, "--vt-to-h") == "<absent>",
          "an absent rectangle side omits the property");
    check(value_of(group.style, "width") == "200px",
          "var() in a developer rule reads the injected custom property");

    // Without group vars the framework does not inject any custom property.
    const ViewTransitionPseudoStyle plain =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Group, "card");
    check(value_of(plain.style, "--vt-from-y") == "<absent>",
          "no group vars means no injected properties");
    // Vars are only injected on the group pseudo-element, never on old/new.
    const ViewTransitionPseudoStyle old =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Old, "card", &vars);
    check(value_of(old.style, "--vt-from-y") == "<absent>", "vars are not injected on old");
}

void test_css_properties_registry_and_supports() {
    const style::PropertyRegistry registry;
    const auto accepts = [&](const char* property, const std::string& value) {
        const style::PropertyExpansionResult result =
            registry.expand(style::Declaration{property, value, false, 0});
        return result.diagnostics.empty() && !result.declarations.empty();
    };
    check(accepts("view-transition-name", "card") && accepts("view-transition-name", "none") &&
              accepts("view-transition-name", "title-1"),
          "view-transition-name grammar accepts identifiers and none");
    check(!accepts("view-transition-name", "root") && !accepts("view-transition-name", "a b") &&
              !accepts("view-transition-name", "123"),
          "view-transition-name rejects root, spaces and leading digits");
    check(accepts("view-transition-fit", "auto") && accepts("view-transition-fit", "fill") &&
              accepts("view-transition-fit", "cover") && accepts("view-transition-fit", "contain"),
          "view-transition-fit grammar");
    check(!accepts("view-transition-fit", "stretch") &&
              !accepts("view-transition-fit", "auto cover"),
          "view-transition-fit rejects unknown values");
    check(accepts("view-transition-clip", "none") &&
              accepts("view-transition-clip", "common-ancestor"),
          "view-transition-clip grammar");
    check(!accepts("view-transition-clip", "parent"), "view-transition-clip rejects unknown");

    for (const char* property :
         {"view-transition-name", "view-transition-fit", "view-transition-clip"}) {
        const style::PropertyInfo* info = registry.find(property);
        check(info != nullptr, std::string(property) + " is registered");
        if (info != nullptr) {
            check(!info->inherited, std::string(property) + " is not inherited");
        }
    }
    const style::PropertyInfo* name_info = registry.find("view-transition-name");
    check(name_info != nullptr && name_info->initial == "none", "name initial is none");
    const style::PropertyInfo* fit_info = registry.find("view-transition-fit");
    check(fit_info != nullptr && fit_info->initial == "auto", "fit initial is auto");
    const style::PropertyInfo* clip_info = registry.find("view-transition-clip");
    check(clip_info != nullptr && clip_info->initial == "none", "clip initial is none");

    const style::SupportsParseResult name_support =
        style::parse_supports_condition("(view-transition-name: card)");
    check(name_support.ok && style::evaluate_supports(name_support.condition, registry),
          "@supports accepts view-transition-name");
    const style::SupportsParseResult fit_support =
        style::parse_supports_condition("(view-transition-fit: cover)");
    check(fit_support.ok && style::evaluate_supports(fit_support.condition, registry),
          "@supports accepts view-transition-fit");
    const style::SupportsParseResult selector_support =
        style::parse_supports_condition("selector(::view-transition-group(card))");
    check(selector_support.ok && style::evaluate_supports(selector_support.condition, registry),
          "@supports selector accepts view-transition pseudo-elements");

    // Cascade through a real stylesheet: values and default initial are computed on the node.
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        ".card { --name: hero; view-transition-name: var(--name); view-transition-fit: cover; "
        "view-transition-clip: common-ancestor; }\n");
    check(sheet.diagnostics().empty(), "the properties compile through a stylesheet");
    style::StyleNode node;
    node.set_classes({"card"});
    const style::ComputedStyle computed = sheet.compute(node, nullptr);
    check(value_of(computed, "view-transition-name") == "hero", "var() resolves to the name");
    check(value_of(computed, "view-transition-fit") == "cover", "fit computes");
    check(value_of(computed, "view-transition-clip") == "common-ancestor", "clip computes");
    style::StyleNode plain;
    const style::ComputedStyle defaulted = sheet.compute(plain, nullptr);
    check(value_of(defaulted, "view-transition-name") == "none", "name defaults to none");
    check(value_of(defaulted, "view-transition-fit") == "auto", "fit defaults to auto");
    check(value_of(defaulted, "view-transition-clip") == "none", "clip defaults to none");
}

double number_of(const style::ComputedStyle& computed, std::string_view property) {
    const std::string text = value_of(computed, property);
    char* end = nullptr;
    const double value = std::strtod(text.c_str(), &end);
    return end != text.c_str() && *end == '\0' ? value : -1.0;
}

void test_pseudo_root_vars_and_keyframe_overrides() {
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        "::view-transition-old(root) { opacity: 0.25; animation: fade var(--vt-duration) linear "
        "both; }\n"
        "::view-transition-new(root) { opacity: 0.75; animation: none; }\n"
        "::view-transition-new(root) { animation-name: reveal; animation-duration: 200ms; "
        "animation-timing-function: linear; animation-fill-mode: both; }\n"
        "@keyframes fade { from { opacity: 0; } to { opacity: 1; } }\n"
        "@keyframes reveal { from { clip-path: circle(0px at var(--vt-x) var(--vt-y)); } "
        "to { clip-path: circle(var(--vt-r) at var(--vt-x) var(--vt-y)); } }\n");
    check(sheet.diagnostics().empty(), "the keyframe override sheet compiles");

    ViewTransitionVars vars;
    vars.x = 10.0f;
    vars.y = 20.0f;
    vars.r = 50.0f;
    vars.w = 400.0f;
    vars.h = 300.0f;
    vars.duration_ms = 200.0f;
    vars.progress = 0.5f;
    vars.elapsed_ms = 100.0;

    const ViewTransitionPseudoStyle old_half =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Old, "root", vars);
    check(old_half.has_rule, "old(root) matches the keyframe rule");
    check(value_of(old_half.style, "--vt-x") == "10px" &&
              value_of(old_half.style, "--vt-y") == "20px" &&
              value_of(old_half.style, "--vt-w") == "400px" &&
              value_of(old_half.style, "--vt-duration") == "200ms" &&
              value_of(old_half.style, "--vt-progress") == "0.5",
          "root --vt-* custom properties are injected");
    check(std::abs(number_of(old_half.style, "opacity") - 0.5) < 0.01,
          "the old(root) keyframe overrides the static opacity at half time");

    vars.elapsed_ms = 0.0;
    const ViewTransitionPseudoStyle old_start =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Old, "root", vars);
    check(std::abs(number_of(old_start.style, "opacity")) < 0.01,
          "the old(root) keyframe starts at its from value");
    vars.elapsed_ms = 200.0;
    const ViewTransitionPseudoStyle old_end =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Old, "root", vars);
    check(std::abs(number_of(old_end.style, "opacity") - 1.0) < 0.01,
          "the old(root) keyframe ends at its to value");

    vars.elapsed_ms = 100.0;
    const ViewTransitionPseudoStyle fresh =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::New, "root", vars);
    check(std::abs(number_of(fresh.style, "opacity") - 0.75) < 0.01,
          "animation:none keeps the static opacity");
    const std::string clip = value_of(fresh.style, "clip-path");
    check(clip.find("circle(") != std::string::npos && clip.find("25px") != std::string::npos &&
              clip.find("10px 20px") != std::string::npos,
          "keyframe clip-path resolves var() and interpolates the radius");

    const ViewTransitionPseudoStyle static_only =
        compute_view_transition_pseudo_style(sheet, ViewTransitionPseudoKind::Old, "root");
    check(std::abs(number_of(static_only.style, "opacity") - 0.25) < 0.01 &&
              value_of(static_only.style, "--vt-x") == "<absent>",
          "the static resolver neither injects vars nor samples animations");
}

// The resolver runs per frame, so a compiled rule carries its parsed selectors (issue #1942).
void test_rules_keep_transition_selectors() {
    const style::CompiledStyleSheet sheet = style::compile_stylesheet(
        ".card { color: red; } ::view-transition-old(root) { opacity: 0; }");
    check(sheet.rules().size() == 2, "both rules compile");
    check(sheet.rules()[0].transition_selectors == nullptr, "an ordinary rule keeps none");
    check(sheet.rules()[1].transition_selectors != nullptr, "a transition rule keeps them");
}

} // namespace

int main() {
    test_rules_keep_transition_selectors();
    test_selectors_and_allowed_properties();
    test_pseudo_cascade_and_unsupported_properties();
    test_group_vars_and_developer_override();
    test_css_properties_registry_and_supports();
    test_pseudo_root_vars_and_keyframe_overrides();
    if (failures != 0) {
        tessera::testing::err() << "view_transition_pseudo_style: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}
