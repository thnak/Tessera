// SPDX-License-Identifier: MIT
//
// The portal `OpenURI` call; see portal_open_uri.hpp for the contract and why it is bounded.

#include "portal_open_uri.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/auth.hpp"
#include "tessera/dbus/reply.hpp"
#include "tessera/dbus/wire.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <memory>
#include <thread>
#include <unistd.h>

namespace tessera::appfw {
namespace {

namespace dbus = tessera::dbus;

constexpr std::string_view kBusName = "org.freedesktop.DBus";
constexpr std::string_view kBusPath = "/org/freedesktop/DBus";
constexpr std::string_view kPortalName = "org.freedesktop.portal.Desktop";
constexpr std::string_view kPortalPath = "/org/freedesktop/portal/desktop";
constexpr std::string_view kOpenUriInterface = "org.freedesktop.portal.OpenURI";

// Hello is serial 1 and OpenURI serial 2: the exchange is one fixed script, so the reply is matched
// by number rather than by a table. A serial alone does not authenticate a reply (issue #1485):
// any same-user process on the session bus can race a `MethodReturn` carrying our `reply_serial`.
// Every reply must also come from the sender the call was addressed to - the bus daemon for
// `Hello`, and the portal's unique name for `OpenURI`, resolved with `GetNameOwner` (serial 3)
// after `Hello` and before the call goes out.
constexpr std::uint32_t kHelloSerial = 1;
constexpr std::uint32_t kOpenUriSerial = 2;
constexpr std::uint32_t kNameOwnerSerial = 3;

constexpr std::size_t kReadChunkBytes = 4096;
constexpr std::size_t kMaxInboundBytes = 64 * 1024;
constexpr int kPollSliceMs = 50;
constexpr auto kIdleSleep = std::chrono::milliseconds(2);

std::uint32_t read_u32(const std::uint8_t* bytes, bool big_endian) {
    std::uint32_t value = 0;
    for (int i = 0; i < 4; ++i) {
        const std::uint32_t byte = bytes[big_endian ? i : 3 - i];
        value = (value << 8U) | byte;
    }
    return value;
}

// `GetNameOwner("org.freedesktop.portal.Desktop")` as a method call with `serial`; empty when the
// message cannot be framed.
std::vector<std::uint8_t> build_portal_name_owner_call(std::uint32_t serial) {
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

// Bytes one complete message occupies, or 0 while more are needed or the header is hostile.
std::size_t frame_size(std::span<const std::uint8_t> bytes) {
    if (bytes.size() < 16 || (bytes[0] != 'l' && bytes[0] != 'B')) {
        return 0;
    }
    const bool big = bytes[0] == 'B';
    const std::size_t body = read_u32(bytes.data() + 4, big);
    const std::size_t fields = read_u32(bytes.data() + 12, big);
    if (body > dbus::kMaxWireBody || fields > dbus::kMaxWireFieldBytes) {
        return 0;
    }
    const std::size_t total = (((16 + fields) + 7) & ~std::size_t{7}) + body;
    return total <= bytes.size() ? total : 0;
}

} // namespace

std::vector<std::uint8_t> build_portal_open_uri_call(std::uint32_t serial, std::string_view url) {
    dbus::MessageHeader header;
    header.type = dbus::MessageType::MethodCall;
    header.serial = serial;
    header.destination = std::string(kPortalName);
    header.path = std::string(kPortalPath);
    header.interface = std::string(kOpenUriInterface);
    header.member = "OpenURI";
    header.signature = "ssa{sv}";
    dbus::MessageWriter writer;
    if (!writer.begin_message(header)) {
        return {};
    }
    writer.write_string(""); // parent_window: none
    writer.write_string(url);
    writer.begin_array('{'); // options: empty a{sv}
    writer.end_array();
    if (!writer.end_message() || writer.error() != dbus::WireError::None) {
        return {};
    }
    return {writer.bytes().begin(), writer.bytes().end()};
}

bool portal_open_uri(dbus::Transport& transport, const dbus::BusAddress& address,
                     std::string_view url, int timeout_ms) {
    struct Closer {
        dbus::Transport& transport;
        ~Closer() {
            transport.close();
        }
    } closer{transport};

    const std::vector<std::uint8_t> call = build_portal_open_uri_call(kOpenUriSerial, url);
    if (call.empty() || !transport.connect(address)) {
        return false;
    }
    dbus::AuthClient auth(dbus::external_identity(dbus::current_uid()));
    const auto request = auth.initial_request();
    if (!request) {
        return false;
    }
    std::vector<std::uint8_t> out(request->begin(), request->end());
    if (!transport.write_all(out)) {
        return false;
    }
    // Written once: a second send of the AUTH line is answered with an `ERROR` line that arrives
    // after BEGIN, where the binary parser reads it as a hostile header and stalls until the
    // deadline. The loopback suite cannot see that; a live `dbus-daemon` did (issue #1160).
    out.clear();

    dbus::MessageHeader hello;
    hello.type = dbus::MessageType::MethodCall;
    hello.serial = kHelloSerial;
    hello.destination = std::string(kBusName);
    hello.path = std::string(kBusPath);
    hello.interface = std::string(kBusName);
    hello.member = "Hello";
    dbus::MessageWriter hello_writer;
    if (!hello_writer.begin_message(hello) || !hello_writer.end_message()) {
        return false;
    }

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
    std::vector<std::uint8_t> inbound;
    bool authenticated = false;
    bool owner_requested = false;
    bool call_sent = false;
    std::string portal_owner;
    std::array<std::uint8_t, kReadChunkBytes> chunk{};
    for (;;) {
        if (std::chrono::steady_clock::now() >= deadline) {
            return false;
        }
        const auto read = transport.read_some(chunk, kPollSliceMs);
        if (!read) {
            if (read.error() != dbus::TransportError::WouldBlock) {
                return false;
            }
            std::this_thread::sleep_for(kIdleSleep);
            continue;
        }
        std::size_t used = 0;
        // SASL is line based and ends at BEGIN: feed byte by byte so anything after the last line
        // is kept for the binary parser instead of being read as text.
        while (!authenticated && used < *read) {
            const auto phase =
                auth.consume(std::span<const std::uint8_t>(chunk.data() + used, 1), out);
            ++used;
            if (!phase || *phase == dbus::AuthPhase::Failed) {
                return false;
            }
            if (*phase == dbus::AuthPhase::Complete) {
                authenticated = true;
                // BEGIN is already in `out`; Hello follows on the same write. The portal call does
                // not: it goes out only after `GetNameOwner` has named its owner, so a forged
                // reply can never beat the call it claims to answer.
                out.insert(out.end(), hello_writer.bytes().begin(), hello_writer.bytes().end());
            }
        }
        if (!out.empty()) {
            if (!transport.write_all(out)) {
                return false;
            }
            out.clear();
        }
        if (inbound.size() + (*read - used) > kMaxInboundBytes) {
            return false;
        }
        inbound.insert(inbound.end(), chunk.begin() + static_cast<std::ptrdiff_t>(used),
                       chunk.begin() + static_cast<std::ptrdiff_t>(*read));
        for (;;) {
            const std::size_t size = frame_size(inbound);
            if (size == 0) {
                break;
            }
            const auto parsed =
                dbus::parse_message(std::span<const std::uint8_t>(inbound).first(size));
            if (!parsed) {
                return false;
            }
            const dbus::MessageHeader& header = parsed->header;
            const auto inb_order =
                inbound[0] == 'B' ? dbus::ByteOrder::Big : dbus::ByteOrder::Little;
            const bool is_reply = header.type == dbus::MessageType::MethodReturn ||
                                  header.type == dbus::MessageType::Error;
            if (is_reply && header.reply_serial == kHelloSerial) {
                // `Hello` is addressed to the daemon, which is the only valid sender.
                if (header.type == dbus::MessageType::Error ||
                    !dbus::reply_sender_ok(kBusName, header.sender)) {
                    return false;
                }
                // Resolve the portal's unique name now, before the call goes out, so a forged
                // reply can never beat the call it claims to answer.
                if (!owner_requested) {
                    owner_requested = true;
                    const std::vector<std::uint8_t> owner_call =
                        build_portal_name_owner_call(kNameOwnerSerial);
                    if (owner_call.empty() || !transport.write_all(owner_call)) {
                        return false;
                    }
                }
            } else if (is_reply && header.reply_serial == kNameOwnerSerial) {
                if (!dbus::reply_sender_ok(kBusName, header.sender)) {
                    // Not the daemon: a forged owner answer is dropped, never believed, and this
                    // message is the one being consumed below (not a `continue`).
                    inbound.erase(inbound.begin(),
                                  inbound.begin() + static_cast<std::ptrdiff_t>(size));
                    continue;
                }
                if (header.type == dbus::MessageType::Error) {
                    // No owner: no portal to hand the URL to (ServiceUnknown/NameHasNoOwner).
                    return false;
                }
                dbus::MessageReader reader(parsed->body, inb_order);
                const std::string_view owner = reader.read_string();
                if (reader.failed() || owner.empty()) {
                    return false;
                }
                portal_owner = std::string(owner);
                if (!call_sent) {
                    call_sent = transport.write_all(call).has_value();
                    if (!call_sent) {
                        return false;
                    }
                }
            } else if (is_reply && header.reply_serial == kOpenUriSerial) {
                // Only the portal's own answer counts (issue #1485): a `MethodReturn` from any
                // other sender is dropped, and the loop keeps waiting to the deadline.
                if (!call_sent || portal_owner.empty() ||
                    !dbus::reply_sender_ok(portal_owner, header.sender)) {
                    inbound.erase(inbound.begin(),
                                  inbound.begin() + static_cast<std::ptrdiff_t>(size));
                    continue;
                }
                return header.type == dbus::MessageType::MethodReturn;
            }
            inbound.erase(inbound.begin(), inbound.begin() + static_cast<std::ptrdiff_t>(size));
        }
    }
}

bool portal_open_uri_session(const std::string& url, int timeout_ms) {
    const auto address = dbus::session_bus_address(dbus::read_session_environment());
    if (!address) {
        return false;
    }
    const std::unique_ptr<dbus::Transport> transport = dbus::create_unix_socket_transport();
    return transport != nullptr && portal_open_uri(*transport, *address, url, timeout_ms);
}

std::string find_program_in_path(std::string_view program, std::string_view path_list) {
    if (program.empty() || program.find('/') != std::string_view::npos) {
        return {};
    }
    std::size_t start = 0;
    while (start <= path_list.size()) {
        std::size_t end = path_list.find(':', start);
        if (end == std::string_view::npos) {
            end = path_list.size();
        }
        // An empty entry means the current directory in a shell; a launcher must not honour it.
        if (end > start) {
            std::string candidate(path_list.substr(start, end - start));
            candidate += '/';
            candidate += program;
            if (::access(candidate.c_str(), X_OK) == 0) {
                return candidate;
            }
        }
        start = end + 1;
    }
    return {};
}

} // namespace tessera::appfw
