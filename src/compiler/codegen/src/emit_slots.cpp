// SPDX-License-Identifier: MIT

// Named and indexed slots in generated C++ (ADR-131, docs/specs/ir-v1-slots.md): the slot list of a
// component, the build() parameters, which slots record their position, direct forwards, and the
// header members. The `children` slot keeps the members and the bytes it had before (#1171).

#include "emit_multi_root.hpp"
#include "emit_slots.hpp"

#include <algorithm>
#include <string>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

bool any_node(const ir::Node& node, const auto& test) {
    if (test(node)) {
        return true;
    }
    for (const ir::Node& child : node.children) {
        if (any_node(child, test)) {
            return true;
        }
    }
    return (node.fallback && any_node(*node.fallback, test)) ||
           (node.item_template && any_node(*node.item_template, test));
}

// True when the Slot `name` has a conditional or list sibling, so its index among its siblings
// moves at run time and the callee's own walk records it (#1180).
bool slot_has_dynamic_siblings(const ir::IrModule& module, const ir::Node& root,
                               std::string_view name) {
    return any_node(root, [&](const ir::Node& parent) {
        const bool holds =
            std::any_of(parent.children.begin(), parent.children.end(), [&](const ir::Node& child) {
                return child.kind == ir::NodeKind::Slot && child.name == name && !child.slot_index;
            });
        return holds && std::any_of(parent.children.begin(), parent.children.end(),
                                    [&](const ir::Node& sibling) {
                                        // ADR-133: a multi-root instance whose count changes.
                                        const RootShape shape =
                                            instance_root_shape(&module, sibling);
                                        return sibling.condition || sibling.loop.has_value() ||
                                               (shape.multi && shape.dynamic);
                                    });
    });
}

// A conditional or list directly in the content of slot `name` of an instance of `id`.
bool targets_with_dynamic_slot(const ir::Node& root, std::string_view id, std::string_view name) {
    return any_node(root, [&](const ir::Node& node) {
        return node.kind == ir::NodeKind::Component && node.component == id &&
               std::any_of(node.children.begin(), node.children.end(), [&](const ir::Node& child) {
                   return child.slot == name && (child.condition || child.loop.has_value());
               });
    });
}

// The own slots an owner forwards directly into slot `name` of an instance of `id`.
void direct_forwards_into(const ir::Node& root, std::string_view id, std::string_view name,
                          std::vector<std::string>& own) {
    (void)any_node(root, [&](const ir::Node& node) {
        if (node.kind == ir::NodeKind::Component && node.component == id) {
            for (const ir::Node& child : node.children) {
                if (child.kind == ir::NodeKind::Slot && child.slot == name) {
                    own.push_back(child.name);
                }
            }
        }
        return false;
    });
}

bool find_forward(const ir::IrModule* module, const ir::Node& node, std::string_view name,
                  unsigned& ordinal, DirectForward& out) {
    const unsigned self = ++ordinal;
    if (node.kind == ir::NodeKind::Component) {
        for (const ir::Node& child : node.children) {
            if (child.kind != ir::NodeKind::Slot || child.name != name || child.slot_index) {
                continue;
            }
            out.ordinal = self;
            out.inner = child.slot;
            bool seen = false;
            for (const ir::Node& sibling : node.children) {
                if (&sibling == &child) {
                    seen = true;
                } else if (sibling.slot == child.slot) {
                    // A multi-root sibling puts its fixed root count in the slot (ADR-133).
                    const std::size_t nodes = instance_root_shape(module, sibling).count;
                    out.before += seen ? 0 : nodes;
                    out.others += nodes;
                }
            }
            return true;
        }
    }
    for (const ir::Node& child : node.children) {
        if (find_forward(module, child, name, ordinal, out)) {
            return true;
        }
    }
    return (node.fallback && find_forward(module, *node.fallback, name, ordinal, out)) ||
           (node.item_template && find_forward(module, *node.item_template, name, ordinal, out));
}

} // namespace

std::vector<SlotParam> slot_params(const ir::Component& component) {
    std::vector<SlotParam> params;
    for (const ir::Prop& prop : component.props) {
        if (prop.name == "children" && prop.type == "children") {
            params.insert(params.begin(), SlotParam{std::string(), false});
        } else if (prop.type == "element" || prop.type == "list<element>") {
            params.push_back(SlotParam{prop.name, prop.type == "list<element>"});
        }
    }
    return params;
}

bool component_takes_slots(const ir::Component& component) {
    return !slot_params(component).empty();
}

std::string_view slot_type(const ir::Component& component, std::string_view name) {
    for (const ir::Prop& prop : component.props) {
        if (name.empty()
                ? prop.name == "children" && prop.type == "children"
                : prop.name == name && (prop.type == "element" || prop.type == "list<element>")) {
            return prop.type;
        }
    }
    return {};
}

std::string slot_ident(std::string_view name) {
    return name.empty() ? std::string("slot") : "slot_" + std::string(name);
}

std::string slot_entries_count(const ir::Expr& expr, const ir::Component& component) {
    if (expr.kind != ir::ExprKind::Ref || expr.id.rfind("prop::", 0) != 0) {
        return {};
    }
    for (const ir::Prop& prop : component.props) {
        if ("prop::" + prop.name == expr.id && prop.type == "list<element>") {
            return slot_ident(prop.name) + "_entries_";
        }
    }
    return {};
}

