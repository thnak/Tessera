// SPDX-License-Identifier: MIT
//
// ADR-083 decision point 5 on its own: every frame's damage reaches every swapchain image, an image
// written by a frame misses nothing, an image is full (copied whole) from the start of a
// generation, after a frame that changed the whole target and when its list overflows.

#include "tessera/testing/err_stream.hpp"
#include "composite_damage.hpp"

#include <cstdint>
#include <span>

namespace {

using tessera::app::detail::CompositeDamage;
using tessera::rendering::rhi::Scissor;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "app_composite_damage: " << message << "\n";
    }
    return condition;
}

bool same(std::span<const Scissor> regions, std::span<const Scissor> expected) {
    if (regions.size() != expected.size()) {
        return false;
    }
    for (std::size_t i = 0; i < regions.size(); ++i) {
        const Scissor& a = regions[i];
        const Scissor& b = expected[i];
        if (a.x != b.x || a.y != b.y || a.width != b.width || a.height != b.height) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    bool ok = true;
    CompositeDamage damage;
    damage.reset(3);
    ok = expect(damage.full(0) && damage.full(1) && damage.full(2) && !damage.written(0),
                "a new generation starts with every image full and unwritten") &&
         ok;

    // Frames 1-3 each write one image after a full change: the images become tracked in turn.
    for (std::uint32_t image = 0; image < 3; ++image) {
        damage.add_full();
        damage.mark_written(image);
    }
    ok = expect(!damage.full(2) && damage.missing(2).empty() && damage.written(2),
                "the image written last misses nothing") &&
         ok;
    ok = expect(damage.full(0) && damage.full(1),
                "images written before the last full change are still full") &&
         ok;

    // Two partial frames, written into images 0 and 1 (full, so copied whole) after a
    // caret-sized change each: image 2 misses both, image 0 misses the second one only.
    const Scissor caret{10, 10, 2, 16};
    const Scissor clock{200, 4, 40, 12};
    damage.add(std::span(&caret, 1));
    damage.mark_written(0);
    damage.add(std::span(&clock, 1));
    damage.mark_written(1);
    const Scissor both[] = {caret, clock};
    ok = expect(same(damage.missing(2), both), "an image misses every frame since its write") && ok;
    ok = expect(same(damage.missing(0), std::span(&clock, 1)),
                "an image misses only the frames after its own write") &&
         ok;

    // A region inside one already listed is not added again.
    const Scissor inside{11, 12, 1, 4};
    damage.add(std::span(&inside, 1));
    ok = expect(same(damage.missing(2), both), "a covered region is not listed twice") && ok;

    // Overflow: more distinct regions than an image can list makes it full.
    damage.mark_written(2);
    for (std::uint32_t i = 0; i <= CompositeDamage::kMaxRegions; ++i) {
        const Scissor region{static_cast<std::int32_t>(i * 8U), 100, 4, 4};
        damage.add(std::span(&region, 1));
    }
    ok = expect(damage.full(2), "an image whose list overflows is copied whole") && ok;

    // A frame painted directly writes its image and makes every other image full.
    damage.mark_written(0);
    damage.mark_written(1);
    damage.add_full();
    damage.mark_written(1);
    ok = expect(damage.full(0) && !damage.full(1),
                "a direct frame leaves only its own image tracked") &&
         ok;

    // Out-of-range indices are safe and report full.
    ok = expect(damage.full(7) && !damage.written(7) && damage.missing(7).empty(),
                "an index outside the generation is full and unwritten") &&
         ok;

    damage.reset(2);
    ok = expect(damage.full(1) && !damage.written(1), "a reset forgets every image") && ok;

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "app_composite_damage: ok\n";
    return 0;
}
