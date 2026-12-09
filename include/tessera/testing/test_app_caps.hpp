// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/platform/capability_requirement.hpp"
#include "tessera/testing/fake_platform_caps.hpp"
#include "tessera/testing/test_app.hpp"

#include <concepts>
#include <expected>

namespace tessera::testing {

// A `TestApp` that runs on a fake machine (ADR-119): the capabilities are installed before the app
// is constructed and removed after it is gone, so the host and every service see them for the whole
// life of the test. The caps are a base class listed first (the base-from-member idiom), which is
// what fixes the order without touching `TestApp`'s own members.
//
// `provide_requiring` registers a service that declares requirements (what
// `ServiceRegistration::capabilities` carries for a hand-built runner): an unmet one comes back as
// `ServiceErrorCode::CapabilityUnmet` and registers nothing. Process-wide: two of these alive at
// once must use the same caps.
class TestAppWithCaps : private ScopedPlatformCaps, public TestApp {
public:
    // Two constructors rather than a default argument, for the reason `TestApp` gives.
    explicit TestAppWithCaps(const platform::PlatformCaps& caps)
        : ScopedPlatformCaps(caps),
          TestApp() {}
    TestAppWithCaps(const platform::PlatformCaps& caps, Config config)
        : ScopedPlatformCaps(caps),
          TestApp(std::move(config)) {}

    template<appfw::ProvidedService T, std::derived_from<T> Impl>
    std::expected<void, appfw::ServiceError>
    provide_requiring(Impl& implementation, const platform::CapabilityRequirement& need,
                      bool required = false) {
        if (!platform::satisfies(platform::platform_caps(), need)) {
            return std::unexpected(
                appfw::ServiceError{appfw::ServiceErrorCode::CapabilityUnmet, T::kServiceId, {}});
        }
        return this->template provide<T>(implementation, required);
    }
};

} // namespace tessera::testing
