// SPDX-License-Identifier: MIT
//
// Linux Secret Service back end for the secret store (ADR-078, issue #841). It speaks the
// freedesktop Secret Service API (`org.freedesktop.secrets`) over the in-tree `tessera::dbus`
// client: no libsecret, no glib (ADR-012). The code is platform neutral (it names only the
// transport seam), so its protocol is tested everywhere against a scripted service; only the
// default transport, the UNIX socket, is Linux.
//
// The transfer algorithm is `plain`: the session bus is a per-user, UID-checked UNIX socket, which
// is the same trust the keyring daemon extends to every client of that user (ADR-078 threat model:
// same-user malware is out of scope). The DH algorithm adds nothing against that attacker and
// needs big-number code we do not want to own. Items carry the attributes `service` and
// `account`, in the default collection, with `replace` on write.
//
// A locked collection or item is unlocked through the service's prompt; the call then waits for the
// user until the prompt deadline. A dismissed prompt is `AccessDenied`. No bus or no service on it
// is `Unavailable`, never a fallback. Blocking: call only through `SecretStore`.
//
// Both waits are bounded by a count of empty reads *and* a wall-clock deadline (issue #1485): a
// peer that always has a complete message to hand back never reports WouldBlock, so a poll count
// alone cannot end the wait. Deadlines read the injected `Clock` (the HAL steady clock by default),
// never the wall clock directly, so tests stay deterministic with `ManualClock`.

#pragma once

#include "tessera/appfw/secret_store.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/runtime/clock.hpp"

#include <functional>
#include <memory>
#include <string>

namespace tessera::appfw {

struct SecretServiceConfig {
    // Makes one transport per operation. Empty: the UNIX-socket transport (null off Linux, which
    // reports `Unavailable`).
    std::function<std::unique_ptr<dbus::Transport>()> transport_factory;
    // Where the session bus lives. Both fields empty: read the process environment.
    dbus::SessionEnvironment environment;
    int read_timeout_ms = 50;
    int call_polls = 100;    // empty reads tolerated while waiting for a reply (about 5 s)
    int call_seconds = 5;    // wall-clock bound on one call; a peer with constant data still ends
    int prompt_polls = 2400; // while the user answers an unlock prompt (about 2 minutes)
    int prompt_seconds = 120;
    std::string collection = "/org/freedesktop/secrets/aliases/default";
    // The deadline clock for every wait. Null: the HAL steady clock.
    const runtime::Clock* clock = nullptr;
};

class SecretServiceBackend final : public SecretBackend {
public:
    explicit SecretServiceBackend(SecretServiceConfig config = {})
        : config_(std::move(config)) {}

    [[nodiscard]] std::string_view name() const noexcept override {
        return "freedesktop-secret-service";
    }
    // Probes the bus for the service name; never prompts, never creates a session.
    [[nodiscard]] bool available() noexcept override;
    [[nodiscard]] std::expected<SecretBytes, SecretError> get(const SecretKey& key) override;
    [[nodiscard]] std::expected<void, SecretError> set(const SecretKey& key,
                                                       const SecretBytes& value) override;
    [[nodiscard]] std::expected<void, SecretError> erase(const SecretKey& key) override;

private:
    SecretServiceConfig config_;
};

} // namespace tessera::appfw
