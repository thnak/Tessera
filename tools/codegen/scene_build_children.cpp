// SPDX-License-Identifier: MIT

// A node's children in source order (issue #166; the two dynamic forms are issue #389).
//
// **Conditional children.** Lowering emits one sibling node per possible branch, each carrying a
// complementary `condition` (src/compiler/lowering/src/control_lowering.cpp): `{open ? <A/> :
// <B/>}` is two siblings, `{open && <A/>}` is one. So this walk visits every branch in source order
// and builds the ones whose condition the evaluator says is true. Two properties fall out of that
// shape rather than out of a rule invented here:
//
//   * **every branch is buildable**, not just the shown one. Both sibling nodes are ordinary IR
//     nodes; the preview builds the selected one now and would build the other for the other state,
//     because nothing about a branch is special-cased. An author toggling a cell therefore gets the
//     other branch, never a preview that broke on the branch it had not built.
//   * **only the shown branch exists in the tree**, which is what the app has: generated code keeps
//     both subtrees alive in branch slots and attaches one (emit_conditional.cpp), so the *painted*
//     child list is the same. Keep-alive state inside a hidden branch is a codegen property with no
//     scene-node counterpart, which is why the preview's snapshot and the native snapshot agree.
//
// **Repeated children.** A node carrying `loop` is the item template (ir-v1 section 5). Its items
// are the list `scene_build_dynamic.cpp` returns for the loop source; each item is built by the
// same `build_node()` with the item and index names bound in the scope, so a per-item expression
// sees the values a generated per-item builder would. Items are contiguous at the template's source
// position, in list order, exactly as `apply_list_<n>()` inserts them.

#include "scene_build_dynamic.hpp"
#include "scene_build_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace detail = tessera::compiler::codegen::cli::detail;
namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace ui = tessera::ui;

// The loop-local names of one item, restored when the item's subtree is done: `item` and `index`
// are local refs (ir-v1 section 5), and a name that leaked past its template would resolve a later
// node against another item's value.
class LoopScope {
public:
    LoopScope(eval::Scope& scope, const ir::Loop& loop, eval::Value item, std::int32_t index)
        : scope_(&scope) {
        bind(loop.item, std::move(item));
        if (!loop.index.empty()) {
            bind(loop.index, eval::Value::of_int(index));
        }
    }
    ~LoopScope() {
        for (auto it = saved_.rbegin(); it != saved_.rend(); ++it) {
            if (it->second) {
                scope_->insert_or_assign(it->first, std::move(*it->second));
            } else {
                scope_->erase(it->first);
            }
        }
    }
    LoopScope(const LoopScope&) = delete;
    LoopScope& operator=(const LoopScope&) = delete;

private:
    void bind(const std::string& name, eval::Value value) {
        if (name.empty()) {
            return;
        }
        // A name the component scope already uses (a state cell called `item`) is put back after
        // the item, so a template cannot permanently shadow component state.
        auto found = scope_->find(name);
        if (found != scope_->end()) {
            saved_.emplace_back(name, std::move(found->second));
        } else {
            saved_.emplace_back(name, std::nullopt);
        }
        (*scope_)[name] = std::move(value);
    }

    eval::Scope* scope_;
    std::vector<std::pair<std::string, std::optional<eval::Value>>> saved_;
};

} // namespace

bool Builder::build_children(const ir::Node& node, ui::Node& parent, std::size_t depth) {
    for (const ir::Node& child : node.children) {
        if (child.condition) {
            if (!build_conditional_child(child, parent, depth)) {
                return false;
            }
            continue;
        }
        if (child.loop) {
            if (!build_repeated_child(child, parent, depth)) {
                return false;
            }
            continue;
        }
        if (!build_node_form(child, parent, depth + 1)) {
            return false;
        }
    }
    return true;
}

bool Builder::build_suspense(const ir::Node& node, ui::Node& parent, std::size_t depth) {
    // The generated base shows the fallback exactly while the boundary model says so; the preview
    // asks the same model (the evaluator's `PendingSession` runs the one `SuspenseBoundary`).
    const std::optional<std::size_t> index =
        pending_ != nullptr ? pending_->boundary_index(node) : std::nullopt;
    if (index && pending_->boundary_at(*index).fallback_live()) {
        // The validator guarantees a fallback; a node without one shows nothing.
        return node.fallback == nullptr || build_node_form(*node.fallback, parent, depth + 1);
    }
    return build_children(node, parent, depth);
}

