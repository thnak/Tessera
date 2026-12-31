// SPDX-License-Identifier: MIT

#include "atspi_client.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/auth.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <utility>

namespace atspi_test {
namespace {

namespace dbus = tessera::dbus;

constexpr std::string_view kBusName = "org.freedesktop.DBus";
constexpr std::string_view kBusPath = "/org/freedesktop/DBus";
constexpr std::string_view kProperties = "org.freedesktop.DBus.Properties";
constexpr std::string_view kAccessible = "org.a11y.atspi.Accessible";
constexpr std::string_view kEventObject = "org.a11y.atspi.Event.Object";
constexpr std::uint32_t kCoordWindow = 1;

int remaining_ms(std::chrono::steady_clock::time_point deadline) {
    const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
        deadline - std::chrono::steady_clock::now());
    return left.count() > 0 ? static_cast<int>(left.count()) : 0;
}

std::uint32_t read_u32(const std::uint8_t* bytes) {
    return static_cast<std::uint32_t>(bytes[0]) | (static_cast<std::uint32_t>(bytes[1]) << 8U) |
           (static_cast<std::uint32_t>(bytes[2]) << 16U) |
           (static_cast<std::uint32_t>(bytes[3]) << 24U);
}

// Every peer on this bus runs on this little-endian machine.
std::size_t frame_size(const std::vector<std::uint8_t>& input) {
    if (input.size() < 16) {
        return 0;
    }
    const std::size_t body = read_u32(input.data() + 4);
    const std::size_t fields = read_u32(input.data() + 12);
    return ((16 + fields + 7U) & ~std::size_t{7U}) + body;
}

Ref read_ref(dbus::MessageReader& reader) {
    Ref ref;
    if (reader.begin_struct()) {
        ref.bus = std::string(reader.read_string());
        ref.path = std::string(reader.read_object_path());
        reader.end_struct();
    }
    return ref;
}

std::optional<std::vector<std::string>> read_strings(dbus::MessageReader& reader) {
    std::vector<std::string> out;
    if (!reader.read_array_header('s')) {
        return std::nullopt;
    }
    while (!reader.array_done() && !reader.failed()) {
        out.emplace_back(reader.read_string());
    }
    if (!reader.finish_array()) {
        return std::nullopt;
    }
    return out;
}

} // namespace

bool Client::fail(std::string_view what) {
    error_ = std::string(what);
    return false;
}

bool Client::open(const std::string& address) {
    const auto environment = dbus::read_session_environment();
    const auto parsed = dbus::parse_bus_address(address, environment.runtime_dir);
    if (!parsed) {
        return fail("unusable bus address: " + address);
    }
    transport_ = dbus::create_unix_socket_transport();
    input_.clear();
    if (!transport_ || !transport_->connect(*parsed)) {
        return fail("cannot connect to " + address);
    }
    const Deadline deadline = std::chrono::steady_clock::now() + kCallTimeout;
    return authenticate(deadline) &&
           call({std::string(kBusName), std::string(kBusPath)}, kBusName, "Hello").has_value();
}

bool Client::authenticate(Deadline deadline) {
    dbus::AuthClient auth(dbus::external_identity(dbus::current_uid()));
    const auto request = auth.initial_request();
    if (!request || !transport_->write_all(std::span<const std::uint8_t>(
                        reinterpret_cast<const std::uint8_t*>(request->data()), request->size()))) {
        return fail("SASL request");
    }
    std::array<std::uint8_t, 512> buffer{};
    std::vector<std::uint8_t> out;
    while (auth.phase() != dbus::AuthPhase::Complete) {
        const auto read = transport_->read_some(buffer, remaining_ms(deadline));
        if (!read || !auth.consume(std::span(buffer).first(*read), out)) {
            return fail("SASL handshake");
        }
        if (!out.empty() && !transport_->write_all(out)) {
            return fail("SASL reply");
        }
        out.clear();
    }
    return true;
}

bool Client::connect() {
    const auto session = dbus::session_bus_address(dbus::read_session_environment());
    if (!session) {
        return fail("no session bus address");
    }
    if (!open(dbus::format_bus_address(*session))) {
        return false;
    }
    const auto reply = call({"org.a11y.Bus", "/org/a11y/bus"}, "org.a11y.Bus", "GetAddress");
    if (!reply) {
        return false;
    }
    dbus::MessageReader reader(reply->parsed.body);
    if (!open(std::string(reader.read_string()))) {
        return false;
    }
    const auto match =
        call({std::string(kBusName), std::string(kBusPath)}, kBusName, "AddMatch", "s",
             [](dbus::MessageWriter& writer) {
                 writer.write_string("type='signal',interface='org.a11y.atspi.Event.Object'");
             });
    // As a screen reader does; this also starts the registry before the application looks for it.
    const auto registered =
        call({"org.a11y.atspi.Registry", "/org/a11y/atspi/registry"}, "org.a11y.atspi.Registry",
             "RegisterEvent", "sass", [](dbus::MessageWriter& writer) {
                 writer.write_string("object:");
                 writer.write_array('s', [](dbus::MessageWriter&) {});
                 writer.write_string("");
             });
    return match.has_value() && registered.has_value();
}

