// SPDX-License-Identifier: MIT
//
// `--capture` runs behaviors (gap V-26): a generated page whose meters come from `useElementSize`
// and whose route comes from an `onScroll` offset through `strokeDashoffset` is captured as a
// window would show it. The same capture without `capture_behaviors` is the control: 0x0 sizes.
// Prints "skipped" without a Vulkan device.

#include "ScrollRoute.hpp"
#include "demo_vector_assets.hpp"
#include "tessera/app/capture_behaviors.hpp"
#include "tessera/app/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/scroll.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>

namespace {

int failures = 0;

void check(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "FAIL: " << message << "\n";
        ++failures;
    }
}

constexpr std::string_view kCss =
    ".scroll { width: 300px; height: 200px; background-color: #000000; }"
    ".page { flex-direction: column; align-items: flex-start; }"
    ".stage { width: 240px; height: 20px; margin-top: 60px; }"
    ".meter { height: 10px; background-color: #0000ff; }"
    ".last { height: 10px; background-color: #00ff00; }"
    ".tail { width: 10px; height: 600px; }";

// The widest run of one pure channel in any row: how long a bar of that colour is.
std::uint32_t longest_run(const tessera::app::CapturedFrame& frame, std::size_t channel) {
    std::uint32_t longest = 0;
    for (std::uint32_t y = 0; y < frame.height; ++y) {
        std::uint32_t run = 0;
        for (std::uint32_t x = 0; x < frame.width; ++x) {
            const std::size_t at = (static_cast<std::size_t>(y) * frame.width + x) * 4;
            const bool match = frame.rgba[at + channel] > 200 &&
                               frame.rgba[at + (channel + 1) % 3] < 60 &&
                               frame.rgba[at + (channel + 2) % 3] < 60;
            run = match ? run + 1 : 0;
            longest = run > longest ? run : longest;
        }
    }
    return longest;
}

std::optional<tessera::app::CapturedFrame> capture(bool behaviors, float scroll_y) {
    tessera::ui::Node root{900};
    tessera::ui::UpdateScheduler scheduler;
    demo::ScrollRoute page;
    page.build(root);
    page.attach_scheduler(scheduler);
    tessera::app::CaptureOptions options;
    options.width = 300;
    options.height = 200;
    options.font_path = TESSERA_TEST_FONT;
    options.scheduler = &scheduler;
    // The `<path>` is a generated vector asset, as in a window.
    const auto vectors = demo::gen::vector_assets::bundle();
    options.vector_assets = &vectors;
    if (behaviors) {
        tessera::app::capture_behaviors(options, page);
    }
    return tessera::app::capture_frame(root, kCss, options, [&] {
        if (scroll_y > 0.0f) {
            (void)tessera::ui::scroll_to(*root.children().front(), 0.0f, scroll_y);
        }
    });
}

bool near(std::uint32_t value, std::uint32_t expected) {
    return value + 2 >= expected && value <= expected + 2;
}

} // namespace

int main() {
    const auto top = capture(true, 0.0f);
    if (!top) {
        tessera::testing::out() << "skipped: no Vulkan device\n";
        return 0;
    }
    // Stage 240px, so the meters are 120, 60 and 30 and the last bar 15.
    check(near(longest_run(*top, 2), 120), "useElementSize reaches the captured frame");
    check(near(longest_run(*top, 1), 15), "a chain of measured sizes settles before the grab");
    check(longest_run(*top, 0) == 0, "at offset 0 the dash offset hides the route");

    const auto half = capture(true, 40.0f);
    check(half && near(longest_run(*half, 0), 100), "the scroll offset draws half the route");

    const auto bare = capture(false, 40.0f);
    check(bare && longest_run(*bare, 2) == 0 && longest_run(*bare, 1) == 0,
          "without behaviors the sizes stay 0x0");
    check(bare && near(longest_run(*bare, 0), 100), "onScroll needs no behavior binding");

    if (failures != 0) {
        tessera::testing::err() << failures << " check(s) failed\n";
        return 1;
    }
    tessera::testing::out() << "capture behaviors tests passed\n";
    return 0;
}
