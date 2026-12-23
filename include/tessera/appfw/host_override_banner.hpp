// SPDX-License-Identifier: MIT
//
// The dev banner of the host override (issue #1899): a persistent toast-layer entry naming every
// override that has matched in this session, so a test server's answer is never taken for
// production's. It exists only with `TESSERA_BUILD_HOST_OVERRIDE=ON`. UI thread only.

#pragma once

#include "tessera/appfw/host_override.hpp"
#include "tessera/ui/overlay/overlay.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// One line per override; no token or header value ever appears.
[[nodiscard]] std::vector<std::string>
host_override_lines(const std::vector<ActiveOverride>& active);

class HostOverrideBanner {
public:
    static constexpr std::string_view kElementId = "tessera-host-override";

    // Both are borrowed and must outlive the banner.
    HostOverrideBanner(ui::OverlayHost& overlays, HostOverrideService& service);
    ~HostOverrideBanner();

    HostOverrideBanner(const HostOverrideBanner&) = delete;
    HostOverrideBanner& operator=(const HostOverrideBanner&) = delete;

    // The entry's handle; empty until the first match.
    [[nodiscard]] ui::OverlayHandle handle() const noexcept {
        return handle_;
    }

private:
    void show();

    ui::OverlayHost* overlays_;
    HostOverrideService* service_;
    ui::OverlayHandle handle_;
    Observable<std::uint64_t>::Subscription subscription_;
};

} // namespace tessera::appfw
