// SPDX-License-Identifier: MIT

#include "emit_control.hpp"
#include "emit_observables.hpp"
#include "emit_record_set.hpp"
#include "emit_storage.hpp"

#include <algorithm>
#include <optional>
#include <string>

namespace tessera::compiler::codegen::internal {
namespace {

std::string slot_name(const ir::State& state) {
    return member_name(state.id) + "storage_";
}

// The types `state_codec.hpp` reads and writes itself, whose text a release already stored: they
// keep that form. Every other persisted JSON type goes through `state_record_codec.hpp`.
bool uses_codec(const ir::State& state) {
    return !state.persist_key.empty() && state.persist_json && state.type != "bool" &&
           state.type != "string" && state.type != "int" && state.type != "float" &&
           state.type != "double";
}

// The declared record a cell holds by value: such a cell has one dirty bit per read leaf.
const ir::RecordType* record_cell(const ir::State& state, std::span<const ir::RecordType> records) {
    const auto found = std::ranges::find(records, state.type, &ir::RecordType::name);
    return found == records.end() ? nullptr : &*found;
}

} // namespace

bool uses_storage(const ir::Component& component) {
    for (const ir::State& state : component.state) {
        if (!state.persist_key.empty()) {
            return true;
        }
    }
    return false;
}

bool uses_mount_services(const ir::Component& component) {
    return uses_observables(component) || uses_storage(component) ||
           uses_view_transitions(component);
}

bool uses_storage_codec(const ir::Component& component) {
    return std::ranges::any_of(component.state, uses_codec);
}

void emit_storage_fields(CppWriter& writer, const ir::Component& component,
                         std::span<const ir::RecordType> records) {
    for (const ir::State& state : component.state) {
        if (state.persist_key.empty()) {
            continue;
        }
        writer.line("// `" + state.id + "` persists under " + escape_string(state.persist_key) +
                    " (ADR-110).");
        writer.line("tessera::appfw::StorageSlot " + slot_name(state) + ";");
        if (const ir::RecordType* record = record_cell(state, records)) {
            // A loaded record is assigned like a handler's `set`: field by field.
            const std::string member = member_name(state.id);
            writer.line("void apply_persisted_" + member + "(" + record->name +
                        " tessera_value) {");
            std::string body;
            emit_record_set(state.id, *record, records, "std::move(tessera_value)", {}, body);
            writer.line(body);
            writer.line("}");
        }
    }
}

bool emit_storage_attach(CppWriter& writer, const ir::Component& component,
                         std::span<const ir::RecordType> records, std::string& error) {
    if (!uses_storage(component)) {
        return true;
    }
    writer.line("{");
    ++writer.indent;
    writer.line("using Owner = std::remove_pointer_t<decltype(this)>;");
    writer.line("auto* const storage_host = std::get<tessera::appfw::StateStorage*>(services_);");
    for (const ir::State& state : component.state) {
        if (state.persist_key.empty()) {
            continue;
        }
        const std::optional<std::string> cpp = cpp_type(state.type, records);
        if (!cpp) {
            error = "TESSERA_CODEGEN_UNSUPPORTED: persisted state `" + state.id +
                    "` has a type with no C++ form";
            return false;
        }
        const std::string member = member_name(state.id);
        // The change callback: decode (a text that does not parse keeps the value), compare, mark
        // the cell and ask for an update, like a handler's write would.
        writer.line("const auto apply_" + member + " = [](void* context, std::string_view text) {");
        ++writer.indent;
        writer.line("auto* const owner = static_cast<Owner*>(context);");
        if (uses_codec(state)) {
            // Read over the current value, so a member the stored text lacks keeps it (ADR-154).
            writer.line(*cpp + " value = tessera::ui::pending_state(owner->" + member + ");");
            writer.line("if (!tessera::appfw::state_load(owner->" + slot_name(state) +
                        ", text, value)) {");
            writer.line("    return;");
            writer.line("}");
        } else {
            writer.line(*cpp + " value{};");
            if (state.persist_json) {
                writer.line("if (!tessera::appfw::state_json_decode(text, value)) {");
                writer.line("    owner->" + slot_name(state) + ".reject();");
                writer.line("    return;");
                writer.line("}");
            } else {
                writer.line("value = std::string(text);");
            }
        }
        writer.line("if (tessera::ui::pending_state(owner->" + member + ") == value) {");
        writer.line("    return;");
        writer.line("}");
        if (record_cell(state, records) != nullptr) {
            writer.line("owner->apply_persisted_" + member + "(std::move(value));");
        } else {
            writer.line("tessera::ui::set_state(owner->" + member +
                        ", std::move(value), owner->dirty_, kBit_" + member + ");");
        }
        writer.line("owner->schedule_update();");
        --writer.indent;
        writer.line("};");
        writer.line("if (storage_host != nullptr && " + slot_name(state) + ".bind(*storage_host, " +
                    escape_string(state.persist_key) + ", apply_" + member + ", this)) {");
        writer.line("    if (const auto cached = " + slot_name(state) + ".cached()) {");
        writer.line("        apply_" + member + "(this, *cached);");
        writer.line("    }");
        writer.line("}");
    }
    --writer.indent;
    writer.line("}");
    return true;
}

void emit_storage_unmount(CppWriter& writer, const ir::Component& component) {
    for (const ir::State& state : component.state) {
        if (!state.persist_key.empty()) {
            writer.line(slot_name(state) + ".unbind();");
        }
    }
}

std::string storage_write_line(const ir::Component& component, const std::string& target) {
    for (const ir::State& state : component.state) {
        if (state.id != target || state.persist_key.empty()) {
            continue;
        }
        const std::string latest = "tessera::ui::pending_state(" + member_name(state.id) + ")";
        if (uses_codec(state)) {
            return "tessera::appfw::state_write(" + slot_name(state) + ", " + latest + ");\n";
        }
        return slot_name(state) + ".write(" +
               (state.persist_json ? "tessera::appfw::state_json_encode(" + latest + ")"
                                   : "std::string(" + latest + ")") +
               ");\n";
    }
    return {};
}

} // namespace tessera::compiler::codegen::internal
