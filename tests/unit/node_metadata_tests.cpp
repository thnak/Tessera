// SPDX-License-Identifier: MIT

// Scene node element metadata (docs/design/scene-graph.md section 5): get/set/clear, dirty-style
// coupling, no-op-on-unchanged, borrowed view length caps and the accessibility pair cap. No GPU.

#include "tessera/foundation/value/symbol.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"
#include "tessera/ui/virtual/inline_px.hpp"

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

std::string long_text(std::size_t size) {
    return std::string(size, 'x');
}

void test_element_kind() {
    ui::Node node(1);
    check(node.element_kind().empty(), "a fresh node has no element kind");
    node.set_element_kind("View");
    check_eq(node.element_kind(), "View", "element kind is read back");
    node.set_element_kind(long_text(ui::Node::kMaxMetadataBytes + 4));
    check(node.element_kind().name().size() == ui::Node::kMaxMetadataBytes,
          "element kind is truncated to the byte cap");
    check(node.dirty() == ui::Dirty::Clean, "element kind does not invalidate style or layout");
}

void test_id_and_class_dirty() {
    ui::Node node(1);
    node.clear_dirty(ui::Dirty::All);
    node.set_element_id("root");
    check_eq(node.element_id(), "root", "id is read back");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "setting an id marks Dirty::Style");

    node.clear_dirty(ui::Dirty::All);
    node.set_element_id("root");
    check(node.dirty() == ui::Dirty::Clean, "setting the same id is a no-op");

    node.set_element_id("other");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "a new id marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    node.clear_element_id();
    check(node.element_id().empty() && ui::has_flag(node.dirty(), ui::Dirty::Style),
          "clearing an id works and marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    node.clear_element_id();
    check(node.dirty() == ui::Dirty::Clean, "clearing an empty id is a no-op");

    node.set_class_name("box wide");
    check_eq(node.class_name(), "box wide", "className is read back");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "setting className marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    node.set_class_name("box wide");
    check(node.dirty() == ui::Dirty::Clean, "setting the same className is a no-op");
    node.set_class_name(long_text(ui::Node::kMaxClassListBytes - 4));
    check(node.class_name().size() == ui::Node::kMaxClassListBytes - 4,
          "a long utility-class list is kept whole");
    node.set_class_name(long_text(ui::Node::kMaxClassListBytes + 4));
    check(node.class_name().size() == ui::Node::kMaxClassListBytes,
          "className is truncated to the byte cap");
    node.clear_dirty(ui::Dirty::All);
    node.clear_class_name();
    check(node.class_name().empty() && ui::has_flag(node.dirty(), ui::Dirty::Style),
          "clearing className works and marks Dirty::Style");
}

// Text going from empty to non-empty re-runs layout (an empty text leaf has no measured size, so
// its new text would never paint); every other payload change stays paint-only.
void test_paint_data_dirty() {
    ui::Node node(1);
    const auto make = [](std::string text) {
        ui::PaintData data;
        data.kind = ui::PaintKind::Text;
        data.text = std::move(text);
        return data;
    };
    node.set_paint_data(make(""));
    node.clear_dirty(ui::Dirty::All);

    node.set_paint_data(make("[x]"));
    check(ui::has_flag(node.dirty(), ui::Dirty::Layout) &&
              ui::has_flag(node.dirty(), ui::Dirty::Paint),
          "empty -> non-empty text marks Dirty::Layout and Dirty::Paint");

    node.clear_dirty(ui::Dirty::All);
    node.set_paint_data(make("[ ]"));
    check(ui::has_flag(node.dirty(), ui::Dirty::Paint) &&
              !ui::has_flag(node.dirty(), ui::Dirty::Layout),
          "non-empty -> non-empty text stays paint-only");

    node.clear_dirty(ui::Dirty::All);
    node.set_paint_data(make(""));
    check(ui::has_flag(node.dirty(), ui::Dirty::Layout),
          "non-empty -> empty text marks Dirty::Layout");

    node.clear_dirty(ui::Dirty::All);
    node.set_paint_data(make(""));
    check(node.dirty() == ui::Dirty::Clean, "the same payload is a no-op");

    ui::Node fresh(2);
    fresh.clear_dirty(ui::Dirty::All);
    fresh.set_paint_data(make("A"));
    check(!ui::has_flag(fresh.dirty(), ui::Dirty::Layout),
          "a first payload on a node stays paint-only");
}

