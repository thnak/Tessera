// SPDX-License-Identifier: MIT

// The process-level tray/status-item service slot (ADR-142 sections 1 and 6, landing 5).
//
// Declared here so `Platform::tray()` has a stable return type; this landing implements no tray
// feature, so every platform inherits the default slot and returns null until a real backend
// lands. A caller that sees null reports the unsupported path once instead of retrying.

#pragma once

namespace tessera::hal {

class TrayHost {
public:
    TrayHost() = default;
    virtual ~TrayHost() = default;
    TrayHost(const TrayHost&) = delete;
    TrayHost& operator=(const TrayHost&) = delete;
};

} // namespace tessera::hal