bool Client::read_more(Deadline deadline) {
    std::array<std::uint8_t, 4096> buffer{};
    const auto read = transport_->read_some(buffer, remaining_ms(deadline));
    if (!read) {
        return false;
    }
    input_.insert(input_.end(), buffer.begin(),
                  buffer.begin() + static_cast<std::ptrdiff_t>(*read));
    return true;
}

std::optional<Message> Client::next_message(Deadline deadline) {
    for (;;) {
        const std::size_t size = frame_size(input_);
        if (size != 0 && input_.size() >= size) {
            Message message;
            message.bytes.assign(input_.begin(),
                                 input_.begin() + static_cast<std::ptrdiff_t>(size));
            input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(size));
            const auto parsed = dbus::parse_message(message.bytes);
            if (!parsed) {
                return std::nullopt;
            }
            // Moving the vector keeps its heap buffer, so the views stay valid.
            message.parsed = *parsed;
            return message;
        }
        if (!read_more(deadline)) {
            return std::nullopt;
        }
    }
}

void Client::queue_signal(const Message& message) {
    const dbus::MessageHeader& header = message.parsed.header;
    if (header.type != dbus::MessageType::Signal || header.interface != kEventObject) {
        return;
    }
    Event event;
    event.source = {header.sender, header.path};
    event.member = header.member;
    dbus::MessageReader reader(message.parsed.body);
    event.detail = std::string(reader.read_string());
    event.detail1 = reader.read_int32();
    (void)reader.read_int32();
    if (const auto signature = reader.read_variant_signature()) {
        if (*signature == "s") {
            event.text = std::string(reader.read_string());
        } else if (*signature == "(so)") {
            event.object = read_ref(reader);
        }
    }
    events_.push_back(std::move(event));
}

std::optional<Event> Client::wait_event(const std::function<bool(const Event&)>& match,
                                        std::string_view what) {
    const Deadline deadline = std::chrono::steady_clock::now() + kEventTimeout;
    for (;;) {
        while (!events_.empty()) {
            Event event = std::move(events_.front());
            events_.pop_front();
            if (match(event)) {
                return event;
            }
        }
        const auto message = next_message(deadline);
        if (!message) {
            (void)fail("timed out (kEventTimeout) waiting for " + std::string(what));
            return std::nullopt;
        }
        queue_signal(*message);
    }
}

std::optional<Message> Client::call(const Ref& target, std::string_view interface,
                                    std::string_view member, std::string_view signature,
                                    const Body& body) {
    dbus::MessageHeader header;
    header.type = dbus::MessageType::MethodCall;
    header.serial = ++serial_;
    header.destination = target.bus;
    header.path = target.path;
    header.interface = std::string(interface);
    header.member = std::string(member);
    header.signature = std::string(signature);
    const std::string name = std::string(member) + " on " + target.bus + target.path;
    dbus::MessageWriter writer;
    if (!writer.begin_message(header)) {
        (void)fail("cannot encode " + name);
        return std::nullopt;
    }
    if (body) {
        body(writer);
    }
    if (!writer.end_message() || !transport_->write_all(writer.bytes())) {
        (void)fail("cannot send " + name);
        return std::nullopt;
    }
    const Deadline deadline = std::chrono::steady_clock::now() + kCallTimeout;
    for (;;) {
        auto message = next_message(deadline);
        if (!message) {
            (void)fail("timed out (kCallTimeout) waiting for " + name);
            return std::nullopt;
        }
        const dbus::MessageHeader& reply = message->parsed.header;
        if (reply.reply_serial != header.serial || reply.type == dbus::MessageType::Signal) {
            queue_signal(*message);
            continue;
        }
        if (reply.type == dbus::MessageType::Error) {
            (void)fail(name + " failed: " + reply.error_name);
            return std::nullopt;
        }
        return message;
    }
}

namespace {

Body property_args(std::string_view interface, std::string_view name) {
    return [interface, name](dbus::MessageWriter& writer) {
        writer.write_string(interface);
        writer.write_string(name);
    };
}

} // namespace

