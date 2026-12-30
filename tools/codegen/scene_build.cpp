// SPDX-License-Identifier: MIT

// IR -> live scene tree for the in-memory preview (issue #166): the entry point that seeds state
// and then hands the walk to `scene_build_walk.cpp` / `scene_build_children.cpp`.
//
// **Where a branch's condition and a list's items come from (issue #389).** Both come from the
// scope this function seeds, and from nothing else:
//
//   1. the cells carried from the previous evaluation of an edited source (`scene_state.cpp`, the
//      `carry` rule) are already in `scope` and win;
//   2. every remaining declared `useState`/`useAnimatedValue` cell is evaluated from its
//   initializer,
//      which is the value the app has before any handler runs;
//   3. a handler the session dispatches assigns into this same `scope` (`scene_session.cpp`), so
//   the
//      next rebuild sees the new value.
//
// A condition is then a `ir::Expr` evaluated through `eval::Evaluator::evaluate()` against that
// scope, and a list's items are the list the loop's `source` reference resolves to in it. That is
// one evaluator and one notion of state for the preview's text, its branches and its lists -- the
// preview does not grow a second semantic path, so what it shows keeps predicting what the
// generated C++ would show for the same state.
//
// The bounded subset is stated in `scene_build_dynamic.hpp`: one list source per repeated child,
// read at the seeded state, at most kMaxPreviewItems items; a condition must be a bool; anything
// else is a named `TESSERA_SCENE_UNSUPPORTED` carrying the node id.

#include "scene_build.hpp"
#include "scene_build_internal.hpp"
#include "scene_pending.hpp"
#include "scene_persist.hpp"

#include <string>

