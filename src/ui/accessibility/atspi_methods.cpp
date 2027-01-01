// SPDX-License-Identifier: MIT

#include "atspi_text_offsets.hpp"
#include "tessera/ui/accessibility/atspi_bridge.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace tessera::ui::a11y {
namespace {

constexpr std::string_view kInvalidArgs = "org.freedesktop.DBus.Error.InvalidArgs";

std::int32_t to_int32(float value) {
    return static_cast<std::int32_t>(std::lround(value));
}

} // namespace

bool AtspiBridge::reply_invalid_args(const MessageHeader& call,
                                     std::span<const std::uint8_t> /*body*/,
                                     std::vector<std::uint8_t>& out) {
    start_error(call, kInvalidArgs, "invalid arguments");
    // Failure is counted and retained by `finish_reply` for `dispatch`; the call is still handled.
    std::ignore = finish_reply(out);
    return true;
}

bool AtspiBridge::handle_accessible(const ParsedMessage& call, A11yIndex index,
                                    std::vector<std::uint8_t>& out) {
    const A11yNode& node = snapshot_.nodes[index];
    const std::string& member = call.header.member;
    const bool is_root = index == 0;

    if (member == "GetName" || member == "GetLocalizedName") {
        start_reply(call.header, "s").write_string(accessible_name(index));
    } else if (member == "GetDescription") {
        start_reply(call.header, "s").write_string(description_of(node));
    } else if (member == "GetRole") {
        start_reply(call.header, "u").write_uint32(static_cast<std::uint32_t>(root_role(index)));
    } else if (member == "GetRoleName" || member == "GetLocalizedRoleName") {
        const bool app_root = root_role(index) == AtspiRole::Application;
        start_reply(call.header, "s")
            .write_string(app_root ? std::string_view("application") : atspi_role_name(node.role));
    } else if (member == "GetState") {
        const StateSet states = atspi_states(node);
        start_reply(call.header, "au").write_array('u', [&states](MessageWriter& array) {
            array.write_uint32(states.low);
            array.write_uint32(states.high);
        });
    } else if (member == "GetInterfaces") {
        const InterfaceSet interfaces = atspi_interfaces(node, is_root);
        std::array<std::string_view, kMaxInterfaceNames> names{};
        const std::size_t count = atspi_interface_names(interfaces, names);
        start_reply(call.header, "as").write_array('s', [&names, count](MessageWriter& array) {
            for (std::size_t position = 0; position < count; ++position) {
                array.write_string(names[position]);
            }
        });
    } else if (member == "GetChildCount") {
        start_reply(call.header, "i").write_int32(node.child_count);
    } else if (member == "GetChildren") {
        MessageWriter& writer = start_reply(call.header, "a(so)");
        writer.write_array('(', [&node, this](MessageWriter& array) {
            for (std::uint16_t child = 0; child < node.child_count; ++child) {
                write_reference(array, node.children()[child]);
            }
        });
    } else if (member == "GetChildAtIndex") {
        MessageReader reader(call.body);
        const std::int32_t child = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        MessageWriter& writer = start_reply(call.header, "(so)");
        if (child < 0 || child >= static_cast<std::int32_t>(node.child_count)) {
            write_reference(writer, kInvalidIndex);
        } else {
            write_reference(writer, node.children()[child]);
        }
    } else if (member == "GetParent") {
        write_parent_reference(start_reply(call.header, "(so)"), index);
    } else if (member == "GetIndexInParent") {
        const A11yIndex parent = parent_of(index);
        std::int32_t position = -1;
        if (parent != kInvalidIndex) {
            const A11yNode& parent_node = snapshot_.nodes[parent];
            for (std::uint16_t child = 0; child < parent_node.child_count; ++child) {
                if (parent_node.children()[child] == index) {
                    position = child;
                    break;
                }
            }
        }
        start_reply(call.header, "i").write_int32(position);
    } else if (member == "GetApplication") {
        write_reference(start_reply(call.header, "(so)"), 0);
    } else if (member == "GetAttributes") {
        start_reply(call.header, "a{ss}").write_array('{', [&node](MessageWriter& array) {
            if (node.level() != 0) {
                array.begin_struct();
                array.write_string("level");
                array.write_string(std::to_string(node.level()));
                array.end_struct();
            }
            if (node.sort() != Sort::None) {
                array.begin_struct();
                array.write_string("sort");
                array.write_string(std::string(sort_token(node.sort())));
                array.end_struct();
            }
        });
    } else if (member == "GetRelationSet") {
        start_reply(call.header, "a(ua(so))").write_array('(', [](MessageWriter&) {});
    } else if (member == "GetAccessibleId") {
        // Automation ids are numeric hashes in this slice; expose nothing rather than a wrong
        // string.
        start_reply(call.header, "s").write_string("");
    } else if (member == "Contains") {
        MessageReader reader(call.body);
        const std::int32_t x = reader.read_int32();
        const std::int32_t y = reader.read_int32();
        (void)reader.read_uint32(); // coordtype: snapshot bounds are already window coordinates
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        const std::int32_t left = to_int32(node.bounds.x);
        const std::int32_t top = to_int32(node.bounds.y);
        const std::int32_t right = left + to_int32(node.bounds.width);
        const std::int32_t bottom = top + to_int32(node.bounds.height);
        start_reply(call.header, "b").write_bool(x >= left && x < right && y >= top && y < bottom);
    } else {
        return false;
    }
    std::ignore = finish_reply(out);
    return true;
}

