// SPDX-License-Identifier: MIT

#pragma once

#include "scene_build.hpp"
#include "scene_host.hpp"
#include "tessera/compiler/eval/evaluator.hpp"
#include "tessera/compiler/ir/component.hpp"
#include "tessera/compiler/ir/module.hpp"
#include "tessera/compiler/ir/node.hpp"
#include "tessera/ui/scene/node.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The IR -> scene walk behind `build_scene()`, split across two translation units so each one stays
// inside the file-size limit (issue #389 pushed the walk past it):
//
//   * `scene_build_walk.cpp`     one node: creation, identity, metadata, focus/scroll, its text;
//   * `scene_build_children.cpp` a node's children: the static order, a conditional branch, and a
//                                repeated child's items with their per-item loop locals.
//
// The split is mechanical. What the preview *decides* about the two dynamic forms -- which state a
// condition reads, what supplies a list's items -- lives in `scene_build_dynamic.hpp`, so that
// decision is readable in one place instead of being spread over two files.
namespace tessera::compiler::codegen::cli::internal {

// Fills `scope` with a component's declared cells (state, animated values, environment, behavior
// outputs) from their initializers. A cell already present is kept (a value carried across an
// edit). With `module`, an `obs::` read of a zustand-shim store is seeded with the store's initial
// state (issue #1102), so the preview shows what the generated service starts with.
[[nodiscard]] bool seed_component_scope(const ir::Component& component, eval::Scope& scope,
                                        std::string& error, const ir::IrModule* module = nullptr,
                                        eval::WorkMeter* work = nullptr,
                                        PreviewHost* host = nullptr);

// The zero value of an IR type (observable-render-read.md section 4).
[[nodiscard]] eval::Value zero_value(const std::string& type, const ir::IrModule* module,
                                     int depth);

class Builder final {
public:
    Builder(ui::Node& root, eval::Scope& scope, SceneBuildResult& result,
            const ir::IrModule* module = nullptr, InstanceScopes* instances = nullptr,
            SceneBuildLimits limits = {}, eval::WorkMeter* work = nullptr)
        : root_(root),
          scope_(&scope),
          result_(result),
          module_(module),
          instances_(instances),
          work_(work),
          host_(limits.host),
          field_cells_(limits.field_cells) {
        evaluator_.set_work_meter(work_);
        next_node_id_ = limits.first_node_id;
        max_nodes_ = limits.max_nodes;
        max_depth_ = limits.max_depth;
        if (module_ != nullptr) {
            evaluator_.set_record_types(&module_->types);
            evaluator_.set_components(&module_->components);
        }
        eval::Evaluator::Budget budget;
        budget.max_value_bytes = limits.max_value_bytes;
        budget.max_steps = limits.max_steps;
        budget.max_depth = limits.max_depth_expr;
        evaluator_.set_budget(budget);
    }

    // Builds `component`'s tree under `root_` (the window content node the caller owns).
    [[nodiscard]] bool build(const ir::Component& component);

    // Builds `node` and its subtree as one child of `parent`. Pre-order: the node is attached
    // before its children are built, and node ids are handed out in that same order, so the same
    // source and state always produce the same ids.
    [[nodiscard]] bool build_node(const ir::Node& node, ui::Node& parent, std::size_t depth);
    // `build_node` under the enclosing-Form stack (issue #1140 item 4): every recursive walk
    // entry goes through here so a Form instance pushes its binding before its subtree builds.
    [[nodiscard]] bool build_node_form(const ir::Node& node, ui::Node& parent, std::size_t depth);
    [[nodiscard]] bool build_node_scoped(const ir::Node& node, ui::Node& parent, std::size_t depth);

    // One node's children in source order (scene_build_children.cpp).
    [[nodiscard]] bool build_children(const ir::Node& node, ui::Node& parent, std::size_t depth);

    [[nodiscard]] bool fail(std::string message) {
        result_.error = std::move(message);
        return false;
    }
    // After an evaluation failure in `result_.error`: true when a host takes the report, so the
    // walk goes on without that value. A spent work budget is never tolerated.
    [[nodiscard]] bool tolerate() {
        if (host_ == nullptr || (work_ != nullptr && work_->spent())) {
            return false;
        }
        host_->degraded(result_.error);
        result_.error.clear();
        return true;
    }
    [[nodiscard]] bool unsupported(const std::string& what) {
        return fail("TESSERA_SCENE_UNSUPPORTED: " + what);
    }

