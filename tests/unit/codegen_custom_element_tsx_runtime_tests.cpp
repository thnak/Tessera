// SPDX-License-Identifier: MIT
//
// CustomElement from TSX, end to end (issue #1432 slice 6). `ElementPage.g.hpp` is generated at
// build time by codegen_custom_element_tsx_emit from a page with a manifest-backed
// `<CustomElement element="Gauge" ...>`; this test builds the generated base, checks the node has
// the CustomElement kind and the manifest id metadata, and checks the common metadata the TSX set.

#include "ElementPage.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

const ui::Node* find_class(const ui::Node& node, std::string_view name) {
    if (node.class_name() == name) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const ui::Node* found = find_class(*child, name); found != nullptr) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

int main() {
    demo::ElementPage page;
    ui::Node root(1);
    page.build(root);
    const ui::Node* gauge = find_class(root, "gauge-box");
    check(gauge != nullptr, "codegen built the CustomElement node");
    if (gauge != nullptr) {
        check(gauge->element_kind() == ui::ElementKind::CustomElement,
              "the node has the CustomElement element kind");
        check(gauge->custom_element_id() == "Gauge", "the manifest id lives on the node");
        bool aria_label = false;
        for (const auto& attribute : gauge->aria_attributes()) {
            if (attribute.name == "aria-label" && attribute.value == "Gauge view") {
                aria_label = true;
            }
        }
        check(aria_label, "common aria-label metadata was emitted");
    }
    if (failures != 0) {
        tessera::testing::err() << "codegen_custom_element_tsx: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "codegen_custom_element_tsx: ok\n";
    return 0;
}
