// SPDX-License-Identifier: MIT
//
// Run-time CSS and unit imports in the interpreted tier (issue #1799, ADR-140 section 3.4,
// ADR-141 section 4): a unit's stylesheet is prepared by the existing stylesheet engine at load
// and attached to the unit's subtree; the untrusted profile refuses `@import` and an external
// `url()` as named diagnostics; a host-staged unit can import another unit of the same origin,
// with the import graph checked (cycles, size, the host's source set) before lowering; and the
// compile cache is keyed by a SHA-256 of the graph. Deterministic: no clock, no network.

#include "genui_spike_support.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace genui_test;
namespace ui = tessera::ui;
namespace ui_style = tessera::ui::style;

constexpr std::string_view kRooted = R"tsx(import { useState } from "tessera";
export function A() {
  return (
    <View>
      <View className="wide" aria-label="wide"><Text>w</Text></View>
      <View aria-label="plain"><Text>p</Text></View>
    </View>
  );
}
)tsx";

// The width a computed style declares, as text ("40px"), or empty when it declares none.
std::string_view width_of(const ui_style::ComputedStyle& computed) {
    const ui_style::StyleValue width = computed.find(ui_style::PropertyId::Width);
    return width.has_value() ? *width : std::string_view();
}

void test_a_unit_stylesheet_styles_its_own_subtree() {
    gs::CompileOptions options;
    options.stylesheet = ".wide { width: 40px; height: 20px; }";
    Sandbox box = make(kRooted, options);
    check(box.ok(), "the unit with CSS builds: " + box.error.code + " " + box.error.detail);
    if (!box.ok()) {
        return;
    }
    const auto bounds_of = [&](std::string_view name) {
        for (const auto& node : box.instance->snapshot().nodes) {
            if (node.name == name) {
                return node.bounds;
            }
        }
        return ui::automation::SnapshotBounds{};
    };
    const ui::automation::SnapshotBounds wide = bounds_of("wide");
    check(wide.width == 40.0f && wide.height == 20.0f,
          "the unit's .wide rule sizes its node (got " + std::to_string(wide.width) + "x" +
              std::to_string(wide.height) + ")");
    const ui::automation::SnapshotBounds plain = bounds_of("plain");
    check(plain.width != 40.0f, "the sibling without the class keeps its own width");
    check(box.instance->unit_stylesheet() != nullptr, "the unit owns its resolved sheet");
}

// The attach is scoped to the unit root: the same `View` selector that styles the unit's own root
// does not match a sibling outside it, which is the property an untrusted unit relies on.
void test_a_unit_stylesheet_does_not_leak_to_a_sibling() {
    gs::CompileOptions options;
    options.stylesheet = "View { width: 40px; }";
    auto unit = gs::compile(kRooted, gs::repository_package(), options);
    check(unit.has_value(), "the stylesheet compiles");
    if (!unit) {
        return;
    }
    gs::Instance instance(*unit, style(), {});
    check(!instance.build().has_value(), "the instance builds");
    check(instance.unit_stylesheet() != nullptr, "the resolved sheet exists");

    ui::Node parent(1);
    parent.set_element_kind("View");
    auto unit_child = std::make_unique<ui::Node>(2);
    unit_child->set_element_kind("View");
    ui::Node& unit_root = parent.add_child(std::move(unit_child));
    auto sibling_child = std::make_unique<ui::Node>(3);
    sibling_child->set_element_kind("View");
    ui::Node& sibling = parent.add_child(std::move(sibling_child));

    ui_style::SceneStyleTree tree(parent);
    tree.attach_sheet(unit_root, instance.unit_stylesheet(), ui_style::AttachmentKind::Scoped);
    const ui_style::ComputedStyle inside = tree.compute(style()->sheet(), unit_root);
    const ui_style::ComputedStyle outside = tree.compute(style()->sheet(), sibling);
    check(width_of(inside) == "40px", "the unit's own View takes the unit rule");
    check(width_of(outside) != "40px", "a sibling outside the unit does not");
}

