// SPDX-License-Identifier: MIT

#include "secret_service_bus.hpp"
#include "tessera/appfw/secret_store_secretservice.hpp"
#include "tessera/runtime/steady_clock.hpp"

#include <cstddef>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::appfw {
namespace {

using detail::BusCall;
using detail::BusMessage;
using detail::SecretBus;
namespace wire = tessera::dbus;

constexpr std::string_view kService = "org.freedesktop.secrets";
constexpr std::string_view kServicePath = "/org/freedesktop/secrets";
constexpr std::string_view kServiceIface = "org.freedesktop.Secret.Service";
constexpr std::string_view kItemIface = "org.freedesktop.Secret.Item";
constexpr std::string_view kPromptIface = "org.freedesktop.Secret.Prompt";
constexpr std::string_view kCollectionIface = "org.freedesktop.Secret.Collection";
constexpr std::string_view kNoPrompt = "/";

const runtime::Clock& default_steady_clock() {
    static const runtime::SteadyClock clock;
    return clock;
}

std::unexpected<SecretError> fail(SecretErrorCode code, std::string_view step) {
    return std::unexpected(SecretError{code, step, 0});
}

std::expected<wire::BusAddress, SecretError> resolve_address(const SecretServiceConfig& config,
                                                             std::string_view step) {
    wire::SessionEnvironment environment = config.environment;
    if (environment.session_bus_address.empty() && environment.runtime_dir.empty()) {
        environment = wire::read_session_environment();
    }
    auto address = wire::session_bus_address(environment);
    if (!address) {
        return fail(SecretErrorCode::Unavailable, step);
    }
    return *address;
}

std::unique_ptr<wire::Transport> make_transport(const SecretServiceConfig& config) {
    return config.transport_factory ? config.transport_factory()
                                    : wire::create_unix_socket_transport();
}

// `a{ss}` with entries in a fixed order; `begin_struct` aligns each dict entry to 8.
void write_search_attributes(wire::MessageWriter& w, const SecretKey& key) {
    w.begin_array('{');
    w.begin_struct();
    w.write_string("account");
    w.write_string(key.account);
    w.begin_struct();
    w.write_string("service");
    w.write_string(key.service);
    w.end_array();
}

void write_object_path_array(wire::MessageWriter& w, const std::vector<std::string>& paths) {
    w.begin_array('o');
    for (const auto& path : paths) {
        w.write_object_path(path);
    }
    w.end_array();
}

bool read_object_paths(wire::MessageReader& r, std::vector<std::string>& out) {
    if (!r.read_array_header('o')) {
        return false;
    }
    while (!r.array_done() && !r.failed()) {
        out.emplace_back(r.read_object_path());
    }
    return r.finish_array().has_value() && !r.failed();
}

// One open connection plus the Secret Service session on it.
struct Session {
    SecretBus bus;
    const SecretServiceConfig& config;
    std::string path;

