// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/parser.hpp"

#include <algorithm>
#include <string_view>

namespace tessera::compiler::codegen::cli::internal {

// The library files a shim imports after the import walk has run, so the walk follows them from
// the import that causes them: the forms shim adds Field and Form (ADR-107), the field-array
// rewrite adds the row wrapper (ADR-165).
template<typename Add> void for_each_shim_import(const jsx::ModuleItem& item, Add add) {
    if (item.source == "react-hook-form") {
        add(std::string_view("tessera-ui/Field"));
        add(std::string_view("tessera-ui/Form"));
    }
    if (item.source.starts_with("tessera-ui") &&
        std::ranges::any_of(
            item.names, [](const jsx::ImportName& entry) { return entry.name == "FieldArray"; })) {
        add(std::string_view("tessera-ui/FieldArrayRow"));
    }
}

} // namespace tessera::compiler::codegen::cli::internal
