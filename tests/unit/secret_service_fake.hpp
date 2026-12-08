// SPDX-License-Identifier: MIT
//
// A scripted in-process Secret Service for tests (ADR-078, issue #841): a `dbus::Transport` whose
// peer is a tiny bus daemon plus `org.freedesktop.secrets`. It answers the exact calls the back end
// makes (`plain` session, SearchItems, Unlock with a prompt, CreateItem with replace, GetSecret,
// Delete) and can be told to lock the collection or the items, dismiss the prompt, be absent from
// the bus, or stay silent. No daemon, no socket, no clock.

#pragma once

#include "tessera/dbus/transport.hpp"
#include "tessera/dbus/wire.hpp"

#include <algorithm>
#include <cstdint>
#include <deque>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace secret_test {

namespace dbus = tessera::dbus;

struct StoredItem {
    std::string service;
    std::string account;
    std::vector<std::uint8_t> value;
    bool locked = false;
};

class FakeSecretService final : public dbus::Transport {
public:
    // Scripting.
    bool service_on_bus = true;
    bool collection_locked = false;
    bool dismiss_prompt = false;
    bool silent = false; // never answers a Secret Service call
    bool refuse_connect = false;
    // Issue #1485: every reply carries the sender the real daemon would stamp -- the daemon for
    // Hello/GetNameOwner, the service's unique name for Secret Service calls. `forge_replies` makes
    // it answer with `forged_sender` instead, standing in for another same-user process racing a
    // reply with the right serial.
    bool forge_replies = false;
    // Issue #1485 (b): after the scripted exchange, every read yields one more complete,
    // unrelated signal. Reads never report WouldBlock, which is the peer a poll count cannot bound.
    bool flood_signals = false;
    // How many flood messages `read_some` produced. A test asserts this exceeded the call's poll
    // count, so the deadline (not the count) is what ended the wait.
    int flood_reads = 0;
    std::string forged_sender = ":1.66";
    std::string unique_name = ":1.7";
    std::string service_sender = ":1.9";
    std::vector<StoredItem> items;
    int prompts_run = 0;
    int create_calls = 0;
    // Every request the back end framed, in order. A test counts OpenSession/SearchItems calls to
    // tell "the call was refused" from "the call was retried until the deadline".
    std::vector<std::string> calls;

    static constexpr const char* kCollection = "/org/freedesktop/secrets/aliases/default";

    std::expected<void, dbus::TransportError> connect(const dbus::BusAddress&) override {
        if (refuse_connect) {
            return std::unexpected(dbus::TransportError::ConnectFailed);
        }
        // A new connection starts a new handshake; the stored items persist across them.
        begun_ = false;
        ok_sent_ = false;
        in_.clear();
        out_.clear();
        connected_ = true;
        return {};
    }
    std::expected<std::size_t, dbus::TransportError> read_some(std::span<std::uint8_t> out,
                                                               int) override {
        if (out_.empty()) {
            if (flood_signals) {
                ++flood_reads;
                send_unrelated_signal();
            } else {
                return std::unexpected(dbus::TransportError::WouldBlock);
            }
        }
        const std::size_t n = std::min(out.size(), out_.size());
        std::copy_n(out_.begin(), n, out.begin());
        out_.erase(out_.begin(), out_.begin() + static_cast<std::ptrdiff_t>(n));
        return n;
    }
    std::expected<void, dbus::TransportError>
    write_all(std::span<const std::uint8_t> bytes) override {
        in_.insert(in_.end(), bytes.begin(), bytes.end());
        pump();
        return {};
    }
    void close() override {
        connected_ = false;
    }
    bool connected() const override {
        return connected_;
    }

private:
    static std::string item_path(std::size_t i) {
        return "/org/freedesktop/secrets/collection/default/" + std::to_string(i + 1);
    }

