// SPDX-License-Identifier: MIT

// Multi-root components (ADR-133): the root shape a caller needs to count an instance, and the
// callee's root members. See emit_multi_root.hpp.

#include "core/emit_common.hpp"
#include "emit_dynamic_plan_query.hpp"
#include "emit_multi_root.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {
namespace {

// Nested multi-root instances are followed at most this deep; reject_component_cycle has already
// refused a cycle, so this only bounds a pathological chain.
constexpr int kMaxShapeDepth = 64;

const ir::Component* target_of(const ir::IrModule* module, const ir::Node& node) {
    if (module == nullptr || node.kind != ir::NodeKind::Component) {
        return nullptr;
    }
    for (const ir::Component& component : module->components) {
        if (component.id == node.component) {
            return &component;
        }
    }
    return nullptr;
}

RootShape shape_of(const ir::IrModule* module, const ir::Component& component, int depth) {
    RootShape shape;
    if (component.root.kind != ir::NodeKind::Fragment) {
        return shape;
    }
    shape.multi = true;
    shape.count = 0;
    for (const ir::Node& root : component.root.children) {
        if (root.condition || root.loop) {
            shape.dynamic = true;
            continue;
        }
        const ir::Component* nested = target_of(module, root);
        if (nested == nullptr || depth >= kMaxShapeDepth) {
            ++shape.count;
            continue;
        }
        const RootShape inner = ir::shows_at_most_one_root(*nested)
                                    ? RootShape{}
                                    : shape_of(module, *nested, depth + 1);
        shape.dynamic = shape.dynamic || inner.dynamic;
        shape.count += inner.count;
    }
    return shape;
}

// The C++ expression that adds what one root group entry holds now.
std::string entry_count(const DynamicChild& child, const DynamicPlan& plan) {
    const std::string ordinal = std::to_string(child.ordinal);
    switch (child.kind) {
    case DynamicChildKind::Conditional:
        return "(this->" + branch_member(child.ordinal, "node_") + " != nullptr ? 1u : 0u)";
    case DynamicChildKind::List: {
        const ListTemplate* list = plan.list(child.ordinal);
        if (list != nullptr && list_is_windowed(*list)) {
            return "(this->list_" + ordinal + "_count_ + (this->list_" + ordinal +
                   "_before_ != nullptr ? 1u : 0u) + (this->list_" + ordinal +
                   "_after_ != nullptr ? 1u : 0u))";
        }
        return "this->list_" + ordinal + "_count_";
    }
    case DynamicChildKind::Roots:
        return "this->" + instance_member(child.ordinal) + ".root_count()";
    case DynamicChildKind::Static:
    case DynamicChildKind::IndexedSlot:
        break;
    }
    return std::to_string(child.roots) + "u";
}

} // namespace

RootShape root_shape(const ir::IrModule* module, const ir::Component& component) {
    return shape_of(module, component, 0);
}

RootShape instance_root_shape(const ir::IrModule* module, const ir::Node& node) {
    const ir::Component* target = target_of(module, node);
    // A component that shows one element at most is placed like any other: under its own host.
    if (target == nullptr || ir::shows_at_most_one_root(*target)) {
        return RootShape{};
    }
    return shape_of(module, *target, 0);
}

void classify_instance_entry(const ir::IrModule* module, const ir::Node& child,
                             DynamicChild& entry) {
    if (entry.kind != DynamicChildKind::Static || child.kind != ir::NodeKind::Component) {
        return;
    }
    const RootShape shape = instance_root_shape(module, child);
    if (!shape.multi) {
        return;
    }
    if (shape.dynamic) {
        entry.kind = DynamicChildKind::Roots;
    } else {
        entry.roots = shape.count;
    }
}

