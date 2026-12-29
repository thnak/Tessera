// SPDX-License-Identifier: MIT

// ADR-040 generated base (docs/design/compiler.md section 7). The legacy emitters write a header
// with a plain struct and a source with out-of-class definitions. A CRTP template has to define
// everything in its header, so this file reshapes those two texts instead of forking the dozens of
// emitters:
//   - `struct X` becomes `template <class Self> struct XBase`, definitions follow the struct as
//     `template <class Self> ... XBase<Self>::name(...)`, not `inline`, so the `extern template` of
//     a developer header keeps other units from compiling them again;
//   - helper functions of the source (anonymous namespaces) move into `namespace X_detail`, marked
//     `inline`, and those that name the component become function templates over `Self` (the
//     event/scheduler thunks cast their `void*` context to `XBase<Self>*`);
//   - each `bind::<id>` is a same-named dispatch thunk calling the member of `Self`, and `build()`
//     starts with one static_assert per binding that names the id, the signature and the TSX
//     location.
// The writer output is deterministic (two-space indent, LF), so the reshaping is too.

#include "base_parts.hpp"
#include "core/emit_locator_ids.hpp"
#include "emit_base.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

bool emit_generated_base(const ir::Component& component,
                         const std::vector<const ir::Binding*>& bindings,
                         const std::string& legacy_header, const std::string& legacy_source,
                         GeneratedFile& out, std::string& error, LineMapMarkers* markers) {
    const std::string& name = component.name;
    const std::string base = name + "Base";
    BaseParts parts;
    parts.name = name;
    parts.type = base + "<Self>";
    parts.thunks = "Thunks<Self>";
    parts.detail = name + "_detail";
    if (!parse_base_parts(legacy_header, legacy_source, parts, error)) {
        return false;
    }
    const std::string& detail = parts.detail;
    Lines contract;
    Lines concept_lines;
    if (!emit_contract(component, bindings, contract, concept_lines, error, markers)) {
        return false;
    }

    // ---- assemble
    Lines out_lines;
    std::size_t last_include = 0;
    for (const std::string& line : parts.preamble) {
        out_lines.push_back(line);
        if (starts_with(line, "#include ")) {
            last_include = out_lines.size();
        }
    }
    out_lines[2] = "// ADR-040 generated base: do not edit. Developer code goes in " + name +
                   ".hpp/.cpp, derived from " + base + "<Self>.";
    Lines includes;
    for (const std::string& include : parts.extra_includes) {
        if (std::find(out_lines.begin(), out_lines.end(), include) == out_lines.end()) {
            includes.push_back(include);
        }
    }
    if (std::find(out_lines.begin(), out_lines.end(), "#include <type_traits>") ==
        out_lines.end()) {
        includes.push_back("#include <type_traits>");
    }
    // Only a component that reads through a guarded optional includes the helper, so the others
    // keep their bytes.
    constexpr std::string_view kPresent = "tessera::ui::present(";
    if (legacy_header.find(kPresent) != std::string::npos ||
        legacy_source.find(kPresent) != std::string::npos) {
        includes.push_back("#include \"tessera/ui/scene/present.hpp\"");
    }
    const Lines locator_ids = emit_locator_ids(component);
    if (!locator_ids.empty() &&
        std::find(out_lines.begin(), out_lines.end(), "#include <cstdint>") == out_lines.end() &&
        std::find(includes.begin(), includes.end(), "#include <cstdint>") == includes.end()) {
        includes.push_back("#include <cstdint>");
    }
    out_lines.insert(out_lines.begin() + static_cast<std::ptrdiff_t>(last_include),
                     includes.begin(), includes.end());
    out_lines.push_back(parts.module_open);
    out_lines.push_back("  namespace gen {");
    out_lines.push_back(parts.comment);
    out_lines.push_back("    template <class Self>");
    out_lines.push_back("    struct " + base + ";");
    if (!parts.thunk_items.empty()) {
        out_lines.push_back("    namespace " + detail + " {");
        out_lines.push_back("      template <class Self>");
        out_lines.push_back("      struct Thunks;");
        out_lines.push_back("    }");
    }
    if (parts.has_aux) {
        out_lines.push_back("    namespace " + detail + " {");
        append(out_lines, parts.aux, 2);
        out_lines.push_back("    }");
    }
    out_lines.push_back("    template <class Self>");
    out_lines.push_back("    struct " + base + " {");
    const std::string friend_line = parts.thunk_items.empty()
                                        ? std::string()
                                        : "      friend struct " + detail + "::Thunks<Self>;";
    for (const std::string& line : apply_access(parts.struct_body, friend_line)) {
        out_lines.push_back(parts.qualify_aux(line));
    }
    out_lines.push_back("    };");
    append(out_lines, concept_lines);
    if (!parts.free_items.empty() || !parts.thunk_items.empty()) {
        out_lines.push_back("    namespace " + detail + " {");
        for (const Item& item : parts.free_items) {
            append(out_lines, item.lead);
            append(out_lines, item.code);
        }
        if (!parts.thunk_items.empty()) {
            out_lines.push_back("      template <class Self>");
            out_lines.push_back("      struct Thunks {");
            for (const Item& item : parts.thunk_items) {
                append(out_lines, item.lead);
                append(out_lines, item.code);
            }
            out_lines.push_back("      };");
        }
        out_lines.push_back("    }");
    }
    for (const Item& item : parts.members) {
        parts.append_member(out_lines, item, true, contract);
    }
    out_lines.push_back("  }");
    append(out_lines, locator_ids);
    out_lines.push_back("}");

    out.path = name + ".g.hpp";
    out.text = finish_lines(out.path, out_lines, markers);
    return true;
}

} // namespace tessera::compiler::codegen::internal