    void send(const dbus::MessageHeader& header,
              const std::function<void(dbus::MessageWriter&)>& body) {
        dbus::MessageWriter w;
        (void)w.begin_message(header);
        if (body) {
            body(w);
        }
        (void)w.end_message();
        out_.insert(out_.end(), w.bytes().begin(), w.bytes().end());
    }
    // The sender the real bus daemon stamps on a reply: itself for daemon calls, the service's
    // unique name for requests routed to `org.freedesktop.secrets`.
    std::string reply_sender(const dbus::MessageHeader& call) const {
        if (forge_replies) {
            return forged_sender;
        }
        return call.destination == "org.freedesktop.DBus" ? std::string("org.freedesktop.DBus")
                                                          : service_sender;
    }
    void reply(const dbus::MessageHeader& call, std::string signature,
               const std::function<void(dbus::MessageWriter&)>& body = {}) {
        dbus::MessageHeader h;
        h.type = dbus::MessageType::MethodReturn;
        h.serial = ++serial_;
        h.reply_serial = call.serial;
        h.signature = std::move(signature);
        h.sender = reply_sender(call);
        send(h, body);
    }
    void error(const dbus::MessageHeader& call, std::string name) {
        dbus::MessageHeader h;
        h.type = dbus::MessageType::Error;
        h.serial = ++serial_;
        h.reply_serial = call.serial;
        h.error_name = std::move(name);
        h.sender = reply_sender(call);
        send(h, {});
    }
    void completed(const std::string& prompt, bool dismissed) {
        dbus::MessageHeader h;
        h.type = dbus::MessageType::Signal;
        h.serial = ++serial_;
        h.path = prompt;
        h.interface = "org.freedesktop.Secret.Prompt";
        h.member = "Completed";
        h.sender = service_sender;
        h.signature = "bv";
        send(h, [&](dbus::MessageWriter& w) {
            w.write_bool(dismissed);
            w.write_variant("ao", [](dbus::MessageWriter& v) {
                v.begin_array('o');
                v.end_array();
            });
        });
    }

    // One complete, valid signal that is not the reply under test: the traffic a busy or hostile
    // peer can always supply. `NameAcquired` is daemon chatter the clients already ignore.
    void send_unrelated_signal() {
        dbus::MessageHeader h;
        h.type = dbus::MessageType::Signal;
        h.serial = ++serial_;
        h.sender = "org.freedesktop.DBus";
        h.path = "/org/freedesktop/DBus";
        h.interface = "org.freedesktop.DBus";
        h.member = "NameAcquired";
        h.signature = "s";
        send(h, [](dbus::MessageWriter& w) { w.write_string(":1.7"); });
    }

