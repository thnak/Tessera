// SPDX-License-Identifier: MIT

// Generated `<Name>::apply_children_<p>()`: one deterministic walk over a parent's child slots that
// attaches/detaches conditional branches at their source position (docs/design/compiler.md section
// 11). Static children are attached by build() and only advance the position; a list template
// advances it by its current item count.

#include "core/data_driven_scope.hpp"
#include "core/emit_common.hpp"
#include "emit_conditional.hpp"
#include "emit_presence.hpp"
#include "expr/emit_expr.hpp"
#include "expr/value_ops.hpp"
#include "plan/emit_dynamic_plan_query.hpp"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

// `a > b` -> `(a > b)`: the emitted condition is used as a bool initializer.
std::string parenthesized(const std::string& text) {
    if (text.size() >= 2 && text.front() == '(' && text.back() == ')') {
        return text;
    }
    return "(" + text + ")";
}

// One deterministic child-set walk: the component-level `apply_children_<p>()` and the per-item
// `apply_item_children_<p>()` differ only in where the parent pointer and the branch slots live
// (docs/design/compiler-node-state.md section 4).
struct WalkTarget {
    std::string head;          // the emitted function signature head
    std::string parent_check;  // statement(s) that bind `parent` or return
    std::string parent;        // the parent lvalue (`parent` or `*tessera_out.group_parent_7`)
    std::string branch_prefix; // `branch_` (members) or `tessera_out.branch_` (item record)
    // Component members end with an underscore (`branch_3_owned_`); item-record fields do not
    // (`branch_3_owned`).
    std::string field_suffix;
    // Statements that mark the template parameters used, so an item walk whose condition reads only
    // the component scope does not trip -Wunused-parameter.
    std::string void_params;
    LocalBindings locals; // loop locals visible to the condition expressions
    // A per-item walk: a list child inside a list template is the retained slot-list shape
    // (#1191), reconciled through `apply_slot_list_<n>`; any other nested list was rejected by
    // the plan.
    bool item = false;
    // The outer template ordinal and item-record expression of a per-item walk (`tessera_out`
    // for `apply_item_children_<p>`); the retained entry needs both to call its reconcile.
    unsigned item_template_ordinal = 0;
    std::string item_record;
    // The position the walk starts at: 0, or the callee's Slot index for a slot host (#1171).
    std::string start = "0";
    // A slot host walk reports how many nodes the caller's slot content holds once the walk is
    // done, so the callee's own walk can skip them (#1180). Empty for any other walk.
    std::string slot_owner;
    // ADR-133: `Base::apply_children_<p>` of this walk, which a changing-count multi-root instance
    // calls back before it attaches a root (empty for an item walk), and the statement a
    // multi-root component's own root walk starts with to have its owner re-place it first.
    std::string refresh;
    std::string prologue;
};

// ADR-131: an indexed slot's position. Every entry was built by the caller and is owned here; the
// one at the index is attached, a changed index detaches it and attaches the other in place, and an
// index outside the list shows nothing. No node is built or freed here.
bool emit_indexed_slot(CppWriter& writer, const ir::Component& component, const DynamicChild& child,
                       const WalkTarget& target, std::string& error) {
    if (target.item || child.node == nullptr || !child.node->slot_index) {
        return fail(error, "an indexed Slot is not inside a list template");
    }
    const ExprEmission index = emit_expr(*child.node->slot_index, component, target.locals);
    if (!index.error.empty()) {
        return fail(error, "the index of `" + child.node->id + "`: " + index.error);
    }
    const std::string stem = "this->" + slot_ident(child.slot_name);
    const std::string owned = stem + "_owned_";
    const std::string live = stem + "_live_";
    const std::string shown = stem + "_shown_";
    writer.line("{");
    ++writer.indent;
    writer.line("const int slot_pick = static_cast<int>(" + index.text + ");");
    writer.line("const int slot_want = slot_pick >= 0 && static_cast<std::size_t>(slot_pick) < " +
                live + ".size() ? slot_pick : -1;");
    writer.open("if (slot_want != " + shown + ")");
    writer.open("if (" + shown + " >= 0)");
    writer.line("const auto at = static_cast<std::size_t>(" + shown + ");");
    writer.line("detach_child(parent, " + owned + "[at], " + live + "[at]);");
    writer.close("");
    writer.open("if (slot_want >= 0)");
    writer.line("const auto at = static_cast<std::size_t>(slot_want);");
    writer.line("attach_child_at(parent, position, " + owned + "[at], " + live + "[at]);");
    writer.close("");
    writer.line(shown + " = slot_want;");
    writer.close("");
    writer.open("if (" + shown + " >= 0)");
    writer.line("++position;");
    writer.close("");
    --writer.indent;
    writer.line("}");
    return true;
}

