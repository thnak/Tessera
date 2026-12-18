// SPDX-License-Identifier: MIT

#include "tessera/runtime/frame_wait.hpp"
#include "tessera/testing/err_stream.hpp"

#include <span>

namespace {

using tessera::hal::AppearancePreference;
using tessera::hal::Clipboard;
using tessera::hal::DisplayInfo;
using tessera::hal::EventSourceDesc;
using tessera::hal::LoopClient;
using tessera::hal::Platform;
using tessera::hal::PumpResult;
using tessera::hal::SourceId;
using tessera::hal::SystemEvent;
using tessera::hal::UnsupportedClipboard;
using tessera::hal::WakeHandle;
using tessera::runtime::FramePacer;
using tessera::runtime::FramePacerConfig;
using tessera::runtime::wait_for_next_frame;

// A scripted platform: records the pump budget and answers whether a source fired. It exists to pin
// the helper's decision logic without a window or an OS wait.
class FakePlatform final : public Platform {
public:
    explicit FakePlatform(bool event)
        : event_(event) {}

    [[nodiscard]] std::unique_ptr<tessera::hal::Window>
    create_window(const tessera::hal::WindowDesc&) override {
        return nullptr;
    }
    void set_client(LoopClient*) override {}
    void run() override {}
    [[nodiscard]] PumpResult pump(double timeout_seconds) override {
        ++pump_calls;
        last_timeout = timeout_seconds;
        PumpResult result;
        result.events_dispatched = event_ ? 1 : 0;
        return result;
    }
    [[nodiscard]] bool supports_infinite_wait() const noexcept override {
        return true;
    }
    void stop() noexcept override {}
    void wake() noexcept override {}
    [[nodiscard]] WakeHandle wake_handle() const noexcept override {
        return {};
    }
    SourceId add_source(const EventSourceDesc&) override {
        return tessera::hal::kInvalidSourceId;
    }
    void remove_source(SourceId) noexcept override {}
    [[nodiscard]] std::size_t displays(std::span<DisplayInfo>) const override {
        return 0;
    }
    [[nodiscard]] AppearancePreference appearance() const noexcept override {
        return {};
    }
    std::size_t poll_system_events(std::span<SystemEvent>) override {
        return 0;
    }
    bool inject_system_event(SystemEvent) override {
        return false;
    }
    [[nodiscard]] Clipboard& clipboard() noexcept override {
        return clipboard_;
    }

    int pump_calls = 0;
    double last_timeout = 0.0;

private:
    bool event_ = false;
    UnsupportedClipboard clipboard_;
};

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_wait: " << message << "\n";
    }
    return condition;
}

} // namespace

int main() {
    FramePacer ready_pacer(FramePacerConfig{0.0});
    ready_pacer.present(0.0);
    FakePlatform ready_platform(false);
    const auto immediate = wait_for_next_frame(ready_platform, ready_pacer);
    if (!expect(immediate.deadline && !immediate.event, "uncapped pacer is ready immediately") ||
        !expect(ready_platform.pump_calls == 0, "no wait when ready")) {
        return 1;
    }

    FramePacer event_pacer(FramePacerConfig{30.0});
    event_pacer.present(tessera::hal::steady_now_seconds());
    FakePlatform event_platform(true);
    const auto event = wait_for_next_frame(event_platform, event_pacer);
    if (!expect(event.event && !event.deadline, "platform event wins") ||
        !expect(event_platform.pump_calls == 1, "one bounded wait") ||
        !expect(event_platform.last_timeout > 0.0 && event_platform.last_timeout <= 0.05,
                "wait budget is bounded by the pacer")) {
        return 2;
    }

    FramePacer deadline_pacer(FramePacerConfig{200.0});
    deadline_pacer.present(tessera::hal::steady_now_seconds());
    FakePlatform deadline_platform(false);
    const auto deadline = wait_for_next_frame(deadline_platform, deadline_pacer);
    if (!expect(deadline.deadline && !deadline.event, "deadline without events") ||
        !expect(deadline_platform.pump_calls >= 1, "waited for the deadline") ||
        !expect(deadline_platform.last_timeout > 0.0, "positive bounded wait")) {
        return 3;
    }

    tessera::testing::out() << "frame_wait: ok\n";
    return 0;
}
