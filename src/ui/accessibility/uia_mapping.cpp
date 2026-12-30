// SPDX-License-Identifier: MIT

#include "a11y_role_traits.hpp"
#include "tessera/ui/accessibility/uia_mapping.hpp"

namespace tessera::ui::a11y {

std::string_view to_string(UiaControlType type) {
    switch (type) {
    case UiaControlType::Button:
        return "button";
    case UiaControlType::CheckBox:
        return "checkbox";
    case UiaControlType::ComboBox:
        return "combobox";
    case UiaControlType::Edit:
        return "edit";
    case UiaControlType::Hyperlink:
        return "hyperlink";
    case UiaControlType::Image:
        return "image";
    case UiaControlType::ListItem:
        return "list item";
    case UiaControlType::List:
        return "list";
    case UiaControlType::Menu:
        return "menu";
    case UiaControlType::MenuBar:
        return "menu bar";
    case UiaControlType::MenuItem:
        return "menu item";
    case UiaControlType::ProgressBar:
        return "progress bar";
    case UiaControlType::RadioButton:
        return "radio button";
    case UiaControlType::Slider:
        return "slider";
    case UiaControlType::TabItem:
        return "tab item";
    case UiaControlType::Text:
        return "text";
    case UiaControlType::ToolTip:
        return "tool tip";
    case UiaControlType::Group:
        return "group";
    case UiaControlType::DataGrid:
        return "data grid";
    case UiaControlType::DataItem:
        return "data item";
    case UiaControlType::Document:
        return "document";
    case UiaControlType::Window:
        return "window";
    case UiaControlType::Pane:
        return "pane";
    case UiaControlType::HeaderItem:
        return "header item";
    case UiaControlType::Table:
        return "table";
    }
    return "pane";
}

UiaControlType control_type_for(Role role) {
    return detail::role_traits(role).uia;
}

std::string_view uia_text(const A11yNode& node) {
    // Mirrors `atspi_text`: a text field's painted text is its value, every other textual role
    // exposes its name (the label the builder copied out of the scene).
    if (detail::role_traits(node.role).editable) {
        return value_of(node);
    }
    return name_of(node);
}

UiaPatterns patterns_for(const A11yNode& node) {
    UiaPatterns patterns = UiaPatterns::None;
    if (has_action(node.actions, Action::Press)) {
        patterns = patterns | UiaPatterns::Invoke;
    }
    if (has_action(node.actions, Action::SetValue)) {
        patterns = patterns | UiaPatterns::Value;
    }
    if (detail::role_traits(node.role).selectable) {
        patterns = patterns | UiaPatterns::SelectionItem;
    }
    // A selected node always answers `SelectionItem.IsSelected`, even when a role tables it
    // differently, because clients read the state to mirror it in their own tree.
    if (has_state(node.states, State::Selected)) {
        patterns = patterns | UiaPatterns::SelectionItem;
    }
    if (has_state(node.states, State::Expandable)) {
        patterns = patterns | UiaPatterns::ExpandCollapse;
    }
    if (detail::role_traits(node.role).selection_container) {
        patterns = patterns | UiaPatterns::Selection;
    }
    if (is_table_role(node.role)) {
        patterns = patterns | UiaPatterns::Grid | UiaPatterns::Table;
    }
    if (node.table().is_cell) {
        patterns = patterns | UiaPatterns::GridItem | UiaPatterns::TableItem;
    }
    // Same rule as AT-SPI's Text interface: a textual role with non-empty exposed text.
    if (detail::role_traits(node.role).textual && !uia_text(node).empty()) {
        patterns = patterns | UiaPatterns::Text;
    }
    return patterns;
}
std::int32_t pattern_id(UiaPatterns pattern) {
    switch (pattern) {
    case UiaPatterns::Invoke:
        return kUiaInvokePatternId;
    case UiaPatterns::Value:
        return kUiaValuePatternId;
    case UiaPatterns::SelectionItem:
        return kUiaSelectionItemPatternId;
    case UiaPatterns::Selection:
        return kUiaSelectionPatternId;
    case UiaPatterns::Grid:
        return kUiaGridPatternId;
    case UiaPatterns::GridItem:
        return kUiaGridItemPatternId;
    case UiaPatterns::Table:
        return kUiaTablePatternId;
    case UiaPatterns::TableItem:
        return kUiaTableItemPatternId;
    case UiaPatterns::Text:
        return kUiaTextPatternId;
    case UiaPatterns::ExpandCollapse:
        return kUiaExpandCollapsePatternId;
    case UiaPatterns::None:
        break;
    }
    return 0;
}

} // namespace tessera::ui::a11y
