// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/accessibility/a11y_tree.hpp"
#include "tessera/ui/accessibility/atspi_mapping.hpp"
#include "tessera/ui/accessibility/uia_mapping.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::ui::a11y::detail {

// One row per `Role`: the single place that knows what a semantics role means to every consumer.
// Before this table the meaning was spread over nine `switch (role)` blocks in four files
// (a11y_roles.cpp, atspi_mapping.cpp, uia_mapping.cpp, a11y_tree.cpp), four of which ended in a
// `default` arm, so adding an ARIA role silently produced a generic value in the ones nobody
// remembered to edit. Here a missing row is a compile error, not a wrong answer
// (docs/architecture/god-type-audit-v1.md section 4.1).
//
// This header lives under src/ rather than beside `Role` in the public a11y_tree.hpp because the
// mapping columns need `AtspiRole`, `AtspiLayer` and `UiaControlType`, and those headers already
// include a11y_tree.hpp; putting the table in the public base header would create a cycle. It is
// internal to `tessera_accessibility`, so no installed header grows a Windows/AT-SPI dependency.
struct RoleTraits {
    // ARIA spelling reported by `to_string` and accepted by `role_from_string`.
    std::string_view name;
    // AT-SPI2 role enum and its English `GetRoleName` stand-in.
    AtspiRole atspi{AtspiRole::Unknown};
    std::string_view atspi_name;
    // Windows UI Automation control type.
    UiaControlType uia{UiaControlType::Pane};
    // AT-SPI2 component layer: screen readers use it for modality decisions.
    AtspiLayer layer{AtspiLayer::Background};
    // Derives `Action::Press` (and therefore AT-SPI2's action count and UIA's Invoke pattern).
    bool press{false};
    // Derives `Action::SetValue` (and therefore UIA's Value pattern).
    bool set_value{false};
    // The role carries readable text, so AT-SPI2 advertises the Text interface.
    bool textual{false};
    // Selectable item: UIA advertises `SelectionItem`.
    bool selectable{false};
    // A container that owns a selection: UIA advertises `Selection`.
    bool selection_container{false};
    // Text entry: the value string is the text content and AT-SPI2 reports Editable.
    bool editable{false};
    // Carries a numeric value: AT-SPI2 advertises the Value interface.
    bool range_value{false};
};

