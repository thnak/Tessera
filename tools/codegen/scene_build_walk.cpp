// SPDX-License-Identifier: MIT

// One IR node -> one scene node (issue #166; the dynamic child forms are issue #389). This is the
// static half of the walk: creation, identity, metadata, focus/scroll flags and the text payload.
// Its children are `scene_build_children.cpp`'s job, because a child may be a conditional branch or
// a repeated child, and both of those need the state decisions `scene_build_dynamic.hpp` states.
//
// Every call here is one the generated C++ makes in the same order (`emit_node.cpp`'s numbered
// emission order), so a preview tree is the tree a native build would have built for the same IR.

#include "scene_build_internal.hpp"
#include "tessera/compiler/eval/number_text.hpp"
#include "tessera/ui/scene/paint_data.hpp"

#include <charconv>
#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace ui = tessera::ui;

// One decimal id field as the IR stores it (`uiId`/`automationId` are decimal strings, section 1 of
// docs/specs/automation-ids-v1.md). An empty field is "no id": `automationId` is optional and an
// unassigned `uiId` stays empty in an unsalted run.
bool parse_id(std::string_view text, std::uint64_t& out) {
    if (text.empty()) {
        return false;
    }
    const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), out);
    return error == std::errc{} && end == text.data() + text.size();
}

// The text a value prints as, for `Text` and for a dynamic inline style. A non-string payload is
// printed the way the template printer prints it, so a `Text` whose whole body is `{count}`
// reports "3" on both sides instead of failing.
bool value_text(const eval::Value& value, std::string_view label, std::string& out,
                std::string& error) {
    if (const std::string* text = value.as_string()) {
        out = *text;
        return true;
    }
    if (value.is_null()) {
        out.clear();
        return true;
    }
    if (const std::int32_t* whole = value.as_int()) {
        out = eval::int_text(*whole);
        return true;
    }
    if (const double* number = value.as_float()) {
        out = eval::float_text(*number);
        return true;
    }
    if (const bool* flag = value.as_bool()) {
        out = *flag ? "true" : "false";
        return true;
    }
    error = std::string(label) + ": a " + std::string(eval::type_name(value)) +
            " has no printable form";
    return false;
}

// The `Text` an IR node paints. A literal is used as-is; a template is evaluated, which is the
// point of running the evaluator at all: `Count: {count}` must print the state value, not the
// source.
bool evaluate_text(eval::Evaluator& evaluator, const ir::Expr& expr, const eval::Scope& scope,
                   std::string& out, std::string& error, std::string_view label = "text") {
    auto value = evaluator.evaluate(expr, scope);
    if (!value) {
        error = std::string(label) + ": " + value.error().code + ": " + value.error().message;
        return false;
    }
    return value_text(*value, label, out, error);
}

ui::PaintData text_paint(std::string text) {
    ui::PaintData data;
    data.kind = ui::PaintKind::Text;
    data.text = std::move(text);
    return data;
}

// A literal string prop (`id`, `className`, `role`, `aria-*`), or nullptr when it is absent or
// dynamic. Dynamic metadata is evaluated by `Builder::metadata_string` below.
const std::string* literal_string(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    if (found == node.props.end() || !found->second ||
        found->second->kind != ir::ExprKind::Literal) {
        return nullptr;
    }
    return std::get_if<std::string>(&found->second->literal);
}

} // namespace

bool Builder::metadata_string(const ir::Node& node, std::string_view name, std::string_view& out,
                              bool& present) {
    present = false;
    const auto found = node.props.find(std::string(name));
    if (found == node.props.end() || !found->second) {
        return true;
    }
    // A literal string is borrowed from the IR, as before. Anything else is evaluated against the
    // scope being built (a `className` template over props and state) and kept in the result,
    // because `ui::Node` borrows the text and the tree outlives this walk.
    if (found->second->kind == ir::ExprKind::Literal) {
        if (const auto* literal = std::get_if<std::string>(&found->second->literal)) {
            out = *literal;
            present = true;
            return true;
        }
    }
    std::string text;
    if (!evaluate_text(evaluator_, *found->second, *scope_, text, result_.error)) {
        return tolerate();
    }
    if (text.empty() && found->second->kind != ir::ExprKind::Literal) {
        return true; // a null/unset value is no attribute
    }
    out = result_.strings.emplace_back(std::move(text));
    present = true;
    return true;
}

