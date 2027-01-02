// SPDX-License-Identifier: MIT

// Helpers of the dynamic-plan walk, split out of emit_dynamic_plan.cpp (docs/design/compiler.md
// 11).

#include "emit_dynamic_plan_util.hpp"
#include "expr/value_ops.hpp"

#include <algorithm>
#include <array>
#include <span>
#include <utility>

namespace tessera::compiler::codegen::internal::plan_detail {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

bool starts_with(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

bool reserved_loop_local(std::string_view name) {
    static constexpr std::array<std::string_view, 11> kReserved = {
        "format_value",  "apply_state", "attach_child_at", "detach_child", "kEffectHashSeed",
        "kItemIdStride", "build_item",  "apply_item",      "apply_list",   "apply_children"};
    if (starts_with(name, "tessera_") || starts_with(name, "node_")) {
        return true;
    }
    return std::find(kReserved.begin(), kReserved.end(), name) != kReserved.end();
}

std::optional<std::string> declared_field_type(const ir::Component& component,
                                               std::string_view ref_id) {
    for (const ir::State& state : component.state) {
        if (state.id == ref_id) {
            return state.type;
        }
    }
    // A service observable (#1138) reads through its generated `obs_<name>_value()` accessor, so
    // it is a list source like a state cell; its manifest type is the `list<T>`.
    for (const ir::Observable& observable : component.observables) {
        if (observable.id == ref_id) {
            return observable.type;
        }
    }
    // A resource's list-typed `.data` (issue #1525) is read through its generated accessor too.
    for (const ir::Resource& resource : component.resources) {
        if (starts_with(ref_id, resource.id) && ref_id.substr(resource.id.size()) == ".data" &&
            !resource.type.empty()) {
            return resource.type;
        }
    }
    if (starts_with(ref_id, "prop::")) {
        const std::string_view name = ref_id.substr(6);
        for (const ir::Prop& prop : component.props) {
            if (prop.name == name) {
                return prop.type;
            }
        }
    }
    return std::nullopt;
}

std::optional<std::string> list_element_type(std::string_view type) {
    if (!starts_with(type, "list<") || type.back() != '>') {
        return std::nullopt;
    }
    return std::string(type.substr(5, type.size() - 6));
}

std::optional<std::string> loop_source_type(const ir::Component& component,
                                            const ir::Expr& source) {
    if (source.kind == ir::ExprKind::Ref) {
        return declared_field_type(component, source.id);
    }
    if (const std::string_view element = ir::constant_list_element(source); !element.empty()) {
        return "list<" + std::string(element) + ">";
    }
    if ((source.kind == ir::ExprKind::ListFilter || source.kind == ir::ExprKind::ListSlice ||
         source.kind == ir::ExprKind::ListSort || source.kind == ir::ExprKind::ListConcat) &&
        !source.operands.empty() && source.operands[0]) {
        return loop_source_type(component, *source.operands[0]);
    }
    if (source.kind == ir::ExprKind::Call && source.id == "unique" && source.operands.size() == 1 &&
        source.operands[0]) {
        return loop_source_type(component, *source.operands[0]);
    }
    if (source.kind == ir::ExprKind::Call && source.id == "mapKeys") {
        return std::string("list<string>");
    }
    if (source.kind == ir::ExprKind::Call && source.id == "mapValues" &&
        source.operands.size() == 1 && source.operands[0]) {
        if (const std::optional<std::string> map =
                loop_source_type(component, *source.operands[0])) {
            constexpr std::string_view kMap = "map<string,";
            if (map->size() > kMap.size() + 1 && map->rfind(kMap, 0) == 0 && map->back() == '>') {
                return "list<" + map->substr(kMap.size(), map->size() - kMap.size() - 1) + ">";
            }
        }
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<std::string> loop_source_type(const ir::Component& component, const ir::Expr& source,
                                            std::span<const ir::RecordType> records) {
    if (source.kind == ir::ExprKind::ListMap && source.operands.size() == 2 && source.operands[0] &&
        source.operands[1]) {
        // Issue #1533: a mapped loop source's element type is the map expression's type, not its
        // inner list's, so it comes from the shared type walk (`value_ops`), not the recursion.
        const std::string mapped = expr_ir_type_string(source, component, records, {});
        if (!mapped.empty()) {
            return mapped;
        }
    }
    // Issue #1533: a derivation over a mapped list (spread or Set of a map) is typed through the
    // owning walk; every other source recurses to its declared ref.
    if (source.kind == ir::ExprKind::ListConcat ||
        (source.kind == ir::ExprKind::Call && source.id == "unique") ||
        source.kind == ir::ExprKind::ListFilter || source.kind == ir::ExprKind::ListSlice ||
        source.kind == ir::ExprKind::ListSort) {
        if (!source.operands.empty() && source.operands[0]) {
            if (const std::optional<std::string> inner =
                    loop_source_type(component, *source.operands[0], records)) {
                return inner;
            }
            const std::string inferred = expr_ir_type_string(source, component, records, {});
            if (!inferred.empty()) {
                return inferred;
            }
        }
        return std::nullopt;
    }
    if (source.kind == ir::ExprKind::Call && source.id == "mapValues" &&
        source.operands.size() == 1 && source.operands[0]) {
        if (const std::optional<std::string> map =
                loop_source_type(component, *source.operands[0], records)) {
            constexpr std::string_view kMap = "map<string,";
            if (map->size() > kMap.size() + 1 && map->rfind(kMap, 0) == 0 && map->back() == '>') {
                return "list<" + map->substr(kMap.size(), map->size() - kMap.size() - 1) + ">";
            }
        }
        return std::nullopt;
    }
    return loop_source_type(component, source);
}

bool mentions_loop_local(const ir::Expr& expr, std::string_view item, std::string_view index) {
    switch (expr.kind) {
    case ir::ExprKind::Ref: {
        const std::string_view base = std::string_view(expr.id).substr(0, expr.id.find('.'));
        return base == item || (!index.empty() && base == index);
    }
    case ir::ExprKind::Literal:
        return false;
    case ir::ExprKind::Template:
        for (const ir::TemplatePart& part : expr.parts) {
            if (part.expr && mentions_loop_local(*part.expr, item, index)) {
                return true;
            }
        }
        return false;
    default:
        for (const ir::ExprPtr& operand : expr.operands) {
            if (operand && mentions_loop_local(*operand, item, index)) {
                return true;
            }
        }
        return false;
    }
}

ListMetadataSite metadata_site(unsigned ordinal, unsigned site, std::string_view name,
                               const ir::Expr* value) {
    ListMetadataSite entry;
    entry.ordinal = ordinal;
    entry.site = site;
    entry.name = std::string(name);
    if (name == "id") {
        entry.field = MetadataField::ElementId;
    } else if (name == "className") {
        entry.field = MetadataField::ClassName;
    } else if (name == "role") {
        entry.field = MetadataField::Role;
    } else if (name == "focusGroup") {
        entry.field = MetadataField::FocusGroup;
    } else if (name == "tabIndex") {
        entry.field = MetadataField::TabIndex;
    } else if (starts_with(name, "aria-")) {
        entry.field = MetadataField::Aria;
    } else if (name == "src") {
        entry.field = MetadataField::ImageSrc; // collected for Image nodes only (#1300)
    } else if (name == "d") {
        entry.field = MetadataField::PathData; // collected for Path nodes only
    } else {
        entry.field = MetadataField::Style;
    }
    entry.value = value;
    return entry;
}

} // namespace tessera::compiler::codegen::internal::plan_detail
