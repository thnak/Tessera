// SPDX-License-Identifier: MIT

// The generated C++ service of a zustand-shim store (docs/specs/store-i18n-shims-v1.md, issue
// #1102). A store is a service `tessera::store::<Name>` that owns one `Observable<State>`; an
// action is a void method applying its `set(partial)` calls in order. The shim pass restricted the
// bodies to exactly that, so this emitter needs no general statement emission: a set reads the
// state as it was before the call (`current`) and the action's parameters, and assigns the written
// members.
//
//   void add(int n) {
//       {
//           const State current = state_.get();
//           State next = current;
//           next.count = static_cast<int>(current.count + n);
//           state_.set(std::move(next));
//       }
//   }
//
// `Observable::set` compares and schedules once per flush, so several sets in one handler notify
// the subscribed components once, and a set that changes nothing schedules nothing.

#include "core/emit_common.hpp"
#include "emit_store.hpp"
#include "expr/emit_expr.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

bool is_scalar(std::string_view ir_type) {
    return ir_type == "int" || ir::is_floating_type(ir_type) || ir_type == "bool" ||
           ir_type == "length";
}

const ir::RecordMember* find_member(const ir::RecordType& record, std::string_view name) {
    for (const ir::RecordMember& member : record.members) {
        if (member.name == name) {
            return &member;
        }
    }
    return nullptr;
}

// How a member is written to and read from the persist field format (persist_fields.hpp). A list,
// optional or record member has none: it is skipped, and keeps its initial value on a restore.
bool is_persistable(std::string_view ir_type) {
    return is_scalar(ir_type) || ir_type == "string" || ir_type == "color";
}

void emit_persist(CppWriter& writer, const ir::Store& store, const ir::RecordType& record) {
    writer.line("");
    writer.line(
        "// Persistence (docs/design/storage-module.md, section 12): the scalar members as");
    writer.line("// `name<TAB>value` lines, for `tessera::appfw::Persist<" + store.name +
                ">`. Bump kPersistVersion when a");
    writer.line(
        "// member is renamed or changes meaning and give `Persist` a migrate hook; adding a");
    writer.line("// member needs neither, the format is tolerant.");
    writer.line("static constexpr std::uint32_t kPersistVersion = 1;");
    writer.line("");
    writer.line("[[nodiscard]] static std::string persist_encode(const State& value) {");
    ++writer.indent;
    writer.line("tessera::appfw::PersistWriter out;");
    for (const ir::RecordMember& member : record.members) {
        if (is_persistable(member.type)) {
            writer.line("out.field(\"" + member.name + "\", value." + member.name + ");");
        }
    }
    writer.line("return out.take();");
    --writer.indent;
    writer.line("}");
    writer.line("");
    writer.line("[[nodiscard]] static State persist_decode(std::string_view body) {");
    ++writer.indent;
    writer.line("State value = initial_state();");
    writer.line("const tessera::appfw::PersistReader in(body);");
    for (const ir::RecordMember& member : record.members) {
        if (is_persistable(member.type)) {
            writer.line("(void)in.read(\"" + member.name + "\", value." + member.name + ");");
        }
    }
    writer.line("return value;");
    --writer.indent;
    writer.line("}");
}

bool emit_action(CppWriter& writer, const ir::IrModule& module, const ir::Store& store,
                 const ir::RecordType& record, const ir::StoreAction& action, std::string& error) {
    static const ir::Component kNoComponent;
    LocalBindings locals;
    locals.push_back({"state", "current", store.state_type});
    std::string signature = "void " + action.name + "(";
    for (std::size_t i = 0; i < action.params.size(); ++i) {
        const ir::Param& param = action.params[i];
        const std::optional<std::string> type = cpp_type(param.type, module.types);
        if (!type) {
            return fail(error, "store `" + store.name + "` action `" + action.name +
                                   "` has a parameter of type `" + param.type +
                                   "`, which has no C++ form");
        }
        signature += (i == 0 ? "" : ", ");
        signature += (is_scalar(param.type) ? *type : "const " + *type + "&") + " " + param.name;
        locals.push_back({param.name, param.name, param.type});
    }
    signature += ") {";
    writer.line(signature);
    ++writer.indent;
    for (const ir::StoreSet& set : action.sets) {
        writer.line("{");
        ++writer.indent;
        writer.line("const State current = state_.get();");
        writer.line("State next = current;");
        for (const ir::RecordField& field : set.fields) {
            const ir::RecordMember* member = find_member(record, field.name);
            if (member == nullptr || field.value == nullptr) {
                return fail(error, "store `" + store.name + "` action `" + action.name +
                                       "` sets `" + field.name + "`, which `" + record.name +
                                       "` does not declare");
            }
            const ExprEmission value = emit_expr(*field.value, kNoComponent, locals);
            if (!value.error.empty()) {
                return fail(error, "store `" + store.name + "` action `" + action.name +
                                       "`: " + value.error);
            }
            // A numeric expression may be wider than the member (`int` is 32-bit, a sum is not);
            // the cast is the language's conversion, explicit so -Wconversion stays quiet.
            std::string text = value.text;
            if (member->type == "int" || ir::is_floating_type(member->type) ||
                member->type == "length") {
                text = "static_cast<" + std::string(member->type == "int" ? "int" : "double") +
                       ">(" + text + ")";
            }
            writer.line("next." + field.name + " = " + text + ";");
        }
        writer.line("state_.set(std::move(next));");
        --writer.indent;
        writer.line("}");
    }
    --writer.indent;
    writer.line("}");
    return true;
}

} // namespace