// One child of the walked parent: advances `position`, attaching or detaching a conditional
// branch, an indexed slot entry or a list's items at their deterministic position.
bool emit_entry(CppWriter& writer, const ir::Component& component,
                std::span<const ir::RecordType> records, const DynamicPlan& plan,
                const DynamicChild& child, const WalkTarget& target, std::string& error) {
    switch (child.kind) {
    case DynamicChildKind::Static:
        if (child.detached) {
            break; // an Overlay is mounted by the host, not attached here (ADR-081)
        }
        if (child.slot) {
            // The callee's own walk: the Slot holds the caller's live nodes, which the
            // caller's walk counts (#1180). In a slot host walk the Slot is a forward of this
            // component's own slot, whose count its caller keeps (ADR-131).
            const std::string ident = slot_ident(child.slot_name);
            if (target.slot_owner.empty()) {
                writer.line("this->" + ident + "_index_ = position;");
            }
            writer.line("position += this->" + ident + "_count_;");
            break;
        }
        if (child.roots != 1) {
            // ADR-133: a multi-root instance with a fixed root count, appended by build().
            writer.line("position += " + std::to_string(child.roots) +
                        "; // the roots of a multi-root instance");
            break;
        }
        writer.line("++position; // a static child is attached by build()");
        break;
    case DynamicChildKind::Roots: {
        // ADR-133: a multi-root instance whose root count changes. Its own walk attaches from the
        // start it recorded, so it is re-placed here, then skipped by its live count.
        if (target.item || !target.slot_owner.empty()) {
            return fail(error, "a multi-root instance whose roots change is not slot content or "
                               "inside a list template");
        }
        const std::string instance = "this->" + instance_member(child.ordinal);
        writer.line(instance + ".place_roots(parent, position);");
        // An earlier sibling may change its count after this walk; the instance then asks this
        // walk to re-place it before it attaches a root of its own.
        writer.line(instance + ".set_roots_owner(this, [](void* owner) { static_cast<" +
                    target.refresh + "(); });");
        writer.line("position += " + instance + ".root_count();");
        break;
    }
    case DynamicChildKind::List: {
        if (target.item) {
            // Issue #1191: only a registered retained slot list reconciles here, through its
            // own member at the entry's deterministic position over the outer item's inner
            // table. Every other list inside a template keeps the nested-template rejection.
            const ListTemplate* retained = plan.list(child.ordinal);
            const ListTemplate* owner = plan.list(target.item_template_ordinal);
            const bool is_retained = retained != nullptr && owner != nullptr &&
                                     std::find(owner->slot_lists.begin(), owner->slot_lists.end(),
                                               child.ordinal) != owner->slot_lists.end();
            if (!is_retained) {
                return fail(error, "a nested list template inside a list template is deferred");
            }
            if (target.item_record.empty()) {
                return fail(error, "a retained slot list reached a per-item walk without its "
                                   "outer item record");
            }
            writer.line("apply_slot_list_" + std::to_string(child.ordinal) + "(" +
                        target.item_record + ", parent, position, " + owner->item +
                        ", tessera_index);");
            writer.line("position += tessera_out." + slot_list_table_prefix(child.ordinal) +
                        "_count;");
            break;
        }
        const std::string list_ordinal = std::to_string(child.ordinal);
        // Items depend on the list cell as a whole plus whatever the template names (ADR-056
        // decision 5); the position still advances by the live count when the list is skipped.
        const bool gated = open_dirty_gate(writer, plan.dirty, BindingKind::ListItem, child.ordinal,
                                           {}, "list:" + list_ordinal);
        const ListTemplate* windowed = plan.list(child.ordinal);
        const bool win = windowed != nullptr && list_is_windowed(*windowed);
        if (win) {
            // The sync hook re-applies the window later, so it needs where the list starts.
            writer.line("list_" + list_ordinal + "_parent_ = &parent;");
            writer.line("list_" + list_ordinal + "_insert_at_ = position;");
        }
        writer.line("apply_list_" + list_ordinal + "(parent, position);");
        close_dirty_gate(writer, gated);
        const bool presence_list = windowed != nullptr && windowed->presence;
        std::string advance = "position += list_" + list_ordinal + "_count_";
        if (presence_list) {
            advance += " + list_" + list_ordinal + "_exiting_.size()";
        }
        if (win) {
            advance += " + (list_" + list_ordinal + "_before_ != nullptr ? 1 : 0) + (list_" +
                       list_ordinal + "_after_ != nullptr ? 1 : 0)";
        }
        writer.line(advance + ";");
        break;
    }
    case DynamicChildKind::Conditional: {
        if (child.node == nullptr || !child.node->condition) {
            return fail(error, "conditional branch " + std::to_string(child.ordinal) +
                                   "` has no condition expression");
        }
        const std::string branch = std::to_string(child.ordinal);
        const std::string prefix = target.branch_prefix + branch;
        const std::string owned = prefix + "_owned" + target.field_suffix;
        const std::string node_field = prefix + "_node" + target.field_suffix;
        const std::string hash_field = prefix + "_hash" + target.field_suffix;
        const std::string set_field = prefix + "_set" + target.field_suffix;
        const std::string present_field = prefix + "_present" + target.field_suffix;
        const std::string hash = "branch_" + branch + "_hash";
        const std::string show = "branch_" + branch + "_show";
        const bool presence = child.presence_group != 0;
        writer.line("{");
        ++writer.indent;
        // A per-item walk runs under its list's gate, so only the component-level walk gates. A
        // presence branch stays ungated: its state machine must still observe a removal/mount
        // after presence tick schedule updates, and the hash below is the real cost gate.
        const bool gated = !presence && !target.item &&
                           open_dirty_gate(writer, plan.dirty, BindingKind::Condition,
                                           child.ordinal, {}, "cond:" + branch);
        writer.line("std::uint64_t " + hash + " = tessera::ui::kEffectHashSeed;");
        if (!emit_value_ops(writer, *child.node->condition, component, records, target.locals, hash,
                            "", error)) {
            return false;
        }
        const ExprEmission condition = emit_expr(*child.node->condition, component, target.locals);
        if (!condition.error.empty()) {
            return fail(error, "the condition of `" + child.node->id + "`: " + condition.error);
        }
        writer.line("const bool " + show + " = " + parenthesized(condition.text) + ";");
        // Hash first: an unchanged condition and presence touch no node API at all.
        writer.open("if (!" + set_field + " || " + hash + " != " + hash_field + " || " + show +
                    " != " + present_field + ")");
        if (presence) {
            writer.line("const bool tessera_presence_first = !" + set_field + ";");
            writer.line("const bool tessera_presence_show_changed = tessera_presence_first || " +
                        show + " != " + present_field + ";");
        }
        writer.line(hash_field + " = " + hash + ";");
        writer.line(set_field + " = true;");
        writer.line(present_field + " = " + show + ";");
        if (presence) {
            writer.open("if (tessera_presence_show_changed)");
            emit_presence_branch_transition(
                writer, plan, child, target.branch_prefix, target.field_suffix, show,
                target.item ? "tessera_out.presence_exit_seq" : "this->presence_exit_seq_");
            writer.close("");
        } else {
            writer.open("if (" + show + ")");
            if (child.lazy) {
                writer.line("if (!" + prefix + "_built_) { build_branch_" + branch + "(); }");
            }
            writer.line("attach_child_at(parent, position, " + owned + ", " + node_field + ");");
            writer.close("");
            writer.line("else {");
            ++writer.indent;
            writer.line("detach_child(parent, " + owned + ", " + node_field + ");");
            --writer.indent;
            writer.line("}");
        }
        writer.close("");
        // A skipped branch keeps its recorded presence, which is what the position follows.
        close_dirty_gate(writer, gated);
        writer.open("if (" +
                    (presence ? node_field + " != nullptr"
                     : gated  ? present_field
                              : show) +
                    ")");
        writer.line("++position;");
        writer.close("");
        --writer.indent;
        writer.line("}");
        break;
    }
    case DynamicChildKind::IndexedSlot:
        if (!emit_indexed_slot(writer, component, child, target, error)) {
            return false;
        }
        break;
    }
    return true;
}