std::optional<std::string> Client::string_property(const Ref& target, std::string_view interface,
                                                   std::string_view name) {
    const auto reply = call(target, kProperties, "Get", "ss", property_args(interface, name));
    if (!reply) {
        return std::nullopt;
    }
    dbus::MessageReader reader(reply->parsed.body);
    const auto signature = reader.read_variant_signature();
    if (!signature || *signature != "s") {
        return std::nullopt;
    }
    return std::string(reader.read_string());
}

std::optional<std::int32_t> Client::int_property(const Ref& target, std::string_view interface,
                                                 std::string_view name) {
    const auto reply = call(target, kProperties, "Get", "ss", property_args(interface, name));
    if (!reply) {
        return std::nullopt;
    }
    dbus::MessageReader reader(reply->parsed.body);
    const auto signature = reader.read_variant_signature();
    if (!signature || *signature != "i") {
        return std::nullopt;
    }
    return reader.read_int32();
}

std::optional<Ref> Client::parent(const Ref& target) {
    const auto reply = call(target, kProperties, "Get", "ss", property_args(kAccessible, "Parent"));
    if (!reply) {
        return std::nullopt;
    }
    dbus::MessageReader reader(reply->parsed.body);
    const auto signature = reader.read_variant_signature();
    if (!signature || *signature != "(so)") {
        return std::nullopt;
    }
    return read_ref(reader);
}

std::optional<std::uint32_t> Client::role(const Ref& target) {
    const auto reply = call(target, kAccessible, "GetRole");
    if (!reply) {
        return std::nullopt;
    }
    return dbus::MessageReader(reply->parsed.body).read_uint32();
}

std::optional<std::uint64_t> Client::states(const Ref& target) {
    const auto reply = call(target, kAccessible, "GetState");
    if (!reply) {
        return std::nullopt;
    }
    dbus::MessageReader reader(reply->parsed.body);
    if (!reader.read_array_header('u')) {
        return std::nullopt;
    }
    const std::uint64_t low = reader.read_uint32();
    const std::uint64_t high = reader.read_uint32();
    if (reader.failed()) {
        return std::nullopt;
    }
    return low | (high << 32U);
}

std::optional<std::vector<Ref>> Client::children(const Ref& target) {
    const auto reply = call(target, kAccessible, "GetChildren");
    if (!reply) {
        return std::nullopt;
    }
    dbus::MessageReader reader(reply->parsed.body);
    std::vector<Ref> out;
    if (!reader.read_array_header('(')) {
        return std::nullopt;
    }
    while (!reader.array_done() && !reader.failed()) {
        out.push_back(read_ref(reader));
    }
    if (!reader.finish_array()) {
        return std::nullopt;
    }
    return out;
}

std::optional<std::vector<std::string>> Client::interfaces(const Ref& target) {
    const auto reply = call(target, kAccessible, "GetInterfaces");
    if (!reply) {
        return std::nullopt;
    }
    dbus::MessageReader reader(reply->parsed.body);
    return read_strings(reader);
}

std::optional<std::vector<std::string>> Client::action_names(const Ref& target) {
    constexpr std::string_view kAction = "org.a11y.atspi.Action";
    const auto count = int_property(target, kAction, "NActions");
    if (!count) {
        return std::nullopt;
    }
    std::vector<std::string> out;
    for (std::int32_t index = 0; index < *count; ++index) {
        const auto reply =
            call(target, kAction, "GetName", "i",
                 [index](dbus::MessageWriter& writer) { writer.write_int32(index); });
        if (!reply) {
            return std::nullopt;
        }
        out.emplace_back(dbus::MessageReader(reply->parsed.body).read_string());
    }
    return out;
}

std::optional<bool> Client::do_action(const Ref& target, std::int32_t index) {
    const auto reply = call(target, "org.a11y.atspi.Action", "DoAction", "i",
                            [index](dbus::MessageWriter& writer) { writer.write_int32(index); });
    if (!reply) {
        return std::nullopt;
    }
    return dbus::MessageReader(reply->parsed.body).read_bool();
}

std::optional<Rect> Client::extents(const Ref& target) {
    const auto reply = call(target, "org.a11y.atspi.Component", "GetExtents", "u",
                            [](dbus::MessageWriter& writer) { writer.write_uint32(kCoordWindow); });
    if (!reply) {
        return std::nullopt;
    }
    dbus::MessageReader reader(reply->parsed.body);
    if (!reader.begin_struct()) {
        return std::nullopt;
    }
    Rect rect;
    rect.x = reader.read_int32();
    rect.y = reader.read_int32();
    rect.width = reader.read_int32();
    rect.height = reader.read_int32();
    if (reader.failed()) {
        return std::nullopt;
    }
    return rect;
}

} // namespace atspi_test