// Registered longhands go through the typed setter; `gap` expands to its two longhands, and an
// unregistered name keeps the borrowed-text fallback.
void test_inline_px() {
    ui::Node node(1);
    ui::virtualization::InlinePx lead;
    const auto px_value = [&node]() {
        const auto declarations = node.inline_style();
        if (declarations.size() != 1 || !declarations[0].is_typed()) {
            return -1.0f;
        }
        return declarations[0].typed().as_float();
    };
    lead.apply(node, "padding-top", 4556.0f);
    check(node.inline_style().size() == 1 && node.inline_style()[0].name() == "padding-top" &&
              node.inline_style()[0].property() == ui::style::PropertyId::PaddingTop &&
              px_value() == 4556.0f,
          "InlinePx writes a typed declaration");
    node.clear_dirty(ui::Dirty::All);
    lead.apply(node, "padding-top", 4556.0f);
    check(node.dirty() == ui::Dirty::Clean, "an unchanged value marks nothing");
    lead.apply(node, "padding-top", 12.5f);
    check(px_value() == 12.5f && ui::has_flag(node.dirty(), ui::Dirty::Style),
          "a new value replaces the old one and marks Dirty::Style");
    lead.apply(node, "padding-top", 4556.0f);
    check(px_value() == 4556.0f, "the value is replaced again");

    ui::Node gap_node(2);
    lead.apply(gap_node, "gap", 8.0f);
    const auto gap = gap_node.inline_style();
    check(gap.size() == 2 &&
              ((gap[0].property() == ui::style::PropertyId::RowGap &&
                gap[1].property() == ui::style::PropertyId::ColumnGap) ||
               (gap[0].property() == ui::style::PropertyId::ColumnGap &&
                gap[1].property() == ui::style::PropertyId::RowGap)) &&
              gap[0].typed().as_float() == 8.0f && gap[1].typed().as_float() == 8.0f,
          "gap expands to typed row-gap and column-gap");

    // An unregistered name keeps the borrowed-text fallback; the node's value view must point into
    // the helper's stable buffer rather than the stack formatting array (issue #1560).
    ui::Node custom_node(3);
    lead.apply(custom_node, "--gap-x", 12.5f);
    const auto custom = custom_node.inline_style();
    check(custom.size() == 1 && !custom[0].is_typed() && custom[0].name() == "--gap-x" &&
              custom[0].value() == "12.50px",
          "an unregistered property keeps a stable borrowed-text declaration");
    custom_node.clear_dirty(ui::Dirty::All);
    lead.apply(custom_node, "--gap-x", 20.0f);
    check(custom_node.inline_style().size() == 1 &&
              custom_node.inline_style()[0].value() == "20.00px" &&
              ui::has_flag(custom_node.dirty(), ui::Dirty::Style),
          "the fallback replaces its text and marks Dirty::Style");
}

void test_automation_and_role() {
    ui::Node node(1);
    check(node.automation_id() == 0, "automationId 0 means unset");
    node.set_automation_id(42);
    check(node.automation_id() == 42, "automationId is read back");
    check(node.dirty() == ui::Dirty::Clean, "automationId does not invalidate style or layout");
    node.set_automation_id(42);
    check(node.automation_id() == 42, "setting the same automationId is a no-op");

    node.set_role("button");
    check_eq(node.role(), "button", "role is read back");
    // Selector views read role ([role=...] rules), so a change restyles like a class change;
    // a same-value rewrite stays clean.
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "setting a role marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    node.set_role("button");
    check(node.dirty() == ui::Dirty::Clean, "rewriting the same role is a no-op");
    node.set_role(long_text(ui::Node::kMaxMetadataBytes + 4));
    check(node.role().size() == ui::Node::kMaxMetadataBytes, "role is truncated to the byte cap");
    node.clear_role();
    check(node.role().empty(), "clearing the role works");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "clearing a role marks Dirty::Style");
}