    // The loop-local names currently in scope, so a nested template is reported the way codegen
    // reports it rather than silently repeating over the wrong list.
    [[nodiscard]] int loop_depth() const noexcept {
        return loop_depth_;
    }
    void set_loop_depth(int depth) noexcept {
        loop_depth_ = depth;
    }

    // The component's `ref` declarations, so the walk can record which scene node each one resolved
    // to (a behavior's target). Set once by `build()`.
    // The pending-UI session that decides which subtree each `Suspense` boundary shows, and that
    // the evaluator reads `res::` values from. Null: boundaries show their children.
    void set_pending(eval::PendingSession* pending) noexcept {
        pending_ = pending;
        evaluator_.set_pending_session(pending);
    }

    void set_messages(const PreviewMessages& messages) noexcept {
        messages.install(evaluator_);
    }

    void set_component_refs(const std::vector<ir::Ref>* refs) noexcept {
        component_refs_ = refs;
    }

private:
    bool build_conditional_child(const ir::Node& child, ui::Node& parent, std::size_t depth);
    [[nodiscard]] bool builds_all_rows(const ir::Node& node) const {
        return host_ != nullptr && node.kind == ir::NodeKind::VirtualList &&
               node.item_template != nullptr && node.item_template->loop;
    }
    bool apply_focus_group(const ir::Node& node, ui::Node& scene);
    bool build_all_rows(const ir::Node& node, ui::Node& scene, std::size_t depth);
    bool build_repeated_child(const ir::Node& child, ui::Node& parent, std::size_t depth);
    // A user component instance (ADR in docs/design/preview-component-instances.md): props are
    // evaluated in the caller's scope into a fresh callee scope, the callee's root is built under
    // the instance's host node, and a `Slot` splices the instance's children back in under the
    // caller's scope.
    bool build_instance(const ir::Node& node, ui::Node& host, std::size_t depth);
    // The component a `Component` node instantiates, or null when the project lacks it.
    [[nodiscard]] const ir::Component* find_callee(const ir::Node& node) const;
    // A `Suspense` boundary: its live subtree, spliced into `parent` (no scene node of its own).
    bool build_suspense(const ir::Node& node, ui::Node& parent, std::size_t depth);
    // An `Overlay` (ADR-081): its content, mounted inline under a placeholder node.
    bool build_overlay(const ir::Node& node, ui::Node& parent, std::size_t depth);
    bool build_slot(const ir::Node& slot, ui::Node& parent, std::size_t depth);
    // ADR-131: the caller's content of slot `name` ("" is `children`); `entry` picks one entry of
    // an indexed slot.
    bool build_slot_content(const ir::Node& instance, const std::string& name,
                            std::optional<std::size_t> entry, ui::Node& parent, std::size_t depth);

    // ADR-140 sections 3.1 and 3.2 (#1797): interpreted-tier runtime forms
    // (scene_build_runtime.cpp): a dynamic child expression, a JSX element value, a dynamic
    // component tag and a function component, plus the record spreads a dynamic component accepts.
    bool build_dynamic_node(const ir::Node& node, ui::Node& parent, std::size_t depth);
    bool build_element_value(const eval::ElementValue& element, ui::Node& parent,
                             std::size_t depth);
    bool build_function_component(const ir::Node& node, ui::Node& host,
                                  const eval::FunctionValue& function, std::size_t depth);
    bool resolve_dynamic_component(const ir::Node& node, ui::Node& host, std::size_t depth,
                                   const ir::Component*& callee);
    bool evaluate_spread_props(const ir::Node& node, std::map<std::string, eval::Value>& out);
    bool build_scalar_child(const eval::Value& value, ui::Node& parent);

    // Everything an instance replaces while its callee builds, restored when it is done.
    struct Context {
        eval::Scope* scope = nullptr;
        int loop_depth = 0;
        const std::vector<ir::Ref>* refs = nullptr;
        std::uint64_t salt = 0;
        std::string key;       // the instance path ("" in the root component)
        std::size_t frame = 0; // index into `result_.frames`
        std::string loop_path; // loop item indices on the way down, so repeated instances differ
    };
    struct CallerFrame {
        Context context;
        const ir::Node* instance = nullptr;
    };
    [[nodiscard]] Context capture() const;
    void apply(const Context& context);

