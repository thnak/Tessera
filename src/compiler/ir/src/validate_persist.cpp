// SPDX-License-Identifier: MIT

// ADR-118 / ADR-154: which state types can be persisted (docs/specs/dom-substitutes-v1.md
// section 11). The generated codec handles booleans, strings, numbers, records, lists and nullable
// forms of these; the walk is bounded so the stored text stays inside the decoder's depth cap.

#include "tessera/compiler/ir/numeric_types.hpp"
#include "validate_internal.hpp"

#include <string>
#include <string_view>

namespace tessera::compiler::ir {
namespace {

bool unwrap(std::string_view& type, std::string_view prefix) {
    if (type.size() <= prefix.size() + 1 || type.substr(0, prefix.size()) != prefix ||
        type.back() != '>') {
        return false;
    }
    type = type.substr(prefix.size(), type.size() - prefix.size() - 1);
    return true;
}

// Empty when `type` persists; otherwise the reason, naming the member that does not.
std::string why_not(const ValidationContext& context, std::string_view type, std::size_t depth) {
    if (depth > kMaxPersistDepth) {
        return "it nests deeper than " + std::to_string(kMaxPersistDepth) + " levels";
    }
    if (unwrap(type, "list<") || unwrap(type, "optional<")) {
        return why_not(context, type, depth + 1);
    }
    // `uint64_t` can exceed the decoder's signed 64 bit integers, so it could not be read back.
    if (type == "bool" || type == "string" || type == "color" || type == "length" ||
        (is_numeric_type(type) && type != "uint64_t")) {
        return {};
    }
    const auto record = context.types.find(std::string(type));
    if (record == context.types.end()) {
        return "`" + std::string(type) + "` has no JSON form";
    }
    for (const RecordMember& member : record->second->members) {
        const std::string reason = why_not(context, member.type, depth + 1);
        if (!reason.empty()) {
            return "member `" + record->second->name + "." + member.name + "`: " + reason;
        }
    }
    return {};
}

} // namespace

void validate_persisted_state(ValidationContext& context, const State& state,
                              const SourceSpan& where) {
    if (state.persist_key.empty()) {
        return;
    }
    if (!state.persist_json) {
        if (state.type != "string") {
            context.report("TESSERA_IR_MALFORMED",
                           "persisted state " + state.id + " has type `" + state.type +
                               "`; `useStorage` keeps a string, use `useStorageJson`",
                           where);
        }
        return;
    }
    const std::string reason = why_not(context, state.type, 0);
    if (!reason.empty()) {
        context.report("TESSERA_IR_MALFORMED",
                       "persisted state " + state.id + " of type `" + state.type +
                           "` cannot be stored by `useStorageJson`: " + reason,
                       where);
    }
}

} // namespace tessera::compiler::ir