// True when a slot host walk fills named slots (ADR-131): each slot lives under its own parent in
// the callee, so the walk runs one block per slot instead of one over the host.
bool segmented(const DynamicGroup& group) {
    return group.slot_host &&
           std::any_of(group.children.begin(), group.children.end(),
                       [](const DynamicChild& child) { return !child.slot_name.empty(); });
}

// One block per callee slot that holds a dynamic entry: the slot's live parent and start come from
// the callee's accessors, and the count is reported back so the callee's own walk skips the nodes.
bool emit_segments(CppWriter& writer, const ir::Component& component,
                   std::span<const ir::RecordType> records, const DynamicPlan& plan,
                   const DynamicGroup& group, const WalkTarget& target, std::string& error) {
    std::vector<std::string> names;
    for (const DynamicChild& child : group.children) {
        if (std::find(names.begin(), names.end(), child.slot_name) == names.end()) {
            names.push_back(child.slot_name);
        }
    }
    for (const std::string& name : names) {
        const bool dynamic =
            std::any_of(group.children.begin(), group.children.end(), [&](const DynamicChild& c) {
                return c.slot_name == name && c.kind != DynamicChildKind::Static;
            });
        if (!dynamic) {
            continue;
        }
        const std::string ident = slot_ident(name);
        writer.open("if (tessera::ui::Node* slot_parent = " + target.slot_owner + "." + ident +
                    "_parent(); slot_parent != nullptr)");
        writer.line("tessera::ui::Node& parent = *slot_parent;");
        writer.line("const std::size_t slot_start = " + target.slot_owner + "." + ident +
                    "_index();");
        writer.line("std::size_t position = slot_start;");
        for (const DynamicChild& child : group.children) {
            if (child.slot_name == name &&
                !emit_entry(writer, component, records, plan, child, target, error)) {
                return false;
            }
        }
        writer.line(target.slot_owner + ".set_" + ident + "_count(position - slot_start);");
        writer.close("");
    }
    return true;
}

