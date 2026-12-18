// SPDX-License-Identifier: MIT

// The process-level notification service slot (ADR-142 sections 1 and 6, landing 5).
//
// Declared here so `Platform::notifications()` has a stable return type; notifications remain an
// `appfw` service over a backend in this landing, so the slot defaults to null where no platform
// implementation exists. A caller that sees null reports the unsupported path once.

#pragma once

namespace tessera::hal {

class NotificationHost {
public:
    NotificationHost() = default;
    virtual ~NotificationHost() = default;
    NotificationHost(const NotificationHost&) = delete;
    NotificationHost& operator=(const NotificationHost&) = delete;
};

} // namespace tessera::hal