bool Builder::build_overlay(const ir::Node& node, ui::Node& parent, std::size_t depth) {
    // ADR-081: the generated base mounts the content in the host's overlay layer while `open`
    // holds. The preview has no host, so it mounts the content inline under a placeholder node and
    // shows the open state whatever `open` evaluates to; real layering, placement and dismissal are
    // device concerns. A host (the dev session) runs the app rather than showing one component's
    // parts, so there a closed overlay is left out.
    if (const auto open = node.props.find("open");
        host_ != nullptr && open != node.props.end() && open->second != nullptr) {
        evaluator_.reset_steps();
        const auto value = evaluator_.evaluate(*open->second, *scope_);
        if (value && value->as_bool() != nullptr && !*value->as_bool()) {
            return true;
        }
    }
    ui::Node& placeholder = parent.add_child(std::make_unique<ui::Node>(next_node_id_++));
    placeholder.set_element_kind("Overlay");
    placeholder.set_class_name("tessera-overlay-preview");
    return build_children(node, placeholder, depth);
}

bool Builder::build_conditional_child(const ir::Node& child, ui::Node& parent, std::size_t depth) {
    bool show = false;
    if (!detail::evaluate_condition(evaluator_, *scope_, child, show, result_.error)) {
        return tolerate();
    }
    if (!show) {
        // The sibling carrying the other branch is its own IR node and is visited in its own turn,
        // so a false condition is a branch that is simply not in the tree, not a subtree skipped
        // because it could not be built.
        return true;
    }
    return build_node_form(child, parent, depth + 1);
}

bool Builder::build_repeated_child(const ir::Node& child, ui::Node& parent, std::size_t depth) {
    if (loop_depth_ >= 2) {
        // A list inside a list is generated (both loop names bound, as here); a third level is
        // refused by lowering and codegen (emit_dynamic_plan.cpp), so the preview refuses it too.
        return unsupported("the list `" + child.id +
                           "` is three lists deep; v1 generates a list inside a list, not deeper");
    }
    eval::List items;
    if (!detail::evaluate_items(evaluator_, *scope_, child, items, result_.error)) {
        return tolerate();
    }
    // A repeated child of a kind the preview does not build (a virtual collection) is reported
    // once, before the first item, rather than once per item. A repeated component instance is
    // built per item like any node: its props are evaluated with the item bound.
    if (child.kind == ir::NodeKind::CustomElement || child.kind == ir::NodeKind::VirtualList ||
        child.kind == ir::NodeKind::VirtualGrid || child.kind == ir::NodeKind::Slot) {
        return unsupported("a repeated `" + std::string(ir::node_kind_name(child.kind)) +
                           "` child (`" + child.id + "`) is not previewed yet") ||
               tolerate();
    }

    const int saved_depth = loop_depth_;
    loop_depth_ = saved_depth + 1;
    bool ok = true;
    // The item key joins the instance path, so two instances of one repeated template differ and an
    // instance's state follows its key through an insert, removal or reorder, as the generated
    // keyed list does. A repeated key is told apart by its position, as there.
    const std::string saved_path = loop_path_;
    std::unordered_set<std::string> seen_keys;
    for (std::size_t index = 0; ok && index < items.size(); ++index) {
        const std::size_t before = parent.children().size();
        {
            // The key is evaluated *inside* the item scope: a key like `key={i}` or `key={row}` is
            // a loop-local reference (ir-v1 section 5), so it is only resolvable with the item
            // bound.
            LoopScope locals(*scope_, *child.loop, items[index], static_cast<std::int32_t>(index));
            bool present = false;
            std::uint64_t key = 0;
            std::string text;
            if (!detail::evaluate_item_key(evaluator_, *scope_, child, present, key, text,
                                           result_.error) &&
                !tolerate()) {
                ok = false;
                break;
            }
            if (text.empty() || !seen_keys.insert(text).second) {
                text += "#" + std::to_string(index);
            }
            // Length first, so a key that holds `/` or `#` cannot spell another item's path.
            loop_path_ = saved_path + "#" + std::to_string(text.size()) + ":" + text;
            if (!build_node_form(child, parent, depth + 1)) {
                ok = false;
                break;
            }
            // The item root is where generated code publishes the numeric automation key
            // (emit_list.cpp), so the key is set on the node whose subtree was just built.
            if (present && parent.children().size() > before) {
                parent.children()[before]->set_item_key(key);
            }
        }
    }
    loop_depth_ = saved_depth;
    loop_path_ = saved_path;
    return ok;
}

