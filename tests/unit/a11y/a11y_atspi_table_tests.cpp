// SPDX-License-Identifier: MIT
//
// AT-SPI2 `Table` and `TableCell` over a snapshot the builder produced from a real scene: counts,
// cell lookup by row and column, extents, per-cell position and spans, and the properties.

#include "../a11y_test_helpers.hpp"
#include "a11y_atspi_fixture.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/accessibility/atspi_mapping.hpp"

#include <string>

namespace {

using namespace a11y_atspi_test;
using a11y_dbus_test::expect;
using tessera::dbus::MessageReader;
using tessera::ui::a11y::find_by_node_id;
using tessera::ui::a11y::kTableCellInterface;
using tessera::ui::a11y::kTableInterface;

// Table 2: thead(3) row(4) [th A (5), th B colspan 2 (6)], tbody(7) row(8) [td rowspan 2 (9), td
// (10), td (11)], row(12) [td (13), td (14)]; an orphan td (20) outside any table.
void build_grid(a11y_test::Node& root) {
    const auto make = [](a11y_test::Node& parent, a11y_test::NodeId id,
                         const char* role) -> a11y_test::Node& {
        a11y_test::Node& node = a11y_test::child(parent, id);
        node.set_element_kind("View");
        node.set_role(role);
        return node;
    };
    a11y_test::Node& table = make(root, 2, "table");
    a11y_test::Node& head = make(table, 3, "rowgroup");
    a11y_test::Node& head_row = make(head, 4, "row");
    make(head_row, 5, "columnheader").set_aria("aria-sort", "ascending");
    make(head_row, 6, "columnheader").set_aria("aria-colspan", "2");
    a11y_test::Node& body = make(table, 7, "rowgroup");
    a11y_test::Node& first = make(body, 8, "row");
    make(first, 9, "cell").set_aria("aria-rowspan", "5");
    make(first, 10, "cell");
    make(first, 11, "cell");
    a11y_test::Node& second = make(body, 12, "row");
    second.set_aria("aria-level", "2");
    make(second, 13, "cell");
    make(second, 14, "cell");
    make(root, 20, "cell");
}

Exchange call_table(AtspiBridge& bridge, std::uint16_t index, const char* member,
                    const char* signature, const Body& body = {}) {
    return exchange(bridge,
                    Call{path_of(index), std::string(kTableInterface), member, signature, body});
}

bool run(AtspiBridge& bridge, const A11ySnapshot& snapshot) {
    const auto table = static_cast<std::uint16_t>(find_by_node_id(snapshot, 2));
    const auto span_cell = static_cast<std::uint16_t>(find_by_node_id(snapshot, 9));
    const auto header_b = static_cast<std::uint16_t>(find_by_node_id(snapshot, 6));
    const auto ints = [](int a, int b) {
        return [a, b](MessageWriter& w) {
            w.write_int32(a);
            w.write_int32(b);
        };
    };
    {
        const Exchange r = call_table(bridge, table, "GetNRows", "");
        if (!is_return(r, "i") || !expect(MessageReader(r.reply->body).read_int32() == 3, "rows")) {
            return false;
        }
    }
    {
        const Exchange r = call_table(bridge, table, "GetNColumns", "");
        if (!is_return(r, "i") ||
            !expect(MessageReader(r.reply->body).read_int32() == 3, "columns")) {
            return false;
        }
    }
    {
        const Exchange r = call_table(bridge, table, "GetAccessibleAt", "ii", ints(2, 0));
        MessageReader reader(r.reply->body);
        if (!is_return(r, "(so)")) {
            return false;
        }
        (void)reader.read_string();
        if (!expect(reader.read_object_path() == path_of(span_cell),
                    "the rowspan cell answers for the row below")) {
            return false;
        }
    }
    {
        const Exchange r = call_table(bridge, table, "GetRowExtentAt", "ii", ints(1, 0));
        if (!is_return(r, "i") ||
            !expect(MessageReader(r.reply->body).read_int32() == 2, "row extent")) {
            return false;
        }
    }
    {
        const Exchange r = call_table(bridge, table, "GetIndexAt", "ii", ints(1, 2));
        if (!is_return(r, "i") || !expect(MessageReader(r.reply->body).read_int32() == 5,
                                          "index is row * columns + column")) {
            return false;
        }
    }
    {
        const Exchange r = call_table(bridge, table, "GetColumnHeader", "i",
                                      [](MessageWriter& w) { w.write_int32(2); });
        MessageReader reader(r.reply->body);
        if (!is_return(r, "(so)")) {
            return false;
        }
        (void)reader.read_string();
        if (!expect(reader.read_object_path() == path_of(header_b), "column 2 header is th B")) {
            return false;
        }
    }
    {
        const Exchange r = exchange(
            bridge,
            Call{path_of(span_cell), std::string(kTableCellInterface), "GetRowColumnSpan", "", {}});
        MessageReader reader(r.reply->body);
        if (!is_return(r, "biiii") || !expect(reader.read_bool(), "is a cell") ||
            !expect(reader.read_int32() == 1 && reader.read_int32() == 0 &&
                        reader.read_int32() == 2 && reader.read_int32() == 1,
                    "row 1 column 0 span 2x1")) {
            return false;
        }
    }
    {
        const Exchange r =
            exchange(bridge, Call{path_of(header_b), std::string("org.freedesktop.DBus.Properties"),
                                  "Get", "ss", [](MessageWriter& w) {
                                      w.write_string(std::string(kTableCellInterface));
                                      w.write_string("ColumnSpan");
                                  }});
        if (!is_return(r, "v")) {
            return false;
        }
    }
    {
        const Exchange r =
            exchange(bridge, Call{path_of(0), std::string(kTableInterface), "GetNRows", "", {}});
        if (!expect(r.reply && r.reply->header.type == MessageType::Error,
                    "a non-table refuses Table calls")) {
            return false;
        }
    }
    // `aria-level` is the AT-SPI object attribute "level"; a node without one has no attributes.
    const auto attributes = [&bridge, &snapshot](a11y_test::NodeId id) {
        const auto index = static_cast<std::uint16_t>(find_by_node_id(snapshot, id));
        return exchange(bridge, Call{path_of(index),
                                     std::string(tessera::ui::a11y::kAccessibleInterface),
                                     "GetAttributes",
                                     "",
                                     {}});
    };
    {
        const Exchange r = attributes(12);
        if (!is_return(r, "a{ss}")) {
            return false;
        }
        MessageReader reader(r.reply->body);
        if (!expect(reader.read_array_header('{').has_value(), "attributes array") ||
            !expect(reader.align(8).has_value(), "dict entry") ||
            !expect(reader.read_string() == "level", "the level key") ||
            !expect(reader.read_string() == "2", "the level value")) {
            return false;
        }
    }
    {
        const Exchange r = attributes(5);
        if (!is_return(r, "a{ss}")) {
            return false;
        }
        MessageReader reader(r.reply->body);
        if (!expect(reader.read_array_header('{').has_value(), "sort attributes array") ||
            !expect(reader.align(8).has_value(), "sort dict entry") ||
            !expect(reader.read_string() == "sort", "the sort key") ||
            !expect(reader.read_string() == "ascending", "the sort value")) {
            return false;
        }
    }
    {
        const Exchange r = attributes(8);
        if (!is_return(r, "a{ss}") ||
            !expect(MessageReader(r.reply->body).read_uint32() == 0, "no level, no attributes")) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    a11y_test::Node root(1);
    root.set_bounds({0, 0, 300, 100});
    build_grid(root);
    a11y_test::StubStyles styles;
    A11ySnapshot snapshot;
    (void)a11y_test::build(root, styles, snapshot);
    tessera::ui::a11y::BridgeConfig config;
    config.bus_address = "unix:path=/tmp/a11y";
    AtspiBridge bridge{config};
    bridge.publish(A11ySnapshot(snapshot));
    bridge.set_bus_name(":1.42");
    if (!run(bridge, snapshot)) {
        return 1;
    }
    tessera::testing::out() << "a11y_atspi_table: ok\n";
    return 0;
}
