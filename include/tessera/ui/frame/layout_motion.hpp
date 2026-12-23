// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/animation/easing.hpp"
#include "tessera/ui/animation/runtime.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstddef>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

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
// Size (bounded relayout), the `size` half of `size` and `all`: a node whose used width or height
// changed between two committed ("natural") layouts does not jump. The observer starts a short
// tween from the size on screen to the new one; each tick the host pins the node to the tweened
// size through `shape_style` and re-lays out, so the siblings reflow with it and text inside
// re-measures through the text measure cache. A real layout round while a tween runs is first taken
// with the pins suspended (`set_suspended`), so the observer always reads the natural size and an
// interruption retargets from the size on screen. The budget (`layoutAnimationMaxNodes`) counts
// the nodes of each animating node's parent subtree once per parent; past it the node snaps and
// TESSERA_ANIM_LAYOUT_BUDGET is reported. Position slides are not started for a node that sits in a
// resizing node or beside one, because the reflow already moves it.
//
// CSS animations and transitions of the layout properties (section 3.7 list) reach layout only on
// a node with `layout-animation: size | all` or an exiting presence node (`collect_css`,
// `shape_style`); elsewhere they are ignored and TESSERA_ANIM_LAYOUT_PROPERTY is reported once.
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

    // Receives a diagnostic code (never null) such as "TESSERA_ANIM_LAYOUT_BUDGET".
    using DiagnosticFn = void (*)(void* context, const char* code);

    LayoutMotion();

    // Re-reads whether the sheet declares `layout-animation` anywhere (a sheet swap or a rule
    // count change re-scans, like the dormancy bind).
    void bind(const style::CompiledStyleSheet& sheet);
    [[nodiscard]] bool enabled() const noexcept {
        return enabled_;
    }

    // True when animation samples can feed layout: `layout-animation`, or a `display` transition.
    [[nodiscard]] bool overlays() const noexcept {
        return enabled_ || discrete_;
    }

    // The next `observe` only records origins and cancels running moves: the layout change it
    // sees (window resize, DPI or fold change, a window shown again, the update of a view
    // transition) lands at once instead of sliding. One-shot.
    void snap_next() noexcept {
        snap_ = true;
    }
    // True while a one-shot snap is waiting for the next observation (even with no layout round).
    [[nodiscard]] bool snap_pending() const noexcept {
        return snap_;
    }
    // Low power entered: ends every running size tween where it is (the next layout is natural).
    // True when any tween was running.
    bool drop_size();
    // Ids of slides stopped by the last `observe` (a snap): the pipeline drops their paint samples.
    [[nodiscard]] const std::vector<NodeId>& stopped() const noexcept {
        return stopped_;
    }

    void set_diagnostic_sink(void* context, DiagnosticFn fn) noexcept {
        diagnostic_context_ = context;
        diagnostic_ = fn;
    }
    // `layoutAnimationMaxNodes`: laid-out nodes per tick; 0 turns size animation off.
    void set_size_budget(std::uint32_t nodes) noexcept {
        budget_ = nodes;
    }

    // True while a size tween runs: the host must lay out every tick until it ends.
    [[nodiscard]] bool size_active() const noexcept {
        return size_active_ != 0;
    }
    // True when something feeds layout besides the sheet (a tween or a CSS layout overlay).
    [[nodiscard]] bool shaping() const noexcept {
        return size_active_ != 0 || !css_.empty() || !released_.empty();
    }
    // While suspended `shape_style` changes nothing: the layout round is the natural one.
    void set_suspended(bool on) noexcept {
        suspended_ = on;
    }

    // Applies the running tween's pinned size and the CSS layout overlay to the layout input style
    // of `node` (called while the input is built). `style` is the node's computed style.
    void shape_style(const Node& node, style::ComputedStyle& style);

    // True when the layout input of `id` is, or this frame just stopped being, shaped by a pin or a
    // CSS overlay: a retained input of such a node must be rebuilt even if it only moved.
    [[nodiscard]] bool shapes(NodeId id) const;

    // Steps the running size tweens by `dt`. Appends (never clears) the ids of the nodes whose
    // pinned size changed or ended, so the caller can mark them layout dirty. A tween that started
    // in this frame's observe shows its first size without consuming time.
    void advance(double dt, std::vector<NodeId>& ids);
    // Appends the ids of every node a pin or CSS overlay is applied to now.
    void shaped_ids(std::vector<NodeId>& ids) const;

    // Records the layout-property declarations of this tick's animation samples. Appends the ids
    // of nodes whose overlay ended since the last tick (they need one more natural layout).
    void collect_css(const std::vector<animation::AnimationSample>& samples,
                     std::vector<NodeId>& ended);

    struct Result {
        std::size_t tracked = 0;
        std::size_t started = 0;
        std::size_t size_started = 0;
    };

    // Walks the tree after the frame's final natural layout round. `animate` false (reduced motion,
    // battery saver) behaves like `snap_next` for this call; `size_animate` false (low power)
    // only drops the size half.
    Result observe(Node& root, paint::StyleProvider& styles, animation::AnimationRuntime& runtime,
                   bool animate, bool size_animate = true);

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
        // Size half: the last natural size and the running tween.
        bool has_size = false;
        bool tweening = false;
        bool fresh = false;
        float w = 0.0f;
        float h = 0.0f;
        float from_w = 0.0f;
        float from_h = 0.0f;
        float to_w = 0.0f;
        float to_h = 0.0f;
        float cur_w = 0.0f;
        float cur_h = 0.0f;
        double elapsed = 0.0;
        NodeId parent = 0;
    };

    // One animating parent subtree's share of the budget.
    struct Charge {
        NodeId parent = 0;
        std::uint32_t cost = 0;
        std::uint32_t users = 0;
    };

    struct Walk;

    void report(const char* code) const {
        if (diagnostic_ != nullptr) {
            diagnostic_(diagnostic_context_, code);
        }
    }
    bool begin_tween(Entry& entry, const Node& node, float from_w, float from_h);
    void end_tween(Entry& entry);
    void apply_tween(Entry& entry);
    bool animation_owns_size(const animation::AnimationRuntime& runtime, NodeId id) const;

    const style::CompiledStyleSheet* bound_ = nullptr;
    std::size_t bound_rules_ = 0;
    bool enabled_ = false;
    bool snap_ = false;
    bool discrete_ = false;     // the sheet says `allow-discrete` somewhere
    bool size_enabled_ = false; // the sheet gives some node `size` or `all`
    bool suspended_ = false;
    std::uint32_t budget_ = 64;
    std::size_t size_active_ = 0;
    DiagnosticFn diagnostic_ = nullptr;
    void* diagnostic_context_ = nullptr;
    std::vector<Charge> charges_;
    std::vector<NodeId> stopped_;
    std::vector<NodeId> released_; // pins and overlays that ended this frame
    std::unordered_map<NodeId, std::vector<style::Declaration>> css_;
    std::unordered_map<NodeId, std::vector<style::Declaration>> css_previous_;
    std::unordered_set<NodeId> ignored_reported_;
    std::uint64_t generation_ = 0;
    animation::Easing easing_;
    std::unordered_map<NodeId, Entry> entries_;
};

} // namespace tessera::ui::frame
