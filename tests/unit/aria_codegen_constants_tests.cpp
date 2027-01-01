// SPDX-License-Identifier: MIT
//
// ADR-086 slice 86e: codegen carries its own ARIA key and role tables because it links only the
// IR. The spellings it emits must agree with the engine enums (the tables are duplicated), and
// only exact canonical roles become enum constants; aliases and custom names keep their authored
// text as symbol or string arguments.

#include "plan/emit_aria_constants.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/aria_key.hpp"

#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace cg = tessera::compiler::codegen::internal;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

void check_eq(std::string_view actual, std::string_view expected, std::string_view message) {
    if (actual != expected) {
        tessera::testing::err() << "FAIL: " << message << "\n  expected: " << expected
                                << "\n  actual:   " << actual << "\n";
        ++failures;
    }
}

// The canonical role enumerators in `AriaRole` order (aria_key.hpp); a mismatch catches a renamed
// or reordered table entry before generated code fails to compile.
constexpr std::array<std::string_view, 40> kRoleEnumerators = {
    "Generic",   "Presentation", "Button",   "Link",     "Text",       "Heading",  "Image",
    "TextField", "Checkbox",     "Radio",    "Switch",   "Slider",     "Progress", "Meter",
    "List",      "ListItem",     "ListBox",  "Option",   "Tab",        "TabList",  "TabPanel",
    "Dialog",    "AlertDialog",  "Menu",     "MenuItem", "ScrollView", "Tooltip",  "Alert",
    "Paragraph", "Group",        "Status",   "Table",    "Row",        "Cell",     "ColumnHeader",
    "RowHeader", "RowGroup",     "TreeGrid", "MenuBar",  "Grid",
};

void test_keys_match_engine() {
    std::array<std::string, static_cast<std::size_t>(ui::AriaKey::kCount)> seen;
    std::size_t count = 0;
    for (std::uint8_t index = 1; index < static_cast<std::uint8_t>(ui::AriaKey::kCount); ++index) {
        const auto key = static_cast<ui::AriaKey>(index);
        const std::string_view name = ui::aria_key_name(key);
        const std::string expression = cg::aria_key_expression(name);
        check(!expression.empty(), "every engine key has a codegen constant: " + std::string(name));
        check(expression.starts_with("tessera::ui::AriaKey::"),
              "a key constant names the engine enum");
        check_eq(cg::aria_key_argument(name), expression,
                 "the known key argument is the enum constant");
        for (std::size_t i = 0; i < count; ++i) {
            check(seen[i] != expression, "each key maps to a distinct enumerator");
        }
        seen[count++] = expression;
    }
    check(count == static_cast<std::size_t>(ui::AriaKey::kCount) - 1,
          "every known AriaKey is covered");
    check(cg::aria_key_expression("aria-custom").empty(), "a custom name has no key constant");
    check_eq(cg::aria_key_argument("aria-custom"), "\"aria-custom\"",
             "a custom name stays a quoted string");
}

void test_roles_match_engine() {
    for (std::uint8_t index = 0; index < static_cast<std::uint8_t>(ui::AriaRole::kCount); ++index) {
        const auto role = static_cast<ui::AriaRole>(index);
        const std::string_view spelling = ui::aria_role_name(role);
        const std::string expected =
            "tessera::ui::AriaRole::" + std::string(kRoleEnumerators[index]);
        check_eq(cg::aria_role_expression(spelling), expected,
                 "each canonical role spelling maps to its enumerator");
        check_eq(cg::aria_role_argument(spelling), expected,
                 "a canonical role argument is the enum constant");
        check(!cg::aria_role_uses_static_symbol(spelling),
              "a canonical role needs no static symbol");
    }
    check(ui::aria_role_from_name("progressbar") == ui::AriaRole::Progress,
          "progressbar is an engine alias");
    check(cg::aria_role_expression("progressbar").empty(), "an alias has no enum constant");
    check(cg::aria_role_uses_static_symbol("progressbar"), "an alias identifier is a symbol");
    check_eq(cg::aria_role_argument("progressbar"), "tessera::ui::style::kSymbol<\"progressbar\">",
             "the alias emits a symbol constant");
    check_eq(cg::aria_role_argument("navigation"), "tessera::ui::style::kSymbol<\"navigation\">",
             "an unknown identifier role emits a symbol constant");
    check_eq(cg::aria_role_argument("none"), "tessera::ui::style::kSymbol<\"none\">",
             "the none alias keeps its authored spelling as a symbol");
    check_eq(cg::aria_role_argument("text field"), "tessera::ui::style::kSymbol<\"text field\">",
             "an alias with a space keeps its authored text as a symbol");
    check_eq(cg::aria_role_argument("BUTTON"), "tessera::ui::style::kSymbol<\"BUTTON\">",
             "a non-canonical case keeps its authored text as a symbol");
    check_eq(cg::aria_role_argument(std::string(257, 'x')), "\"" + std::string(257, 'x') + "\"",
             "a role over the static name cap stays quoted text");
}

} // namespace

int main() {
    test_keys_match_engine();
    test_roles_match_engine();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "aria codegen constants tests passed\n";
    return 0;
}
