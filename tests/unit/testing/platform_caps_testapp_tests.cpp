// SPDX-License-Identifier: MIT
//
// The TestApp seam of the capability registry (ADR-119): `TestAppWithCaps` installs fake
// capabilities for the app's lifetime, restores the real ones afterwards, and a service that
// declares requirements is refused when the fake machine does not meet them.

#include "tessera/appfw/service.hpp"
#include "tessera/appfw/service_runner.hpp"
#include "tessera/platform/capability_requirement.hpp"
#include "tessera/platform/platform_caps.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/testing/expect.hpp"
#include "tessera/testing/test_app_caps.hpp"

#include <cstdint>

namespace {

namespace appfw = tessera::appfw;
namespace platform = tessera::platform;
namespace testing = tessera::testing;

class CameraService final : public appfw::Service {
public:
    static constexpr appfw::ServiceId kServiceId = appfw::service_id("test.camera");

    tessera::runtime::Task<appfw::ServiceStatus> start(appfw::StartContext& /*ctx*/) override {
        co_return appfw::ServiceStatus::Ok;
    }
    tessera::runtime::Task<void> stop(appfw::StopContext& /*ctx*/) override {
        co_return;
    }
};

platform::CapabilityRequirement needs_camera() {
    platform::CapabilityRequirement need;
    need.camera = true;
    need.min_memory = platform::MemoryClass::mid;
    return need;
}

} // namespace

int main() {
    const platform::PlatformCaps real = platform::platform_caps();
    {
        platform::PlatformCaps phone = testing::fake_desktop_caps();
        phone.memory = platform::MemoryClass::low;
        phone.camera = platform::Availability::present;
        testing::TestAppWithCaps app(phone);
        testing::expect(platform::platform_caps().memory == platform::MemoryClass::low,
                        "the app sees the fake caps while it lives");

        CameraService camera;
        const auto refused = app.provide_requiring<CameraService>(camera, needs_camera());
        testing::expect(!refused.has_value() &&
                            refused.error().code == appfw::ServiceErrorCode::CapabilityUnmet,
                        "a low-memory phone refuses a service that needs mid memory");
        // The refusal left nothing behind: the same id registers without the requirement.
        testing::expect(app.provide<CameraService>(camera).has_value(),
                        "the refused service left no registration behind");
    }
    testing::expect(platform::platform_caps().memory == real.memory,
                    "the real caps are back after the app is gone");
    {
        testing::TestAppWithCaps app(testing::fake_desktop_caps());
        CameraService camera;
        testing::expect(app.provide_requiring<CameraService>(camera, needs_camera()).has_value(),
                        "a desktop with a camera and memory accepts the service");
        testing::expect(app.prepare().has_value(), "the runner prepares with the service");
    }
    {
        // A fake without a camera: only an absent flag fails, an unknown one does not.
        platform::PlatformCaps no_camera = testing::fake_desktop_caps();
        no_camera.camera = platform::Availability::absent;
        testing::TestAppWithCaps app(no_camera);
        CameraService camera;
        testing::expect(!app.provide_requiring<CameraService>(camera, needs_camera()).has_value(),
                        "an absent camera fails the requirement");
        no_camera.camera = platform::Availability::unknown;
        const testing::ScopedPlatformCaps unknown(no_camera);
        testing::expect(app.provide_requiring<CameraService>(camera, needs_camera()).has_value(),
                        "an unknown camera flag passes");
    }
    {
        // The runner itself enforces a registration's declared capabilities.
        platform::PlatformCaps phone = testing::fake_desktop_caps();
        phone.memory = platform::MemoryClass::low;
        const testing::ScopedPlatformCaps scope(phone);
        tessera::runtime::ManualClock clock;
        tessera::runtime::CompletionQueue queue(8);
        appfw::ServiceRunner runner(clock, queue, nullptr);
        CameraService camera;
        appfw::ServiceRegistration registration;
        registration.id = CameraService::kServiceId;
        registration.capabilities = needs_camera();
        const auto refused = runner.add(registration, camera);
        testing::expect(!refused.has_value() &&
                            refused.error().code == appfw::ServiceErrorCode::CapabilityUnmet,
                        "ServiceRunner::add refuses an unmet declaration");
    }
    if (testing::g_failures == 0) {
        tessera::testing::out() << "platform_caps_testapp: ok\n";
    }
    return testing::g_failures == 0 ? 0 : 1;
}
