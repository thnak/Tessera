// SPDX-License-Identifier: MIT

// A user component instance in the preview scene build (issue #594). The callee is built under a
// host `View` (the shape generated code gives an instance, docs/design/compiler-node-state.md), in
// a scope of its own: its props are the caller's expressions evaluated in the caller's scope, its
// state cells live in the session's `InstanceScopes` under the instance's path (so they survive a
// rebuild), and a `Slot` splices the instance's children back in under the CALLER's scope
// (ir-v1 section 3.4: slot content belongs to the caller).
//
// The instance node's `events` are the caller's callbacks for this instance. They are recorded on
// the instance's frame, and the session runs the caller's handler when the callee's handler
// reaches a `callProp` for that name.

#include "scene_build_internal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;
namespace ui = tessera::ui;

// FNV-1a of the instance path, never zero: zero means "not inside an instance".
std::uint64_t path_salt(const std::string& path) {
    std::uint64_t hash = 1469598103934665603ULL;
    for (const char c : path) {
        hash = (hash ^ static_cast<unsigned char>(c)) * 1099511628211ULL;
    }
    return hash | 1ULL;
}

} // namespace

Builder::Context Builder::capture() const {
    return {scope_, loop_depth_, component_refs_, salt_, instance_key_, frame_index_, loop_path_};
}

void Builder::apply(const Context& context) {
    scope_ = context.scope;
    loop_depth_ = context.loop_depth;
    component_refs_ = context.refs;
    salt_ = context.salt;
    instance_key_ = context.key;
    frame_index_ = context.frame;
    loop_path_ = context.loop_path;
}

const ir::Component* Builder::find_callee(const ir::Node& node) const {
    if (module_ == nullptr) {
        return nullptr;
    }
    for (const ir::Component& candidate : module_->components) {
        if (candidate.id == node.component || candidate.component_id == node.component ||
            candidate.name == node.component) {
            return &candidate;
        }
    }
    return nullptr;
}