    // Issue #1140 item 4: records this node's library-Form binding contribution (its own form,
    // its Field, or its submit/reset button) in `result_`, and maintains the enclosing-Form
    // stack for its subtree. False with `result_.error` set when the binding cannot be modeled.
    // Defined in `scene_form.cpp`.
    [[nodiscard]] bool note_form_node(const ir::Node& node, std::uint64_t automation_id,
                                      bool has_id);
    [[nodiscard]] bool is_library_form(const ir::Node& node) const;
    [[nodiscard]] bool is_library_field(const ir::Node& node) const;
    [[nodiscard]] bool is_library_array(const ir::Node& node, std::string_view name) const;
    [[nodiscard]] bool note_array_node(const ir::Node& node);

    // A metadata string the node supplies: its literal, or the value of a dynamic expression
    // (kept alive in `result_.strings`). False with `result_.error` set when evaluation failed.
    bool metadata_string(const ir::Node& node, std::string_view name, std::string_view& out,
                         bool& present);

    // Applies a node's `style={{...}}` declarations. A literal is used as written; a dynamic value
    // (the spike's `style={{ width: w }}`) is evaluated in the build's scope and printed the same
    // way a `Text` payload is, so a state-driven length reaches the box at build time. False with
    // `result_.error` set when the expression cannot be evaluated or printed.
    bool apply_inline_style(const ir::Node& node, ui::Node& scene);
    bool apply_rows(const ir::Node& node, ui::Node& scene);
    // Scene_build_text_field.cpp. `automation_id` 0: no edit controller will attach.
    bool finish_text_field(const ir::Node& node, ui::Node& scene, std::string value,
                           std::uint64_t automation_id, bool controlled);

    ui::Node& root_;
    eval::Scope* scope_;
    SceneBuildResult& result_;
    const ir::IrModule* module_ = nullptr;
    // The instances being built, innermost last: each entry is the caller's state to return to.
    std::vector<CallerFrame> frames_;
    InstanceScopes* instances_ = nullptr;
    // The build's total work, shared with the evaluators that seed instance state. Null: no cap.
    eval::WorkMeter* work_ = nullptr;
    PreviewHost* host_ = nullptr;
    const SceneFieldCells* field_cells_ = nullptr;
    // Non-zero inside a callee: a hash of the instance path, mixed into automation ids so two
    // instances of one component do not share the ids of its nodes (and the ids survive a rebuild).
    std::uint64_t salt_ = 0;
    std::string instance_key_;
    std::size_t frame_index_ = 0;
    std::string loop_path_;
    // The evaluator every node/prop expression runs through. Its step budget bounds ONE expression
    // (ADR-140 section 5: "steps since reset_steps()"), so each top-level `evaluate` call below
    // resets it first; without that, a large but perfectly ordinary tree accumulated the whole
    // tree's steps and tripped the handler budget (HeatmapCalendar, WeekStrip).
    eval::Evaluator evaluator_;
    eval::PendingSession* pending_ = nullptr;
    std::uint64_t next_node_id_ = 2; // 1 is the window content root the caller owns
    // The sandbox's build ceilings (ADR-122 decision 3). The preview's own defaults are the same
    // values the fixed checks used.
    std::size_t max_nodes_ = kMaxPreviewNodes;
    std::size_t max_depth_ = kMaxPreviewDepth;
    int loop_depth_ = 0;
    // ADR-140 section 3.2 (#1797): nested component/function-component builds, bounded so a
    // runaway recursive component reports the depth budget instead of exhausting the stack.
    std::size_t component_depth_ = 0;
    // ADR-140 section 3.1 (#1797): dynamic element values need a distinct instance path per build.
    std::size_t dynamic_occurrence_ = 0;
    // The component's `ref` declarations, borrowed from the IR for the duration of one build.
    const std::vector<ir::Ref>* component_refs_ = nullptr;
    // Issue #1140 item 4: the enclosing library Forms of the node being built, innermost last,
    // as indices into `result_.forms`. Empty outside a Form. A Form instance pushes its index
    // before its subtree builds and pops it after (see `note_form_node`).
    std::vector<std::size_t> form_stack_;
};

} // namespace tessera::compiler::codegen::cli::internal
