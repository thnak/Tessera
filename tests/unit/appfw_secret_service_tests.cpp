// SPDX-License-Identifier: MIT
//
// ADR-078 evidence (issue #841): the Linux Secret Service back end over `tessera::dbus`, proved
// against a scripted in-process service (tests/unit/secret_service_fake.hpp). Covers the
// CreateItem/GetSecret/Delete round trip, replace on overwrite, the locked-collection and
// locked-item prompt (accepted and dismissed), "no service on the bus" and "no bus" reporting
// `Unavailable`, a silent peer ending in bounded work, binary and large values, and the async
// `SecretStore` front end on top. Deterministic: no daemon, no socket, no clock.

#include "secret_service_fake.hpp"
#include "tessera/appfw/secret_store.hpp"
#include "tessera/appfw/secret_store_secretservice.hpp"
#include "tessera/runtime/manual_io_executor.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <string_view>

namespace {

using namespace tessera::appfw;
using secret_test::FakeSecretService;

int g_failures = 0;

void expect(bool condition, std::string_view message) {
    if (!condition) {
        tessera::testing::err() << "appfw_secret_service: " << message << "\n";
        ++g_failures;
    }
}

// A transport handle the backend can own while the test keeps the service to script and inspect.
// Issue #1485 (b): the fake's flood mode feeds one complete, unrelated message per read, so
// `read_some` never reports WouldBlock. Each read advances the injected clock by one second; the
// scripted handshake takes three reads (inside `open`'s budget), and a call that only ever sees the
// flood runs out its own deadline.
class Borrowed final : public tessera::dbus::Transport {
public:
    static constexpr int kFloodReadCap = 50;

    Borrowed(FakeSecretService& service, tessera::runtime::ManualClock& clock)
        : service_(service),
          clock_(clock) {}
    std::expected<void, tessera::dbus::TransportError>
    connect(const tessera::dbus::BusAddress& a) override {
        return service_.connect(a);
    }
    std::expected<std::size_t, tessera::dbus::TransportError> read_some(std::span<std::uint8_t> out,
                                                                        int t) override {
        auto read = service_.read_some(out, t);
        if (read && service_.flood_signals) {
            clock_.advance(1.0);
            // A buggy client with no wall-clock bound would read forever; the cap turns that
            // regression into a fast, wrong error (`Unavailable`, not the expected `Backend`)
            // instead of a hung test.
            if (++flood_reads_ > kFloodReadCap) {
                return std::unexpected(tessera::dbus::TransportError::Closed);
            }
        }
        return read;
    }
    std::expected<void, tessera::dbus::TransportError>
    write_all(std::span<const std::uint8_t> b) override {
        return service_.write_all(b);
    }
    void close() override {
        service_.close();
    }
    bool connected() const override {
        return service_.connected();
    }

private:
    FakeSecretService& service_;
    tessera::runtime::ManualClock& clock_;
    int flood_reads_ = 0;
};

struct Harness {
    FakeSecretService service;
    tessera::runtime::ManualClock clock;
    SecretServiceBackend backend{make_config()};
    SecretKey key{"api.example.com", "refresh-token"};

