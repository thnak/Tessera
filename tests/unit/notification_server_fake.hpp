// SPDX-License-Identifier: MIT
//
// A scripted in-process session bus with an `org.freedesktop.Notifications` server (issue #1036): a
// `dbus::Transport` that answers the calls the back end makes and can emit its signals. No daemon,
// no socket, no clock. With `blocking` set, an empty read waits for `interrupt` or new bytes, like
// a socket, so the threaded back end can be driven too.

#pragma once

#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <map>
#include <mutex>
#include <span>
#include <string>
#include <vector>

namespace notify_test {

namespace dbus = tessera::dbus;

struct Notified {
    std::string app_name;
    std::uint32_t replaces = 0;
    std::string summary;
    std::string body;
    std::vector<std::string> actions;
    std::vector<std::string> hints;
};

// Shared so the state outlives the transport the back end owns.
struct ServerState {
    // Scripting.
    bool refuse_connect = false;
    bool server_present = true;
    bool silent = false; // never answers a server call
    bool blocking = false;
    std::vector<std::string> capabilities{"actions", "body"};

    // Recorded.
    std::vector<Notified> notified;
    std::vector<std::uint32_t> closed;
    std::vector<std::string> matches;
    std::string owner = ":1.9";

    std::mutex mutex;
    std::condition_variable changed;
    std::deque<std::uint8_t> out;
    bool interrupted = false;
    std::uint32_t serial = 100;
    std::uint32_t next_id = 40;

    void send(const dbus::MessageHeader& header,
              const std::function<void(dbus::MessageWriter&)>& body = {}) {
        dbus::MessageWriter w;
        (void)w.begin_message(header);
        if (body) {
            body(w);
        }
        (void)w.end_message();
        out.insert(out.end(), w.bytes().begin(), w.bytes().end());
        changed.notify_all();
    }
    void signal(const std::string& sender, const std::string& path, const std::string& interface,
                const std::string& member, const std::string& signature,
                const std::function<void(dbus::MessageWriter&)>& body) {
        dbus::MessageHeader h;
        h.type = dbus::MessageType::Signal;
        h.serial = ++serial;
        h.sender = sender;
        h.path = path;
        h.interface = interface;
        h.member = member;
        h.signature = signature;
        send(h, body);
    }
    // The signals a test raises. `sender` empty means the real server.
    void action_invoked(std::uint32_t id, const std::string& key, std::string sender = {}) {
        const std::lock_guard lock(mutex);
        signal(sender.empty() ? owner : sender, "/org/freedesktop/Notifications",
               "org.freedesktop.Notifications", "ActionInvoked", "us", [&](dbus::MessageWriter& w) {
                   w.write_uint32(id);
                   w.write_string(key);
               });
    }
    void notification_closed(std::uint32_t id) {
        const std::lock_guard lock(mutex);
        signal(owner, "/org/freedesktop/Notifications", "org.freedesktop.Notifications",
               "NotificationClosed", "uu", [&](dbus::MessageWriter& w) {
                   w.write_uint32(id);
                   w.write_uint32(2);
               });
    }
    void owner_changed(const std::string& next) {
        const std::lock_guard lock(mutex);
        const std::string previous = owner;
        owner = next;
        server_present = !next.empty();
        signal("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus",
               "NameOwnerChanged", "sss", [&](dbus::MessageWriter& w) {
                   w.write_string("org.freedesktop.Notifications");
                   w.write_string(previous);
                   w.write_string(next);
               });
    }
};

class FakeNotificationServer final : public dbus::Transport {
public:
    explicit FakeNotificationServer(ServerState& state)
        : s_(state) {}

