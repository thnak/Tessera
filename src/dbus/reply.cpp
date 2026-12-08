// SPDX-License-Identifier: MIT

#include "tessera/dbus/reply.hpp"

namespace tessera::dbus {

bool reply_sender_ok(std::string_view expected_owner, std::string_view actual_sender) noexcept {
    if (expected_owner.empty() || actual_sender.empty()) {
        return false;
    }
    // The daemon is trusted and both routes a service's answer (sender = the service's unique
    // name) and answers for a name it cannot route (sender = the daemon itself).
    return actual_sender == expected_owner || actual_sender == kBusDaemonName;
}

} // namespace tessera::dbus