// Order must match `Role`; every accessor below indexes this array directly.
inline constexpr std::array<RoleTraits, static_cast<std::size_t>(Role::kCount)> kRoleTable = {{
    // Generic
    {.name = "generic",
     .atspi = AtspiRole::Filler,
     .atspi_name = "filler",
     .uia = UiaControlType::Pane,
     .layer = AtspiLayer::Background},
    // Presentation (decorative)
    {.name = "presentation",
     .atspi = AtspiRole::Filler,
     .atspi_name = "filler",
     .uia = UiaControlType::Pane,
     .layer = AtspiLayer::Background},
    // Button
    {.name = "button",
     .atspi = AtspiRole::PushButton,
     .atspi_name = "push button",
     .uia = UiaControlType::Button,
     .layer = AtspiLayer::Widget,
     .press = true},
    // Link
    {.name = "link",
     .atspi = AtspiRole::Link,
     .atspi_name = "link",
     .uia = UiaControlType::Hyperlink,
     .layer = AtspiLayer::Widget,
     .press = true,
     .textual = true},
    // Text
    {.name = "text",
     .atspi = AtspiRole::Label,
     .atspi_name = "label",
     .uia = UiaControlType::Text,
     .layer = AtspiLayer::Widget,
     .textual = true},
    // Heading
    {.name = "heading",
     .atspi = AtspiRole::Heading,
     .atspi_name = "heading",
     .uia = UiaControlType::Text,
     .layer = AtspiLayer::Widget,
     .textual = true},
    // Image
    {.name = "img",
     .atspi = AtspiRole::Image,
     .atspi_name = "image",
     .uia = UiaControlType::Image,
     .layer = AtspiLayer::Widget},
    // TextField
    {.name = "textbox",
     .atspi = AtspiRole::Entry,
     .atspi_name = "entry",
     .uia = UiaControlType::Edit,
     .layer = AtspiLayer::Widget,
     .set_value = true,
     .textual = true,
     .editable = true},
    // Checkbox
    {.name = "checkbox",
     .atspi = AtspiRole::CheckBox,
     .atspi_name = "check box",
     .uia = UiaControlType::CheckBox,
     .layer = AtspiLayer::Widget,
     .press = true,
     .selectable = true},
    // Radio
    {.name = "radio",
     .atspi = AtspiRole::RadioButton,
     .atspi_name = "radio button",
     .uia = UiaControlType::RadioButton,
     .layer = AtspiLayer::Widget,
     .press = true,
     .selectable = true},
    // Switch: UIA has no switch control type, so a binary toggle is a checkbox to clients.
    {.name = "switch",
     .atspi = AtspiRole::ToggleButton,
     .atspi_name = "toggle button",
     .uia = UiaControlType::CheckBox,
     .layer = AtspiLayer::Widget,
     .press = true,
     .selectable = true},
    // Slider
    {.name = "slider",
     .atspi = AtspiRole::Slider,
     .atspi_name = "slider",
     .uia = UiaControlType::Slider,
     .layer = AtspiLayer::Widget,
     .set_value = true,
     .range_value = true},
    // Progress
    {.name = "progress",
     .atspi = AtspiRole::ProgressBar,
     .atspi_name = "progress bar",
     .uia = UiaControlType::ProgressBar,
     .layer = AtspiLayer::Widget,
     .range_value = true},
    // Meter (ARIA `meter`): a scalar reading against low/high/optimum. AT-SPI and UIA have no
    // meter control type, so both report it as a progress bar carrying the same range value.
    {.name = "meter",
     .atspi = AtspiRole::ProgressBar,
     .atspi_name = "meter",
     .uia = UiaControlType::ProgressBar,
     .layer = AtspiLayer::Widget,
     .range_value = true},
    // List
    {.name = "list",
     .atspi = AtspiRole::List,
     .atspi_name = "list",
     .uia = UiaControlType::List,
     .layer = AtspiLayer::Background,
     .selection_container = true},
    // ListItem
    {.name = "listitem",
     .atspi = AtspiRole::ListItem,
     .atspi_name = "list item",
     .uia = UiaControlType::ListItem,
     .layer = AtspiLayer::Background,
     .selectable = true},
    // ListBox and Option: the popup of a Selector/DropdownMenu. AT-SPI has no listbox role the
    // bridge emits, so a listbox is a list and an option a list item; UIA exposes a listbox as a
    // list and an option as a list item.
    {.name = "listbox",
     .atspi = AtspiRole::List,
     .atspi_name = "list box",
     .uia = UiaControlType::List,
     .layer = AtspiLayer::Popup,
     .selection_container = true},
    {.name = "option",
     .atspi = AtspiRole::ListItem,
     .atspi_name = "option",
     .uia = UiaControlType::ListItem,
     .layer = AtspiLayer::Popup,
     .press = true,
     .selectable = true},
    // Tab
    {.name = "tab",
     .atspi = AtspiRole::PageTab,
     .atspi_name = "page tab",
     .uia = UiaControlType::TabItem,
     .layer = AtspiLayer::Widget,
     .press = true,
     .selectable = true},
    // TabList (`tablist`): the container of a tab set. UIA has no tab-list control type, so it is
    // a group there; AT-SPI has PageTabList.
    {.name = "tablist",
     .atspi = AtspiRole::PageTabList,
     .atspi_name = "page tab list",
     .uia = UiaControlType::Group,
     .layer = AtspiLayer::Widget,
     .selection_container = true},
    // TabPanel
    {.name = "tabpanel",
     .atspi = AtspiRole::Panel,
     .atspi_name = "panel",
     .uia = UiaControlType::Pane,
     .layer = AtspiLayer::Background},
    // Dialog
    {.name = "dialog",
     .atspi = AtspiRole::Dialog,
     .atspi_name = "dialog",
     .uia = UiaControlType::Pane,
     .layer = AtspiLayer::Popup},
    // AlertDialog: a dialog whose content must be acknowledged. The same AT-SPI/UIA shape as a
    // Dialog; the difference is the ARIA role a screen reader announces (and the author's need to
    // name it), which is what makes it distinct from a plain `alert`.
    {.name = "alertdialog",
     .atspi = AtspiRole::Dialog,
     .atspi_name = "alert dialog",
     .uia = UiaControlType::Pane,
     .layer = AtspiLayer::Popup},
    // Menu
    {.name = "menu",
     .atspi = AtspiRole::Menu,
     .atspi_name = "menu",
     .uia = UiaControlType::Menu,
     .layer = AtspiLayer::Popup,
     .selection_container = true},
    // MenuItem
    {.name = "menuitem",
     .atspi = AtspiRole::MenuItem,
     .atspi_name = "menu item",
     .uia = UiaControlType::MenuItem,
     .layer = AtspiLayer::Popup,
     .press = true,
     .selectable = true},
    // ScrollView
    {.name = "scroll view",
     .atspi = AtspiRole::ScrollPane,
     .atspi_name = "scroll pane",
     .uia = UiaControlType::Pane,
     .layer = AtspiLayer::Background},
    // Tooltip
    {.name = "tooltip",
     .atspi = AtspiRole::ToolTip,
     .atspi_name = "tool tip",
     .uia = UiaControlType::ToolTip,
     .layer = AtspiLayer::Popup,
     .textual = true},
    // Alert: UIA exposes it as Text so its name is read like a live region.
    {.name = "alert",
     .atspi = AtspiRole::Alert,
     .atspi_name = "alert",
     .uia = UiaControlType::Text,
     .layer = AtspiLayer::Popup,
     .textual = true},
    // Paragraph: UIA has no paragraph control type; it is Text.
    {.name = "paragraph",
     .atspi = AtspiRole::Paragraph,
     .atspi_name = "paragraph",
     .uia = UiaControlType::Text,
     .layer = AtspiLayer::Background,
     .textual = true},
    // Group (`group`, `radiogroup`): a labelled grouping container; UIA exposes it as Group.
    {.name = "group",
     .atspi = AtspiRole::Panel,
     .atspi_name = "panel",
     .uia = UiaControlType::Group,
     .layer = AtspiLayer::Background},
    // Status: a polite live region (ARIA `status`). UIA exposes it as Text so its name is read
    // like a live region, as it does for alert.
    {.name = "status",
     .atspi = AtspiRole::StatusBar,
     .atspi_name = "status bar",
     .uia = UiaControlType::Text,
     .layer = AtspiLayer::Widget,
     .textual = true},
    // Table, Row, Cell, ColumnHeader (ARIA `table`, `row`, `cell`, `columnheader`): the HTML table
    // tags' roles. AT-SPI has no row role the bridge emits, so a row is a filler; UIA exposes a
    // row as a group, a cell as a data item and a header as a header item.
    {.name = "table",
     .atspi = AtspiRole::Table,
     .atspi_name = "table",
     .uia = UiaControlType::Table,
     .layer = AtspiLayer::Background},
    {.name = "row",
     .atspi = AtspiRole::Filler,
     .atspi_name = "table row",
     .uia = UiaControlType::Group,
     .layer = AtspiLayer::Background},
    {.name = "cell",
     .atspi = AtspiRole::TableCell,
     .atspi_name = "table cell",
     .uia = UiaControlType::DataItem,
     .layer = AtspiLayer::Background,
     .textual = true},
    {.name = "columnheader",
     .atspi = AtspiRole::TableColumnHeader,
     .atspi_name = "table column header",
     .uia = UiaControlType::HeaderItem,
     .layer = AtspiLayer::Background,
     .textual = true},
    // RowHeader (`th scope="row"`) and RowGroup (`thead`/`tbody`/`tfoot`): a row header is the
    // header of its row, a row group a grouping container like a row.
    {.name = "rowheader",
     .atspi = AtspiRole::TableRowHeader,
     .atspi_name = "table row header",
     .uia = UiaControlType::HeaderItem,
     .layer = AtspiLayer::Background,
     .textual = true},
    {.name = "rowgroup",
     .atspi = AtspiRole::Filler,
     .atspi_name = "row group",
     .uia = UiaControlType::Group,
     .layer = AtspiLayer::Background},
    // TreeGrid (ARIA `treegrid`): Core-AAM maps it to a UIA DataGrid and an AT-SPI tree table.
    {.name = "treegrid",
     .atspi = AtspiRole::TreeTable,
     .atspi_name = "tree table",
     .uia = UiaControlType::DataGrid,
     .layer = AtspiLayer::Background},
    // MenuBar
    {.name = "menubar",
     .atspi = AtspiRole::MenuBar,
     .atspi_name = "menu bar",
     .uia = UiaControlType::MenuBar,
     .layer = AtspiLayer::Widget,
     .selection_container = true},
    // Grid (ARIA `grid`): Core-AAM maps it to a UIA DataGrid and an AT-SPI table.
    {.name = "grid",
     .atspi = AtspiRole::Table,
     .atspi_name = "table",
     .uia = UiaControlType::DataGrid,
     .layer = AtspiLayer::Background},
}};

