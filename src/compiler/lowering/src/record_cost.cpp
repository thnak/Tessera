// SPDX-License-Identifier: MIT

#include "record_cost.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr int kMaxNesting = 8;

struct Measure {
    std::size_t bytes = 0;
    std::size_t align = 1;
    std::size_t members = 0;
};

std::size_t round_up(std::size_t value, std::size_t align) {
    return (value + align - 1) / align * align;
}

const ir::RecordType* find_record(std::span<const ir::RecordType> table, std::string_view name) {
    const auto found = std::find_if(table.begin(), table.end(), [&](const ir::RecordType& record) {
        return record.name == name;
    });
    return found == table.end() ? nullptr : &*found;
}

std::optional<std::string_view> unwrap(std::string_view type, std::string_view wrapper) {
    if (type.size() > wrapper.size() + 1 && type.rfind(wrapper, 0) == 0 && type.back() == '>') {
        return type.substr(wrapper.size(), type.size() - wrapper.size() - 1);
    }
    return std::nullopt;
}

Measure measure_record(const ir::RecordType& record, std::span<const ir::RecordType> table,
                       int depth);

std::string limit_text(std::size_t limit) {
    return limit == 0 ? "off" : std::to_string(limit);
}

// The generated C++ type of an IR type is std::string for string/color, double for float/length,
// std::vector<T> for list<T> and T plus a presence flag for optional<T> (emit_expr_names.cpp).
Measure measure_type(std::string_view type, std::span<const ir::RecordType> table, int depth) {
    if (type == "bool") {
        return {1, 1, 1};
    }
    if (type == "int") {
        return {4, 4, 1};
    }
    if (ir::is_floating_type(type) || type == "length" || type == "node_ref") {
        return {8, 8, 1};
    }
    if (type == "string" || type == "color") {
        return {32, 8, 1};
    }
    if (unwrap(type, "list<")) {
        return {24, 8, 1}; // the elements live on the heap, not in the aggregate
    }
    if (const auto inner = unwrap(type, "optional<")) {
        const Measure value = measure_type(*inner, table, depth);
        return {round_up(value.bytes + 1, value.align), value.align, value.members};
    }
    if (depth < kMaxNesting) {
        if (const ir::RecordType* nested = find_record(table, type)) {
            return measure_record(*nested, table, depth + 1);
        }
    }
    return {8, 8, 1};
}

Measure measure_record(const ir::RecordType& record, std::span<const ir::RecordType> table,
                       int depth) {
    Measure total;
    for (const ir::RecordMember& member : record.members) {
        const Measure one = measure_type(member.type, table, depth);
        // An optional member is a presence flag next to the value (the IR spells it either as
        // optional<T> or as the `optional` flag of the member).
        const Measure sized =
            member.optional ? Measure{round_up(one.bytes + 1, one.align), one.align, one.members}
                            : one;
        total.bytes = round_up(total.bytes, sized.align) + sized.bytes;
        total.align = std::max(total.align, sized.align);
        total.members += sized.members;
    }
    total.bytes = round_up(total.bytes, total.align);
    return total;
}

} // namespace

RecordCost estimate_record_cost(const ir::RecordType& record,
                                std::span<const ir::RecordType> table) {
    const Measure measure = measure_record(record, table, 0);
    return RecordCost{measure.bytes, measure.members};
}

std::vector<LoweringWarning> large_record_warnings(std::span<const ir::RecordType> table,
                                                   const CostLimits& limits) {
    std::vector<LoweringWarning> warnings;
    for (const ir::RecordType& record : table) {
        const RecordCost cost = estimate_record_cost(record, table);
        if (!is_large(cost, limits)) {
            continue;
        }
        const jsx::ResolvedSpan span{
            jsx::Span{record.source.offset, record.source.length},
            jsx::Location{record.source.line, record.source.column},
            jsx::Location{record.source.end_line, record.source.end_column}};
        warnings.push_back(LoweringWarning{
            record.source.file,
            jsx::Diagnostic{
                "TESSERA_IR_LARGE_RECORD", jsx::Severity::Warning,
                "record `" + record.name + "` is about " + std::to_string(cost.bytes) +
                    " bytes with " + std::to_string(cost.members) +
                    " fields (limits: " + limit_text(limits.record_bytes) + " bytes, " +
                    limit_text(limits.record_fields) +
                    " fields); every prop, state slot and "
                    "copy holds it by value",
                span, "split it into smaller records, or keep the bulk in a service and pass an id",
                std::nullopt, record.source.file}});
    }
    return warnings;
}

bool is_large(const RecordCost& cost, const CostLimits& limits) {
    return (limits.record_bytes != 0 && cost.bytes > limits.record_bytes) ||
           (limits.record_fields != 0 && cost.members > limits.record_fields);
}

std::vector<LoweringWarning> large_by_value_warnings(const LoweredModule& module,
                                                     const CostLimits& limits) {
    std::vector<LoweringWarning> warnings;
    const auto check = [&](const ir::Component& component, std::string_view what,
                           const std::string& member, std::string_view type) {
        const std::string_view held = unwrap(type, "optional<").value_or(type);
        const ir::RecordType* record = find_record(module.types, held);
        if (record == nullptr) {
            return;
        }
        const RecordCost cost = estimate_record_cost(*record, module.types);
        if (!is_large(cost, limits)) {
            return;
        }
        const ir::SourceSpan& at = component.source;
        warnings.push_back(LoweringWarning{
            at.file,
            jsx::Diagnostic{
                "TESSERA_IR_LARGE_PROP_BY_VALUE", jsx::Severity::Warning,
                std::string(what) + " `" + member + "` of component `" + component.name +
                    "` holds record `" + record->name + "` (about " + std::to_string(cost.bytes) +
                    " bytes, " + std::to_string(cost.members) +
                    " fields) by value; each pass to a child and each change copies and hashes it",
                jsx::ResolvedSpan{jsx::Span{at.offset, at.length},
                                  jsx::Location{at.line, at.column},
                                  jsx::Location{at.end_line, at.end_column}},
                "pass an id and read the record from a service, or split it into smaller records",
                std::nullopt, at.file}});
    };
    for (const ir::Component& component : module.components) {
        for (const ir::Prop& prop : component.props) {
            check(component, "prop", prop.name, prop.type);
        }
        for (const ir::State& state : component.state) {
            check(component, "state slot", state.name, state.type);
        }
    }
    return warnings;
}

} // namespace tessera::compiler::lowering::internal

namespace tessera::compiler::lowering {

std::vector<LoweringWarning> cost_warnings(const LoweredModule& module, const CostLimits& limits) {
    std::vector<LoweringWarning> warnings = internal::large_record_warnings(module.types, limits);
    for (LoweringWarning& warning : internal::large_by_value_warnings(module, limits)) {
        warnings.push_back(std::move(warning));
    }
    return warnings;
}

} // namespace tessera::compiler::lowering
