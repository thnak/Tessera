// SPDX-License-Identifier: MIT

// The non-template component core of ADR-149 (see emit_core.hpp). It reshapes the same legacy texts
// as emit_base.cpp, but the bodies leave the header: a translation unit that includes the component
// parses declarations, and one unit compiles the definitions.

#include "base_parts.hpp"
#include "core/data_driven_scope.hpp"
#include "core/emit_locator_ids.hpp"
#include "emit_core.hpp"

#include <algorithm>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// The dispatch thunks of emit_base_accessors.cpp call the developer class directly; the core does
// not know it and goes through the slot table.
std::string through_slots(std::string line) {
    constexpr std::string_view kDirect = "static_cast<Self&>(*this).";
    const std::size_t at = line.find(kDirect);
    if (at == std::string::npos) {
        return line;
    }
    line.replace(at, kDirect.size(), "tessera_slots_->");
    const std::size_t paren = line.find('(', at);
    if (paren != std::string::npos) {
        line.insert(paren + 1, line.compare(paren + 1, 1, ")") == 0 ? "*this" : "*this, ");
    }
    return line;
}

// A definition whose return type is deduced must precede its uses in the unit.
bool deduces_return_type(const Item& item) {
    return starts_with(trimmed(item.code.front()), "auto ");
}

struct Slot {
    std::string name;
    BindingShape shape;
};

void append_items(Lines& out, const std::vector<Item>& items) {
    for (const Item& item : items) {
        append(out, item.lead);
        append(out, item.code);
    }
}

void add_include(Lines& lines, const std::string& include) {
    if (std::find(lines.begin(), lines.end(), include) != lines.end()) {
        return;
    }
    std::size_t last = lines.size();
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (starts_with(lines[i], "#include ")) {
            last = i + 1;
        }
    }
    lines.insert(lines.begin() + static_cast<std::ptrdiff_t>(last), include);
}

bool mentions(const std::vector<Item>& items, std::string_view text) {
    return std::ranges::any_of(items, [&](const Item& item) {
        return std::ranges::any_of(item.code, [&](const std::string& line) {
            return line.find(text) != std::string::npos;
        });
    });
}

void append_slot_table(Lines& out, const std::string& core, const std::string& table,
                       const std::vector<Slot>& slots) {
    out.push_back("    // The developer members the core calls, one function per `bind::` id.");
    out.push_back("    struct " + table + " {");
    for (const Slot& slot : slots) {
        out.push_back("      " + slot.shape.return_type + " (*" + slot.name + ")(" + core +
                      "& core" + (slot.shape.event ? ", " + slot.shape.param_decl : "") + ");");
    }
    out.push_back("    };");
}

// `template <class Self> struct XBase : XCore`: the contract, the slot table and nothing else.
void append_base(Lines& out, const BaseParts& parts, const std::string& base,
                 const std::string& table, const std::vector<Slot>& slots, const Lines& contract) {
    const std::string& core = parts.type;
    out.push_back("    template <class Self>");
    out.push_back("    struct " + base + " : " + core + " {");
    if (slots.empty()) {
        out.push_back("    };");
        return;
    }
    out.push_back("      " + base + "() noexcept : " + core + "(tessera_slot_table()) {}");
    out.push_back("    private:");
    out.push_back(
        "      // Declared so that a class without the member names this private one: the");
    out.push_back("      // contract below then reports the missing binding (ADR-040).");
    for (const Slot& slot : slots) {
        out.push_back("      " + slot.shape.return_type + " " + slot.name + "(" +
                      (slot.shape.event ? slot.shape.param_decl : "") + ");");
    }
    for (const Slot& slot : slots) {
        out.push_back("      static " + slot.shape.return_type + " tessera_call_" + slot.name +
                      "(" + core + "& core" +
                      (slot.shape.event ? ", " + slot.shape.param_decl : "") + ") {");
        out.push_back("        return static_cast<Self&>(static_cast<" + base + "&>(core))." +
                      slot.name + "(" + (slot.shape.event ? slot.shape.param_name : "") + ");");
        out.push_back("      }");
    }
    out.push_back("      static const " + table + "& tessera_slot_table() noexcept {");
    append(out, contract, 2);
    out.push_back("        static constexpr " + table + " kTable = {");
    for (const Slot& slot : slots) {
        out.push_back("          &" + base + "::tessera_call_" + slot.name + ",");
    }
    out.push_back("        };");
    out.push_back("        return kTable;");
    out.push_back("      }");
    out.push_back("    };");
}

} // namespace

