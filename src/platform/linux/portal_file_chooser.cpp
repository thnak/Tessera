// SPDX-License-Identifier: MIT
//
// The portal FileChooser exchange (issue #1247); see portal_file_chooser.hpp for the contract. The
// wire builders and response decoder live in `portal_file_chooser_wire.cpp`.

#include "portal_file_chooser.hpp"
#include "portal_file_chooser_wire.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/auth.hpp"
#include "tessera/dbus/reply.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace {

namespace dbus = tessera::dbus;

constexpr std::string_view kBusName = "org.freedesktop.DBus";
constexpr std::string_view kBusPath = "/org/freedesktop/DBus";
constexpr std::string_view kRequestInterface = "org.freedesktop.portal.Request";
constexpr std::string_view kResponseMember = "Response";

// One fixed script: replies are matched by serial and authenticated by sender (issue #1485).
constexpr std::uint32_t kHelloSerial = 1;
constexpr std::uint32_t kNameOwnerSerial = 2;
constexpr std::uint32_t kAddMatchSerial = 3;
constexpr std::uint32_t kChooserSerial = 4;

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

bool portal_choose_file(dbus::Transport& transport, const dbus::BusAddress& address,
                        const DialogRequest& request, runtime::CancellationToken token,
                        int timeout_ms, DialogResult& result) {
    if (token.cancelled()) {
        return false;
    }
    struct Closer {
        dbus::Transport& transport;
        ~Closer() {
            transport.close();
        }
    } closer{transport};

    static std::atomic<std::uint64_t> next_token{1};
    const std::string handle_token = "tessera" + std::to_string(next_token.fetch_add(1));
    const std::vector<std::uint8_t> call =
        build_portal_file_chooser_call(kChooserSerial, request, handle_token);
    if (call.empty() || !transport.connect(address)) {
        return false;
    }
    dbus::AuthClient auth(dbus::external_identity(dbus::current_uid()));
    const auto initial = auth.initial_request();
    if (!initial) {
        return false;
    }
    std::vector<std::uint8_t> out(initial->begin(), initial->end());
    if (!transport.write_all(out)) {
        return false;
    }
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
    bool setup_sent = false;
    std::string portal_owner;
    std::string request_path;
    bool have_request_path = false;
    std::array<std::uint8_t, kReadChunkBytes> chunk{};
    for (;;) {
        if (token.cancelled() || std::chrono::steady_clock::now() >= deadline) {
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
        while (!authenticated && used < *read) {
            const auto phase =
                auth.consume(std::span<const std::uint8_t>(chunk.data() + used, 1), out);
            ++used;
            if (!phase || *phase == dbus::AuthPhase::Failed) {
                return false;
            }
            if (*phase == dbus::AuthPhase::Complete) {
                authenticated = true;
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
            const bool big = inbound[0] == 'B';
            const bool is_reply = header.type == dbus::MessageType::MethodReturn ||
                                  header.type == dbus::MessageType::Error;
            if (is_reply && header.reply_serial == kHelloSerial) {
                if (header.type == dbus::MessageType::Error ||
                    !dbus::reply_sender_ok(kBusName, header.sender)) {
                    return false;
                }
                if (!owner_requested) {
                    owner_requested = true;
                    const auto owner_call = detail::build_portal_name_owner_call(kNameOwnerSerial);
                    if (owner_call.empty() || !transport.write_all(owner_call)) {
                        return false;
                    }
                }
            } else if (is_reply && header.reply_serial == kNameOwnerSerial) {
                if (!dbus::reply_sender_ok(kBusName, header.sender)) {
                    inbound.erase(inbound.begin(),
                                  inbound.begin() + static_cast<std::ptrdiff_t>(size));
                    continue;
                }
                if (header.type == dbus::MessageType::Error) {
                    return false;
                }
                dbus::MessageReader reader(parsed->body,
                                           big ? dbus::ByteOrder::Big : dbus::ByteOrder::Little);
                const std::string_view owner = reader.read_string();
                if (reader.failed() || owner.empty()) {
                    return false;
                }
                portal_owner = std::string(owner);
                if (!setup_sent) {
                    setup_sent = true;
                    const auto match = detail::build_portal_add_match_call(kAddMatchSerial);
                    if (match.empty() || !transport.write_all(match) ||
                        !transport.write_all(call)) {
                        return false;
                    }
                }
            } else if (is_reply && header.reply_serial == kAddMatchSerial) {
                if (!dbus::reply_sender_ok(kBusName, header.sender)) {
                    inbound.erase(inbound.begin(),
                                  inbound.begin() + static_cast<std::ptrdiff_t>(size));
                    continue;
                }
                if (header.type == dbus::MessageType::Error) {
                    return false;
                }
            } else if (is_reply && header.reply_serial == kChooserSerial) {
                if (!setup_sent || portal_owner.empty() ||
                    !dbus::reply_sender_ok(portal_owner, header.sender)) {
                    inbound.erase(inbound.begin(),
                                  inbound.begin() + static_cast<std::ptrdiff_t>(size));
                    continue;
                }
                if (header.type == dbus::MessageType::Error) {
                    return false;
                }
                dbus::MessageReader reader(parsed->body,
                                           big ? dbus::ByteOrder::Big : dbus::ByteOrder::Little);
                const std::string_view path = reader.read_object_path();
                if (reader.failed() || path.empty()) {
                    return false;
                }
                request_path = std::string(path);
                have_request_path = true;
            } else if (header.type == dbus::MessageType::Signal) {
                const bool response = have_request_path && !portal_owner.empty() &&
                                      header.interface == kRequestInterface &&
                                      header.member == kResponseMember &&
                                      header.path == request_path &&
                                      dbus::reply_sender_ok(portal_owner, header.sender);
                if (!response) {
                    inbound.erase(inbound.begin(),
                                  inbound.begin() + static_cast<std::ptrdiff_t>(size));
                    continue;
                }
                return detail::parse_portal_file_response(parsed->body, big, result);
            }
            inbound.erase(inbound.begin(), inbound.begin() + static_cast<std::ptrdiff_t>(size));
        }
    }
}

DialogResult portal_choose_file_session(const DialogRequest& request,
                                        runtime::CancellationToken token, int timeout_ms) {
    DialogResult result;
    result.cancelled = true;
    const auto address = dbus::session_bus_address(dbus::read_session_environment());
    if (!address) {
        return result;
    }
    const std::unique_ptr<dbus::Transport> transport = dbus::create_unix_socket_transport();
    if (transport == nullptr) {
        return result;
    }
    DialogResult parsed;
    if (!portal_choose_file(*transport, *address, request, token, timeout_ms, parsed)) {
        return result;
    }
    return parsed;
}

} // namespace tessera::appfw
