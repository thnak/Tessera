// SPDX-License-Identifier: MIT

// Effect dependency hashing (docs/design/compiler.md section 11): each `useEffect` dependency
// resolved to the generated member or accessor it reads, folded into the effect's deps hash. Split
// out of emit_lifecycle.cpp, which keeps mount/update_effects/unmount.

#include "core/emit_common.hpp"
#include "core/emit_record_hash.hpp"
#include "emit_effect_deps.hpp"
#include "hooks/emit_behavior_options.hpp"
#include "hooks/emit_environment.hpp"
#include "hooks/emit_observables.hpp"
#include "hooks/emit_resources.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {

// Defined in `text_type_declared.cpp`.
std::string_view declared_ir_type(const ir::Component& component, std::string_view id);

namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

// Resolves one effect dependency to its generated member and C++ type. A record-typed cell is
// allowed (its type now has a generated `hash_value`, ADR-051 implementation note #834); the
// caller picks the hash spelling from `is_record`.
bool dep_member(const ir::Component& component, const ir::IrModule& module, std::string_view dep,
                std::string& member, std::string& type, bool& is_record, std::string& error) {
    const auto resolve_record = [&](std::string_view ir_type) {
        return find_record_type(module, ir_type) != nullptr;
    };
    for (const ir::State& state : component.state) {
        if (state.id == dep) {
            const std::optional<std::string> mapped = cpp_type(state.type, module.types);
            if (!mapped) {
                return fail(error,
                            "effect dep `" + std::string(dep) + "` has a type with no C++ form");
            }
            member = member_name(state.id);
            type = *mapped;
            is_record = resolve_record(state.type);
            return true;
        }
    }
    for (const ir::Environment& env : component.environment) {
        if (env.id == dep) {
            member = member_name(env.id);
            type = environment_cpp_type(env, module.types);
            is_record = false;
            return true;
        }
    }
    for (const ir::Prop& prop : component.props) {
        if ("prop::" + prop.name != dep) {
            continue;
        }
        const std::optional<std::string> mapped = cpp_type(prop.type, module.types);
        if (!mapped) {
            return fail(error, "effect dep `" + std::string(dep) + "` has a type with no C++ form");
        }
        member = member_name("prop::" + prop.name);
        type = *mapped;
        is_record = resolve_record(prop.type);
        return true;
    }
    for (const ir::AnimatedValue& value : component.animated_values) {
        if (value.id == dep) {
            const std::optional<std::string> mapped = cpp_type(value.type, module.types);
            if (!mapped) {
                return fail(error,
                            "effect dep `" + std::string(dep) + "` has a type with no C++ form");
            }
            member = member_name(value.id);
            type = *mapped;
            is_record = resolve_record(value.type);
            return true;
        }
    }
    if (dep.rfind("beh::", 0) == 0) {
        return behavior_dep_member(component, module, dep, member, type, is_record, error);
    }
    for (const ir::Observable& observable : component.observables) {
        if (observable.id != dep) {
            continue;
        }
        const std::optional<std::string> mapped = cpp_type(observable.type, module.types);
        if (!mapped) {
            return fail(error, "effect dep `" + std::string(dep) + "` has a type with no C++ form");
        }
        // The live value through the generated accessor (the zero value before attach).
        member = observable_accessor_name(observable) + "()";
        type = *mapped;
        is_record = resolve_record(observable.type);
        return true;
    }
    return fail(error, "effect dep `" + std::string(dep) +
                           "` is not a state, prop, animated value or observable reference");
}