std::string slot_parameter_list(const ir::Component& component) {
    std::string list;
    for (const SlotParam& param : slot_params(component)) {
        list += (list.empty() ? "" : ", ");
        list += "std::vector<std::unique_ptr<tessera::ui::Node>> " + slot_ident(param.name);
    }
    return list;
}

std::string caller_slot_vector(unsigned ordinal, std::string_view name) {
    return "slot_" + std::to_string(ordinal) + (name.empty() ? "" : "_" + std::string(name));
}

bool tree_places_slot(const ir::Node& root, std::string_view name) {
    return any_node(root, [&](const ir::Node& node) {
        return node.kind == ir::NodeKind::Slot && node.name == name;
    });
}

bool slot_needs_position(const ir::IrModule& module, const ir::Component& component,
                         std::string_view name) {
    const std::string_view type = slot_type(component, name);
    if (type.empty() || type == "list<element>") {
        return false; // an indexed slot's entries are attached by the callee's own walk
    }
    if (slot_has_dynamic_siblings(module, component.root, name)) {
        return true;
    }
    for (const ir::Component& owner : module.components) {
        if (targets_with_dynamic_slot(owner.root, component.id, name)) {
            return true;
        }
        std::vector<std::string> own;
        direct_forwards_into(owner.root, component.id, name, own);
        for (const std::string& forwarded : own) {
            if (&owner != &component && slot_needs_position(module, owner, forwarded)) {
                return true;
            }
        }
    }
    return false;
}

std::optional<DirectForward> find_direct_forward(const ir::Component& component,
                                                 std::string_view name,
                                                 const ir::IrModule* module) {
    DirectForward forward;
    unsigned ordinal = 0;
    if (!find_forward(module, component.root, name, ordinal, forward)) {
        return std::nullopt;
    }
    return forward;
}

void emit_slot_members(CppWriter& writer, const ir::IrModule& module,
                       const ir::Component& component) {
    for (const SlotParam& param : slot_params(component)) {
        const std::string ident = slot_ident(param.name);
        if (param.indexed) {
            writer.line("// Indexed slot `" + param.name +
                        "` (ADR-131): the caller's entries, owned here while detached;");
            writer.line("// apply_state() attaches the one at the index.");
            writer.line("std::vector<std::unique_ptr<tessera::ui::Node>> " + ident + "_owned_;");
            writer.line("// The entry count (`" + param.name +
                        ".length`, issue #1610), fixed when build() takes the entries.");
            writer.line("std::int32_t " + ident + "_entries_ = 0;");
            writer.line("std::vector<tessera::ui::Node*> " + ident + "_live_;");
            writer.line("int " + ident + "_shown_ = -1;");
            continue;
        }
        if (!slot_needs_position(module, component, param.name)) {
            continue;
        }
        if (const std::optional<DirectForward> forward =
                find_direct_forward(component, param.name, &module)) {
            // The content lands in the inner instance's slot, so its position is the inner one
            // plus the static nodes before it (ADR-131 decision 5).
            const std::string inner = "this->" + instance_member(forward->ordinal);
            const std::string inner_ident = slot_ident(forward->inner);
            writer.line("// `" + (param.name.empty() ? std::string("children") : param.name) +
                        "` is forwarded into the slot of `" + instance_member(forward->ordinal) +
                        "`: its position is that slot's.");
            writer.line("std::size_t " + ident + "_count_ = 0;");
            writer.line("tessera::ui::Node* " + ident + "_parent() const {");
            writer.line("    return " + inner + "." + inner_ident + "_parent();");
            writer.line("}");
            writer.line("std::size_t " + ident + "_index() const {");
            writer.line("    return " + inner + "." + inner_ident + "_index() + " +
                        std::to_string(forward->before) + ";");
            writer.line("}");
            writer.line("void set_" + ident + "_count(std::size_t count) {");
            writer.line("    " + ident + "_count_ = count;");
            writer.line("    " + inner + ".set_" + inner_ident + "_count(count + " +
                        std::to_string(forward->others) + ");");
            writer.line("}");
            continue;
        }
        writer.line(
            "// A caller puts a conditional or list directly in the slot (#1171, #1179), or");
        writer.line("// the Slot has dynamic siblings (#1180): where the Slot sits and how many");
        writer.line("// nodes it holds, so the caller attaches in place and this walk skips it.");
        writer.line("tessera::ui::Node* " + ident + "_parent_ = nullptr;");
        writer.line("std::size_t " + ident + "_index_ = 0;");
        writer.line("std::size_t " + ident + "_count_ = 0;");
        writer.line("tessera::ui::Node* " + ident + "_parent() const {");
        writer.line("    return " + ident + "_parent_;");
        writer.line("}");
        writer.line("std::size_t " + ident + "_index() const {");
        writer.line("    return " + ident + "_index_;");
        writer.line("}");
        writer.line("void set_" + ident + "_count(std::size_t count) {");
        writer.line("    " + ident + "_count_ = count;");
        writer.line("}");
    }
}

} // namespace tessera::compiler::codegen::internal