bool AtspiBridge::handle_application(const ParsedMessage& call, std::vector<std::uint8_t>& out) {
    const std::string& member = call.header.member;
    if (member == "GetLocale") {
        MessageWriter& writer = start_reply(call.header, "(ss)");
        writer.write_string(config_.locale);
        writer.write_string("");
    } else if (member == "GetApplicationBusAddress") {
        start_reply(call.header, "s").write_string(config_.bus_address);
    } else if (member == "GetName" || member == "GetApplicationName") {
        start_reply(call.header, "s").write_string(config_.application_name);
    } else if (member == "GetVersion") {
        start_reply(call.header, "s").write_string(config_.application_version);
    } else if (member == "GetToolkitName") {
        start_reply(call.header, "s").write_string(config_.toolkit_name);
    } else if (member == "GetId") {
        start_reply(call.header, "i").write_int32(0);
    } else {
        return false;
    }
    std::ignore = finish_reply(out);
    return true;
}

bool AtspiBridge::handle_action(const ParsedMessage& call, A11yIndex index,
                                std::vector<std::uint8_t>& out) {
    const A11yNode& node = snapshot_.nodes[index];
    const std::string& member = call.header.member;
    const std::uint32_t count = atspi_action_count(node);

    if (member == "GetActions") {
        MessageWriter& writer = start_reply(call.header, "a(sss)");
        writer.write_array('(', [&node, count](MessageWriter& array) {
            for (std::uint32_t action = 0; action < count; ++action) {
                array.write_struct([&node, action](MessageWriter& entry) {
                    entry.write_string(atspi_action_name(node, action));
                    entry.write_string("");
                    entry.write_string("");
                });
            }
        });
    } else if (member == "GetName" || member == "GetLocalizedName" || member == "GetDescription" ||
               member == "GetKeyBinding") {
        MessageReader reader(call.body);
        const std::int32_t action = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        const bool valid = action >= 0 && action < static_cast<std::int32_t>(count);
        MessageWriter& writer = start_reply(call.header, "s");
        const bool is_name = member.ends_with("Name");
        writer.write_string(is_name && valid
                                ? atspi_action_name(node, static_cast<std::uint32_t>(action))
                                : std::string_view{});
    } else if (member == "DoAction") {
        MessageReader reader(call.body);
        const std::int32_t action = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        const bool valid = action >= 0 && action < static_cast<std::int32_t>(count);
        // The bridge never mutates UI state: it queues a command for the UI thread (section 10.1).
        const bool accepted =
            valid && queue_action(ActionRequest{index, Action::Press,
                                                static_cast<std::uint32_t>(action), 0.0});
        start_reply(call.header, "b").write_bool(accepted);
    } else {
        return false;
    }
    std::ignore = finish_reply(out);
    return true;
}