    [[nodiscard]] dbus::PollBudget call_budget() const noexcept {
        return dbus::PollBudget{config.call_polls, static_cast<double>(config.call_seconds), 0.0};
    }
    [[nodiscard]] std::expected<BusMessage, SecretError> call(const BusCall& c,
                                                              std::string_view step) {
        return bus.call(c, call_budget(), step);
    }
};

std::expected<Session, SecretError> open_session(const SecretServiceConfig& config,
                                                 std::string_view step) {
    const auto address = resolve_address(config, step);
    if (!address) {
        return std::unexpected(address.error());
    }
    Session session{SecretBus(make_transport(config), config.read_timeout_ms,
                              config.clock != nullptr ? config.clock : &default_steady_clock()),
                    config,
                    {}};
    if (auto opened = session.bus.open(*address, step); !opened) {
        return std::unexpected(opened.error());
    }
    BusCall open_call{kService, kServicePath, kServiceIface, "OpenSession", "sv", {}};
    open_call.body = [](wire::MessageWriter& w) {
        w.write_string("plain");
        w.write_variant("s", [](wire::MessageWriter& v) { v.write_string(""); });
    };
    const auto reply = session.call(open_call, step);
    if (!reply) {
        return std::unexpected(reply.error());
    }
    auto reader = reply->reader();
    const auto sig = reader.read_variant_signature();
    if (!sig || !reader.skip_value(*sig)) {
        return fail(SecretErrorCode::Backend, step);
    }
    session.path = std::string(reader.read_object_path());
    if (reader.failed() || session.path.empty()) {
        return fail(SecretErrorCode::Backend, step);
    }
    return session;
}

// Runs the service's prompt to completion. A dismissed prompt is AccessDenied.
std::expected<void, SecretError> run_prompt(Session& s, const std::string& prompt,
                                            std::string_view step) {
    if (prompt == kNoPrompt) {
        return {};
    }
    // The signal is only delivered to a client that asked the daemon for it, and it can beat the
    // reply to `Prompt`, so the rule goes first and `wait_signal` also drains the queue.
    BusCall match{"org.freedesktop.DBus",
                  "/org/freedesktop/DBus",
                  "org.freedesktop.DBus",
                  "AddMatch",
                  "s",
                  {}};
    match.body = [](wire::MessageWriter& w) {
        w.write_string(
            "type='signal',interface='org.freedesktop.Secret.Prompt',member='Completed'");
    };
    if (auto added = s.call(match, step); !added) {
        return std::unexpected(added.error());
    }
    BusCall prompt_call{kService, prompt, kPromptIface, "Prompt", "s", {}};
    prompt_call.body = [](wire::MessageWriter& w) { w.write_string(""); };
    if (auto started = s.call(prompt_call, step); !started) {
        return std::unexpected(started.error());
    }
    const auto done = s.bus.wait_signal(
        prompt, "Completed",
        dbus::PollBudget{s.config.prompt_polls, static_cast<double>(s.config.prompt_seconds), 0.0},
        step);
    if (!done) {
        return fail(SecretErrorCode::AccessDenied, step);
    }
    auto reader = done->reader();
    if (reader.read_bool() || reader.failed()) {
        return fail(SecretErrorCode::AccessDenied, step);
    }
    return {};
}

// Unlocks objects (items or the collection) and runs the prompt if the service asks for one.
std::expected<void, SecretError> unlock(Session& s, const std::vector<std::string>& objects,
                                        std::string_view step) {
    BusCall c{kService, kServicePath, kServiceIface, "Unlock", "ao", {}};
    c.body = [&](wire::MessageWriter& w) { write_object_path_array(w, objects); };
    const auto reply = s.call(c, step);
    if (!reply) {
        return std::unexpected(reply.error());
    }
    auto reader = reply->reader();
    std::vector<std::string> unlocked;
    if (!read_object_paths(reader, unlocked)) {
        return fail(SecretErrorCode::Backend, step);
    }
    const std::string prompt(reader.read_object_path());
    if (reader.failed()) {
        return fail(SecretErrorCode::Backend, step);
    }
    return run_prompt(s, prompt, step);
}

struct Found {
    std::vector<std::string> unlocked;
    std::vector<std::string> locked;
};

std::expected<Found, SecretError> search(Session& s, const SecretKey& key, std::string_view step) {
    BusCall c{kService, kServicePath, kServiceIface, "SearchItems", "a{ss}", {}};
    c.body = [&](wire::MessageWriter& w) { write_search_attributes(w, key); };
    const auto reply = s.call(c, step);
    if (!reply) {
        return std::unexpected(reply.error());
    }
    auto reader = reply->reader();
    Found found;
    if (!read_object_paths(reader, found.unlocked) || !read_object_paths(reader, found.locked)) {
        return fail(SecretErrorCode::Backend, step);
    }
    return found;
}

} // namespace

bool SecretServiceBackend::available() noexcept {
    const auto address = resolve_address(config_, "probe");
    if (!address) {
        return false;
    }
    // `open` already resolves `org.freedesktop.secrets` to its unique-name owner (issue #1485), so
    // the probe is one handshake: no owner means `open` failed, and there is no second call whose
    // reply could come from anyone but that owner.
    SecretBus bus(make_transport(config_), config_.read_timeout_ms,
                  config_.clock != nullptr ? config_.clock : &default_steady_clock());
    const bool owned = bus.open(*address, "probe").has_value();
    bus.close();
    return owned;
}