void test_an_import_is_a_named_diagnostic() {
    gs::CompileOptions options;
    options.stylesheet = "@import \"theme.css\";\n.wide { width: 40px; }";
    auto unit = gs::compile(kRooted, gs::repository_package(), options);
    check(!unit.has_value(), "an @import is refused");
    check(!unit.has_value() && unit.error().code == "GENUI_CSS_IMPORT_DENIED",
          "@import is GENUI_CSS_IMPORT_DENIED, got " +
              (unit ? std::string("none") : unit.error().code));
}

void test_an_external_stylesheet_url_is_a_named_diagnostic() {
    gs::CompileOptions options;
    options.stylesheet = ".wide { background-image: url(https://example.com/a.png); }";
    auto unit = gs::compile(kRooted, gs::repository_package(), options);
    check(!unit.has_value(), "an external url() is refused");
    check(!unit.has_value() && unit.error().code == "GENUI_CSS_URL_DENIED",
          "an external url() is GENUI_CSS_URL_DENIED, got " +
              (unit ? std::string("none") : unit.error().code));
    // A relative URL stays inside the host's content and is not the profile's concern.
    gs::CompileOptions relative;
    relative.stylesheet = ".wide { background-image: url(images/a.png); }";
    check(gs::compile(kRooted, gs::repository_package(), relative).has_value(),
          "a relative url() is accepted");
}

void test_a_unit_import_resolves_through_the_host_sources() {
    gs::UnitSources units;
    units.add("ui/Header.tsx", R"tsx(export function Header(props: { title: string }) {
  return <Text>{props.title}</Text>;
})tsx");
    constexpr std::string_view source = R"tsx(import { Header } from "./Header";
export function A() {
  return <Header title="Imported" />;
}
)tsx";
    gs::CompileOptions options;
    options.policy.allow_units = true;
    options.units = &units;
    Sandbox box = make(source, options);
    check(box.ok(), "the relative unit import builds: " + box.error.code + " " + box.error.detail);
    check(box.ok() && has_text(*box.instance, "Imported"), "the imported component renders");

    // The same import without the host's staged units keeps the pre-#1799 refusal.
    gs::CompileOptions denied;
    auto refused = gs::compile(source, gs::repository_package(), denied);
    check(!refused.has_value() && refused.error().code == "GENUI_IMPORT_DENIED",
          "a relative import is denied when the host staged no units");

    // A staged set that does not contain the path is different from a disabled policy.
    gs::UnitSources empty;
    gs::CompileOptions missing;
    missing.policy.allow_units = true;
    missing.units = &empty;
    auto unresolved = gs::compile(source, gs::repository_package(), missing);
    check(!unresolved.has_value() && unresolved.error().code == "GENUI_IMPORT_UNRESOLVED",
          "a missing unit is GENUI_IMPORT_UNRESOLVED");
}

void test_an_import_cycle_is_a_diagnostic() {
    gs::UnitSources units;
    units.add("ui/A.tsx", R"tsx(import { B } from "./B";
export function A() {
  return <B />;
}
)tsx");
    units.add("ui/B.tsx", R"tsx(import { A } from "./A";
export function B() {
  return <A />;
}
)tsx");
    constexpr std::string_view source = R"tsx(import { A } from "./A";
export function Entry() {
  return <A />;
}
)tsx";
    gs::CompileOptions options;
    options.policy.allow_units = true;
    options.units = &units;
    auto unit = gs::compile(source, gs::repository_package(), options);
    check(!unit.has_value(), "a cycle is refused before lowering");
    check(!unit.has_value() && unit.error().code == "GENUI_IMPORT_CYCLE",
          "a cycle is GENUI_IMPORT_CYCLE, got " + (unit ? std::string("none") : unit.error().code));
    check(!unit.has_value() && unit.error().detail.find("ui/A.tsx") != std::string::npos,
          "the diagnostic names the cycle: " + (unit ? std::string("none") : unit.error().detail));
}