bool AtspiBridge::handle_component(const ParsedMessage& call, A11yIndex index,
                                   std::vector<std::uint8_t>& out) {
    const A11yNode& node = snapshot_.nodes[index];
    const std::string& member = call.header.member;
    const std::int32_t left = to_int32(node.bounds.x);
    const std::int32_t top = to_int32(node.bounds.y);
    const std::int32_t width = to_int32(node.bounds.width);
    const std::int32_t height = to_int32(node.bounds.height);

    if (member == "GetExtents") {
        (void)MessageReader(call.body).read_uint32(); // coordtype
        MessageWriter& writer = start_reply(call.header, "(iiii)");
        writer.write_int32(left);
        writer.write_int32(top);
        writer.write_int32(width);
        writer.write_int32(height);
    } else if (member == "GetPosition") {
        (void)MessageReader(call.body).read_uint32();
        MessageWriter& writer = start_reply(call.header, "(ii)");
        writer.write_int32(left);
        writer.write_int32(top);
    } else if (member == "GetSize") {
        MessageWriter& writer = start_reply(call.header, "(ii)");
        writer.write_int32(width);
        writer.write_int32(height);
    } else if (member == "GetLayer") {
        start_reply(call.header, "u").write_uint32(static_cast<std::uint32_t>(atspi_layer(node)));
    } else if (member == "GetMDIZOrder") {
        start_reply(call.header, "n").write_int16(0);
    } else if (member == "GetAlpha") {
        start_reply(call.header, "d").write_double(1.0);
    } else if (member == "GrabFocus") {
        const bool accepted = queue_action(ActionRequest{index, Action::Focus, 0, 0.0});
        start_reply(call.header, "b").write_bool(accepted);
    } else if (member == "Contains") {
        MessageReader reader(call.body);
        const std::int32_t x = reader.read_int32();
        const std::int32_t y = reader.read_int32();
        (void)reader.read_uint32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        start_reply(call.header, "b")
            .write_bool(x >= left && x < left + width && y >= top && y < top + height);
    } else {
        return false;
    }
    std::ignore = finish_reply(out);
    return true;
}

