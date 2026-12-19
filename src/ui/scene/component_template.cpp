// SPDX-License-Identifier: MIT

// See component_template.hpp (ADR-149 Phase 0).

#include "tessera/ui/scene/component_template.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <memory>
#include <optional>

namespace tessera::ui {

void instantiate_component(std::span<const ComponentTemplateNode> rows, Node& root,
                           std::uint64_t ids, Node** created) {
    // `parents[i]` is what row i+1 attaches to. Row 0 is not a node: the first row's parent is the
    // root. Keeping it as an indexable array avoids a second pass.
    for (std::size_t i = 0; i < rows.size(); ++i) {
        const ComponentTemplateNode& row = rows[i];
        Node* parent = &root;
        if (row.parent != 0) {
            if (row.parent > i) {
                // A forward or self parent: the table is malformed. Never attach to a wrong node;
                // leave the row unattached and report it through the null entry.
                if (created != nullptr) {
                    created[i] = nullptr;
                }
                continue;
            }
            parent = created != nullptr ? created[row.parent - 1] : nullptr;
            if (parent == nullptr) {
                // Without an output array an intermediate parent cannot be found. The emitter only
                // uses parents when it asks for the array, so this is a caller error.
                continue;
            }
        }
        auto node = std::make_unique<Node>(static_cast<NodeId>(ids + row.node_id));
        if (row.element_name.empty()) {
            node->set_element_kind(row.element);
        } else {
            node->set_element_kind(row.element_name);
        }
        if (row.class_list != style::ClassList::None) {
            node->set_class_name(row.class_list);
        }
        if (row.component_name != style::Symbol::None) {
            node->set_component_name(row.component_name);
        }
        if (row.automation_id != 0) {
            node->set_automation_id(row.automation_id);
        }
        if (row.has_role) {
            node->set_role(row.role);
        }
        if (!row.text.empty() || row.element == ElementKind::Text) {
            PaintData paint;
            paint.text = std::string(row.text);
            node->set_paint_data(std::move(paint));
        }
        Node* raw = node.get();
        parent->add_child(std::move(node));
        if (created != nullptr) {
            created[i] = raw;
        }
    }
}

} // namespace tessera::ui