void test_aria_pairs() {
    ui::Node node(1);
    check(node.aria_attributes().empty(), "a fresh node has no aria pairs");

    check(node.set_aria("aria-label", "close"), "adding an aria pair succeeds");
    check(node.aria_attributes().size() == 1, "one pair is stored");
    check_eq(node.aria_attributes()[0].name, "aria-label", "aria name is stored");
    check_eq(node.aria_attributes()[0].value, "close", "aria value is stored");
    // Selector views read aria attributes ([aria-expanded="true"] rules), so a change restyles;
    // a same-value rewrite stays clean (aria-expanded toggling is the canonical case).
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "adding an aria pair marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    check(node.set_aria("aria-label", "close"), "rewriting the same aria value succeeds");
    check(node.dirty() == ui::Dirty::Clean, "rewriting the same aria value is a no-op");

    check(node.set_aria("aria-label", "open"), "replacing an aria value succeeds");
    check(node.aria_attributes().size() == 1, "replacing does not add a pair");
    check_eq(node.aria_attributes()[0].value, "open", "the value is replaced");

    // One pair drops out without disturbing the rest (the dynamic aria value that became empty,
    // Item's aria-selected outside the option form): order is kept, a missing name reports false.
    check(node.set_aria("aria-hidden", "true"), "a second pair is stored");
    check(node.remove_aria("aria-label"), "removing a stored pair reports it");
    check(node.aria_attributes().size() == 1, "one pair remains");
    check_eq(node.aria_attributes()[0].name, "aria-hidden", "the surviving pair is untouched");
    check(!node.remove_aria("aria-label"), "removing an absent pair reports false");
    check(!node.remove_aria("aria-selected"), "removing a never-set pair reports false");

    check(!node.set_aria("", "x"), "an empty aria name is rejected");
    // Metadata views are borrowed: keep the test storage alive for the life of the node. The
    // capacity is reserved up front because a reallocation would move the strings and leave the
    // node holding views into the freed block (ASan reports that as a heap-use-after-free).
    std::vector<std::string> names;
    names.reserve(ui::Node::kMaxAriaPairs);
    for (std::size_t i = 1; i < ui::Node::kMaxAriaPairs; ++i) {
        names.push_back("aria-p" + std::to_string(i));
        check(node.set_aria(names.back(), "v"), "pairs below the cap are accepted");
    }
    check(node.aria_attributes().size() == ui::Node::kMaxAriaPairs, "the pair cap is stored");
    check(!node.set_aria("aria-overflow", "v"), "a pair beyond the cap is rejected");

    node.clear_aria();
    check(node.aria_attributes().empty(), "clearing the aria set works");

    std::string long_name = long_text(ui::Node::kMaxAriaNameBytes + 4);
    node.set_aria(long_name, "v");
    check(node.aria_attributes()[0].name.size() == ui::Node::kMaxAriaNameBytes,
          "aria names are truncated to the name cap");
    std::string long_value = long_text(ui::Node::kMaxAriaValueBytes + 4);
    node.set_aria("aria-long", long_value);
    check(node.aria_attributes()[1].value.size() == ui::Node::kMaxAriaValueBytes,
          "aria values are truncated to the value cap");
    std::string long_href = long_text(ui::kMaxAriaHrefBytes + 4);
    node.set_aria("aria-href", long_href);
    check(node.aria_attributes()[2].value.size() == ui::kMaxAriaHrefBytes,
          "aria-href keeps the longer URL cap");
}