    SecretServiceConfig make_config() {
        SecretServiceConfig config;
        config.transport_factory = [this] { return std::make_unique<Borrowed>(service, clock); };
        config.environment.session_bus_address = "unix:path=/run/user/1000/bus";
        config.call_polls = 3;
        config.prompt_polls = 3;
        config.call_seconds = 5;
        config.prompt_seconds = 5;
        // A ManualClock that does not move: deterministic, and the poll count is what ends a wait.
        config.clock = &clock;
        return config;
    }
};

std::string text_of(const SecretBytes& bytes) {
    std::string out;
    for (const std::byte b : bytes.bytes()) {
        out.push_back(static_cast<char>(b));
    }
    return out;
}

void round_trip_overwrite_and_erase() {
    Harness h;
    expect(h.backend.available(), "service on the bus is available");
    expect(h.backend.get(h.key).error().code == SecretErrorCode::NotFound, "absent is NotFound");
    expect(h.backend.set(h.key, SecretBytes::from_text("v1")).has_value(), "set");
    auto got = h.backend.get(h.key);
    expect(got.has_value() && text_of(*got) == "v1", "get returns the stored bytes");
    expect(h.backend.set(h.key, SecretBytes::from_text("v2")).has_value(), "overwrite");
    expect(h.service.items.size() == 1, "overwrite replaces, it does not add");
    got = h.backend.get(h.key);
    expect(got.has_value() && text_of(*got) == "v2", "overwrite is visible");
    expect(h.service.items.front().service == "api.example.com" &&
               h.service.items.front().account == "refresh-token",
           "item carries the service and account attributes");
    expect(h.backend.erase(h.key).has_value() && h.service.items.empty(), "erase");
    expect(h.backend.erase(h.key).has_value(), "erase of an absent entry succeeds");
    expect(h.backend.get(h.key).error().code == SecretErrorCode::NotFound, "erased is NotFound");
}

void keys_are_isolated() {
    Harness h;
    const SecretKey other{"api.example.com", "access-token"};
    expect(h.backend.set(h.key, SecretBytes::from_text("a")).has_value(), "set a");
    expect(h.backend.set(other, SecretBytes::from_text("b")).has_value(), "set b");
    expect(h.service.items.size() == 2, "two entries");
    auto got = h.backend.get(other);
    expect(got.has_value() && text_of(*got) == "b", "the other key reads its own value");
}

void binary_and_large_values() {
    Harness h;
    std::vector<std::byte> bytes(9000);
    for (std::size_t i = 0; i < bytes.size(); ++i) {
        bytes[i] = static_cast<std::byte>(i % 251); // includes NUL bytes
    }
    expect(h.backend.set(h.key, SecretBytes(bytes)).has_value(), "set 9000 binary bytes");
    auto got = h.backend.get(h.key);
    expect(got.has_value() && got->size() == bytes.size() &&
               std::equal(got->bytes().begin(), got->bytes().end(), bytes.begin()),
           "binary value round trips exactly");
}

void locked_collection_prompt() {
    Harness h;
    h.service.collection_locked = true;
    expect(h.backend.set(h.key, SecretBytes::from_text("v")).has_value(),
           "set unlocks the collection through the prompt");
    expect(h.service.prompts_run == 1 && h.service.items.size() == 1, "one prompt, one item");

    Harness dismissed;
    dismissed.service.collection_locked = true;
    dismissed.service.dismiss_prompt = true;
    const auto result = dismissed.backend.set(dismissed.key, SecretBytes::from_text("v"));
    expect(!result && result.error().code == SecretErrorCode::AccessDenied,
           "a dismissed prompt is AccessDenied");
    expect(dismissed.service.items.empty() && dismissed.service.create_calls == 0,
           "nothing is created behind a dismissed prompt");
}

void locked_item_prompt() {
    Harness h;
    expect(h.backend.set(h.key, SecretBytes::from_text("v")).has_value(), "seed");
    h.service.items.front().locked = true;
    auto got = h.backend.get(h.key);
    expect(got.has_value() && text_of(*got) == "v" && h.service.prompts_run == 1,
           "a locked item is unlocked through the prompt, then read");

    h.service.items.front().locked = true;
    h.service.dismiss_prompt = true;
    const auto denied = h.backend.get(h.key);
    expect(!denied && denied.error().code == SecretErrorCode::AccessDenied,
           "a dismissed prompt on get is AccessDenied");

    h.service.dismiss_prompt = false;
    expect(h.backend.erase(h.key).has_value() && h.service.items.empty(),
           "erase unlocks a locked item, then deletes it");
}

void no_service_is_unavailable() {
    Harness absent;
    absent.service.service_on_bus = false;
    expect(!absent.backend.available(), "no service name owner: not available");
    expect(absent.backend.get(absent.key).error().code == SecretErrorCode::Unavailable,
           "get without a service is Unavailable");
    expect(absent.backend.set(absent.key, SecretBytes::from_text("v")).error().code ==
               SecretErrorCode::Unavailable,
           "set without a service is Unavailable, with no fallback");
    expect(absent.backend.erase(absent.key).error().code == SecretErrorCode::Unavailable,
           "erase without a service is Unavailable");

    Harness refused;
    refused.service.refuse_connect = true;
    expect(!refused.backend.available(), "no bus connection: not available");
    expect(refused.backend.get(refused.key).error().code == SecretErrorCode::Unavailable,
           "connect failure is Unavailable");

    SecretServiceConfig config;
    config.environment.runtime_dir = "";
    config.environment.session_bus_address = "tcp:host=localhost,port=1";
    config.transport_factory = [] { return std::make_unique<FakeSecretService>(); };
    SecretServiceBackend no_address(config);
    expect(!no_address.available(), "an unsupported bus address is not available");
}

void silent_peer_is_bounded() {
    Harness h;
    h.service.silent = true;
    const auto result = h.backend.get(h.key);
    expect(!result && result.error().code == SecretErrorCode::Backend,
           "a peer that never answers ends in a Backend error after a bounded number of polls");
}

// Issue #1485 (a): a reply with our serial from a sender that is not the service's owner is
// dropped. Here the fake answers every call correctly but stamped with another connection's unique
// name, standing in for a same-user process racing a forged MethodReturn. The wait must run out and
// report a timeout rather than accept the forged answer.
void forged_reply_sender_is_ignored() {
    Harness h;
    h.service.forge_replies = true;
    const auto got = h.backend.get(h.key);
    expect(!got && got.error().code == SecretErrorCode::Backend,
           "a reply from an unexpected sender does not satisfy the call");
    expect(h.service.items.empty() && h.service.create_calls == 0,
           "the forged reply stored or read nothing");
    expect(h.service.forged_sender != h.service.service_sender,
           "the forged sender is not the resolved owner");

    // `open` learns the sender of `Hello`; forging that answer must fail the call too.
    Harness hello;
    hello.service.forge_replies = true;
    expect(!hello.backend.available(), "a forged Hello reply fails the handshake");
}

// Issue #1485 (b): a peer that always returns a complete message (here a flood of unrelated
// signals, never WouldBlock once the scripted exchange is done) must not pin the worker. The read
// clock advances once per read, so the pending call's wall-clock deadline ends the wait; the poll
// count is what the prior tests drove and must not be the only bound.
void constant_traffic_is_bounded_by_the_deadline() {
    Harness h;
    h.service.flood_signals = true;
    // The daemon still answers Hello/GetNameOwner (the handshake); only the Secret Service call is
    // left unanswered, so the flood is the only thing the pending call ever reads.
    h.service.silent = true;
    const auto got = h.backend.get(h.key);
    expect(!got && got.error().code == SecretErrorCode::Backend,
           "constant unrelated traffic ends in a timeout, not an indefinite wait");
    bool opened = false;
    for (const auto& call : h.service.calls) {
        opened = opened || call == "OpenSession";
    }
    expect(opened, "the handshake completed; the flood held the pending call, not the handshake");
    // `call_polls` is 3: had only the poll count bounded the call, the flood would have stopped
    // after 3 messages. The deadline is what ended it, so many more messages were read.
    expect(
        h.service.flood_reads > 3,
        "the deadline, not the poll count, ended the flood (more than call_polls messages read)");
    expect(h.clock.now_seconds() >= 5.0,
           "the pending call ran to its deadline on the injected clock");
}

void store_front_end_reports_unavailable() {
    tessera::runtime::ManualIoExecutor executor;
    Harness h;
    h.service.service_on_bus = false;
    SecretStore store(SecretStoreConfig{}, executor, h.backend);
    SecretErrorCode code = SecretErrorCode::None;
    store.set(h.key, SecretBytes::from_text("v"), {},
              [&](std::expected<void, SecretError> r) { code = r.error().code; });
    executor.run(4);
    executor.run_completions(4);
    expect(code == SecretErrorCode::Unavailable && h.service.items.empty(),
           "SecretStore::set over a missing service is Unavailable and stores nothing");

    Harness ok;
    SecretStore live(SecretStoreConfig{}, executor, ok.backend);
    std::string got;
    live.set(ok.key, SecretBytes::from_text("tok"), {}, [](std::expected<void, SecretError>) {});
    live.get(ok.key, {}, [&](std::expected<SecretBytes, SecretError> r) {
        if (r) {
            got = text_of(*r);
        }
    });
    executor.run(8);
    executor.run_completions(8);
    expect(got == "tok", "SecretStore round trip over the Secret Service back end");
}

} // namespace

int main() {
    round_trip_overwrite_and_erase();
    keys_are_isolated();
    binary_and_large_values();
    locked_collection_prompt();
    locked_item_prompt();
    no_service_is_unavailable();
    silent_peer_is_bounded();
    forged_reply_sender_is_ignored();
    constant_traffic_is_bounded_by_the_deadline();
    store_front_end_reports_unavailable();
    if (g_failures != 0) {
        return 1;
    }
    tessera::testing::out() << "appfw_secret_service: ok\n";
    return 0;
}