bool check_multi_root_use(const ir::IrModule& module, const ir::Component& owner,
                          const ir::Node& node, bool in_template, std::string& error) {
    const auto fail = [&](const std::string& message) {
        error = "TESSERA_CODEGEN_UNSUPPORTED: " + message;
        return false;
    };
    // Slot content is placed by the callee, so a count that moves there would leave the callee's
    // own walk counting stale nodes.
    for (const ir::Node& child : node.children) {
        const RootShape content = instance_root_shape(&module, child);
        if (content.multi && content.dynamic) {
            return fail("the multi-root instance `" + child.id +
                        "` has conditional or list roots, so it is not slot content in V1; "
                        "wrap it in an element");
        }
    }
    const RootShape shape = instance_root_shape(&module, node);
    if (!shape.multi) {
        return true;
    }
    const std::string what = "the multi-root instance `" + node.id + "` (`" + node.component + "`)";
    if (node.condition) {
        return fail(what + " is conditional; it has no single node to attach, so wrap it in an "
                           "element or put the condition on its roots");
    }
    if (node.loop) {
        return fail(what + " is a list template; wrap it in an element");
    }
    if (in_template && shape.dynamic) {
        return fail(what + " has conditional or list roots and is inside a list template; wrap "
                           "it in an element");
    }
    if (!node.automation_id.empty()) {
        return fail(what + " has no node of its own, so it takes no automationId; put the id on "
                           "one of its roots");
    }
    for (const ir::Ref& ref : owner.refs) {
        if (ref.target == node.id) {
            return fail(what + " has no node of its own for `useRef` `" + ref.name + "`");
        }
    }
    for (const ir::Component& target : module.components) {
        if (target.id == node.component && observes_size(target, module)) {
            return fail(what + " observes its size, but it has no box of its own");
        }
    }
    return true;
}

void emit_multi_root_members(CppWriter& writer, const ir::IrModule& module,
                             const ir::Component& component, const DynamicPlan& plan) {
    const RootShape shape = root_shape(&module, component);
    if (!shape.multi) {
        return;
    }
    const unsigned root_ordinal = 1; // the Fragment is the component root
    const DynamicGroup* group = plan.group(root_ordinal);
    writer.line(
        "// ADR-133: a multi-root component. build() appends its roots to the parent it is");
    writer.line("// given, where the caller wrote the instance; it has no node of its own.");
    if (!shape.dynamic || group == nullptr) {
        writer.line("[[nodiscard]] std::size_t root_count() const {");
        writer.line("    return " + std::to_string(shape.count) + "u;");
        writer.line("}");
        writer.line(
            "// The roots never move relative to each other, so there is nothing to record.");
        writer.line("void place_roots(tessera::ui::Node& parent, std::size_t index) {");
        writer.line("    (void)parent;");
        writer.line("    (void)index;");
        writer.line("}");
        return;
    }
    writer.line(
        "// The roots start at `roots_index_` in `children_parent_1_`; a conditional or list root");
    writer.line(
        "// attaches there, and the caller's walk re-places them when its own children move.");
    writer.line("std::size_t roots_index_ = 0;");
    writer.line(
        "// The owner's walk, which the root walk runs first so an earlier sibling that changed");
    writer.line("// its own count since then cannot leave `roots_index_` stale.");
    writer.line("void* roots_owner_ = nullptr;");
    writer.line("void (*roots_refresh_)(void*) = nullptr;");
    writer.line("[[nodiscard]] std::size_t root_count() const {");
    std::string sum;
    for (const DynamicChild& child : group->children) {
        if (child.detached) {
            continue;
        }
        sum += (sum.empty() ? "" : " + ") + entry_count(child, plan);
    }
    writer.line("    return " + (sum.empty() ? std::string("0u") : sum) + ";");
    writer.line("}");
    writer.line("void set_roots_owner(void* owner, void (*refresh)(void*)) {");
    writer.line("    this->roots_owner_ = owner;");
    writer.line("    this->roots_refresh_ = refresh;");
    writer.line("}");
    writer.line("void place_roots(tessera::ui::Node& parent, std::size_t index) {");
    writer.line("    this->children_parent_1_ = &parent;");
    writer.line("    this->roots_index_ = index;");
    bool nested = false;
    for (const DynamicChild& child : group->children) {
        nested = nested || child.kind == DynamicChildKind::Roots;
    }
    if (nested) {
        // A nested multi-root instance attaches its own conditional roots from its recorded start,
        // so it moves with this one.
        writer.line("    std::size_t position = index;");
        for (const DynamicChild& child : group->children) {
            if (child.kind == DynamicChildKind::Roots) {
                writer.line("    this->" + instance_member(child.ordinal) +
                            ".place_roots(parent, position);");
            }
            writer.line("    position += " + entry_count(child, plan) + ";");
        }
        writer.line("    (void)position;");
    }
    writer.line("}");
}

} // namespace tessera::compiler::codegen::internal
