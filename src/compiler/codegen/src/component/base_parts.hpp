// SPDX-License-Identifier: MIT

// The legacy header/source texts of one component, taken apart once for the two generated shapes:
// the CRTP base of ADR-040 (`emit_base.cpp`) and the non-template core of ADR-149
// (`emit_core.cpp`). Both reshape the same parts and differ only in the class the bodies belong to
// (`XBase<Self>` or `XBaseCore`), so the parsing and the per-line rewriting live here.

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_base_accessors.hpp"

#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

struct BaseParts {
    std::string name;   // `X`
    std::string type;   // the class the bodies belong to: `XBase<Self>` or `XBaseCore`
    std::string thunks; // how a body names the helper struct: `Thunks<Self>` or `Thunks`
    std::string detail; // `X_detail`

    Lines preamble;          // the header up to the module namespace
    std::string module_open; // `namespace app {`
    std::string comment;     // the line that names the component
    Lines aux;               // declarations ahead of the struct (item records, constants)
    std::vector<std::string> aux_names; // the names `aux` declares
    bool has_aux = false;
    Lines struct_body;
    Lines extra_includes;          // includes of the source the header does not have to carry
    std::vector<Item> free_items;  // helpers that do not name the component
    std::vector<Item> thunk_items; // helpers that cast a context to the component
    std::set<std::string> thunk_names;
    std::vector<Item> members; // out-of-class member definitions

    [[nodiscard]] bool has_detail() const {
        return !free_items.empty() || !thunk_items.empty() || has_aux;
    }
    // Prefixes the auxiliary names with the detail namespace, for text outside it.
    [[nodiscard]] std::string qualify_aux(std::string line) const;
    // Appends the definition of `item`, a member of `type`. A templated definition gets its
    // `template <class Self>` head and `inline`; `contract` opens the body of build().
    void append_member(Lines& out, Item item, bool templated, const Lines& contract) const;
};

// Takes the two legacy texts apart. `parts.name`, `type`, `thunks` and `detail` are inputs.
[[nodiscard]] bool parse_base_parts(const std::string& legacy_header,
                                    const std::string& legacy_source, BaseParts& parts,
                                    std::string& error);

// The developer-class contract of `XBase<Self>`: one static_assert per binding (`contract`, the
// statements) and the `XContract` concept (`concept_lines`).
[[nodiscard]] bool emit_contract(const ir::Component& component,
                                 const std::vector<const ir::Binding*>& bindings, Lines& contract,
                                 Lines& concept_lines, std::string& error, LineMapMarkers* markers);

// The text of a finished file, with its line-map markers resolved.
[[nodiscard]] std::string finish_lines(const std::string& path, const Lines& lines,
                                       const LineMapMarkers* markers);

} // namespace tessera::compiler::codegen::internal