bool emit_walk(CppWriter& writer, const ir::Component& component,
               std::span<const ir::RecordType> records, const DynamicPlan& plan,
               const DynamicGroup& group, const WalkTarget& target, std::string& error) {
    writer.open(target.head);
    writer.line(target.parent_check);
    if (!target.prologue.empty()) {
        writer.line(target.prologue);
    }
    if (!target.void_params.empty()) {
        std::size_t start = 0;
        while (start <= target.void_params.size()) {
            const std::size_t end = target.void_params.find('\n', start);
            const std::size_t stop = end == std::string::npos ? target.void_params.size() : end;
            writer.line(std::string_view(target.void_params).substr(start, stop - start));
            if (end == std::string::npos) {
                break;
            }
            start = end + 1;
        }
    }
    if (segmented(group)) {
        if (!emit_segments(writer, component, records, plan, group, target, error)) {
            return false;
        }
        writer.close("");
        writer.line("");
        return true;
    }
    writer.line("tessera::ui::Node& parent = " + target.parent + ";");
    if (target.slot_owner.empty()) {
        writer.line("std::size_t position = " + target.start + ";");
    } else {
        writer.line("const std::size_t slot_start = " + target.start + ";");
        writer.line("std::size_t position = slot_start;");
    }
    for (const DynamicChild& child : group.children) {
        if (!emit_entry(writer, component, records, plan, child, target, error)) {
            return false;
        }
    }
    if (!target.slot_owner.empty()) {
        writer.line(target.slot_owner + ".set_slot_count(position - slot_start);");
    }
    writer.close("");
    writer.line("");
    return true;
}

} // namespace

