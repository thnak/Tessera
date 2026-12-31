// SPDX-License-Identifier: MIT

#include "atspi_text_offsets.hpp"
#include "tessera/ui/accessibility/atspi_bridge.hpp"

#include <array>
#include <span>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::a11y {
namespace {

constexpr std::string_view kInvalidArgs = "org.freedesktop.DBus.Error.InvalidArgs";

// Property names per interface, in the order `GetAll` emits them. AT-SPI2 clients read properties
// instead of calling the equivalent getters when they can, so the set covers what a screen reader
// touches while walking the tree.
constexpr std::array<std::string_view, 6> kAccessibleProperties{
    "Name", "Description", "Parent", "ChildCount", "Interfaces", "AccessibleId"};
constexpr std::array<std::string_view, 6> kApplicationProperties{
    "Name", "ToolkitName", "Version", "AtspiVersion", "Id", "Locale"};
constexpr std::array<std::string_view, 2> kTextProperties{"CharacterCount", "CaretOffset"};
constexpr std::string_view kSetMember = "Set";
constexpr std::string_view kIdProperty = "Id";
constexpr std::string_view kCurrentValueProperty = "CurrentValue";
constexpr std::string_view kActionCountProperty = "NActions";
constexpr std::string_view kInt32Signature = "i";
constexpr std::string_view kDoubleSignature = "d";
constexpr std::array<std::string_view, 1> kActionProperties{kActionCountProperty};
constexpr std::array<std::string_view, 4> kValueProperties{"CurrentValue", "MinimumValue",
                                                           "MaximumValue", "MinimumIncrement"};
constexpr std::array<std::string_view, 6> kTableProperties{
    "NRows", "NColumns", "NSelectedRows", "NSelectedColumns", "Caption", "Summary"};
constexpr std::array<std::string_view, 4> kTableCellProperties{"ColumnSpan", "RowSpan", "Position",
                                                               "Table"};
constexpr std::array<std::string_view, 0> kNoProperties{};

std::span<const std::string_view> property_names(std::string_view interface) {
    if (interface == kAccessibleInterface) {
        return kAccessibleProperties;
    }
    if (interface == kApplicationInterface) {
        return kApplicationProperties;
    }
    if (interface == kActionInterface) {
        return kActionProperties;
    }
    if (interface == kTextInterface) {
        return kTextProperties;
    }
    if (interface == kValueInterface) {
        return kValueProperties;
    }
    if (interface == kTableInterface) {
        return kTableProperties;
    }
    if (interface == kTableCellInterface) {
        return kTableCellProperties;
    }
    return kNoProperties;
}

bool known_interface(std::string_view interface) {
    return interface == kAccessibleInterface || interface == kApplicationInterface ||
           interface == kComponentInterface || interface == kActionInterface ||
           interface == kTextInterface || interface == kValueInterface ||
           interface == kTableInterface || interface == kTableCellInterface;
}

} // namespace

bool AtspiBridge::write_property_value(MessageWriter& writer, A11yIndex index,
                                       std::string_view interface, std::string_view property) {
    const A11yNode& node = snapshot_.nodes[index];
    if (interface == kAccessibleInterface) {
        if (property == "Name") {
            const std::string_view name = accessible_name(index);
            writer.write_variant("s", [name](MessageWriter& value) { value.write_string(name); });
        } else if (property == "Description") {
            writer.write_variant(
                "s", [&node](MessageWriter& value) { value.write_string(description_of(node)); });
        } else if (property == "Parent") {
            writer.write_variant("(so)", [this, index](MessageWriter& value) {
                write_parent_reference(value, index);
            });
        } else if (property == "ChildCount") {
            writer.write_variant(
                "i", [&node](MessageWriter& value) { value.write_int32(node.child_count); });
        } else if (property == "Interfaces") {
            const InterfaceSet interfaces = atspi_interfaces(node, index == 0);
            std::array<std::string_view, kMaxInterfaceNames> names{};
            const std::size_t count = atspi_interface_names(interfaces, names);
            writer.write_variant("as", [&names, count](MessageWriter& value) {
                value.write_array('s', [&names, count](MessageWriter& array) {
                    for (std::size_t position = 0; position < count; ++position) {
                        array.write_string(names[position]);
                    }
                });
            });
        } else if (property == "AccessibleId") {
            // Automation ids are numeric hashes in this slice; expose nothing rather than a wrong
            // string (same rule as `GetAccessibleId`).
            writer.write_variant("s", [](MessageWriter& value) { value.write_string(""); });
        } else {
            return false;
        }
        return true;
    }
    if (interface == kApplicationInterface) {
        if (index != 0) {
            return false;
        }
        if (property == "Name") {
            writer.write_variant("s", [this](MessageWriter& value) {
                value.write_string(config_.application_name);
            });
        } else if (property == "ToolkitName") {
            writer.write_variant(
                "s", [this](MessageWriter& value) { value.write_string(config_.toolkit_name); });
        } else if (property == "Version") {
            writer.write_variant("s", [this](MessageWriter& value) {
                value.write_string(config_.application_version);
            });
        } else if (property == "AtspiVersion") {
            writer.write_variant("s", [](MessageWriter& value) { value.write_string("2.1"); });
        } else if (property == "Id") {
            writer.write_variant(
                "i", [this](MessageWriter& value) { value.write_int32(application_id_); });
        } else if (property == "Locale") {
            writer.write_variant(
                "s", [this](MessageWriter& value) { value.write_string(config_.locale); });
        } else {
            return false;
        }
        return true;
    }
    if (interface == kActionInterface) {
        const std::uint32_t count = atspi_action_count(node);
        if (count == 0 || property != kActionCountProperty) {
            return false;
        }
        writer.write_variant("i", [count](MessageWriter& value) {
            value.write_int32(static_cast<std::int32_t>(count));
        });
        return true;
    }
    if (interface == kTextInterface) {
        if (!atspi_interfaces(node, index == 0).text) {
            return false;
        }
        if (property == "CharacterCount") {
            // Code points, not bytes (atspi_text_offsets.hpp); same unit as `GetCharacterCount`.
            writer.write_variant("i", [&node](MessageWriter& value) {
                value.write_int32(atspi_character_count(atspi_text(node)));
            });
        } else if (property == "CaretOffset") {
            // Same value as `GetCaretOffset` (issue #1326 tail T3b): the caret byte offset
            // converted to code points, or 0 when this node does not carry the caret.
            const std::int32_t caret =
                snapshot_.selection.caret_node == node.id
                    ? atspi_caret_character_offset(atspi_text(node), snapshot_.selection.caret)
                    : 0;
            writer.write_variant("i", [caret](MessageWriter& value) { value.write_int32(caret); });
        } else {
            return false;
        }
        return true;
    }
    if (interface == kValueInterface) {
        if (!atspi_interfaces(node, index == 0).value) {
            return false;
        }
        const AtspiValue value = atspi_value(node);
        if (property == "CurrentValue") {
            writer.write_variant(
                "d", [&value](MessageWriter& target) { target.write_double(value.current); });
        } else if (property == "MinimumValue") {
            writer.write_variant(
                "d", [&value](MessageWriter& target) { target.write_double(value.minimum); });
        } else if (property == "MaximumValue") {
            writer.write_variant(
                "d", [&value](MessageWriter& target) { target.write_double(value.maximum); });
        } else if (property == "MinimumIncrement") {
            writer.write_variant(
                "d", [&value](MessageWriter& target) { target.write_double(value.increment); });
        } else {
            return false;
        }
        return true;
    }
    if (interface == kTableInterface || interface == kTableCellInterface) {
        return write_table_property(writer, index, interface, property);
    }
    return false;
}