std::expected<SecretBytes, SecretError> SecretServiceBackend::get(const SecretKey& key) {
    auto session = open_session(config_, "get");
    if (!session) {
        return std::unexpected(session.error());
    }
    const auto found = search(*session, key, "get");
    if (!found) {
        return std::unexpected(found.error());
    }
    std::string item;
    if (!found->unlocked.empty()) {
        item = found->unlocked.front();
    } else if (!found->locked.empty()) {
        item = found->locked.front();
        if (auto opened = unlock(*session, {item}, "get"); !opened) {
            return std::unexpected(opened.error());
        }
    } else {
        return fail(SecretErrorCode::NotFound, "get");
    }
    BusCall c{kService, item, kItemIface, "GetSecret", "o", {}};
    c.body = [&](wire::MessageWriter& w) { w.write_object_path(session->path); };
    const auto reply = session->call(c, "get");
    if (!reply) {
        return std::unexpected(reply.error());
    }
    auto reader = reply->reader();
    if (!reader.begin_struct()) {
        return fail(SecretErrorCode::Backend, "get");
    }
    (void)reader.read_object_path();
    // Parameters: empty for the plain algorithm. Value: the secret.
    for (int part = 0; part < 2; ++part) {
        if (!reader.read_array_header('y')) {
            return fail(SecretErrorCode::Backend, "get");
        }
        std::vector<std::byte> bytes;
        while (!reader.array_done() && !reader.failed()) {
            bytes.push_back(static_cast<std::byte>(reader.read_byte()));
        }
        if (!reader.finish_array() || reader.failed()) {
            return fail(SecretErrorCode::Backend, "get");
        }
        if (part == 1) {
            return SecretBytes(std::move(bytes));
        }
    }
    return fail(SecretErrorCode::Backend, "get");
}

std::expected<void, SecretError> SecretServiceBackend::set(const SecretKey& key,
                                                           const SecretBytes& value) {
    auto session = open_session(config_, "set");
    if (!session) {
        return std::unexpected(session.error());
    }
    // A locked collection cannot take an item, so unlock it first; a collection that does not
    // exist is a keystore we cannot use, not a missing secret.
    if (auto opened = unlock(*session, {config_.collection}, "set"); !opened) {
        const auto code = opened.error().code == SecretErrorCode::NotFound
                              ? SecretErrorCode::Unavailable
                              : opened.error().code;
        return fail(code, "set");
    }
    BusCall c{kService, config_.collection, kCollectionIface, "CreateItem", "a{sv}(oayays)b", {}};
    c.body = [&](wire::MessageWriter& w) {
        w.begin_array('{');
        w.begin_struct();
        w.write_string("org.freedesktop.Secret.Item.Label");
        w.write_variant("s", [&](wire::MessageWriter& v) {
            v.write_string("tessera:" + key.service + "/" + key.account);
        });
        w.begin_struct();
        w.write_string("org.freedesktop.Secret.Item.Attributes");
        w.write_variant("a{ss}", [&](wire::MessageWriter& v) { write_search_attributes(v, key); });
        w.end_array();
        w.begin_struct();
        w.write_object_path(session->path);
        w.begin_array('y');
        w.end_array();
        w.begin_array('y');
        for (const std::byte b : value.bytes()) {
            w.write_byte(static_cast<std::uint8_t>(b));
        }
        w.end_array();
        w.write_string("text/plain");
        w.end_struct();
        w.write_bool(true); // replace: overwrite an item with the same attributes
    };
    const auto reply = session->call(c, "set");
    if (!reply) {
        return std::unexpected(reply.error());
    }
    auto reader = reply->reader();
    (void)reader.read_object_path();
    const std::string prompt(reader.read_object_path());
    if (reader.failed()) {
        return fail(SecretErrorCode::Backend, "set");
    }
    return run_prompt(*session, prompt, "set");
}

std::expected<void, SecretError> SecretServiceBackend::erase(const SecretKey& key) {
    auto session = open_session(config_, "erase");
    if (!session) {
        return std::unexpected(session.error());
    }
    const auto found = search(*session, key, "erase");
    if (!found) {
        return std::unexpected(found.error());
    }
    if (!found->locked.empty()) {
        if (auto opened = unlock(*session, found->locked, "erase"); !opened) {
            return std::unexpected(opened.error());
        }
    }
    std::vector<std::string> all = found->unlocked;
    all.insert(all.end(), found->locked.begin(), found->locked.end());
    for (const auto& item : all) {
        BusCall c{kService, item, kItemIface, "Delete", "", {}};
        const auto reply = session->call(c, "erase");
        if (!reply) {
            return std::unexpected(reply.error());
        }
        auto reader = reply->reader();
        const std::string prompt(reader.read_object_path());
        if (reader.failed()) {
            return fail(SecretErrorCode::Backend, "erase");
        }
        if (auto done = run_prompt(*session, prompt, "erase"); !done) {
            return done;
        }
    }
    return {};
}

} // namespace tessera::appfw
