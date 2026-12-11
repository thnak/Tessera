// SPDX-License-Identifier: MIT

// Slot checks (docs/specs/ir-v1.md section 3.4 and docs/specs/ir-v1-slots.md, ADR-131): the
// `children` slot, named slots (`element` props), indexed slots (`list<element>` props), the slot
// content of a `Component` node, and forwarding a `Slot` into another component's slot content.

#include "validate_internal.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <unordered_set>
#include <variant>

namespace tessera::compiler::ir {
namespace {

const Prop* find_prop(const Component& component, std::string_view name) {
    for (const Prop& prop : component.props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

const Component* find_target(const ValidationContext& context, const Node& node) {
    const auto found = context.components.find(node.component);
    return found == context.components.end() ? nullptr : found->second;
}

std::string slot_label(std::string_view name) {
    return name.empty() ? std::string("the `children` slot") : "slot `" + std::string(name) + "`";
}

} // namespace

bool is_named_slot_type(std::string_view type) {
    return type == "element" || type == "list<element>";
}

void validate_slot_prop(ValidationContext& context, const Prop& prop, const SourceSpan& where) {
    if (!is_named_slot_type(prop.type)) {
        return;
    }
    if (prop.name == "children") {
        return; // reported by the declaration pass: `children` has type `children`
    }
    if (prop.default_value) {
        context.report("TESSERA_IR_SLOT",
                       "prop `" + prop.name + "` is a slot (`" + prop.type +
                           "`), so it has no default value",
                       where);
    }
}

void validate_slot_node(ValidationContext& context, const ComponentScope& scope, const Node& node,
                        const SlotWalk& walk, std::unordered_set<std::string>& placed) {
    // A Slot is a bare position marker; the caller's nodes fill it at run time. It may name the
    // slot it places (`name`), the inner slot it is forwarded into (`slot`) and an entry index.
    const bool has_payload = !node.props.empty() || !node.style.empty() || !node.events.empty() ||
                             node.text || node.key || node.condition || node.loop ||
                             node.fallback || node.item_template || !node.children.empty() ||
                             !node.element.empty() || !node.component.empty() ||
                             !node.automation_id.empty();
    if (has_payload) {
        context.report("TESSERA_IR_SLOT",
                       "a Slot is a leaf with no props, style, events, key, condition, loop or "
                       "children",
                       node.source);
    }
    const Prop* prop = node.name.empty() ? nullptr : find_prop(*scope.component, node.name);
    if (node.name.empty()) {
        if (!scope.declares_children) {
            context.report("TESSERA_IR_SLOT",
                           "a Slot needs the component's `children` prop (section 3.4)",
                           node.source);
        }
    } else if (prop == nullptr || !is_named_slot_type(prop->type)) {
        context.report("TESSERA_IR_SLOT",
                       "a Slot named `" + node.name +
                           "` needs a prop of that name typed `element` or `list<element>`",
                       node.source);
    }
    const bool indexed_prop = prop != nullptr && prop->type == "list<element>";
    if (indexed_prop && !node.slot_index) {
        context.report("TESSERA_IR_SLOT",
                       "slot `" + node.name +
                           "` is an element list, so its Slot shows one entry by `index`; an "
                           "indexed slot is not forwarded whole",
                       node.source);
    }
    if (node.slot_index) {
        if (!indexed_prop) {
            context.report("TESSERA_IR_SLOT",
                           "only a Slot of a `list<element>` prop has an `index`", node.source);
        }
        const Expr& index = *node.slot_index;
        const bool bad_literal =
            index.kind == ExprKind::Literal && !std::holds_alternative<std::int64_t>(index.literal);
        if (bad_literal || index.kind == ExprKind::Template) {
            context.report("TESSERA_IR_SLOT", "a slot index is an `int` expression", node.source);
        }
        validate_expr(context, scope, walk.locals, node.slot_index.get(), node.source);
        if (walk.direct_content) {
            context.report("TESSERA_IR_SLOT",
                           "an indexed Slot is placed inside an element, not directly as another "
                           "component's slot content",
                           node.source);
        }
    }
    if (!node.slot.empty() && !walk.direct_content) {
        context.report("TESSERA_IR_SLOT",
                       "only a child of a Component node fills a named slot (`slot`)", node.source);
    }
    if (walk.is_root) {
        context.report("TESSERA_IR_SLOT", "a Slot cannot be the component root", node.source);
    }
    if (!placed.insert(node.name).second) {
        context.report("TESSERA_IR_SLOT",
                       "a component places " + slot_label(node.name) + " at most once",
                       node.source);
    }
    if (walk.loop_depth > 0) {
        context.report("TESSERA_IR_SLOT", "a Slot is not inside a loop template", node.source);
    }
}

void validate_slot_content(ValidationContext& context, const Node& node) {
    const Component* target = find_target(context, node);
    if (target == nullptr) {
        return; // the unresolved component is reported by the shape pass
    }
    // One pass per slot name: the content is grouped by the slot it fills.
    std::unordered_set<std::string> named_content;
    for (const Node& child : node.children) {
        const Prop* prop =
            child.slot.empty() ? find_prop(*target, "children") : find_prop(*target, child.slot);
        const bool declared = child.slot.empty()
                                  ? prop != nullptr && prop->type == "children"
                                  : prop != nullptr && is_named_slot_type(prop->type);
        if (!declared) {
            context.report("TESSERA_IR_SLOT",
                           child.slot.empty()
                               ? "a Component node has slot children, but `" + node.component +
                                     "` does not declare a `children` prop"
                               : "`" + node.component + "` has no slot `" + child.slot +
                                     "` (a prop typed `element` or `list<element>`)",
                           child.source);
            continue;
        }
        if (prop->type == "list<element>" && (child.condition || child.loop)) {
            context.report("TESSERA_IR_SLOT",
                           "an entry of the element list `" + child.slot +
                               "` is one element, not a conditional or a list",
                           child.source);
        }
        if (prop->type == "element") {
            named_content.insert(child.slot);
        }
        if (child.kind != NodeKind::Slot) {
            continue;
        }
        // A forwarded Slot written directly as slot content: its siblings in that slot are static,
        // so its offset inside the inner slot is a constant (ADR-131 decision 5).
        for (const Node& sibling : node.children) {
            if (&sibling != &child && sibling.slot == child.slot &&
                (sibling.condition || sibling.loop)) {
                context.report("TESSERA_IR_SLOT",
                               "a forwarded Slot has static siblings in " + slot_label(child.slot) +
                                   "; move the conditional or list into an element around them",
                               sibling.source);
                break;
            }
        }
    }
    // An element prop's value is its presence (a bool); a slot list and `children` have none.
    for (const auto& [name, value] : node.props) {
        const Prop* prop = find_prop(*target, name);
        if (prop == nullptr || value == nullptr) {
            continue;
        }
        if (prop->type == "list<element>") {
            context.report("TESSERA_IR_SLOT",
                           "prop `" + name +
                               "` is an element list; pass its entries as slot "
                               "content, not a value",
                           node.source);
        } else if (prop->type == "element" && value->kind == ExprKind::Literal &&
                   !std::holds_alternative<bool>(value->literal)) {
            context.report("TESSERA_IR_SLOT",
                           "prop `" + name +
                               "` is a slot; its value is the presence of the "
                               "content (a bool), so pass JSX",
                           node.source);
        }
    }
    for (const std::string& name : named_content) {
        if (node.props.count(name) == 0) {
            context.report("TESSERA_IR_SLOT",
                           "content for slot `" + name + "` comes with its presence prop",
                           node.source);
        }
    }
}

} // namespace tessera::compiler::ir
