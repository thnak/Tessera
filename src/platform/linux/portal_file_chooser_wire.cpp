// SPDX-License-Identifier: MIT

#include "portal_file_chooser.hpp"
#include "portal_file_chooser_wire.hpp"
#include "tessera/dbus/wire.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace {

namespace dbus = tessera::dbus;

constexpr std::string_view kBusName = "org.freedesktop.DBus";
constexpr std::string_view kBusPath = "/org/freedesktop/DBus";
constexpr std::string_view kPortalName = "org.freedesktop.portal.Desktop";
constexpr std::string_view kPortalPath = "/org/freedesktop/portal/desktop";
constexpr std::string_view kChooserInterface = "org.freedesktop.portal.FileChooser";
constexpr std::string_view kMatchRule =
    "type='signal',interface='org.freedesktop.portal.Request',member='Response'";
constexpr std::size_t kMaxUris = 64;

void put_bool(dbus::MessageWriter& writer, std::string_view key, bool value) {
    writer.begin_struct();
    writer.write_string(key);
    writer.write_variant("b", [value](dbus::MessageWriter& inner) { inner.write_bool(value); });
    writer.end_struct();
}

void put_string(dbus::MessageWriter& writer, std::string_view key, std::string_view value) {
    writer.begin_struct();
    writer.write_string(key);
    writer.write_variant("s", [value](dbus::MessageWriter& inner) { inner.write_string(value); });
    writer.end_struct();
}

void put_bytes(dbus::MessageWriter& writer, std::string_view key, std::string_view bytes) {
    writer.begin_struct();
    writer.write_string(key);
    writer.write_variant("ay", [bytes](dbus::MessageWriter& inner) {
        inner.begin_array('y');
        for (const char character : bytes) {
            inner.write_byte(static_cast<std::uint8_t>(character));
        }
        inner.end_array();
    });
    writer.end_struct();
}

[[nodiscard]] std::string pattern_for_extension(std::string_view extension) {
    if (extension.empty()) {
        return "*";
    }
    std::string pattern = "*";
    if (extension.front() != '.') {
        pattern.push_back('.');
    }
    pattern.append(extension);
    return pattern;
}

void put_filters(dbus::MessageWriter& writer, const std::vector<DialogFilter>& filters) {
    if (filters.empty()) {
        return;
    }
    writer.begin_struct();
    writer.write_string("filters");
    writer.write_variant("a(sa(us))", [&filters](dbus::MessageWriter& inner) {
        inner.begin_array('(');
        for (const DialogFilter& filter : filters) {
            inner.begin_struct();
            inner.write_string(filter.label);
            inner.begin_array('(');
            bool wrote = false;
            for (const std::string& extension : filter.extensions) {
                if (extension.empty()) {
                    continue;
                }
                wrote = true;
                inner.begin_struct();
                inner.write_uint32(0);
                inner.write_string(pattern_for_extension(extension));
                inner.end_struct();
            }
            if (!wrote) {
                inner.begin_struct();
                inner.write_uint32(0);
                inner.write_string("*");
                inner.end_struct();
            }
            inner.end_array();
            inner.end_struct();
        }
        inner.end_array();
    });
    writer.end_struct();
}

void put_directory_option(dbus::MessageWriter& writer, std::string_view directory) {
    if (directory.empty()) {
        return;
    }
    // `current_folder` is a NUL-terminated UTF-8 path in an `ay`.
    std::string bytes(directory);
    bytes.push_back('\0');
    put_bytes(writer, "current_folder", bytes);
}

[[nodiscard]] int hex_digit(char digit) noexcept {
    if (digit >= '0' && digit <= '9') {
        return digit - '0';
    }
    if (digit >= 'a' && digit <= 'f') {
        return digit - 'a' + 10;
    }
    if (digit >= 'A' && digit <= 'F') {
        return digit - 'A' + 10;
    }
    return -1;
}

} // namespace

std::vector<std::uint8_t> detail::build_portal_name_owner_call(std::uint32_t serial) {
    dbus::MessageHeader header;
    header.type = dbus::MessageType::MethodCall;
    header.serial = serial;
    header.destination = std::string(kBusName);
    header.path = std::string(kBusPath);
    header.interface = std::string(kBusName);
    header.member = "GetNameOwner";
    header.signature = "s";
    dbus::MessageWriter writer;
    if (!writer.begin_message(header)) {
        return {};
    }
    writer.write_string(kPortalName);
    if (!writer.end_message() || writer.error() != dbus::WireError::None) {
        return {};
    }
    return {writer.bytes().begin(), writer.bytes().end()};
}

std::vector<std::uint8_t> detail::build_portal_add_match_call(std::uint32_t serial) {
    dbus::MessageHeader header;
    header.type = dbus::MessageType::MethodCall;
    header.serial = serial;
    header.destination = std::string(kBusName);
    header.path = std::string(kBusPath);
    header.interface = std::string(kBusName);
    header.member = "AddMatch";
    header.signature = "s";
    dbus::MessageWriter writer;
    if (!writer.begin_message(header)) {
        return {};
    }
    writer.write_string(kMatchRule);
    if (!writer.end_message() || writer.error() != dbus::WireError::None) {
        return {};
    }
    return {writer.bytes().begin(), writer.bytes().end()};
}