bool Builder::apply_inline_style(const ir::Node& node, ui::Node& scene) {
    for (const auto& [name, value] : node.style) {
        if (!value) {
            continue;
        }
        const std::string label = "style `" + name + "`";
        // A literal and a state-driven value take the same path: the evaluator returns the literal
        // unchanged, and a dynamic value (the spike's `style={{ width: w }}`) is evaluated in the
        // scope being built. The generated tier applies the dynamic form through `apply_state()`;
        // this walk rebuilds the whole tree on a state change, so applying it here is the same
        // observation at the same point in the tree's life. A null value declares nothing, as in
        // React (`width: maybe`).
        evaluator_.reset_steps();
        auto evaluated = evaluator_.evaluate(*value, *scope_);
        if (!evaluated) {
            result_.error =
                label + ": " + evaluated.error().code + ": " + evaluated.error().message;
            if (!tolerate()) {
                return false;
            }
            continue;
        }
        if (evaluated->is_null()) {
            continue;
        }
        std::string text;
        if (!value_text(*evaluated, label, text, result_.error)) {
            if (!tolerate()) {
                return false;
            }
            continue;
        }
        // The node borrows an inline declaration's value, so it must outlive this call (issue
        // #1560). The build's string deque is what outlives the tree.
        if (value->kind == ir::ExprKind::Literal) {
            if (const auto* literal = std::get_if<std::string>(&value->literal)) {
                scene.set_inline_style_text(name, *literal);
                continue;
            }
        }
        scene.set_inline_style_text(name, result_.strings.emplace_back(std::move(text)));
    }
    return true;
}

bool Builder::build(const ir::Component& component) {
    // The window content node is a plain `View`, the shape `AppHost` gives a scene root; the
    // component's own root is its child, exactly as a generated base attaches its tree.
    root_.set_element_kind("View");
    // The refs are borrowed for this build only, so the walk can record which scene node each one
    // resolved to (a behavior's target).
    set_component_refs(&component.refs);
    result_.frames.push_back({"", &component, 0, scope_, {}});
    return build_node_form(component.root, root_, 0);
}

// One node's subtree, with the enclosing-Form stack maintained around it (issue #1140 item 4):
// a library Form instance pushes its binding before its callee builds and pops it after, so a
// Field or button in its slot content records the right owner. The pop runs on every exit,
// including a failed build, so the stack never describes a node that is not being built.
bool Builder::build_node_scoped(const ir::Node& node, ui::Node& parent, std::size_t depth) {
    const bool is_form = is_library_form(node);
    const bool pushed = is_form && note_form_node(node, 0, false);
    if (is_form && !pushed) {
        return false; // `result_.error` names the rejected binding
    }
    const bool built = build_node(node, parent, depth);
    if (is_form) {
        form_stack_.pop_back();
    }
    return built;
}

