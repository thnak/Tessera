// SPDX-License-Identifier: MIT
//
// The special members of `TypedTablesBox` (prepared_stylesheet.hpp): out of line so the header does
// not need the complete `TypedTables`.

#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/stylesheet/prepared_stylesheet.hpp"

#include <memory>

namespace tessera::ui::style {

TypedTablesBox::TypedTablesBox()
    : tables_(std::make_unique<TypedTables>()) {}
TypedTablesBox::~TypedTablesBox() = default;
TypedTablesBox::TypedTablesBox(const TypedTablesBox& other)
    : tables_(std::make_unique<TypedTables>(*other.tables_)) {}
TypedTablesBox::TypedTablesBox(TypedTablesBox&& other) noexcept = default;

TypedTablesBox& TypedTablesBox::operator=(const TypedTablesBox& other) {
    if (this != &other) {
        tables_ = std::make_unique<TypedTables>(*other.tables_);
    }
    return *this;
}
TypedTablesBox& TypedTablesBox::operator=(TypedTablesBox&& other) noexcept = default;

} // namespace tessera::ui::style
