// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>

namespace tessera::ui::style {

// A small integer naming an interned identifier (ADR-086): a class, an id, a tag, a part. Equal
// symbols from one table are equal names, so a pass compares four bytes instead of a string. The
// table behind it is `SymbolTable` (symbol.hpp); this header holds only the handle, so a type that
// stores one (every scene node) does not parse the table's locks and containers.
enum class Symbol : std::uint32_t { None = 0 };

// A whole `class` attribute value, interned (ADR-086 slice 4): a node stores this four-byte handle
// instead of the text, and the class symbols were split out once when the value was first seen.
// Capturing the node for style then copies symbols; it neither tokenizes nor hashes a name. The
// table behind it is `ClassListTable` (class_list.hpp).
enum class ClassList : std::uint32_t { None = 0 };

} // namespace tessera::ui::style
