// SPDX-License-Identifier: MIT

#include "core/emit_common.hpp"
#include "emit_state_codecs.hpp"

#include <set>
#include <string>
#include <string_view>

namespace tessera::compiler::codegen::internal {

std::vector<const ir::RecordType*>
persisted_records(const ir::IrModule& module, const std::vector<const ir::RecordType*>& order) {
    std::vector<std::string_view> pending;
    for (const ir::Component& component : module.components) {
        for (const ir::State& state : component.state) {
            if (!state.persist_key.empty() && state.persist_json) {
                pending.push_back(state.type);
            }
        }
    }
    std::set<std::string_view> wanted;
    while (!pending.empty()) {
        const std::string_view type = pending.back();
        pending.pop_back();
        const ir::RecordType* record = find_record_type(module, innermost_record_name(type));
        if (record == nullptr || !wanted.insert(record->name).second) {
            continue;
        }
        for (const ir::RecordMember& member : record->members) {
            pending.push_back(member.type);
        }
    }
    std::vector<const ir::RecordType*> records;
    for (const ir::RecordType* record : order) {
        if (wanted.contains(record->name)) {
            records.push_back(record);
        }
    }
    return records;
}

void emit_state_codecs(CppWriter& writer, const std::vector<const ir::RecordType*>& records) {
    const auto encoder = [](const ir::RecordType& record) {
        return "inline void tessera_state_encode(std::string& out, const " + record.name +
               "& value)";
    };
    const auto decoder = [](const ir::RecordType& record) {
        return "inline bool tessera_state_decode(const tessera::harness::JsonValue& json, " +
               record.name + "& out, tessera::appfw::StateDecode& context)";
    };
    for (const ir::RecordType* record : records) {
        writer.line(encoder(*record) + ";");
        writer.line(decoder(*record) + ";");
    }
    for (const ir::RecordType* record : records) {
        writer.line("");
        writer.open(encoder(*record));
        writer.line("out += '{';");
        for (const ir::RecordMember& member : record->members) {
            writer.line("tessera::appfw::state_encode_member(out, " + escape_string(member.name) +
                        ", value." + member.name + ");");
        }
        writer.line("out += '}';");
        writer.close("");
        writer.open(decoder(*record));
        writer.line("std::size_t found = 0;");
        writer.line("return json.is_object()");
        for (const ir::RecordMember& member : record->members) {
            writer.line("    && tessera::appfw::state_decode_member(json, " +
                        escape_string(member.name) + ", out." + member.name + ", found, context)");
        }
        writer.line("    && tessera::appfw::state_decode_end(json, found, context);");
        writer.close("");
    }
    writer.line("");
}

} // namespace tessera::compiler::codegen::internal