bool AtspiBridge::handle_text(const ParsedMessage& call, A11yIndex index,
                              std::vector<std::uint8_t>& out) {
    const A11yNode& node = snapshot_.nodes[index];
    const std::string& member = call.header.member;
    const std::string_view text = atspi_text(node);

    if (member == "GetCharacterCount") {
        // AT-SPI2 units are Unicode code points, not bytes (atspi_text_offsets.hpp).
        start_reply(call.header, "i").write_int32(atspi_character_count(text));
    } else if (member == "GetText") {
        MessageReader reader(call.body);
        const std::int32_t start = reader.read_int32();
        const std::int32_t end = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        // The client's offsets are code points; translate to byte offsets before slicing, so a
        // range can never split a multibyte sequence. Both clamp to the text, and an empty or
        // reversed range stays empty.
        const std::size_t begin = atspi_byte_offset_for_character(text, start);
        const std::size_t stop = std::max(begin, atspi_byte_offset_for_character(text, end));
        start_reply(call.header, "s").write_string(text.substr(begin, stop - begin));
    } else if (member == "GetTextAtOffset") {
        MessageReader reader(call.body);
        (void)reader.read_int32();  // offset (code points)
        (void)reader.read_uint32(); // boundary
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        // One run for the whole text: the snapshot has no line/word segmentation yet. The run
        // bounds are code-point offsets like every other Text offset.
        MessageWriter& writer = start_reply(call.header, "(sii)");
        writer.write_string(text);
        writer.write_int32(0);
        writer.write_int32(atspi_character_count(text));
    } else if (member == "GetCaretOffset") {
        // The caret is a byte offset in the node's painted text; AT-SPI2 speaks code points, so
        // convert at the boundary (issue #1326 tail T3b). A node that does not carry the caret
        // answers 0, the AT-SPI convention for "no caret here".
        const std::int32_t caret =
            snapshot_.selection.caret_node == node.id
                ? atspi_caret_character_offset(text, snapshot_.selection.caret)
                : 0;
        start_reply(call.header, "i").write_int32(caret);
    } else if (member == "SetCaretOffset") {
        // Convert the client's code-point offset to the byte offset the scene selection speaks,
        // then queue a collapsed range for the UI thread. `atspi_byte_offset_for_character`
        // clamps to the exposed text, so a past-the-end request lands at the end rather than
        // being invented into a position the text does not have.
        MessageReader reader(call.body);
        const std::int32_t character = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        ActionRequest request;
        request.node = index;
        request.action = Action::None;
        request.selection = TextSelectionRequest::Caret;
        request.selection_start =
            static_cast<std::uint32_t>(atspi_byte_offset_for_character(text, character));
        request.selection_end = request.selection_start;
        start_reply(call.header, "b").write_bool(queue_action(request));
    } else if (member == "SetSelection") {
        // `(selection_num, start, end)`: one selection per accessible, so only 0 is addressable.
        MessageReader reader(call.body);
        const std::int32_t selection_num = reader.read_int32();
        const std::int32_t start_character = reader.read_int32();
        const std::int32_t end_character = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        if (selection_num != 0) {
            // A second selection is not a state this accessible has; refusing beats pretending.
            start_reply(call.header, "b").write_bool(false);
        } else {
            ActionRequest request;
            request.node = index;
            request.action = Action::None;
            request.selection = TextSelectionRequest::Range;
            request.selection_start =
                static_cast<std::uint32_t>(atspi_byte_offset_for_character(text, start_character));
            request.selection_end =
                static_cast<std::uint32_t>(atspi_byte_offset_for_character(text, end_character));
            start_reply(call.header, "b").write_bool(queue_action(request));
        }
    } else if (member == "GetSelectionCount" || member == "GetNSelections") {
        // Per-node selection (issue #1326 tail T3b): a multi-node selection is reported one
        // segment per accessible, so this node has 0 or 1. An empty (or unrepresentable) segment
        // is 0, never a phantom selection.
        const A11ySelectionSegment* segment = snapshot_.selection.segment_for(node.id);
        std::int32_t start = 0;
        std::int32_t stop = 0;
        const bool selected =
            segment != nullptr &&
            atspi_selection_character_range(text, segment->begin, segment->end, start, stop);
        start_reply(call.header, "i").write_int32(selected ? 1 : 0);
    } else if (member == "GetSelection") {
        MessageReader reader(call.body);
        const std::int32_t selection_num = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        const A11ySelectionSegment* segment = snapshot_.selection.segment_for(node.id);
        std::int32_t start = 0;
        std::int32_t stop = 0;
        if (selection_num != 0 || segment == nullptr ||
            !atspi_selection_character_range(text, segment->begin, segment->end, start, stop)) {
            // No such selection on this accessible. The client saw count 0 and asked anyway.
            return reply_invalid_args(call.header, call.body, out);
        }
        MessageWriter& writer = start_reply(call.header, "(ii)");
        writer.write_int32(start);
        writer.write_int32(stop);
    } else {
        return false;
    }
    std::ignore = finish_reply(out);
    return true;
}

bool AtspiBridge::handle_value(const ParsedMessage& call, A11yIndex index,
                               std::vector<std::uint8_t>& out) {
    const A11yNode& node = snapshot_.nodes[index];
    const std::string& member = call.header.member;
    const AtspiValue value = atspi_value(node);

    if (member == "GetCurrentValue") {
        start_reply(call.header, "d").write_double(value.current);
    } else if (member == "GetMinimumValue") {
        start_reply(call.header, "d").write_double(value.minimum);
    } else if (member == "GetMaximumValue") {
        start_reply(call.header, "d").write_double(value.maximum);
    } else if (member == "GetMinimumIncrement") {
        start_reply(call.header, "d").write_double(value.increment);
    } else if (member == "SetCurrentValue") {
        MessageReader reader(call.body);
        const double requested = reader.read_double();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        const bool accepted =
            value.has_value && queue_action(ActionRequest{index, Action::SetValue, 0, requested});
        start_reply(call.header, "b").write_bool(accepted);
    } else {
        return false;
    }
    std::ignore = finish_reply(out);
    return true;
}

} // namespace tessera::ui::a11y