static_assert(kRoleTable.size() == static_cast<std::size_t>(Role::kCount),
              "kRoleTable needs exactly one row per Role value");

// Extra spellings `role_from_string` accepts besides the canonical `name` above. Kept apart so the
// table above stays one row per role.
struct RoleAlias {
    std::string_view name;
    Role role;
};

inline constexpr RoleAlias kRoleAliases[] = {
    {"image", Role::Image},
    {"img", Role::Image},
    {"text field", Role::TextField},
    {"textfield", Role::TextField},
    {"progressbar", Role::Progress},
    {"list item", Role::ListItem},
    {"tab panel", Role::TabPanel},
    {"menu item", Role::MenuItem},
    {"scrollview", Role::ScrollView},
    {"none", Role::Presentation},
    {"radiogroup", Role::Group},
    // A grid cell is a table cell to every platform; `grid` itself is its own role (`Role::Grid`).
    {"gridcell", Role::Cell},
};

// Row for `role`. An out-of-range value (only reachable by casting an arbitrary integer) degrades
// to Generic, which is what every mapper returned for an unknown role before the table existed.
[[nodiscard]] constexpr const RoleTraits& role_traits(Role role) noexcept {
    const auto index = static_cast<std::size_t>(role);
    return index < kRoleTable.size() ? kRoleTable[index] : kRoleTable.front();
}

} // namespace tessera::ui::a11y::detail