bool AtspiBridge::handle_properties(const ParsedMessage& call, A11yIndex index,
                                    std::vector<std::uint8_t>& out) {
    const std::string& member = call.header.member;
    if (member == "Get") {
        MessageReader reader(call.body);
        const std::string_view interface = reader.read_string();
        const std::string_view property = reader.read_string();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        MessageWriter& writer = start_reply(call.header, "v");
        if (!write_property_value(writer, index, interface, property)) {
            start_error(call.header, kInvalidArgs, "unknown property");
        }
        // Failure is counted and retained by `finish_reply` for `dispatch`; the call is handled.
        std::ignore = finish_reply(out);
        return true;
    }
    if (member == kSetMember) {
        return handle_property_set(call, index, out);
    }
    if (member == "GetAll") {
        MessageReader reader(call.body);
        const std::string_view interface = reader.read_string();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        if (!known_interface(interface)) {
            start_error(call.header, kInvalidArgs, "unknown interface");
            std::ignore = finish_reply(out);
            return true;
        }
        MessageWriter& writer = start_reply(call.header, "a{sv}");
        writer.write_array('{', [this, &interface, index](MessageWriter& array) {
            for (const std::string_view property : property_names(interface)) {
                array.begin_struct();
                array.write_string(property);
                if (!write_property_value(array, index, interface, property)) {
                    // A property the node's interfaces do not implement is simply absent; an
                    // unwritten struct would produce a malformed array, so write a null string.
                    array.write_variant("s", [](MessageWriter& value) { value.write_string(""); });
                }
                array.end_struct();
            }
        });
        std::ignore = finish_reply(out);
        return true;
    }
    return false;
}

bool AtspiBridge::handle_property_set(const ParsedMessage& call, A11yIndex index,
                                      std::vector<std::uint8_t>& out) {
    MessageReader reader(call.body);
    const std::string_view interface = reader.read_string();
    const std::string_view property = reader.read_string();
    const auto signature = reader.read_variant_signature();
    if (reader.failed() || !signature) {
        return reply_invalid_args(call.header, call.body, out);
    }
    if (interface == kApplicationInterface && property == kIdProperty && index == 0 &&
        *signature == kInt32Signature) {
        const std::int32_t id = reader.read_int32();
        if (reader.failed()) {
            return reply_invalid_args(call.header, call.body, out);
        }
        application_id_ = id;
    } else if (interface == kValueInterface && property == kCurrentValueProperty &&
               *signature == kDoubleSignature) {
        const double requested = reader.read_double();
        if (reader.failed() || !atspi_value(snapshot_.nodes[index]).has_value ||
            !queue_action(ActionRequest{index, Action::SetValue, 0, requested})) {
            return reply_invalid_args(call.header, call.body, out);
        }
    } else {
        return reply_invalid_args(call.header, call.body, out);
    }
    start_reply(call.header, std::string_view{});
    std::ignore = finish_reply(out);
    return true;
}

} // namespace tessera::ui::a11y
