// SPDX-License-Identifier: MIT

// Collection of a `FieldArray` instance (ADR-165). Its props are compiler-written literals (the
// front end's field-array rewrite), so anything else here was written by hand and is refused.

#include "form_binding.hpp"

#include <charconv>
#include <string>
#include <string_view>
#include <system_error>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

const ir::Expr* prop_of(const ir::Node& node, std::string_view name) {
    const auto found = node.props.find(std::string(name));
    return found == node.props.end() ? nullptr : found->second.get();
}

const std::string* string_of(const ir::Expr* expr) {
    return expr != nullptr && expr->kind == ir::ExprKind::Literal
               ? std::get_if<std::string>(&expr->literal)
               : nullptr;
}

bool fail(std::string& error, const ir::Node& node, std::string_view message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: the FieldArray `" + node.id + "` " + std::string(message);
    return false;
}

// `row.column=value`, rows in order.
bool add_seed(FieldArrayBinding& array, std::string_view seed) {
    const std::size_t dot = seed.find('.');
    const std::size_t equals = seed.find('=', dot == std::string_view::npos ? 0 : dot);
    if (dot == std::string_view::npos || equals == std::string_view::npos) {
        return false;
    }
    std::size_t row = 0;
    const auto parsed = std::from_chars(seed.data(), seed.data() + dot, row);
    if (parsed.ec != std::errc{} || parsed.ptr != seed.data() + dot || row > array.seed.size()) {
        return false;
    }
    if (row == array.seed.size()) {
        array.seed.emplace_back(array.columns.size());
    }
    const std::string_view column = seed.substr(dot + 1, equals - dot - 1);
    for (std::size_t i = 0; i < array.columns.size(); ++i) {
        if (array.columns[i] == column) {
            array.seed[row][i] = std::string(seed.substr(equals + 1));
            return true;
        }
    }
    return false;
}

} // namespace

bool parse_field_array(const ir::Node& node, FieldArrayBinding& array, std::string& error) {
    const std::string* name = string_of(prop_of(node, "name"));
    if (name == nullptr || name->empty()) {
        return fail(error, node, "needs a string-literal `name`");
    }
    array.name = *name;
    array.symbol = form_symbol(array.name);
    const ir::Expr* columns = prop_of(node, "columns");
    if (columns == nullptr || columns->kind != ir::ExprKind::Array || columns->operands.empty()) {
        return fail(error, node, "has no columns; write its rows as a render function");
    }
    for (const ir::ExprPtr& item : columns->operands) {
        const std::string* column = string_of(item.get());
        if (column == nullptr) {
            return fail(error, node, "needs literal `columns`");
        }
        array.columns.push_back(*column);
    }
    if (const ir::Expr* seed = prop_of(node, "seed")) {
        for (const ir::ExprPtr& item : seed->operands) {
            const std::string* text = string_of(item.get());
            if (text == nullptr || !add_seed(array, *text)) {
                return fail(error, node, "has a `seed` that is not `row.column=value`");
            }
        }
    }
    if (const ir::Expr* max_rows = prop_of(node, "maxRows")) {
        const auto* value = std::get_if<std::int64_t>(&max_rows->literal);
        if (max_rows->kind != ir::ExprKind::Literal || value == nullptr || *value < 0) {
            return fail(error, node, "needs a literal `maxRows`");
        }
        array.max_rows = *value;
    }
    if (const std::string* data = string_of(prop_of(node, "data"))) {
        array.data_state = *data;
    }
    const ir::Expr* rows = prop_of(node, "rows");
    constexpr std::string_view kState = "state::";
    if (rows == nullptr || rows->kind != ir::ExprKind::Ref || !rows->id.starts_with(kState)) {
        return fail(error, node, "has no row state; write its rows as a render function");
    }
    array.rows_state = rows->id.substr(kState.size());
    return true;
}

} // namespace tessera::compiler::codegen::internal
