// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>

namespace tessera::ui::frame {

// Position (FLIP) layout animation, element-transitions-v1.md section 3.7 and ADR-139 decision 1.
//
// A node whose computed `layout-animation` is `position` or `all` and whose origin moved in its
// parent's coordinates between two committed layouts does not jump: the animation runtime plays a
// paint-only `translate` from the old offset to zero (ease-out). The layout itself is already
// final, so hit testing and input use the new position, and nothing here ever marks layout dirty.
// Children are painted under their parent's matrix, so they move with it without an entry of
// their own. A move that interrupts a running one starts from the offset currently on screen.
//
// `size` and `all`'s size half are parsed and stored by the property but not acted on here.
//
// The observer keeps one record per tracked node (the last committed origin and the running
// animation), pruned by a per-walk stamp; a frame without layout work never calls it, and a sheet
// that does not declare the property makes `observe` a single boolean test.
class LayoutMotion {
public:
    // The "normal" motion duration of the spec until a motion-token table exists.
    static constexpr double kDurationSeconds = 0.2;
    // A move of at most this many logical px on both axes is layout noise, not motion.
    static constexpr float kThresholdPx = 0.5f;

    LayoutMotion();

    // Re-reads whether the sheet declares `layout-animation` anywhere (a sheet swap or a rule
    // count change re-scans, like the dormancy bind).
    void bind(const style::CompiledStyleSheet& sheet);
    [[nodiscard]] bool enabled() const noexcept {
        return enabled_;
    }

    // The next `observe` only records origins and cancels running moves: the layout change it
    // sees (window resize, DPI or fold change, a window shown again, the update of a view
    // transition) lands at once instead of sliding. One-shot.
    void snap_next() noexcept {
        snap_ = true;
    }

    struct Result {
        std::size_t tracked = 0;
        std::size_t started = 0;
    };

    // Walks the tree after the frame's final layout round. `animate` false (reduced motion,
    // battery saver) behaves like `snap_next` for this call.
    Result observe(Node& root, paint::StyleProvider& styles, animation::AnimationRuntime& runtime,
                   bool animate);

    [[nodiscard]] std::size_t tracked() const noexcept {
        return entries_.size();
    }

private:
    struct Entry {
        float x = 0.0f;
        float y = 0.0f;
        std::uint64_t stamp = 0;
        animation::AnimationId animation = 0;
        float from_x = 0.0f; // the offset the running move started from
        float from_y = 0.0f;
    };

    struct Walk;

    const style::CompiledStyleSheet* bound_ = nullptr;
    std::size_t bound_rules_ = 0;
    bool enabled_ = false;
    bool snap_ = false;
    std::uint64_t generation_ = 0;
    animation::Easing easing_;
    std::unordered_map<NodeId, Entry> entries_;
};

} // namespace tessera::ui::frame