// A resource field as the value an effect hashes: the generated public accessors of the component
// (`res_feed_status()`, `res_feed_state()`), read through `component`.
bool resource_dep_hash_expression(const ir::Component& component, const std::string& dep,
                                  std::string& expression, std::string& error) {
    const std::size_t dot = dep.find('.');
    const std::string id = dep.substr(0, dot);
    const std::string field = dep.substr(dot + 1);
    for (const ir::Resource& resource : component.resources) {
        if (resource.id != id) {
            continue;
        }
        const std::string stem = "component." + resource_stem(resource);
        if (field == "status") {
            expression = "std::string_view(" + stem + "_status())";
        } else if (field == "error") {
            expression = "std::string_view(" + stem + "_state().error)";
        } else if (resource.type == "string") {
            expression = "std::string_view(" + stem + "_state().text)";
        } else if (resource.type == "bool") {
            expression = "(" + stem + "_state().number != 0.0)";
        } else if (resource.type == "int") {
            expression = "static_cast<std::int64_t>(" + stem + "_state().number)";
        } else if (ir::is_floating_type(resource.type)) {
            expression = stem + "_state().number";
        } else if (!resource.type.empty()) {
            // A list, record or optional (issue #1525): the data changes exactly when the
            // resource publishes a new epoch, so the epoch is the dependency.
            expression = "static_cast<std::int64_t>(" + stem + "_state().epoch)";
        } else {
            return fail(error, "effect dep `" + dep +
                                   "` reads the data of an untyped resource (the service method's "
                                   "declared return type is neither a scalar nor a declared "
                                   "record)");
        }
        return true;
    }
    return fail(error, "effect dep `" + dep + "` names no resource of this component");
}

// `obs::current.id`: the field of a record observable read through the generated accessor (the
// zero record before attach), so a field dependency re-runs the effect only when that field
// changes.
bool observable_field_dep(const ir::Component& component, const ir::IrModule& module,
                          const std::string& dep, std::string& expression, bool& is_record,
                          std::string& error) {
    const std::size_t dot = dep.find('.');
    const std::string id = dep.substr(0, dot);
    const std::string field = dep.substr(dot + 1);
    for (const ir::Observable& observable : component.observables) {
        if (observable.id != id) {
            continue;
        }
        const ir::RecordType* record = find_record_type(module, observable.type);
        if (record == nullptr) {
            return fail(error, "effect dep `" + dep + "` names a field of `" + observable.type +
                                   "`, which is not a declared record");
        }
        for (const ir::RecordMember& member : record->members) {
            if (member.name == field) {
                expression = "component." + observable_accessor_name(observable) + "()." + field;
                is_record = find_record_type(module, member.type) != nullptr;
                return true;
            }
        }
        return fail(error, "effect dep `" + dep + "`: record `" + observable.type +
                               "` has no field `" + field + "`");
    }
    return fail(error, "effect dep `" + dep + "` names no observable of this component");
}

} // namespace

bool emit_dep_hash(CppWriter& writer, const ir::Component& component, const ir::IrModule& module,
                   std::size_t index, const ir::Effect& effect, std::string& error) {
    writer.line("std::uint64_t dep_hash_" + std::to_string(index) + "(const " + component.name +
                "& component) {");
    ++writer.indent;
    writer.line("std::uint64_t hash = tessera::ui::kEffectHashSeed;");
    if (effect.deps.empty()) {
        // A mount-only effect (`[]`) reads nothing: keep -Wunused-parameter quiet.
        writer.line("(void)component;");
    }
    for (const std::string& dep : effect.deps) {
        if (dep.rfind("res::", 0) == 0) {
            std::string expression;
            if (!resource_dep_hash_expression(component, dep, expression, error)) {
                return false;
            }
            writer.line("hash = tessera::ui::effect_hash(hash, " + expression + ");");
            continue;
        }
        if (dep.rfind("obs::", 0) == 0 && dep.find('.') != std::string::npos) {
            // `current.id` of a record observable (#1228): the live field through the accessor.
            std::string expression;
            bool is_record = false;
            if (!observable_field_dep(component, module, dep, expression, is_record, error)) {
                return false;
            }
            writer.line("hash = tessera::ui::effect_hash(hash, " +
                        (is_record ? "hash_value(" + expression + ")" : expression) + ");");
            continue;
        }
        std::string member;
        std::string type;
        bool is_record = false;
        if (!dep_member(component, module, dep, member, type, is_record, error)) {
            return false;
        }
        // A nullable dep (`[who]` of `User | null`): presence, then the value.
        if (type.starts_with("std::optional<")) {
            if (!emit_value_hash(writer, declared_ir_type(component, dep), "component." + member,
                                 module, 0, error)) {
                return false;
            }
            continue;
        }
        // A record folds its generated field-wise hash in as a 64-bit value; every other type uses
        // the scalar/list overload directly.
        writer.line("hash = tessera::ui::effect_hash(hash, " +
                    (is_record ? "hash_value(component." + member + ")" : "component." + member) +
                    ");");
    }
    writer.line("return hash;");
    --writer.indent;
    writer.line("}");
    return true;
}

} // namespace tessera::compiler::codegen::internal
