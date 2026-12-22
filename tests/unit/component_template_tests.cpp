// SPDX-License-Identifier: MIT

// The Phase 0 data-driven tree (ADR-149, issue #1893): one row per node builds the same scene the
// generated straight-line `build()` used to.

#include "tessera/foundation/value/static_names.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/component_template.hpp"
#include "tessera/ui/scene/constant_props.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using tessera::ui::AriaRole;
using tessera::ui::ComponentTemplateNode;
using tessera::ui::ElementKind;
using tessera::ui::instantiate_component;
using tessera::ui::Node;
using tessera::ui::style::install_static_symbols;
using tessera::ui::style::kClassList;
using tessera::ui::style::kSymbol;
using tessera::ui::style::StaticSymbolEntry;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "component_template: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    constexpr std::array<StaticSymbolEntry, 1> symbols = {{{"Button", kSymbol<"Button">}}};
    if (!expect(install_static_symbols(symbols), "the static symbol table installs")) {
        return 1;
    }

    // card > (title, body); body is a Text child attached to the card through its row index.
    constexpr std::array<ComponentTemplateNode, 3> rows = {{
        {.parent = 0,
         .element = ElementKind::View,
         .class_list = kClassList<"card">,
         .node_id = 10,
         .automation_id = 100,
         .role = AriaRole::Generic,
         .has_role = true,
         .text = {}},
        {.parent = 1,
         .element = ElementKind::Text,
         .class_list = kClassList<"title">,
         .node_id = 11,
         .automation_id = 101,
         .role = AriaRole::Text,
         .has_role = true,
         .text = "Hello"},
        {.parent = 1,
         .element = ElementKind::Text,
         .node_id = 12,
         .automation_id = 102,
         .has_role = false,
         .text = "Body"},
    }};

    Node root(1);
    Node* created[rows.size()] = {};
    instantiate_component(std::span<const ComponentTemplateNode>(rows), root, 1000, created);

    if (!expect(root.children().size() == 1, "the root gets the one top-level row") ||
        !expect(created[0] != nullptr && created[1] != nullptr && created[2] != nullptr,
                "every row created a node") ||
        !expect(created[0]->parent() == &root, "row 0 attaches to the root") ||
        !expect(created[1]->parent() == created[0] && created[2]->parent() == created[0],
                "rows 1 and 2 attach to row 0") ||
        !expect(created[0]->children().size() == 2, "the card holds its two text rows") ||
        !expect(created[0]->id() == 1010 && created[1]->id() == 1011 && created[2]->id() == 1012,
                "the id base is added to every row id") ||
        !expect(created[0]->element_kind() == ElementKind::View, "row 0 is a View") ||
        !expect(created[1]->element_kind() == ElementKind::Text, "row 1 is Text") ||
        !expect(created[2]->element_kind() == ElementKind::Text, "row 2 is Text") ||
        !expect(created[0]->class_list() == kClassList<"card">, "row 0 carries its class list") ||
        !expect(created[1]->class_list() == kClassList<"title">, "row 1 carries its class list") ||
        !expect(created[0]->automation_id() == 100, "the automation id is copied") ||
        !expect(created[1]->paint_data().has_value() && created[1]->paint_data()->text == "Hello",
                "row 1 paints its text") ||
        !expect(created[2]->paint_data().has_value() && created[2]->paint_data()->text == "Body",
                "row 2 paints its text") ||
        !expect(created[1]->role() == "text", "row 1 sets its role")) {
        return 1;
    }

    // A row that names a later row as its parent is malformed; it is skipped, never attached to a
    // wrong node, and its entry is null.
    constexpr std::array<ComponentTemplateNode, 2> bad = {{
        {.parent = 2, .element = ElementKind::View, .node_id = 1},
        {.parent = 0, .element = ElementKind::View, .node_id = 2},
    }};
    Node bad_root(2);
    Node* bad_created[bad.size()] = {};
    instantiate_component(std::span<const ComponentTemplateNode>(bad), bad_root, 0, bad_created);
    if (!expect(bad_created[0] == nullptr, "a forward-parent row is skipped") ||
        !expect(bad_created[1] != nullptr && bad_root.children().size() == 1,
                "the valid row still attaches to the root")) {
        return 1;
    }

    // A component row names its child type without interning on the build path.
    constexpr std::array<ComponentTemplateNode, 1> component = {{
        {.parent = 0,
         .element = ElementKind::Component,
         .component_name = kSymbol<"Button">,
         .node_id = 1},
    }};
    Node component_root(3);
    instantiate_component(std::span<const ComponentTemplateNode>(component), component_root, 0);
    if (!expect(component_root.children().size() == 1 &&
                    component_root.children().front()->component_name() == "Button",
                "a component row sets its component name")) {
        return 1;
    }

    // The constant props of a child: assigned over whatever the member held.
    std::string label = "old";
    tessera::ui::assign_constant(label, "Beta");
    std::vector<std::string> tags = {"x", "y", "z"};
    constexpr std::string_view values[] = {"a", "b"};
    tessera::ui::assign_constant(tags, values);
    if (!expect(label == "Beta" && tags == std::vector<std::string>{"a", "b"},
                "assign_constant replaces the value")) {
        return 1;
    }

    return 0;
}
