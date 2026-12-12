// SPDX-License-Identifier: MIT
//
// `org.a11y.atspi.Table` and `org.a11y.atspi.TableCell`: what a screen reader asks a table for its
// size and a cell for its position and spans. Both answer from the `TablePosition` the snapshot
// builder wrote (a11y_table.cpp), so the AT-SPI and UIA bridges agree. Table selection is not
// modelled: the selection queries answer empty and the mutators refuse.

#include "tessera/ui/accessibility/a11y_table.hpp"
#include "tessera/ui/accessibility/atspi_bridge.hpp"

#include <array>
#include <string>
#include <utility>

namespace tessera::ui::a11y {
namespace {

// Upper bound of header references one reply lists (a row's or column's header cells).
constexpr std::size_t kMaxHeaderRefs = 16;

std::int32_t index_at(const A11yNode& table, std::int32_t row, std::int32_t column) {
    if (row < 0 || column < 0 || row >= table.table().row_count ||
        column >= table.table().column_count) {
        return -1;
    }
    return row * table.table().column_count + column;
}

} // namespace

bool AtspiBridge::write_table_property(MessageWriter& writer, A11yIndex index,
                                       std::string_view interface, std::string_view property) {
    const A11yNode& node = snapshot_.nodes[index];
    const auto write_int = [&writer](std::int32_t number) {
        writer.write_variant("i", [number](MessageWriter& value) { value.write_int32(number); });
    };
    if (interface == kTableInterface) {
        if (!is_table(snapshot_, index)) {
            return false;
        }
        if (property == "NRows") {
            write_int(node.table().row_count);
        } else if (property == "NColumns") {
            write_int(node.table().column_count);
        } else if (property == "NSelectedRows" || property == "NSelectedColumns") {
            write_int(0);
        } else if (property == "Caption" || property == "Summary") {
            writer.write_variant(
                "(so)", [this](MessageWriter& value) { write_reference(value, kInvalidIndex); });
        } else {
            return false;
        }
        return true;
    }
    if (!is_table_cell(snapshot_, index)) {
        return false;
    }
    if (property == "ColumnSpan") {
        write_int(node.table().column_span);
    } else if (property == "RowSpan") {
        write_int(node.table().row_span);
    } else if (property == "Position") {
        writer.write_variant("(ii)", [&node](MessageWriter& value) {
            value.begin_struct();
            value.write_int32(node.table().row);
            value.write_int32(node.table().column);
            value.end_struct();
        });
    } else if (property == "Table") {
        writer.write_variant("(so)", [this, index](MessageWriter& value) {
            write_reference(value, containing_table(snapshot_, index));
        });
    } else {
        return false;
    }
    return true;
}

bool AtspiBridge::handle_table(const ParsedMessage& call, A11yIndex index,
                               std::vector<std::uint8_t>& out) {
    if (!is_table(snapshot_, index)) {
        return false;
    }
    const A11yNode& table = snapshot_.nodes[index];
    const std::string& member = call.header.member;
    MessageReader reader(call.body);

    if (member == "GetCaption" || member == "GetSummary") {
        write_reference(start_reply(call.header, "(so)"), kInvalidIndex);
    } else if (member == "GetNRows" || member == "GetNColumns") {
        start_reply(call.header, "i")
            .write_int32(member == "GetNRows" ? table.table().row_count
                                              : table.table().column_count);
    } else if (member == "GetAccessibleAt" || member == "GetIndexAt" ||
               member == "GetRowExtentAt" || member == "GetColumnExtentAt" ||
               member == "IsSelected") {
        const std::int32_t row = reader.read_int32();
        const std::int32_t column = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        const A11yIndex cell = table_cell_at(snapshot_, index, row, column);
        if (member == "GetAccessibleAt") {
            write_reference(start_reply(call.header, "(so)"), cell);
        } else if (member == "GetIndexAt") {
            start_reply(call.header, "i").write_int32(index_at(table, row, column));
        } else if (member == "IsSelected") {
            start_reply(call.header, "b")
                .write_bool(cell != kInvalidIndex &&
                            has_state(snapshot_.nodes[cell].states, State::Selected));
        } else {
            const std::int32_t extent = cell == kInvalidIndex ? 0
                                        : member == "GetRowExtentAt"
                                            ? snapshot_.nodes[cell].table().row_span
                                            : snapshot_.nodes[cell].table().column_span;
            start_reply(call.header, "i").write_int32(extent);
        }
    } else if (member == "GetRowAtIndex" || member == "GetColumnAtIndex" ||
               member == "GetRowColumnExtentsAtIndex") {
        const std::int32_t position = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        const std::int32_t columns = table.table().column_count;
        const bool valid =
            columns > 0 && position >= 0 && position < columns * table.table().row_count;
        const std::int32_t row = valid ? position / columns : -1;
        const std::int32_t column = valid ? position % columns : -1;
        if (member == "GetRowAtIndex") {
            start_reply(call.header, "i").write_int32(row);
        } else if (member == "GetColumnAtIndex") {
            start_reply(call.header, "i").write_int32(column);
        } else {
            const A11yIndex cell = table_cell_at(snapshot_, index, row, column);
            MessageWriter& writer = start_reply(call.header, "biiiib");
            writer.write_bool(cell != kInvalidIndex);
            writer.write_int32(cell == kInvalidIndex ? -1 : snapshot_.nodes[cell].table().row);
            writer.write_int32(cell == kInvalidIndex ? -1 : snapshot_.nodes[cell].table().column);
            writer.write_int32(cell == kInvalidIndex ? 0 : snapshot_.nodes[cell].table().row_span);
            writer.write_int32(cell == kInvalidIndex ? 0
                                                     : snapshot_.nodes[cell].table().column_span);
            writer.write_bool(cell != kInvalidIndex &&
                              has_state(snapshot_.nodes[cell].states, State::Selected));
        }
    } else if (member == "GetRowDescription" || member == "GetColumnDescription") {
        (void)reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        start_reply(call.header, "s").write_string("");
    } else if (member == "GetRowHeader" || member == "GetColumnHeader") {
        const std::int32_t line = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        // The first header cell that covers the row or column.
        const bool column_axis = member == "GetColumnHeader";
        std::array<A11yIndex, kMaxNodes> headers{};
        const std::size_t count =
            table_headers(snapshot_, index, column_axis ? HeaderAxis::Column : HeaderAxis::Row,
                          kInvalidIndex, headers);
        A11yIndex found = kInvalidIndex;
        for (std::size_t i = 0; i < count && found == kInvalidIndex; ++i) {
            const TablePosition& at = snapshot_.nodes[headers[i]].table();
            const int lo = column_axis ? at.column : at.row;
            const int span = column_axis ? at.column_span : at.row_span;
            if (line >= lo && line < lo + span) {
                found = headers[i];
            }
        }
        write_reference(start_reply(call.header, "(so)"), found);
    } else if (member == "GetSelectedRows" || member == "GetSelectedColumns") {
        start_reply(call.header, "ai").write_array('i', [](MessageWriter&) {});
    } else if (member == "IsRowSelected" || member == "IsColumnSelected" ||
               member == "AddRowSelection" || member == "AddColumnSelection" ||
               member == "RemoveRowSelection" || member == "RemoveColumnSelection") {
        (void)reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        start_reply(call.header, "b").write_bool(false);
    } else {
        return false;
    }
    // Failure is counted and retained by `finish_reply` for `dispatch`; the call is still handled.
    std::ignore = finish_reply(out);
    return true;
}

bool AtspiBridge::handle_table_cell(const ParsedMessage& call, A11yIndex index,
                                    std::vector<std::uint8_t>& out) {
    if (!is_table_cell(snapshot_, index)) {
        return false;
    }
    const TablePosition& at = snapshot_.nodes[index].table();
    const std::string& member = call.header.member;
    if (member == "GetRowColumnSpan") {
        MessageWriter& writer = start_reply(call.header, "biiii");
        writer.write_bool(true);
        writer.write_int32(at.row);
        writer.write_int32(at.column);
        writer.write_int32(at.row_span);
        writer.write_int32(at.column_span);
    } else if (member == "GetRowHeaderCells" || member == "GetColumnHeaderCells") {
        const A11yIndex table = containing_table(snapshot_, index);
        std::array<A11yIndex, kMaxHeaderRefs> headers{};
        const std::size_t count = table_headers(
            snapshot_, table, member == "GetRowHeaderCells" ? HeaderAxis::Row : HeaderAxis::Column,
            index, headers);
        MessageWriter& writer = start_reply(call.header, "a(so)");
        writer.write_array('(', [this, &headers, count](MessageWriter& array) {
            for (std::size_t i = 0; i < count; ++i) {
                write_reference(array, headers[i]);
            }
        });
    } else {
        return false;
    }
    std::ignore = finish_reply(out);
    return true;
}

} // namespace tessera::ui::a11y