// A `VirtualList` for a host that runs a real program: every item (within the preview's item bound)
// in a scrolling column, each `itemSize` tall and `gap` apart, where the runtime realizes only the
// visible window of the same layout.
bool Builder::build_all_rows(const ir::Node& node, ui::Node& scene, std::size_t depth) {
    const auto pixels = [this, &node](const char* name) -> std::string {
        const auto found = node.props.find(name);
        if (found == node.props.end() || !found->second) {
            return {};
        }
        evaluator_.reset_steps();
        const auto value = evaluator_.evaluate(*found->second, *scope_);
        if (!value || !value->is_number() || value->number() < 0.0) {
            return {};
        }
        return std::to_string(value->number()) + "px";
    };
    scene.set_scrollable_y(true);
    scene.set_inline_style_text("display", "flex");
    scene.set_inline_style_text("flex-direction", "column");
    if (const std::string gap = pixels("gap"); !gap.empty()) {
        scene.set_inline_style_text("row-gap", result_.strings.emplace_back(gap));
    }
    const std::string size = pixels("itemSize");
    if (!build_repeated_child(*node.item_template, scene, depth)) {
        return false;
    }
    if (!size.empty()) {
        const std::string& height = result_.strings.emplace_back(size);
        for (const auto& row : scene.children()) {
            row->set_inline_style_text("height", height);
            row->set_inline_style_text("flex-shrink", "0");
        }
    }
    return true;
}

bool Builder::apply_focus_group(const ir::Node& node, ui::Node& scene) {
    // `tabIndex` (a link's included) and `autoFocus`, as generated code sets them
    // (emit_node_behavior.cpp): lowering left literals.
    const auto literal = [&node](std::string_view name) -> const ir::Expr* {
        const auto found = node.props.find(std::string(name));
        const bool usable = found != node.props.end() && found->second &&
                            found->second->kind == ir::ExprKind::Literal;
        return usable ? found->second.get() : nullptr;
    };
    if (const ir::Expr* index = literal("tabIndex")) {
        if (const auto* value = std::get_if<std::int64_t>(&index->literal)) {
            scene.set_focusable(true);
            scene.set_tab_index(static_cast<int>(*value));
        }
    }
    if (const ir::Expr* automatic = literal("autoFocus")) {
        const auto* value = std::get_if<bool>(&automatic->literal);
        scene.set_auto_focus(value != nullptr && *value);
    }
    std::string_view meta;
    bool present = false;
    if (!metadata_string(node, "focusGroup", meta, present)) {
        return false;
    }
    if (present) {
        scene.set_focus_group(meta == "horizontal" ? ui::Node::FocusGroup::Horizontal
                              : meta == "vertical" ? ui::Node::FocusGroup::Vertical
                              : meta == "grid"     ? ui::Node::FocusGroup::Grid
                                                   : ui::Node::FocusGroup::Both);
    } else if (node.props.find("focusGroup") != node.props.end()) {
        // An expression that evaluated to an empty string is unknown, like any other off-list
        // value.
        scene.set_focus_group(ui::Node::FocusGroup::Both);
    }
    return true;
}

// `<textarea rows>` as the generated component wires it (emit_controlled.cpp): one `em` per line.
bool Builder::apply_rows(const ir::Node& node, ui::Node& scene) {
    const auto found = node.props.find("rows");
    if (node.kind != ir::NodeKind::TextArea || found == node.props.end() || !found->second) {
        return true;
    }
    evaluator_.reset_steps();
    const auto value = evaluator_.evaluate(*found->second, *scope_);
    if (!value) {
        result_.error = "rows: " + value.error().code + ": " + value.error().message;
        return tolerate();
    }
    if (const std::int32_t* rows = value->as_int()) {
        // 1.2em per line, as emit_controlled.cpp writes it.
        const std::int64_t tenths = std::int64_t{*rows < 1 ? 1 : *rows} * 12;
        const std::string height =
            std::to_string(tenths / 10) + "." + std::to_string(tenths % 10) + "em";
        scene.set_inline_style_text("min-height", result_.strings.emplace_back(height));
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
