// SPDX-License-Identifier: MIT
//
// The service interface contributed by the acme.conformance add-on (ADR-050, ADR-082 slice 7):
// `ui/services.json` declares it and the generated app base checks `kServiceId` at compile time.

#pragma once

#include "tessera/appfw/service_id.hpp"

#include <cstdint>

namespace acme {

class ConformanceService {
public:
    static constexpr tessera::appfw::ServiceId kServiceId =
        tessera::appfw::service_id("acme.conformance");
    virtual ~ConformanceService() = default;
    virtual void pulse() = 0;
    [[nodiscard]] virtual std::uint64_t pulses() const = 0;
};

// The add-on's own native implementation, defined in native/conformance.cpp.
class ConformanceServiceImpl final : public ConformanceService {
public:
    void pulse() override;
    [[nodiscard]] std::uint64_t pulses() const override;

private:
    std::uint64_t pulses_ = 0;
};

} // namespace acme