    void pump() {
        if (!begun_) {
            const std::string text(in_.begin(), in_.end());
            if (text.find("AUTH EXTERNAL") != std::string::npos && !ok_sent_) {
                ok_sent_ = true;
                const std::string ok = "OK 00000000000000000000000000000000\r\n";
                out_.insert(out_.end(), ok.begin(), ok.end());
            }
            const auto begin = text.find("BEGIN\r\n");
            if (begin == std::string::npos) {
                return;
            }
            begun_ = true;
            in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(begin + 7));
        }
        for (;;) {
            if (in_.size() < 16) {
                return;
            }
            const auto parsed = dbus::parse_message(in_);
            if (!parsed) {
                return; // incomplete frame
            }
            const dbus::MessageHeader header = parsed->header;
            const std::vector<std::uint8_t> body(parsed->body.begin(), parsed->body.end());
            in_.erase(in_.begin(), in_.begin() + static_cast<std::ptrdiff_t>(parsed->consumed));
            handle(header, body);
        }
    }

    void handle(const dbus::MessageHeader& h, const std::vector<std::uint8_t>& body) {
        dbus::MessageReader r(body);
        calls.push_back(h.member);
        if (h.interface == "org.freedesktop.DBus") {
            if (h.member == "Hello") {
                reply(h, "s", [&](dbus::MessageWriter& w) { w.write_string(unique_name); });
            } else if (h.member == "GetNameOwner") {
                // The owner exists exactly when the service is on the bus.
                if (!service_on_bus) {
                    error(h, "org.freedesktop.DBus.Error.NameHasNoOwner");
                } else {
                    reply(h, "s", [&](dbus::MessageWriter& w) { w.write_string(service_sender); });
                }
            } else if (h.member == "NameHasOwner") {
                reply(h, "b", [&](dbus::MessageWriter& w) { w.write_bool(service_on_bus); });
            } else {
                reply(h, "");
            }
            return;
        }
        if (!service_on_bus) {
            error(h, "org.freedesktop.DBus.Error.ServiceUnknown");
            return;
        }
        if (silent) {
            return;
        }
        if (h.member == "OpenSession") {
            reply(h, "vo", [](dbus::MessageWriter& w) {
                w.write_variant("s", [](dbus::MessageWriter& v) { v.write_string(""); });
                w.write_object_path("/org/freedesktop/secrets/session/s1");
            });
        } else if (h.member == "SearchItems") {
            search(h, r);
        } else if (h.member == "Unlock") {
            unlock(h, r);
        } else if (h.member == "Prompt") {
            ++prompts_run;
            reply(h, "");
            if (!dismiss_prompt) {
                collection_locked = false;
                for (auto& item : items) {
                    item.locked = false;
                }
            }
            completed(h.path, dismiss_prompt);
        } else if (h.member == "CreateItem") {
            create(h, r);
        } else if (h.member == "GetSecret") {
            get_secret(h);
        } else if (h.member == "Delete") {
            const auto index = index_of(h.path);
            if (index < items.size()) {
                items.erase(items.begin() + static_cast<std::ptrdiff_t>(index));
            }
            reply(h, "o", [](dbus::MessageWriter& w) { w.write_object_path("/"); });
        } else {
            error(h, "org.freedesktop.DBus.Error.UnknownMethod");
        }
    }

    std::size_t index_of(const std::string& path) const {
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (item_path(i) == path) {
                return i;
            }
        }
        return items.size();
    }

    static void read_attributes(dbus::MessageReader& r, std::string& service,
                                std::string& account) {
        (void)r.read_array_header('{');
        while (!r.array_done() && !r.failed()) {
            (void)r.begin_struct();
            const std::string key(r.read_string());
            const std::string value(r.read_string());
            (key == "service" ? service : account) = value;
        }
        (void)r.finish_array();
    }

    void search(const dbus::MessageHeader& h, dbus::MessageReader& r) {
        std::string service;
        std::string account;
        read_attributes(r, service, account);
        std::vector<std::string> open;
        std::vector<std::string> locked;
        for (std::size_t i = 0; i < items.size(); ++i) {
            if (items[i].service == service && items[i].account == account) {
                (items[i].locked ? locked : open).push_back(item_path(i));
            }
        }
        reply(h, "aoao", [&](dbus::MessageWriter& w) {
            for (const auto* list : {&open, &locked}) {
                w.begin_array('o');
                for (const auto& p : *list) {
                    w.write_object_path(p);
                }
                w.end_array();
            }
        });
    }

    void unlock(const dbus::MessageHeader& h, dbus::MessageReader& r) {
        std::vector<std::string> wanted;
        (void)r.read_array_header('o');
        while (!r.array_done() && !r.failed()) {
            wanted.emplace_back(r.read_object_path());
        }
        (void)r.finish_array();
        bool needs_prompt = false;
        for (const auto& p : wanted) {
            if (p == kCollection && collection_locked) {
                needs_prompt = true;
            }
            const auto i = index_of(p);
            if (i < items.size() && items[i].locked) {
                needs_prompt = true;
            }
        }
        reply(h, "aoo", [&](dbus::MessageWriter& w) {
            w.begin_array('o');
            if (!needs_prompt) {
                for (const auto& p : wanted) {
                    w.write_object_path(p);
                }
            }
            w.end_array();
            w.write_object_path(needs_prompt ? "/org/freedesktop/secrets/prompt/p1" : "/");
        });
    }

    void create(const dbus::MessageHeader& h, dbus::MessageReader& r) {
        ++create_calls;
        if (collection_locked) {
            error(h, "org.freedesktop.Secret.Error.IsLocked");
            return;
        }
        StoredItem item;
        (void)r.read_array_header('{');
        while (!r.array_done() && !r.failed()) {
            (void)r.begin_struct();
            const std::string key(r.read_string());
            const auto sig = r.read_variant_signature();
            if (key == "org.freedesktop.Secret.Item.Attributes") {
                read_attributes(r, item.service, item.account);
            } else if (sig) {
                (void)r.skip_value(*sig);
            }
        }
        (void)r.finish_array();
        (void)r.begin_struct();
        (void)r.read_object_path();
        (void)r.read_array_header('y');
        (void)r.finish_array();
        (void)r.read_array_header('y');
        while (!r.array_done() && !r.failed()) {
            item.value.push_back(r.read_byte());
        }
        (void)r.finish_array();
        (void)r.read_string(); // content type
        const bool replace = r.read_bool();
        for (auto& existing : items) {
            if (replace && existing.service == item.service && existing.account == item.account) {
                existing.value = item.value;
                reply(h, "oo", [](dbus::MessageWriter& w) {
                    w.write_object_path("/x");
                    w.write_object_path("/");
                });
                return;
            }
        }
        items.push_back(std::move(item));
        reply(h, "oo", [&](dbus::MessageWriter& w) {
            w.write_object_path(item_path(items.size() - 1));
            w.write_object_path("/");
        });
    }

    void get_secret(const dbus::MessageHeader& h) {
        const auto i = index_of(h.path);
        if (i >= items.size()) {
            error(h, "org.freedesktop.Secret.Error.NoSuchObject");
            return;
        }
        if (items[i].locked) {
            error(h, "org.freedesktop.Secret.Error.IsLocked");
            return;
        }
        reply(h, "(oayays)", [&](dbus::MessageWriter& w) {
            w.begin_struct();
            w.write_object_path("/org/freedesktop/secrets/session/s1");
            w.begin_array('y');
            w.end_array();
            w.begin_array('y');
            for (const auto b : items[i].value) {
                w.write_byte(b);
            }
            w.end_array();
            w.write_string("text/plain");
            w.end_struct();
        });
    }

    bool connected_ = false;
    bool begun_ = false;
    bool ok_sent_ = false;
    std::uint32_t serial_ = 100;
    std::vector<std::uint8_t> in_;
    std::deque<std::uint8_t> out_;
};

} // namespace secret_test