// `host` is the instance's host node, or the caller's parent for a multi-root callee (ADR-133),
// whose roots join that parent.
bool Builder::build_instance(const ir::Node& node, ui::Node& host, std::size_t depth) {
    if (module_ == nullptr || instances_ == nullptr) {
        return unsupported("a user component instance (`" + node.id +
                           "`) needs the project's components, which this build was not given");
    }
    const ir::Component* callee = find_callee(node);
    if (node.component_expr) {
        if (!resolve_dynamic_component(node, host, depth, callee)) {
            return false;
        }
        if (callee == nullptr) {
            return true; // a function component or element value built into the host directly
        }
    }
    if (callee == nullptr) {
        return unsupported("a user component instance (`" + node.id + "`) names `" +
                           node.component + "`, which is not in the project");
    }
    host.set_component_name(callee->name);
    if (component_depth_ >= max_depth_) {
        return fail("TESSERA_IR_EVAL_DEPTH: component recursion exceeded the depth budget (" +
                    std::to_string(max_depth_) + ")");
    }
    struct DepthGuard {
        std::size_t& depth;
        explicit DepthGuard(std::size_t& value)
            : depth(value) {
            ++depth;
        }
        ~DepthGuard() {
            --depth;
        }
    } depth_guard(component_depth_);
    std::map<std::string, eval::Value> spread_props;
    if (!evaluate_spread_props(node, spread_props)) {
        return false;
    }
    const std::string key = instance_key_ + "/" + node.id + loop_path_;
    // The callee's scope: a state cell the instance already has is kept (the rebuild after a
    // click), its props are re-evaluated every build, and any cell it lacks starts at its
    // initializer. A callback prop and the `children` slot carry no value.
    eval::Scope& callee_scope = (*instances_)[key];
    for (const ir::Prop& prop : callee->props) {
        if (prop.type == "children" || prop.type == "callback") {
            continue;
        }
        if (prop.type == "list<element>") {
            // Issue #1610: an indexed slot reads as its entries, so `panels.length` is the count
            // the caller passed; the entries themselves are built by the slot, not read as values.
            std::size_t entries = 0;
            for (const ir::Node& child : node.children) {
                entries += child.slot == prop.name ? 1U : 0U;
            }
            callee_scope["prop::" + prop.name] =
                eval::Value::of_list(eval::List(entries, eval::Value::null()));
            continue;
        }
        // ADR-131: a named slot reads as its presence, false when the caller passed nothing.
        if (prop.type == "element" && node.props.find(prop.name) == node.props.end()) {
            callee_scope["prop::" + prop.name] = eval::Value::of_bool(false);
            continue;
        }
        const auto given = node.props.find(prop.name);
        const auto spread = spread_props.find(prop.name);
        const eval::Scope empty;
        const bool from_caller = given != node.props.end() && given->second != nullptr;
        eval::Value value = eval::Value::null();
        if (from_caller) {
            evaluator_.reset_steps();
            auto evaluated = evaluator_.evaluate(*given->second, *scope_);
            if (evaluated) {
                value = std::move(*evaluated);
            } else {
                result_.error = "prop `" + prop.name + "` of `" + node.id +
                                "`: " + evaluated.error().code + ": " + evaluated.error().message;
                if (!tolerate()) {
                    return false;
                }
                value = zero_value(prop.type, module_, 0);
            }
        } else if (spread != spread_props.end()) {
            value = spread->second;
        } else if (prop.default_value != nullptr) {
            evaluator_.reset_steps();
            auto evaluated = evaluator_.evaluate(*prop.default_value, empty);
            if (!evaluated) {
                return fail("prop `" + prop.name + "` of `" + node.id +
                            "`: " + evaluated.error().code + ": " + evaluated.error().message);
            }
            value = std::move(*evaluated);
        }
        if ((prop.type == "float" || prop.type == "length") && value.as_int() != nullptr) {
            value = eval::Value::of_float(value.number());
        }
        callee_scope["prop::" + prop.name] = std::move(value);
    }
    if (field_cells_ != nullptr) {
        if (const auto cells = field_cells_->find(key); cells != field_cells_->end()) {
            for (const auto& [name, value] : cells->second) {
                callee_scope[name] = value;
            }
        }
    }
    if (!seed_component_scope(*callee, callee_scope, result_.error, module_, work_, host_)) {
        return false;
    }

    SceneInstanceFrame frame;
    frame.key = key;
    frame.node_id = node.id;
    frame.component = callee;
    frame.parent = frame_index_;
    frame.scope = &callee_scope;
    frame.callbacks.insert(node.events.begin(), node.events.end());
    // Issue #1196: the loop names a callback's handler reads are bound in the caller's scope right
    // now (the item being built); keep their values for the handler to run with later.
    for (const auto& [event, handler_id] : node.events) {
        for (const ir::Handler& handler : result_.frames[frame_index_].component->handlers) {
            if (handler.id != handler_id) {
                continue;
            }
            for (const std::string& name : handler.captures) {
                const auto bound = scope_->find(name);
                if (bound != scope_->end()) {
                    frame.callback_captures[event].emplace_back(name, bound->second);
                }
            }
        }
    }
    result_.frames.push_back(std::move(frame));

    const CallerFrame caller{capture(), &node};
    frames_.push_back(caller);
    scope_ = &callee_scope;
    loop_depth_ = 0;
    component_refs_ = nullptr;
    instance_key_ = key;
    frame_index_ = result_.frames.size() - 1;
    salt_ = path_salt(key);
    loop_path_.clear();
    const bool built = build_node_form(callee->root, host, depth + 1);
    apply(caller.context);
    frames_.pop_back();
    return built;
}

bool Builder::build_slot(const ir::Node& slot, ui::Node& parent, std::size_t depth) {
    if (frames_.empty()) {
        return unsupported("a `Slot` position (`" + slot.id + "`) outside a component instance");
    }
    // ADR-131: an indexed slot shows the entry its index names, read in the callee's scope; an
    // index outside the list shows nothing, as in generated code.
    std::optional<std::size_t> entry;
    if (slot.slot_index) {
        evaluator_.reset_steps();
        auto index = evaluator_.evaluate(*slot.slot_index, *scope_);
        if (!index) {
            return fail("slot index of `" + slot.id + "`: " + index.error().code + ": " +
                        index.error().message);
        }
        const std::int32_t* whole = index->as_int();
        if (whole == nullptr || *whole < 0) {
            return true;
        }
        entry = static_cast<std::size_t>(*whole);
    }
    // The content belongs to the caller: it is built under the caller's scope, loop locals, frame
    // and id salt, then the callee's context is put back. A forwarded Slot inside that content
    // reaches the next caller out the same way.
    const CallerFrame caller = frames_.back();
    const Context callee_context = capture();
    frames_.pop_back();
    apply(caller.context);
    const bool built = build_slot_content(*caller.instance, slot.name, entry, parent, depth);
    frames_.push_back(caller);
    apply(callee_context);
    return built;
}

bool Builder::build_slot_content(const ir::Node& instance, const std::string& name,
                                 std::optional<std::size_t> entry, ui::Node& parent,
                                 std::size_t depth) {
    std::size_t seen = 0;
    for (const ir::Node& child : instance.children) {
        if (child.slot != name || (entry && seen++ != *entry)) {
            continue;
        }
        const bool built = child.condition ? build_conditional_child(child, parent, depth)
                           : child.loop    ? build_repeated_child(child, parent, depth)
                                           : build_node_form(child, parent, depth + 1);
        if (!built) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::cli::internal