bool emit_apply_children(CppWriter& writer, const ir::Component& component,
                         std::span<const ir::RecordType> records, const DynamicPlan& plan,
                         const DynamicGroup& group, std::string& error) {
    const std::string ordinal = std::to_string(group.parent_ordinal);
    WalkTarget target;
    target.head = "void " + component.name + "::apply_children_" + ordinal + "()";
    target.parent_check = "if (children_parent_" + ordinal + "_ == nullptr) { return; }";
    target.parent = "*children_parent_" + ordinal + "_";
    target.branch_prefix = "branch_";
    target.field_suffix = "_";
    target.refresh = generated_owner_class(component.name) + "*>(owner)->apply_children_" + ordinal;
    if (group.parent_ordinal == 1 && component.root.kind == ir::NodeKind::Fragment) {
        // ADR-133: the roots start where the caller put them, refreshed from the caller's walk.
        target.start = "this->roots_index_";
        target.prologue =
            "if (this->roots_refresh_ != nullptr) { this->roots_refresh_(this->roots_owner_); }";
    }
    if (group.slot_host) {
        target.start = "this->" + instance_member(group.parent_ordinal) + ".slot_index()";
        target.slot_owner = "this->" + instance_member(group.parent_ordinal);
    }
    return emit_walk(writer, component, records, plan, group, target, error);
}

bool emit_item_apply_children(CppWriter& writer, const ir::Component& component,
                              std::span<const ir::RecordType> records, const DynamicPlan& plan,
                              const DynamicGroup& group, std::string& error) {
    const ListTemplate* owner = nullptr;
    for (const ListTemplate& list : plan.lists) {
        if (list.ordinal == group.template_ordinal) {
            owner = &list;
            break;
        }
    }
    if (owner == nullptr) {
        return fail(error, "a dynamic child set inside a template has no owning list template");
    }
    const std::string ordinal = std::to_string(group.parent_ordinal);
    WalkTarget target;
    target.head = "void " + component.name + "::apply_item_children_" + ordinal + "(Item_" +
                  std::to_string(owner->ordinal) + "& tessera_out, const " + owner->element_cpp +
                  "& " + owner->item + ", std::size_t tessera_index)";
    target.parent_check = "if (tessera_out.group_parent_" + ordinal + " == nullptr) { return; }";
    target.parent = "*tessera_out.group_parent_" + ordinal;
    target.branch_prefix = "tessera_out.branch_";
    target.item = true;
    target.item_template_ordinal = owner->ordinal;
    target.item_record = "tessera_out";
    if (group.slot_host) {
        target.start = "tessera_out.child_" + ordinal + "->slot_index()";
        target.slot_owner = "(*tessera_out.child_" + ordinal + ")";
    }
    target.void_params = "(void)" + owner->item + ";\n(void)tessera_index;";
    target.locals.push_back(LocalBinding{owner->item, owner->item, owner->element_type});
    if (!owner->index.empty()) {
        target.locals.push_back(
            LocalBinding{owner->index, "static_cast<int>(tessera_index)", "int"});
    }
    return emit_walk(writer, component, records, plan, group, target, error);
}

} // namespace tessera::compiler::codegen::internal
