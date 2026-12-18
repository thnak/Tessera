// SPDX-License-Identifier: MIT

// The schema rows vertical Tabs relies on (#1077): `aria-orientation` is a common expression prop
// lowering to `props.aria-orientation`, and a View's `focusGroup` accepts an expression so a
// component prop can choose the roving axis at run time.

#include "tessera/schema/intrinsics.hpp"
#include "tessera/testing/err_stream.hpp"

#include <span>
#include <string_view>

namespace {

namespace schema = tessera::schema;

int failures = 0;

void check(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

const schema::PropRow* find_prop(std::span<const schema::PropRow> props, std::string_view name) {
    for (const schema::PropRow& prop : props) {
        if (prop.name == name) {
            return &prop;
        }
    }
    return nullptr;
}

void test_vertical_tabs_schema_rows() {
    const schema::PropRow* aria_orientation = find_prop(schema::common_props(), "aria-orientation");
    check(aria_orientation != nullptr && aria_orientation->lowers_to == "props.aria-orientation" &&
              aria_orientation->value == schema::ValueKind::Expression,
          "aria-orientation is an expression prop lowering to aria-orientation (#1077)");
    const schema::ElementRow* view = schema::find_element("View");
    check(view != nullptr, "the View element exists");
    if (view == nullptr) {
        return;
    }
    const schema::PropRow* focus_group = find_prop(view->props, "focusGroup");
    check(focus_group != nullptr && focus_group->value == schema::ValueKind::Expression,
          "focusGroup accepts an expression over a component prop (#1077)");
}

} // namespace

int main() {
    test_vertical_tabs_schema_rows();
    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "schema focus group tests passed\n";
    return 0;
}
