// SPDX-License-Identifier: MIT

// Dotted `ref` member checks (docs/specs/ir-v1.md sections 4.3 and 9; ADR-051, ADR-067, ADR-134):
// a path read through a declared record, a resource's `.status`/`.data`/`.error`, and a list
// index field path. Split out of validate_record_value.cpp (source-size limit).

#include "validate_record_detail.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::ir {

using record_detail::find_declared_type;
using record_detail::find_member;
using record_detail::innermost_type;
using record_detail::unwrap;

namespace {

// Walks the dotted path `rest` through the declared records, starting at `start_type`.
void walk_record_path(ValidationContext& context, std::string_view id, std::string_view start_type,
                      std::string_view rest, const SourceSpan& where) {
    // Walk each dotted segment through the declared records; a payload record's members are element
    // schema data, so the walk stops there (section 9.1, "deliberately not covered").
    std::string current(start_type);
    while (true) {
        const std::string_view inner = innermost_type(current);
        if (inner != current) {
            if (unwrap(current, "list<").has_value()) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "`" + std::string(id) + "` indexes a list member", where);
                return;
            }
            current = std::string(inner);
        }
        const RecordType* type = find_declared_type(context, current);
        if (type == nullptr) {
            return; // A payload record or a non-record base: not member-checked in this slice.
        }
        const std::size_t next = rest.find('.');
        const std::string_view segment = rest.substr(0, next);
        std::size_t index = 0;
        const RecordMember* member = find_member(*type, segment, index);
        if (member == nullptr) {
            context.report("TESSERA_IR_UNRESOLVED",
                           "`" + std::string(id) + "` reads `" + std::string(segment) +
                               "`, which record `" + current + "` does not have",
                           where);
            return;
        }
        if (is_handler_type(member->type)) {
            // Issue #1612: a context handler is called through a callContext action, never read as
            // a value.
            context.report("TESSERA_IR_MALFORMED",
                           "`" + std::string(id) + "` reads handler `" + std::string(segment) +
                               "` of `" + current + "`; call it instead of reading it",
                           where);
            return;
        }
        context.used_types.insert(current);
        if (next == std::string_view::npos) {
            return;
        }
        current = member->type;
        rest = rest.substr(next + 1);
    }
}

} // namespace

void validate_reference_member(ValidationContext& context, const ComponentScope& scope,
                               std::string_view id, const SourceSpan& where) {
    const std::size_t dot = id.find('.');
    // ADR-067 item 1: a resource is read through exactly one of three members; the bare id is a
    // record, not a value.
    if (id.substr(0, 5) == "res::") {
        const std::string_view member = dot == std::string_view::npos ? "" : id.substr(dot + 1);
        // `res::feed.data.title` reads a field of a record-typed `.data` (issue #1525): the
        // remainder is walked through the declared record like a record cell.
        if (member.substr(0, 5) == "data.") {
            const auto data = scope.declared_types.find(std::string(id.substr(0, dot + 5)));
            if (data == scope.declared_types.end()) {
                context.report("TESSERA_IR_UNRESOLVED",
                               "`" + std::string(id) +
                                   "` reads a field of the data of an untyped resource",
                               where);
                return;
            }
            walk_record_path(context, id, data->second, member.substr(5), where);
            return;
        }
        if (member != "status" && member != "data" && member != "error") {
            context.report("TESSERA_IR_UNRESOLVED",
                           "`" + std::string(id) +
                               "` must read `.status`, `.data` or `.error` of the resource",
                           where);
        }
        return;
    }
    if (dot == std::string_view::npos) {
        const auto declared = scope.declared_types.find(std::string(id));
        if (declared != scope.declared_types.end() && is_handler_type(declared->second)) {
            context.report("TESSERA_IR_MALFORMED",
                           "`" + std::string(id) +
                               "` is a handler context; call it instead of "
                               "reading it as a value",
                           where);
        }
        return;
    }
    const auto declared = scope.declared_types.find(std::string(id.substr(0, dot)));
    if (declared == scope.declared_types.end()) {
        // A loop item or a handler parameter: its element type is not a module-level record.
        return;
    }
    walk_record_path(context, id, declared->second, id.substr(dot + 1), where);
}

void validate_list_index_path(ValidationContext& context, const ComponentScope& scope,
                              const Expr& list, std::string_view path, const SourceSpan& where) {
    // Issue #1610 (ADR-134): a declared list read by index is a value list; a path names members.
    const Expr* ref = list_source_ref(list);
    if (ref == nullptr || ref->id.find('.') != std::string::npos) {
        return; // a literal, a concat, a loop local or a dotted member: not typed here
    }
    const auto declared = scope.declared_types.find(ref->id);
    if (declared == scope.declared_types.end()) {
        return;
    }
    const std::optional<std::string_view> element = unwrap(declared->second, "list<");
    if (!element || *element == "element") {
        context.report(element ? "TESSERA_IR_SLOT" : "TESSERA_IR_UNSUPPORTED",
                       "`" + ref->id + "` is `" + declared->second + "`; a list index reads " +
                           (element ? "an element list only as a child, `{list[i]}`"
                                    : "a value list (`list<T>`)"),
                       where);
        return;
    }
    if (!path.empty() && element->find('<') == std::string_view::npos &&
        find_declared_type(context, *element) == nullptr) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "`" + ref->id + "` holds `" + std::string(*element) +
                           "`, which has no member `" + std::string(path) + "`",
                       where);
    } else if (!path.empty()) {
        walk_record_path(context, ref->id + "[]." + std::string(path), *element, path, where);
    }
}

} // namespace tessera::compiler::ir