bool Builder::build_node(const ir::Node& node, ui::Node& parent, std::size_t depth) {
    if (depth > max_depth_) {
        if (component_depth_ != 0) {
            return fail("TESSERA_IR_EVAL_DEPTH: component recursion exceeded the depth budget (" +
                        std::to_string(max_depth_) + ")");
        }
        return fail("the tree nests deeper than the preview allows (" + std::to_string(max_depth_) +
                    ")");
    }
    if (node.kind == ir::NodeKind::Dynamic) {
        // ADR-140 section 3.1 (#1797): the node owns no scene node of its own; its expression
        // decides what is built (an element, a Text, or nothing).
        return build_dynamic_node(node, parent, depth);
    }
    if (++result_.nodes > max_nodes_) {
        return fail("the tree has more nodes than the preview allows (" +
                    std::to_string(max_nodes_) + ")");
    }
    switch (node.kind) {
    case ir::NodeKind::CustomElement:
        return unsupported("`CustomElement` nodes are not previewed yet") || tolerate();
    case ir::NodeKind::VirtualList:
    case ir::NodeKind::VirtualGrid:
        return unsupported("a virtual collection (`" + node.id + "`) is not previewed yet") ||
               tolerate();
    case ir::NodeKind::Suspense:
        return build_suspense(node, parent, depth);
    case ir::NodeKind::Overlay:
        return build_overlay(node, parent, depth);
    case ir::NodeKind::Slot:
        // The position is replaced by the instance's children, so it owns no scene node.
        return build_slot(node, parent, depth);
    case ir::NodeKind::Stage3D:
        // A 3D element is data of its Stage, never a scene node (ADR-126).
        return unsupported("a Stage3D node (`" + node.id + "`) is built by its Stage");
    case ir::NodeKind::Fragment:
        // ADR-133: the roots of a multi-root component join the parent, as in generated code.
        return build_children(node, parent, depth);
    case ir::NodeKind::Component:
        // ADR-133: an instance of a multi-root component has no host node; its roots are built
        // straight into the parent.
        if (const ir::Component* callee = find_callee(node);
            callee != nullptr && callee->root.kind == ir::NodeKind::Fragment &&
            !ir::shows_at_most_one_root(*callee)) {
            return build_instance(node, parent, depth);
        }
        break;
    default:
        break;
    }

    auto created = std::make_unique<ui::Node>(next_node_id_++);
    ui::Node& scene = parent.add_child(std::move(created));
    // An instance's host node is a plain `View`, as in generated code: the callee's own root is its
    // child, and the instance's events are callback props, not scene events.
    const bool instance = node.kind == ir::NodeKind::Component;
    // A Stage is an ordinary box in the 2D scene (ADR-126), like a View with an accessible name.
    scene.set_element_kind(
        instance || node.kind == ir::NodeKind::Stage ? "View" : ir::node_kind_name(node.kind));
    if (instance) {
        // Generated hosts are typed by component name (emit_composition.cpp); the cascade key is
        // that name, and the host default (ADR-136) keys on it. Report the callee name when the
        // module is known, otherwise the IR reference, so the preview host matches native code.
        if (const ir::Component* callee = find_callee(node); callee != nullptr) {
            scene.set_component_name(callee->name);
        } else {
            scene.set_component_name(node.component);
        }
    }

    // The IR span of the JSX element this node came from (issue #171's `source.patch` slice). It is
    // recorded here because this is the last point that holds the `ir::Node`: the scene node
    // carries no span (a `ui::Node` field would break the node memory budget for a design-time-only
    // fact), so the commit path reads it from the side table this fills. A node with no span (a
    // synthesized node, or a source the front end could not locate) records nothing, and a commit
    // for it answers `component_invalid` rather than editing a guessed range.
    if (!node.source.file.empty() && node.source.length != 0) {
        result_.sources.push_back({scene.id(), node.source});
    }

    // Numeric identity: an explicit `automationId` replaces the computed `uiId` (section 2), and
    // the scene node's automation id is what the snapshot reports. Both are decimal strings.
    std::uint64_t id = 0;
    const bool has_id = parse_id(node.automation_id, id) || parse_id(node.ui_id, id);
    // Inside a callee every instance repeats the callee's ids, so each one is salted by its
    // instance ordinal; the caller's own nodes (salt 0) keep the ids the IR assigned.
    if (has_id && salt_ != 0) {
        id = (id ^ (salt_ * 0x9E3779B97F4A7C15ULL)) | 1ULL;
    }
    if (has_id) {
        scene.set_automation_id(id);
    }

    // The node's declared events, keyed by the automation id a dispatched scene event reports: that
    // id is how the session finds the handler to run, because `Node::bind_event` carries no IR
    // identity of its own. A node with a handler but no id cannot be addressed by a scripted click
    // (`click <automationId>`), so it is reported rather than silently unbound.
    // An instance node's events are the caller's callbacks (recorded by `build_instance`), not
    // scene events. Any other node's handlers belong to the frame being built.
    if (!node.events.empty() && !instance) {
        if (!has_id) {
            return fail("a node with an event handler has no automation id (`" + node.id +
                        "`), so nothing can address it");
        }
        const ir::Component& owner = *result_.frames[frame_index_].component;
        for (const auto& [event, handler] : node.events) {
            // Issue #1140 item 4: a `form::submit`/`form::reset` click names no handler body;
            // it is the enclosing library Form's action. Record it against its owning form
            // (collected in `scene_form.cpp`) instead of as a scene-event handler, so the
            // session runs the submit/reset rather than reporting the id unrun. The scene
            // binding below still installs the click callback that marks the slot reached.
            if (handler == "form::submit" || handler == "form::reset") {
                result_.form_buttons.push_back({id, handler, 0, frame_index_});
                continue;
            }
            SceneBuildResult::SceneEventHandler entry;
            entry.automation_id = id;
            entry.event = event;
            entry.handler = handler;
            entry.frame = frame_index_;
            // Issue #1199: a scene-event handler inside a list template that reads the loop names
            // runs with the item and index the node was built for, which are in the scope right now
            // and gone by dispatch time. The session binds them for the run.
            for (const ir::Handler& declared : owner.handlers) {
                if (declared.id != handler) {
                    continue;
                }
                for (const std::string& name : declared.captures) {
                    const auto bound = scope_->find(name);
                    if (bound != scope_->end()) {
                        entry.captures.emplace_back(name, bound->second);
                    }
                }
                break;
            }
            result_.handlers.push_back(std::move(entry));
        }
    }

    // Issue #1140 item 4: the library-Form binding this node belongs to (its Field, or its
    // submit/reset button). A Form instance itself was already pushed by `build_node_scoped`
    // before this node built, so only its Field/button contributions are noted here;
    // `scene_form.cpp` states the collection rule.
    if (module_ != nullptr && !is_library_form(node) && !note_form_node(node, id, has_id)) {
        return false;
    }

    // The `ref` this node carries, if any (behavior-hooks-v1.md section 8): a behavior's target is
    // the node a `ref` resolved to, so the session needs the mapping from `ref::` id to scene node.
    // Recorded here because this is the last point that holds the `ir::Node`; the scene node
    // carries no ref id of its own.
    if (component_refs_ != nullptr && salt_ == 0) {
        for (const ir::Ref& ref : *component_refs_) {
            if (ref.target == node.id) {
                result_.ref_targets.push_back({ref.id, scene.id()});
            }
        }
    }

    // Element metadata: the channels codegen fills (emit_node_attributes.cpp). They are how a
    // stylesheet selects the node and how the snapshot reports its accessible name.
    std::string_view meta;
    bool present = false;
    if (!metadata_string(node, "id", meta, present)) {
        return false;
    }
    if (present) {
        scene.set_element_id(meta);
    }
    if (!metadata_string(node, "className", meta, present)) {
        return false;
    }
    if (present) {
        scene.set_class_name(meta);
    }
    if (!metadata_string(node, "role", meta, present)) {
        return false;
    }
    if (present) {
        scene.set_role(meta);
    }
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
    if (!metadata_string(node, "tag", meta, present)) {
        return false;
    }
    if (present) {
        scene.set_element_tag(meta);
    }
    for (const auto& [name, value] : node.props) {
        if (name.rfind("aria-", 0) != 0) {
            continue;
        }
        if (!metadata_string(node, name, meta, present)) {
            return false;
        }
        if (present) {
            (void)scene.set_aria(name, meta);
        }
    }
    if (!apply_inline_style(node, scene)) {
        return false;
    }

    // A control is focusable and tab-reachable in generated code (emit_node_behavior.cpp), so the
    // preview must set it too: it decides the snapshot's `focused` state and how a control
    // participates in layout.
    if (node.kind == ir::NodeKind::Button || node.kind == ir::NodeKind::TextInput ||
        node.kind == ir::NodeKind::TextArea) {
        scene.set_focusable(true);
    }
    if (node.kind == ir::NodeKind::Scroll) {
        const std::string* axis = literal_string(node, "axis");
        const std::string_view value = axis != nullptr ? std::string_view(*axis) : "y";
        scene.set_scrollable_x(value == "x" || value == "both");
        scene.set_scrollable_y(value == "y" || value == "both");
    }

    if (instance) {
        return build_instance(node, scene, depth);
    }
    if (node.text) {
        std::string text;
        if (!evaluate_text(evaluator_, *node.text, *scope_, text, result_.error) && !tolerate()) {
            return false;
        }
        scene.set_paint_data(text_paint(std::move(text)));
    } else if (node.kind == ir::NodeKind::Button) {
        // A `Button`'s caption is its `label` prop, not its text child, so without this a button
        // painted an empty box even once the preview had a font (issue #387).
        const auto label = node.props.find("label");
        if (label != node.props.end() && label->second != nullptr) {
            std::string text;
            if (!evaluate_text(evaluator_, *label->second, *scope_, text, result_.error) &&
                !tolerate()) {
                return false;
            }
            scene.set_paint_data(text_paint(std::move(text)));
        }
    } else if (node.kind == ir::NodeKind::TextInput || node.kind == ir::NodeKind::TextArea) {
        // A text field paints its value (issue #601); the session attaches the edit controller that
        // keeps the buffer, the caret and the preedit. `value` is controlled, `defaultValue` seeds.
        const auto value = node.props.find("value");
        const bool controlled = value != node.props.end() && value->second != nullptr;
        const auto seed = controlled ? value : node.props.find("defaultValue");
        std::string text;
        if (seed != node.props.end() && seed->second != nullptr &&
            !evaluate_text(evaluator_, *seed->second, *scope_, text, result_.error) &&
            !tolerate()) {
            return false;
        }
        scene.set_paint_data(text_paint(std::move(text)));
        if (!apply_rows(node, scene)) {
            return false;
        }
        if (has_id) {
            result_.text_fields.push_back({id, node.kind == ir::NodeKind::TextArea, controlled});
        }
    } else if (node.kind == ir::NodeKind::Text && !node.children.empty()) {
        // `<Text><b>x</b></Text>` is the inline-span form, which needs the span byte ranges codegen
        // computes while it creates the children (emit_node_behavior.cpp).
        return unsupported("an inline-span `Text` (`" + node.id + "`) is not previewed yet") ||
               tolerate();
    }

    if (node.kind == ir::NodeKind::Stage) {
        // The 3D subtree is data. Previewing the scene waits for the Stage host (the evaluator
        // hookup, `tessera_stage_eval`, builds it for the tests and the generative UI); the box is
        // laid out and named like a View, with no scene children.
        return true;
    }
    return build_children(node, scene, depth);
}

// The public entry the children/instance walks call: `build_node` under the Form stack.
bool Builder::build_node_form(const ir::Node& node, ui::Node& parent, std::size_t depth) {
    return build_node_scoped(node, parent, depth);
}

} // namespace tessera::compiler::codegen::cli::internal