std::vector<std::uint8_t> build_portal_file_chooser_call(std::uint32_t serial,
                                                         const DialogRequest& request,
                                                         std::string_view handle_token) {
    dbus::MessageHeader header;
    header.type = dbus::MessageType::MethodCall;
    header.serial = serial;
    header.destination = std::string(kPortalName);
    header.path = std::string(kPortalPath);
    header.interface = std::string(kChooserInterface);
    header.member = request.kind == DialogKind::Save ? "SaveFile" : "OpenFile";
    header.signature = "ssa{sv}";
    dbus::MessageWriter writer;
    if (!writer.begin_message(header)) {
        return {};
    }
    writer.write_string(""); // parent_window: none
    switch (request.kind) {
    case DialogKind::Open:
        writer.write_string(request.open.title);
        break;
    case DialogKind::Save:
        writer.write_string(request.save.title);
        break;
    case DialogKind::Folder:
        writer.write_string(request.folder.title);
        break;
    }
    writer.begin_array('{');
    put_string(writer, "handle_token", handle_token);
    switch (request.kind) {
    case DialogKind::Open:
        if (request.open.multiple) {
            put_bool(writer, "multiple", true);
        }
        put_filters(writer, request.open.filters);
        put_directory_option(writer, request.open.default_directory);
        break;
    case DialogKind::Save:
        if (!request.save.suggested_name.empty()) {
            put_string(writer, "current_name", request.save.suggested_name);
        }
        put_filters(writer, request.save.filters);
        put_directory_option(writer, request.save.default_directory);
        break;
    case DialogKind::Folder:
        put_bool(writer, "directory", true);
        put_directory_option(writer, request.folder.default_directory);
        break;
    }
    writer.end_array();
    if (!writer.end_message() || writer.error() != dbus::WireError::None) {
        return {};
    }
    return {writer.bytes().begin(), writer.bytes().end()};
}

std::string decode_portal_file_uri(std::string_view uri) {
    if (uri.size() < 8) {
        return {};
    }
    if (uri[0] != 'f' || uri[1] != 'i' || uri[2] != 'l' || uri[3] != 'e' || uri[4] != ':' ||
        uri[5] != '/' || uri[6] != '/') {
        return {};
    }
    const std::size_t slash = uri.find('/', 7);
    if (slash == std::string_view::npos) {
        return {};
    }
    const std::string_view authority = uri.substr(7, slash - 7);
    if (!authority.empty() && authority != "localhost") {
        return {};
    }
    const std::string_view encoded = uri.substr(slash);
    std::string path;
    path.reserve(encoded.size());
    for (std::size_t index = 0; index < encoded.size(); ++index) {
        const char character = encoded[index];
        if (character != '%') {
            path.push_back(character);
            continue;
        }
        if (index + 2 >= encoded.size()) {
            return {};
        }
        const int high = hex_digit(encoded[index + 1]);
        const int low = hex_digit(encoded[index + 2]);
        if (high < 0 || low < 0) {
            return {};
        }
        const char decoded = static_cast<char>((high << 4) | low);
        if (decoded == '\0') {
            return {};
        }
        path.push_back(decoded);
        index += 2;
    }
    if (path.empty() || path.front() != '/') {
        return {};
    }
    return path;
}

bool detail::parse_portal_file_response(std::span<const std::uint8_t> body, bool big_endian,
                                        DialogResult& result) {
    dbus::MessageReader reader(body, big_endian ? dbus::ByteOrder::Big : dbus::ByteOrder::Little);
    const std::uint32_t response = reader.read_uint32();
    if (reader.failed()) {
        return false;
    }
    auto dict = reader.read_array_header('{');
    if (!dict) {
        return false;
    }
    std::vector<std::string> uris;
    while (!reader.array_done()) {
        const auto entered = reader.begin_struct();
        if (!entered) {
            return false;
        }
        const std::string_view key = reader.read_string();
        const auto signature = reader.read_variant_signature();
        if (reader.failed() || !signature) {
            return false;
        }
        if (key == "uris" && *signature == "as") {
            auto array = reader.read_array_header('s');
            if (!array) {
                return false;
            }
            while (!reader.array_done()) {
                const std::string_view uri = reader.read_string();
                if (reader.failed() || uris.size() >= kMaxUris) {
                    return false;
                }
                uris.emplace_back(uri);
            }
            if (auto done = reader.finish_array(); !done) {
                return false;
            }
        } else if (auto skipped = reader.skip_value(*signature); !skipped) {
            return false;
        }
        reader.end_struct();
    }
    if (auto done = reader.finish_array(); !done) {
        return false;
    }
    if (reader.failed()) {
        return false;
    }
    result.paths.clear();
    result.cancelled = response != 0;
    if (response != 0) {
        return true;
    }
    for (const std::string& uri : uris) {
        std::string path = decode_portal_file_uri(uri);
        if (!path.empty()) {
            result.paths.push_back(std::move(path));
        }
    }
    return true;
}

} // namespace tessera::appfw
