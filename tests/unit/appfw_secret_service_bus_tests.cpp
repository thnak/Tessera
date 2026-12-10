// SPDX-License-Identifier: MIT
//
// ADR-078 evidence (issue #841), Linux only: the Secret Service back end over the real UNIX-socket
// transport and SASL EXTERNAL against a real `dbus-daemon` session bus. A bare session bus has no
// `org.freedesktop.secrets` owner, so this proves the "no service on the bus" path end to end:
// the probe is false and every operation reports `Unavailable` with nothing stored. Skips (exit 77)
// when there is no session bus address, so a lane without a bus is not a failure; the ctest entry
// wraps it in `dbus-run-session` where that tool exists.

#include "tessera/appfw/secret_store.hpp"
#include "tessera/appfw/secret_store_secretservice.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdlib>

int main() {
    using namespace tessera::appfw;
    const char* address = std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if (address == nullptr || *address == '\0') {
        tessera::testing::out() << "appfw_secret_service_bus: skipped, no session bus\n";
        return 77;
    }
    SecretServiceBackend backend; // default config: process environment, UNIX-socket transport
    const SecretKey key{"tessera-spike-841", "real-bus"};
    int failures = 0;
    auto check = [&](bool ok, const char* what) {
        if (!ok) {
            tessera::testing::err() << "appfw_secret_service_bus: " << what << "\n";
            ++failures;
        }
    };
    if (backend.available()) {
        // A real keyring owns the name here; the no-service path is not what this lane can show.
        tessera::testing::out()
            << "appfw_secret_service_bus: a Secret Service is present, skipped\n";
        return 77;
    }
    check(backend.get(key).error().code == SecretErrorCode::Unavailable, "get is Unavailable");
    check(backend.set(key, SecretBytes::from_text("v")).error().code ==
              SecretErrorCode::Unavailable,
          "set is Unavailable");
    check(backend.erase(key).error().code == SecretErrorCode::Unavailable, "erase is Unavailable");
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "appfw_secret_service_bus: ok\n";
    return 0;
}