bool emit_generated_core(const ir::Component& component,
                         const std::vector<const ir::Binding*>& bindings,
                         const std::string& legacy_header, const std::string& legacy_source,
                         GeneratedFile& header, GeneratedFile& source, std::string& error,
                         LineMapMarkers* markers) {
    const std::string& name = component.name;
    const std::string base = name + "Base";
    const std::string core = generated_owner_class(name);
    const std::string table = name + "BaseSlots";
    BaseParts parts;
    parts.name = name;
    parts.type = core;
    parts.thunks = "Thunks";
    parts.detail = name + "_detail";
    if (!parse_base_parts(legacy_header, legacy_source, parts, error)) {
        return false;
    }
    Lines contract;
    Lines concept_lines;
    if (!emit_contract(component, bindings, contract, concept_lines, error, markers)) {
        return false;
    }
    std::vector<Slot> slots;
    for (const ir::Binding* binding : bindings) {
        std::optional<BindingShape> shape = binding_shape(*binding, error);
        if (!shape) {
            return false;
        }
        slots.push_back({binding->region, std::move(*shape)});
    }
    const Lines locator_ids = emit_locator_ids(component);

    // ---- <Name>.g.hpp
    // The build-time names (ADR-120) are read by the bodies only, so they move with them.
    const auto names_begin =
        std::find_if(parts.preamble.begin(), parts.preamble.end(), [](const std::string& line) {
            return starts_with(line, "// Build-time names of ");
        });
    Lines out(parts.preamble.begin(), names_begin);
    out[2] = "// ADR-149 generated core: do not edit. Developer code goes in " + name +
             ".hpp/.cpp, derived from " + base + "<Self>; bodies are in " + name + ".g.cpp.";
    add_include(out, "#include <type_traits>");
    if (!locator_ids.empty()) {
        add_include(out, "#include <cstdint>");
    }
    // A project include of the source may declare the type of a member; the standard ones serve the
    // bodies only.
    for (const std::string& include : parts.extra_includes) {
        if (starts_with(include, "#include \"")) {
            add_include(out, include);
        }
    }
    out.push_back(parts.module_open);
    out.push_back("  namespace gen {");
    out.push_back(parts.comment);
    if (!parts.thunk_items.empty() || parts.has_aux) {
        out.push_back("    namespace " + parts.detail + " {");
        if (!parts.thunk_items.empty()) {
            out.push_back("      struct Thunks;");
        }
        append(out, parts.aux, 2);
        out.push_back("    }");
    }
    if (!slots.empty()) {
        out.push_back("    struct " + core + ";");
        append_slot_table(out, core, table, slots);
    }
    out.push_back("    struct " + core + " {");
    if (!slots.empty()) {
        out.push_back("    protected:");
        out.push_back("      explicit " + core + "(const " + table +
                      "& slots) noexcept : tessera_slots_(&slots) {}");
        out.push_back("    private:");
        out.push_back("      const " + table + "* tessera_slots_;");
    }
    const std::string friend_line = parts.thunk_items.empty()
                                        ? std::string()
                                        : "      friend struct " + parts.detail + "::Thunks;";
    for (const std::string& line : apply_access(parts.struct_body, friend_line)) {
        out.push_back(through_slots(parts.qualify_aux(line)));
    }
    out.push_back("    };");
    append_base(out, parts, base, table, slots, contract);
    append(out, concept_lines);
    out.push_back("  }");
    append(out, locator_ids);
    out.push_back("}");
    header.path = name + ".g.hpp";
    header.text = finish_lines(header.path, out, markers);

    // ---- <Name>.g.cpp
    out.assign({"// SPDX-License-Identifier: MIT",
                "// Generated by Tessera codegen from the IR; see docs/design/codegen.md.",
                "// ADR-149 generated core of " + name + ": do not edit.",
                "#include \"" + name + ".g.hpp\"", ""});
    if (mentions(parts.members, "tessera::ui::instantiate_component(")) {
        out.push_back("#include \"tessera/ui/scene/component_template.hpp\"");
    }
    if (mentions(parts.members, "tessera::ui::assign_constant(")) {
        out.push_back("#include \"tessera/ui/scene/constant_props.hpp\"");
    }
    for (const std::string& include : parts.extra_includes) {
        if (starts_with(include, "#include <")) {
            out.push_back(include);
        }
    }
    out.push_back("");
    out.insert(out.end(), names_begin, parts.preamble.end());
    out.push_back(parts.module_open);
    out.push_back("  namespace gen {");
    if (!parts.free_items.empty()) {
        out.push_back("    namespace " + parts.detail + " {");
        append_items(out, parts.free_items);
        out.push_back("    }");
    }
    for (const Item& item : parts.members) {
        if (deduces_return_type(item)) {
            parts.append_member(out, item, false, {});
        }
    }
    if (!parts.thunk_items.empty()) {
        out.push_back("    namespace " + parts.detail + " {");
        out.push_back("      struct Thunks {");
        append_items(out, parts.thunk_items);
        out.push_back("      };");
        out.push_back("    }");
    }
    for (const Item& item : parts.members) {
        if (!deduces_return_type(item)) {
            parts.append_member(out, item, false, {});
        }
    }
    out.push_back("  }");
    out.push_back("}");
    source.path = name + ".g.cpp";
    source.text = finish_lines(source.path, out, markers);
    return true;
}

} // namespace tessera::compiler::codegen::internal
