// SPDX-License-Identifier: MIT
//
// Issue #1721 slice 3: CSS `animation-timeline: view()` flowing through the frame pipeline —
// per-subject cover progress against the nearest scrollable ancestor (nested scroller wins),
// the viewport fallback with no scrollable ancestor, restyle rebind view<->scroll<->none,
// settled-no-wake/held discipline, node removal mid-scrub (stop-before-prune, no dangling),
// parked-subject freeze, and a 0-allocation retained tick over a scroll storm. Deterministic:
// scripted offsets and geometry only, no wall clock.

#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete" // replaced operator new/delete pair below
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/animation/scroll_timeline.hpp"
#include "tessera/ui/animation/view_timeline.hpp"
#include "tessera/ui/frame_pipeline.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <map>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace view_css_support {

using tessera::rendering::DamageAccumulator;
using tessera::rendering::DamageConfig;
using tessera::rendering::rhi::Extent2D;
using tessera::runtime::ManualClock;
using tessera::runtime::RuntimeLoop;
using tessera::ui::Dirty;
using tessera::ui::DirtyPass;
using tessera::ui::has_flag;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::animation::AnimationRuntime;
using tessera::ui::animation::ScrollAxis;
using tessera::ui::animation::ViewPhase;
using tessera::ui::frame::FramePipeline;
using tessera::ui::frame::FrameTick;
using tessera::ui::layout::DamageTracker;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;
using tessera::ui::style::Declaration;
using tessera::ui::style::KeyframeBlock;
using tessera::ui::style::KeyframeStep;

inline std::size_t g_allocation_count = 0;

inline std::size_t& allocation_count() {
    return g_allocation_count;
}

inline bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "view_css: " << message << "\n";
    }
    return condition;
}

inline bool near(double lhs, double rhs, double tolerance = 0.001) {
    return std::abs(lhs - rhs) <= tolerance;
}

inline KeyframeBlock rise_block() {
    KeyframeBlock block;
    block.name = "scrub";
    block.steps.push_back(KeyframeStep{0.0, {Declaration{"opacity", "0", false, 0}}});
    block.steps.push_back(KeyframeStep{100.0, {Declaration{"opacity", "1", false, 0}}});
    return block;
}

inline ComputedStyle styled(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle style;
    for (const auto& [property, value] : values) {
        style.set(property, value);
    }
    return style;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

inline void clear_tree(Node& node) {
    node.clear_dirty(Dirty::All);
    for (const auto& child : node.children()) {
        clear_tree(*child);
    }
}

inline double sampled(const FrameTick& tick, std::uint64_t target, const char* property) {
    if (tick.animation == nullptr) {
        return -1.0;
    }
    for (const auto& sample : tick.animation->samples) {
        if (sample.target != target) {
            continue;
        }
        for (const auto& declaration : sample.declarations) {
            if (declaration.property == property) {
                return std::stod(declaration.value);
            }
        }
    }
    return -1.0;
}

inline bool held_sample(const FrameTick& tick, std::uint64_t target) {
    if (tick.animation == nullptr) {
        return false;
    }
    for (const auto& sample : tick.animation->samples) {
        if (sample.target == target) {
            return sample.held;
        }
    }
    return false;
}

inline ComputedStyle view_style(const char* timeline) {
    return styled({{"animation-name", "scrub"},
                   {"animation-duration", "1s"},
                   {"animation-timing-function", "linear"},
                   {"animation-fill-mode", "both"},
                   {"animation-timeline", timeline}});
}

// The gallery-shaped fixture from the brief's acceptance: a hero scrubbed by view progress.
// Root scroller 200x100 viewport (content 600 tall); hero 50 tall at content y=200.
// Cover travel = 100+50 = 150; at offset 0 the hero start (200) is past the scrollport end
// (100) -> progress 0. Offset 125: scrollport [125,225], hero [200,250]: travelled 25/150.
// Offset 250: scrollport [250,350] wait hero end 250 == scrollport start -> progress 1.
// (250+100-200)/150 = 1. Scrub back to 200 -> (300-200)/150 = 2/3.

} // namespace view_css_support