void test_the_import_graph_is_bounded() {
    gs::UnitSources units;
    units.add("ui/Header.tsx", "export function Header(props: { title: string }) { return "
                               "<Text>{props.title}</Text>; }\n");
    constexpr std::string_view source = R"tsx(import { Header } from "./Header";
export function A() {
  return <Header title="x" />;
}
)tsx";
    gs::CompileOptions options;
    options.policy.allow_units = true;
    options.units = &units;
    options.limits.max_unit_files = 1; // the entry alone
    auto unit = gs::compile(source, gs::repository_package(), options);
    check(!unit.has_value() && unit.error().code == "GENUI_LIMIT_GRAPH_FILES",
          "the graph file cap is GENUI_LIMIT_GRAPH_FILES, got " +
              (unit ? std::string("none") : unit.error().code));

    gs::CompileOptions bytes;
    bytes.policy.allow_units = true;
    bytes.units = &units;
    bytes.limits.max_unit_graph_bytes = source.size() + 8; // room for the entry, not the callee
    auto big = gs::compile(source, gs::repository_package(), bytes);
    check(!big.has_value() && big.error().code == "GENUI_LIMIT_GRAPH_BYTES",
          "the graph byte cap is GENUI_LIMIT_GRAPH_BYTES, got " +
              (big ? std::string("none") : big.error().code));
}

void test_the_cache_key_covers_the_graph() {
    gs::UnitSources first;
    first.add("ui/Header.tsx", "export function Header() { return <Text>one</Text>; }\n");
    gs::UnitSources second = first;
    second.add("ui/Header.tsx", "export function Header() { return <Text>two</Text>; }\n");
    const gs::Versions versions;
    const gs::CacheKey a = gs::make_key("entry", "", &first, versions);
    const gs::CacheKey b = gs::make_key("entry", "", &first, versions);
    const gs::CacheKey changed = gs::make_key("entry", "", &second, versions);
    const gs::CacheKey styled = gs::make_key("entry", ".x { width: 1px; }", &first, versions);
    check(a == b, "the graph key is a pure function of its inputs");
    check(!(a == changed), "a change to an imported unit changes the key");
    check(!(a == styled), "a change to the unit stylesheet changes the key");
}

void test_a_wake_hits_the_compile_cache_across_a_unit_graph() {
    gs::UnitSources units;
    units.add("ui/Header.tsx", "export function Header() { return <Text>head</Text>; }\n");
    constexpr std::string_view source = R"tsx(import { Header } from "./Header";
export function A() { return <Header />; }
)tsx";
    gs::CompileOptions options;
    options.policy.allow_units = true;
    options.units = &units;
    gs::CompileCache compiled(1u << 20);
    gs::StateCache states(1u << 20);
    gs::Host host(gs::repository_package(), style(), compiled, states);
    gs::WakeReport first;
    auto live = host.wake("m", source, options, {}, first);
    check(live != nullptr && !first.compile_hit, "the first wake compiles the graph");
    if (live == nullptr) {
        return;
    }
    host.sleep("m", gs::Host::key_for(source, options), std::move(live));
    gs::WakeReport second;
    auto woken = host.wake("m", source, options, {}, second);
    check(woken != nullptr && second.compile_hit && host.compile_count() == 1,
          "a second wake hits the graph key");
}

} // namespace

int main() {
    test_a_unit_stylesheet_styles_its_own_subtree();
    test_a_unit_stylesheet_does_not_leak_to_a_sibling();
    test_an_import_is_a_named_diagnostic();
    test_an_external_stylesheet_url_is_a_named_diagnostic();
    test_a_unit_import_resolves_through_the_host_sources();
    test_an_import_cycle_is_a_diagnostic();
    test_the_import_graph_is_bounded();
    test_the_cache_key_covers_the_graph();
    test_a_wake_hits_the_compile_cache_across_a_unit_graph();
    return finish("genui_spike_css_tests");
}
