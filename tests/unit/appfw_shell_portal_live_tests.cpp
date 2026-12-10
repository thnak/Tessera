// SPDX-License-Identifier: MIT
//
// The portal `OpenURI` launcher (issue #1160) against a REAL session bus, not the loopback one.
// The loopback suite proves the bytes; this proves the first contact with a live `dbus-daemon`:
// SASL EXTERNAL, `Hello`, and the broker's own reply to a call whose destination may not exist.
//
// Environment decides what is checked, so the same binary is a CI-safe skip, a broker check and a
// full portal check:
//   * no `DBUS_SESSION_BUS_ADDRESS`: skip (exit 0), the lanes without a bus stay green;
//   * a bus with no `org.freedesktop.portal.Desktop` (`dbus-run-session` on a headless box): the
//     broker answers `ServiceUnknown`, so the launcher must return false, and promptly;
//   * a real portal (a desktop session, or a Flatpak without `xdg-open`): set
//     `TESSERA_LIVE_PORTAL_EXPECT=accept` and the launcher must return true. The portal may show a
//     chooser; set the variable only where that is acceptable.
// `TESSERA_LIVE_PORTAL_EXPECT=refuse` pins the headless case when the caller knows no portal runs.

#include "portal_open_uri.hpp"
#include "tessera/testing/err_stream.hpp"

#include <chrono>
#include <cstdlib>
#include <string>

int main() {
    const char* bus = std::getenv("DBUS_SESSION_BUS_ADDRESS");
    if (bus == nullptr || *bus == '\0') {
        tessera::testing::out() << "appfw_shell_portal_live: skipped (no session bus)\n";
        return 0;
    }
    const char* expect_env = std::getenv("TESSERA_LIVE_PORTAL_EXPECT");
    const std::string expect = expect_env == nullptr ? "" : expect_env;

    constexpr int kTimeoutMs = 3000;
    const auto begin = std::chrono::steady_clock::now();
    const bool accepted =
        tessera::appfw::portal_open_uri_session("https://example.invalid/tessera-live", kTimeoutMs);
    const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                std::chrono::steady_clock::now() - begin)
                                .count();
    tessera::testing::out() << "appfw_shell_portal_live: accepted=" << accepted << " in "
                            << elapsed_ms << " ms\n";

    int failures = 0;
    // A refusal is a bus error reply, not silence: only the deadline would take the full timeout.
    if (!accepted && elapsed_ms >= kTimeoutMs) {
        tessera::testing::err()
            << "appfw_shell_portal_live: the bus answered nothing before the deadline\n";
        ++failures;
    }
    if (expect == "accept" && !accepted) {
        tessera::testing::err() << "appfw_shell_portal_live: expected the portal to accept\n";
        ++failures;
    }
    if (expect == "refuse" && accepted) {
        tessera::testing::err() << "appfw_shell_portal_live: expected a refusal\n";
        ++failures;
    }
    return failures == 0 ? 0 : 1;
}
