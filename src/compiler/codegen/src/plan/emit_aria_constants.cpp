// SPDX-License-Identifier: MIT
//
// The ARIA key and role spellings codegen emits as constants. Kept in one small translation unit
// apart from the node emitter (emit_node_attributes.cpp is at its size limit) and apart from
// emit_static_names.cpp. Each table mirrors the engine enum of ADR-086 slice 86d
// (include/tessera/ui/scene/aria_key.hpp); aria_constants_tests_compat in codegen_tests checks the
// generated spelling for representative keys/roles and the runtime tests compile and run the rest.

#include "emit_aria_constants.hpp"
#include "emit_static_names.hpp"
#include "tessera/compiler/spelling.hpp"

#include <array>
#include <cstddef>

namespace tessera::compiler::codegen::internal {
namespace {

struct KeyEntry {
    std::string_view name;
    std::string_view enumerator;
};

// In `AriaKey` order, starting after `Unknown`.
constexpr std::array<KeyEntry, 41> kAriaKeys = {{
    {"aria-label", "Label"},
    {"aria-labelledby", "LabelledBy"},
    {"aria-describedby", "DescribedBy"},
    {"aria-description", "Description"},
    {"aria-controls", "Controls"},
    {"aria-level", "Level"},
    {"aria-start", "Start"},
    {"aria-reversed", "Reversed"},
    {"aria-value", "Value"},
    {"aria-colspan", "ColSpan"},
    {"aria-rowspan", "RowSpan"},
    {"aria-href", "Href"},
    {"aria-current", "Current"},
    {"aria-for", "For"},
    {"aria-hidden", "Hidden"},
    {"aria-disabled", "Disabled"},
    {"aria-selected", "Selected"},
    {"aria-expanded", "Expanded"},
    {"aria-haspopup", "HasPopup"},
    {"aria-busy", "Busy"},
    {"aria-invalid", "Invalid"},
    {"aria-readonly", "ReadOnly"},
    {"aria-required", "Required"},
    {"aria-pressed", "Pressed"},
    {"aria-modal", "Modal"},
    {"aria-live", "Live"},
    {"aria-orientation", "Orientation"},
    {"aria-checked", "Checked"},
    {"aria-valuenow", "ValueNow"},
    {"aria-valuemin", "ValueMin"},
    {"aria-valuemax", "ValueMax"},
    {"aria-valuetext", "ValueText"},
    {"aria-sort", "Sort"},
    {"aria-multiselectable", "MultiSelectable"},
    {"aria-rowcount", "RowCount"},
    {"aria-colcount", "ColCount"},
    {"aria-rowindex", "RowIndex"},
    {"aria-colindex", "ColIndex"},
    {"aria-setsize", "SetSize"},
    {"aria-posinset", "PosInSet"},
    {"aria-placeholder", "Placeholder"},
}};

struct RoleEntry {
    std::string_view spelling;
    std::string_view enumerator;
};

// The canonical ARIA spellings of `AriaRole`, in the engine's enum order. An alias (`progressbar`,
// `none`, `gridcell`, ...) is deliberately absent: it keeps its authored text and takes the symbol
// path.
constexpr std::array<RoleEntry, 40> kAriaRoles = {{
    {"generic", "Generic"},
    {"presentation", "Presentation"},
    {"button", "Button"},
    {"link", "Link"},
    {"text", "Text"},
    {"heading", "Heading"},
    {"img", "Image"},
    {"textbox", "TextField"},
    {"checkbox", "Checkbox"},
    {"radio", "Radio"},
    {"switch", "Switch"},
    {"slider", "Slider"},
    {"progress", "Progress"},
    {"meter", "Meter"},
    {"list", "List"},
    {"listitem", "ListItem"},
    {"listbox", "ListBox"},
    {"option", "Option"},
    {"tab", "Tab"},
    {"tablist", "TabList"},
    {"tabpanel", "TabPanel"},
    {"dialog", "Dialog"},
    {"alertdialog", "AlertDialog"},
    {"menu", "Menu"},
    {"menuitem", "MenuItem"},
    {"scroll view", "ScrollView"},
    {"tooltip", "Tooltip"},
    {"alert", "Alert"},
    {"paragraph", "Paragraph"},
    {"group", "Group"},
    {"status", "Status"},
    {"table", "Table"},
    {"row", "Row"},
    {"cell", "Cell"},
    {"columnheader", "ColumnHeader"},
    {"rowheader", "RowHeader"},
    {"rowgroup", "RowGroup"},
    {"treegrid", "TreeGrid"},
    {"menubar", "MenuBar"},
    {"grid", "Grid"},
}};

std::string quoted(std::string_view text) {
    return "\"" + spelling::escape_cpp_string(text) + "\"";
}

} // namespace

std::string aria_key_expression(std::string_view name) {
    for (const KeyEntry& entry : kAriaKeys) {
        if (entry.name == name) {
            return "tessera::ui::AriaKey::" + std::string(entry.enumerator);
        }
    }
    return {};
}

std::string aria_key_argument(std::string_view name) {
    const std::string expression = aria_key_expression(name);
    return expression.empty() ? quoted(name) : expression;
}

std::string aria_role_expression(std::string_view name) {
    for (const RoleEntry& entry : kAriaRoles) {
        if (entry.spelling == name) {
            return "tessera::ui::AriaRole::" + std::string(entry.enumerator);
        }
    }
    return {};
}

bool aria_role_uses_static_symbol(std::string_view name) {
    return static_id_text(name) && aria_role_expression(name).empty();
}

std::string aria_role_argument(std::string_view name) {
    const std::string expression = aria_role_expression(name);
    if (!expression.empty()) {
        return expression;
    }
    if (aria_role_uses_static_symbol(name)) {
        return "tessera::ui::style::kSymbol<" + quoted(name) + ">";
    }
    return quoted(name);
}

} // namespace tessera::compiler::codegen::internal
