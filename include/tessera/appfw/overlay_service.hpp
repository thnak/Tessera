// SPDX-License-Identifier: MIT
//
// `OverlayService`: the window's OverlayHost as a service (ADR-081,
// docs/design/overlay-lowering.md).
//
// A component that writes an `<Overlay>` element needs the host its content is mounted into. The
// lowering adds this interface to the component's services (as the router shim adds RouterService),
// so the generated base resolves the host once at mount and keeps only the pointer. The app wires
// `HostOverlayService` over `AppHost::overlays()`; a test wires it over a host of its own.
#pragma once

#include "tessera/appfw/service_id.hpp"
#include "tessera/ui/overlay/overlay.hpp"
// Generated code builds an OverlayBinding over the host this service hands out, so the one include
// that names the service names the whole overlay surface.
#include "tessera/ui/overlay/overlay_binding.hpp"

namespace tessera::appfw {

class OverlayService {
public:
    static constexpr ServiceId kServiceId = service_id("tessera.overlay");

    virtual ~OverlayService() = default;

    // The host the overlays of this window open on. Valid for the life of the service.
    [[nodiscard]] virtual ui::OverlayHost& host() noexcept = 0;
};

// The default implementation: a borrowed host, which must outlive the service.
class HostOverlayService final : public OverlayService {
public:
    explicit HostOverlayService(ui::OverlayHost& host) noexcept
        : host_(host) {}

    [[nodiscard]] ui::OverlayHost& host() noexcept override {
        return host_;
    }

private:
    ui::OverlayHost& host_;
};

} // namespace tessera::appfw