std::string store_header_name(const ir::Store& store) {
    return store.name + ".store.hpp";
}

bool emit_store_header(const ir::IrModule& module, const ir::Store& store, GeneratedFile& file,
                       std::string& error) {
    const auto record =
        std::find_if(module.types.begin(), module.types.end(),
                     [&](const ir::RecordType& type) { return type.name == store.state_type; });
    if (record == module.types.end() || store.initial == nullptr) {
        return fail(error, "store `" + store.name + "` needs a declared record state type");
    }
    static const ir::Component kNoComponent;
    const ExprEmission initial = emit_expr(*store.initial, kNoComponent);
    if (!initial.error.empty()) {
        return fail(error, "store `" + store.name + "` initial state: " + initial.error);
    }
    for (const ir::StoreAction& action : store.actions) {
        if (reserved_member(action.name) || action.name == "state" || action.name == "State" ||
            action.name == "initial_state" || action.name == "kServiceId" ||
            action.name == "persist_encode" || action.name == "persist_decode" ||
            action.name == "kPersistVersion") {
            return fail(error, "store `" + store.name + "` action `" + action.name +
                                   "` collides with a generated member");
        }
    }
    const std::string state_type = module.name + "::gen::" + store.state_type;
    CppWriter writer;
    writer.line("// SPDX-License-Identifier: MIT");
    writer.line("// Generated by Tessera codegen from the IR (store `" + store.name +
                "`); see docs/specs/store-i18n-shims-v1.md.");
    writer.line("// Developer code belongs only inside [DEVELOPER_LOGIC_START/END] regions.");
    writer.line("#pragma once");
    writer.line("");
    writer.line("#include \"" + module.name + "_types.hpp\"");
    writer.line("#include \"tessera/appfw/observable.hpp\"");
    writer.line("#include \"tessera/appfw/persist_fields.hpp\"");
    writer.line("#include \"tessera/appfw/service_id.hpp\"");
    writer.line("#include \"tessera/ui/scene/update_scheduler.hpp\"");
    writer.line("");
    writer.line("#include <cstdint>");
    writer.line("#include <optional>");
    writer.line("#include <string>");
    writer.line("#include <string_view>");
    writer.line("#include <utility>");
    writer.line("#include <vector>");
    writer.line("");
    writer.open("namespace tessera::store");
    writer.line("// The service `" + store.id + "`: provide one per application with");
    writer.line("// `context.provide<" + store.name +
                ">(store)`; components read `state()` and call the");
    writer.line("// action methods through `useService<" + store.name + ">()`.");
    writer.open("class " + store.name + " final");
    writer.line("public:");
    writer.line("using State = " + state_type + ";");
    writer.line("static constexpr tessera::appfw::ServiceId kServiceId =");
    writer.line("    tessera::appfw::service_id(\"" + store.id + "\");");
    writer.line("");
    writer.line("explicit " + store.name + "(tessera::ui::UpdateScheduler& scheduler)");
    writer.line("    : state_(scheduler, initial_state()) {}");
    writer.line("");
    writer.line("// The observable the manifest names; subscribing registers an observer, so it is "
                "not const.");
    writer.line("[[nodiscard]] tessera::appfw::Observable<State>& state() noexcept {");
    writer.line("    return state_;");
    writer.line("}");
    for (const ir::StoreAction& action : store.actions) {
        writer.line("");
        if (!emit_action(writer, module, store, *record, action, error)) {
            return false;
        }
    }
    emit_persist(writer, store, *record);
    writer.line("");
    writer.line("private:");
    writer.line("static State initial_state() {");
    writer.line("    using namespace " + module.name + "::gen;");
    writer.line("    return " + initial.text + ";");
    writer.line("}");
    writer.line("");
    writer.line("tessera::appfw::Observable<State> state_;");
    writer.close(";");
    writer.close("");
    file.path = store_header_name(store);
    file.text = std::move(writer.text);
    return true;
}

} // namespace tessera::compiler::codegen::internal