    std::expected<void, dbus::TransportError> connect(const dbus::BusAddress&) override {
        if (s_.refuse_connect) {
            return std::unexpected(dbus::TransportError::ConnectFailed);
        }
        connected_ = true;
        return {};
    }
    std::expected<std::size_t, dbus::TransportError> read_some(std::span<std::uint8_t> out,
                                                               int timeout_ms) override {
        std::unique_lock lock(s_.mutex);
        if (s_.blocking && s_.out.empty()) {
            s_.changed.wait_for(lock, std::chrono::milliseconds(timeout_ms),
                                [this] { return !s_.out.empty() || s_.interrupted; });
        }
        s_.interrupted = false;
        if (s_.out.empty()) {
            return std::unexpected(dbus::TransportError::WouldBlock);
        }
        const std::size_t n = std::min(out.size(), s_.out.size());
        std::copy_n(s_.out.begin(), n, out.begin());
        s_.out.erase(s_.out.begin(), s_.out.begin() + static_cast<std::ptrdiff_t>(n));
        return n;
    }
    std::expected<void, dbus::TransportError>
    write_all(std::span<const std::uint8_t> bytes) override {
        const std::lock_guard lock(s_.mutex);
        in_.insert(in_.end(), bytes.begin(), bytes.end());
        pump();
        return {};
    }
    void interrupt() noexcept override {
        const std::lock_guard lock(s_.mutex);
        s_.interrupted = true;
        s_.changed.notify_all();
    }
    void close() override {
        connected_ = false;
    }
    bool connected() const override {
        return connected_;
    }

private:
    void pump() {
        if (!begun_) {
            const std::string text(in_.begin(), in_.end());
            if (!ok_sent_ && text.find("AUTH EXTERNAL") != std::string::npos) {
                ok_sent_ = true;
                const std::string ok = "OK 00000000000000000000000000000000\r\n";
                s_.out.insert(s_.out.end(), ok.begin(), ok.end());
            }
            const auto begin = text.find("BEGIN\r\n");
            if (begin == std::string::npos) {
                return;
            }
            begun_ = true;
            in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(begin + 7));
        }
        while (const auto parsed = dbus::parse_message(in_)) {
            const dbus::MessageHeader header = parsed->header;
            const std::vector<std::uint8_t> body(parsed->body.begin(), parsed->body.end());
            in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(parsed->consumed));
            handle(header, body);
        }
    }

    void reply(const dbus::MessageHeader& call, const std::string& signature,
               const std::function<void(dbus::MessageWriter&)>& body = {}) {
        dbus::MessageHeader h;
        h.type = dbus::MessageType::MethodReturn;
        h.serial = ++s_.serial;
        h.reply_serial = call.serial;
        h.signature = signature;
        h.sender = call.destination == "org.freedesktop.DBus" ? call.destination : s_.owner;
        s_.send(h, body);
    }
    void error(const dbus::MessageHeader& call) {
        dbus::MessageHeader h;
        h.type = dbus::MessageType::Error;
        h.serial = ++s_.serial;
        h.reply_serial = call.serial;
        h.error_name = "org.freedesktop.DBus.Error.ServiceUnknown";
        h.sender = "org.freedesktop.DBus";
        s_.send(h);
    }

    void handle(const dbus::MessageHeader& h, const std::vector<std::uint8_t>& body) {
        dbus::MessageReader r(body);
        if (h.destination == "org.freedesktop.DBus") {
            if (h.member == "Hello") {
                reply(h, "s", [](dbus::MessageWriter& w) { w.write_string(":1.7"); });
            } else if (h.member == "AddMatch") {
                s_.matches.emplace_back(r.read_string());
                reply(h, "");
            } else if (!s_.server_present) {
                error(h);
            } else if (h.member == "GetNameOwner") {
                reply(h, "s", [&](dbus::MessageWriter& w) { w.write_string(s_.owner); });
            } else {
                reply(h, "u", [](dbus::MessageWriter& w) { w.write_uint32(1); });
            }
            return;
        }
        if (s_.silent) {
            return;
        }
        if (h.member == "GetCapabilities") {
            reply(h, "as", [&](dbus::MessageWriter& w) {
                w.begin_array('s');
                for (const auto& c : s_.capabilities) {
                    w.write_string(c);
                }
                w.end_array();
            });
        } else if (h.member == "Notify" && h.signature == "susssasa{sv}i") {
            notify(h, r);
        } else if (h.member == "CloseNotification") {
            s_.closed.push_back(r.read_uint32());
            reply(h, "");
        } else {
            error(h);
        }
    }

    void notify(const dbus::MessageHeader& h, dbus::MessageReader& r) {
        Notified n;
        n.app_name = r.read_string();
        n.replaces = r.read_uint32();
        (void)r.read_string(); // icon
        n.summary = r.read_string();
        n.body = r.read_string();
        (void)r.read_array_header('s');
        while (!r.array_done() && !r.failed()) {
            n.actions.emplace_back(r.read_string());
        }
        (void)r.finish_array();
        (void)r.read_array_header('{');
        while (!r.array_done() && !r.failed()) {
            (void)r.begin_struct();
            n.hints.emplace_back(r.read_string());
            if (const auto signature = r.read_variant_signature()) {
                (void)r.skip_value(*signature);
            }
        }
        (void)r.finish_array();
        (void)r.read_int32();
        if (r.failed()) {
            error(h);
            return;
        }
        const std::uint32_t id = n.replaces != 0 ? n.replaces : ++s_.next_id;
        s_.notified.push_back(std::move(n));
        reply(h, "u", [id](dbus::MessageWriter& w) { w.write_uint32(id); });
    }

    ServerState& s_;
    bool connected_ = false;
    bool begun_ = false;
    bool ok_sent_ = false;
    std::vector<std::uint8_t> in_;
};

} // namespace notify_test