namespace tessera::compiler::codegen::cli {
namespace {

namespace eval = tessera::compiler::eval;
namespace ir = tessera::compiler::ir;

} // namespace

namespace internal {
// The zero value of an IR type, which is what a generated `obs_<name>_value()` accessor returns
// before the service is attached (observable-render-read.md section 4): the preview has no service
// to read, so it starts every observable the host did not seed from the same value (#1057). A
// record is built member by member (an optional member is left out, as the format allows), a list
// is empty and an optional is absent. `depth` stops a malformed self-referencing table.
eval::Value zero_value(const std::string& type, const ir::IrModule* module, int depth) {
    if (type == "bool") {
        return eval::Value::of_bool(false);
    }
    if (type == "int") {
        return eval::Value::of_int(0);
    }
    if (type == "float" || type == "length") {
        return eval::Value::of_float(0.0);
    }
    if (type == "string" || type == "color") {
        return eval::Value::of_string(std::string());
    }
    if (type.rfind("list<", 0) == 0) {
        return eval::Value::of_list({});
    }
    constexpr std::string_view kMapPrefix = "map<string,";
    if (type.rfind(kMapPrefix, 0) == 0 && type.back() == '>' && depth < 8) {
        eval::MapValue map;
        map.zero = zero_value(type.substr(kMapPrefix.size(), type.size() - kMapPrefix.size() - 1),
                              module, depth + 1);
        return eval::Value::of_map(std::move(map));
    }
    if (module != nullptr && depth < 8) {
        for (const ir::RecordType& record : module->types) {
            if (record.name != type) {
                continue;
            }
            eval::Record value;
            value.type = record.name;
            for (const ir::RecordMember& member : record.members) {
                if (!member.optional) {
                    value.fields.push_back(
                        {member.name, zero_value(member.type, module, depth + 1)});
                }
            }
            return eval::Value::of_record(std::move(value));
        }
    }
    return eval::Value::null();
}

namespace {
// The store a component's `state` observable reads: the service the observable names is declared
// with the generated class `tessera::store::<Name>`.
const ir::Store* find_store(const ir::Component& component, const ir::IrModule& module,
                            const ir::Observable& observable) {
    for (const ir::Service& service : component.services) {
        if (service.id != observable.service) {
            continue;
        }
        for (const ir::Store& store : module.stores) {
            if (service.type == "tessera::store::" + store.name) {
                return &store;
            }
        }
    }
    return nullptr;
}
} // namespace

bool seed_component_scope(const ir::Component& component, eval::Scope& scope, std::string& error,
                          const ir::IrModule* module, eval::WorkMeter* work, PreviewHost* host) {
    // The state cells first, in declaration order, from their initializers: a node expression reads
    // them through `state::<name>` (ir-v1 section 4), so the scope must exist before the walk. This
    // is the evaluator's `initial_scope()` rule (tests/parity/parity_runner.cpp), kept in step with
    // it by construction: both build the scope from the declared cells and their initial
    // expressions.
    eval::Evaluator evaluator;
    evaluator.set_work_meter(work);
    if (module != nullptr) {
        evaluator.set_record_types(&module->types);
    }
    const eval::Scope empty;
    // The state cells of a carried edit are already in `scope` (`scene_state.cpp`); every other
    // cell is evaluated from its initializer. The presence test is the whole merge rule: a carried
    // value is never recomputed, and an initializer never overwrites one. This keeps the preview's
    // "state survives an edit" behaviour in one place instead of re-deriving it per caller.
    const auto add = [&](const std::string& id, const std::string& type,
                         const ir::ExprPtr& initial) -> bool {
        if (scope.find(id) != scope.end()) {
            return true; // carried across the edit
        }
        if (!initial) {
            scope[id] = eval::Value::null();
            return true;
        }
        // A component instance reads its props in an initializer (`useState(defaultChecked)`): the
        // callee's props are already in `scope` (ADR-122 spike), so it is the evaluation scope. A
        // root component has no props, which leaves it what it was.
        auto value = evaluator.evaluate(*initial, scope);
        if (!value) {
            error = id + ": " + value.error().code + ": " + value.error().message;
            if (host == nullptr || (work != nullptr && work->spent())) {
                return false;
            }
            host->degraded(error);
            error.clear();
            scope[id] = zero_value(type, module, 0);
            return true;
        }
        // A float-typed cell holds a double even when its initial is written as an integer, as the
        // generated field does (`float` and `length` both map to `double`).
        if ((type == "float" || type == "length") && value->as_int() != nullptr) {
            *value = eval::Value::of_float(value->number());
        }
        // A `float` cell is 32 bit: its initial rounds and every later store does (#1887 slice 3b).
        if (type == "float") {
            if (const double* number = value->as_float()) {
                *value = eval::Value::of_float(eval::Evaluator::round_to_binary32(*number));
            }
            evaluator.mark_binary32(id);
        }
        // ADR-111 item 4: a `map<string,V>` cell's absent-key zero comes from V, which the map
        // value cannot infer from an empty literal, so the declared type seeds it.
        constexpr std::string_view kMapPrefix = "map<string,";
        if (type.rfind(kMapPrefix, 0) == 0 && type.back() == '>' && value->as_map() != nullptr) {
            const eval::MapValue* current = value->as_map();
            if (!current->zero) {
                eval::MapValue map = *current;
                map.zero = zero_value(
                    type.substr(kMapPrefix.size(), type.size() - kMapPrefix.size() - 1), module, 0);
                *value = eval::Value::of_map(std::move(map));
            }
        }
        scope[id] = std::move(*value);
        return true;
    };
    for (const ir::State& state : component.state) {
        if (!add(state.id, state.type, state.initial)) {
            return false;
        }
    }
    for (const ir::AnimatedValue& value : component.animated_values) {
        if (!add(value.id, value.type, value.initial)) {
            return false;
        }
    }
    // A `useStorage` cell reads what the host stored under its key, over any value it had.
    if (host != nullptr) {
        for (const ir::State& state : component.state) {
            if (state.persist_key.empty()) {
                continue;
            }
            const std::optional<std::string> text = host->stored(state.persist_key);
            if (!text) {
                continue;
            }
            if (auto value = decode_persisted(state.type, state.persist_json, *text)) {
                scope[state.id] = std::move(*value);
            }
        }
    }
    // A store observable (`useCart` of the zustand shim) reads the service's `state` member, which
    // the generated class constructs from the store's initial record; the preview has no service,
    // so it evaluates the same record (issue #1102).
    if (module != nullptr) {
        for (const ir::Observable& observable : component.observables) {
            if (observable.member != "state" || scope.find(observable.id) != scope.end()) {
                continue;
            }
            const ir::Store* store = find_store(component, *module, observable);
            if (store == nullptr || store->initial == nullptr) {
                continue;
            }
            auto value = evaluator.evaluate(*store->initial, empty);
            if (!value) {
                error = observable.id + ": " + value.error().code + ": " + value.error().message;
                return false;
            }
            scope[observable.id] = std::move(*value);
        }
    }
    // Any other service observable has no service in the preview either: it reads the zero value of
    // its type, so a component that renders one still builds (#1057).
    // A host answers for its services on every build, so a value that moved (the route) is read.
    for (const ir::Observable& observable : component.observables) {
        if (observable.member != "state" && host != nullptr) {
            for (const ir::Service& service : component.services) {
                if (service.id != observable.service) {
                    continue;
                }
                if (auto value = host->observe(service, observable)) {
                    scope[observable.id] = std::move(*value);
                }
            }
        }
        if (scope.find(observable.id) == scope.end()) {
            scope[observable.id] = zero_value(observable.type, module, 0);
        }
    }
    // An `environment` hook value (docs/specs/jsx-subset-v1.md section 7.1, issue #692) is
    // engine-owned, so the preview seeds it with the same initial the generated base's field starts
    // at. The session overwrites it from the live viewport after the build, exactly as it does for
    // a behavior output.
    for (const ir::Environment& env : component.environment) {
        if (scope.find(env.id) != scope.end()) {
            continue;
        }
        if (env.provider == "reduced_motion") {
            scope[env.id] = eval::Value::of_bool(false); // #1316: not reduced until the viewer says
            continue;
        }
        scope[env.id] =
            eval::Value::of_string(env.provider == "breakpoint" ? "compact" : "default");
    }
    // A behavior output is readable in any pure expression (behavior-hooks-v1.md section 6), and
    // before the first attach it holds its manifest default (section 8). The preview seeds each one
    // with that default here, so the first build reads a value instead of failing on an unknown
    // ref; the session overwrites them from the live instance after it attaches.
    for (const ir::Behavior& behavior : component.behaviors) {
        for (const ir::BehaviorOutput& output : behavior.outputs) {
            const std::string id = behavior.id + "." + output.name;
            if (scope.find(id) != scope.end()) {
                continue;
            }
            if (output.type == "bool") {
                scope[id] = eval::Value::of_bool(false);
            } else if (output.type == "number") {
                scope[id] = eval::Value::of_float(0.0);
            } else {
                scope[id] = eval::Value::of_string(std::string());
            }
        }
    }
    return true;
}
} // namespace internal

SceneBuildResult build_scene(const ir::Component& component, ui::Node& root, eval::Scope& scope,
                             const ir::IrModule* module, InstanceScopes* instances,
                             eval::PendingSession* pending, const PreviewMessages* messages,
                             const SceneBuildLimits& limits) {
    SceneBuildResult result;
    // A caller with no session keeps no instance state: the scopes live for this build only, so the
    // frames in the result must not be used after it returns.
    InstanceScopes local;
    eval::WorkMeter meter{.limit = limits.max_total_work};
    eval::WorkMeter* const work = limits.max_total_work != 0 ? &meter : nullptr;
    const auto finish = [&] {
        result.work = meter.used;
        result.work_spent = !result.error.empty() && meter.spent();
    };
    if (!internal::seed_component_scope(component, scope, result.error, module, work,
                                        limits.host)) {
        finish();
        return result;
    }
    if (pending != nullptr && pending->configured()) {
        // The seed gave every behavior output its manifest default; the pending session owns these,
        // so the evaluator must reach it (an unresolved `beh::` read) instead of a stale default.
        for (const ir::Behavior& behavior : component.behaviors) {
            if (pending_drives(behavior)) {
                for (const ir::BehaviorOutput& output : behavior.outputs) {
                    scope.erase(behavior.id + "." + output.name);
                }
            }
        }
    }
    internal::Builder builder(root, scope, result, module,
                              instances != nullptr ? instances : &local, limits, work);
    builder.set_pending(pending);
    if (messages != nullptr) {
        builder.set_messages(*messages);
    }
    // A failed build leaves `error` set for the caller; the tree is discarded, because a partially
    // built tree would be a snapshot of a program that does not exist.
    (void)builder.build(component);
    finish();
    return result;
}

} // namespace tessera::compiler::codegen::cli