void test_typed_role_and_aria_setters() {
    ui::Node node(1);
    node.set_role(ui::AriaRole::Button);
    check_eq(node.role(), "button", "the role constant stores the canonical spelling");
    check(node.role_kind() == ui::AriaRole::Button, "the role constant parses directly");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "a role constant marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    node.set_role(ui::AriaRole::Button);
    check(node.dirty() == ui::Dirty::Clean, "the same role constant is a no-op");

    const ui::style::Symbol navigation = ui::style::symbols().intern("navigation");
    node.set_role(navigation);
    check_eq(node.role(), "navigation", "a role symbol stores its authored text");
    check(node.role_kind() == ui::AriaRole::Generic, "an unknown role symbol stays Generic");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "a role symbol marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    node.set_role(navigation);
    check(node.dirty() == ui::Dirty::Clean, "the same role symbol is a no-op");

    check(node.set_aria(ui::AriaKey::Label, "close"), "a key setter stores the canonical pair");
    check(node.aria_attributes().size() == 1, "one pair is stored");
    check_eq(node.aria_attributes()[0].name, "aria-label", "the key stores its spelling");
    check_eq(node.aria_attributes()[0].value, "close", "the value is stored");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "a key setter marks Dirty::Style");
    node.clear_dirty(ui::Dirty::All);
    check(node.set_aria(ui::AriaKey::Label, "close"), "the same key value succeeds");
    check(node.dirty() == ui::Dirty::Clean, "the same key value is a no-op");

    check(node.set_aria(ui::AriaKey::Hidden, "true"), "a state key stores its pair");
    check(node.aria_hidden(), "a state key derives its parsed bit");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "a state key marks Dirty::Style");
    check(node.remove_aria(ui::AriaKey::Hidden), "removing a key pair reports it");
    check(!node.aria_hidden(), "removing a key pair clears its bit");
    check(!node.remove_aria(ui::AriaKey::Hidden), "removing an absent key pair reports false");
    check(!node.set_aria(ui::AriaKey::Unknown, "x"), "the unknown key is rejected");
}

// The regression this file exists to pin (review finding): toggling aria-expanded through the
// setter must make an [aria-expanded="true"] rule apply on the next restyle, with no tree
// rebuild and no other edit. Drives the host's real mechanism: the memo keeps the style, the
// setter's Style dirt is what makes prepare_style_tree restyle the subtree (restyle_subtree +
// resolve), and the selector view is re-read from the scene there.
void test_aria_toggle_restyles() {
    ui::Node root(1);
    root.set_element_kind("View");
    auto child = std::make_unique<ui::Node>(2);
    child->set_element_kind("View");
    ui::Node* child_ptr = child.get();
    root.add_child(std::move(child));

    const ui::style::CompiledStyleSheet sheet =
        ui::style::compile_stylesheet("View[aria-expanded=\"true\"] { color: #ff0000; }\n");
    ui::style::SceneStyleTree tree(root);
    tree.begin_memo();
    const ui::style::ComputedStyle& before = tree.resolve(sheet, *child_ptr);
    check(before.find("color") == nullptr || *before.find("color") != "rgb(255, 0, 0)",
          "aria toggle: the expanded rule does not match before the toggle");
    tree.end_memo();

    child_ptr->set_aria("aria-expanded", "true");
    check(ui::has_flag(child_ptr->dirty(), ui::Dirty::Style),
          "aria toggle: the setter marks the node Style-dirty");

    tree.begin_memo(true);
    tree.restyle_subtree(*child_ptr);
    const ui::style::ComputedStyle& after = tree.resolve(sheet, *child_ptr);
    check(after.find("color") != nullptr && *after.find("color") == "rgb(255, 0, 0)",
          "aria toggle: [aria-expanded=true] applies after the toggle");
    tree.end_memo();
}

void test_custom_element_id() {
    ui::Node node(1);
    check(node.custom_element_id().empty(), "a fresh node has no custom element id");
    node.set_custom_element_id("acme.Gauge");
    check_eq(node.custom_element_id(), "acme.Gauge", "the manifest id is read back");
    check(ui::has_flag(node.dirty(), ui::Dirty::Style), "setting the manifest id marks Style");
    node.clear_dirty(ui::Dirty::All);
    node.set_custom_element_id("acme.Gauge");
    check(node.dirty() == ui::Dirty::Clean, "the same manifest id is a no-op");
    node.set_custom_element_id(long_text(ui::Node::kMaxMetadataBytes + 8));
    check(node.custom_element_id().size() == ui::Node::kMaxMetadataBytes,
          "the manifest id is truncated to the metadata byte cap");
}

} // namespace

int main() {
    test_element_kind();
    test_id_and_class_dirty();
    test_paint_data_dirty();
    test_inline_px();
    test_automation_and_role();
    test_aria_pairs();
    test_typed_role_and_aria_setters();
    test_aria_toggle_restyles();
    test_custom_element_id();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "node metadata tests passed\n";
    return 0;
}
