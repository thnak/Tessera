// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <span>
#include <unordered_map>
#include <vector>

namespace tessera::ui::frame {

// Dormant subtrees (ADR-087, level 1): `content-visibility` decides which nodes park their
// children (`Node::park`), so the style, layout, paint, hit-test and accessibility passes visit
// the node and not what is below it.
//
// `hidden` parks always. `auto` parks while the node's box is outside its scrollport (the nearest
// scrolling ancestor, or the viewport) expanded by one scrollport on each side, and wakes when it
// comes back; the box is the one the last layout produced, so a wake is decided after layout and
// the woken children are styled and laid out by the next round of the frame's loop.
//
// A parked node is laid out as an empty box of the size it had when it was parked (its measured
// height, applied as a border-box `height`), so the content after it does not move. A parked node
// that was never measured (born parked, see `park_unplaced`) takes, in order, the height of
// `contain-intrinsic-size`, a fixed `height` of its own, the height of the last row measured with
// the same style, and the 32 px estimate of virtualization-v1 (`hidden` takes zero instead: size
// containment). When a wake changes a row's size, `anchor_woken` keeps what the user looks at in
// place.
class Dormancy {
public:
    struct Result {
        std::uint32_t parked = 0;
        std::uint32_t woken = 0;
        [[nodiscard]] bool changed() const noexcept {
            return parked + woken != 0;
        }
    };

    // Whether `sheet` declares `content-visibility` anywhere. Checked once per sheet and rule
    // count: a stylesheet without it costs the frame nothing.
    void bind(const style::CompiledStyleSheet& sheet);
    [[nodiscard]] bool enabled() const noexcept {
        return enabled_;
    }

    // Applies `content-visibility` to the live tree below `root` against its current layout.
    // `viewport` is the window's rect, the scrollport of a node with no scrolling ancestor.
    // `restyled` says what the restyle that ran just before this pass touched; `known = false` (the
    // default) means nothing is known and every node is visited. With it a wide parent (a table
    // body) is walked through its vertical index instead of row by row, see `Walk::visit_wide`.
    struct RestyleScope {
        bool known = false;
        std::span<const Node* const> roots;
        std::span<const Node* const> nodes;
    };
    Result update(Node& root, paint::StyleProvider& styles, const rhi::Rect& viewport);
    Result update(Node& root, paint::StyleProvider& styles, const rhi::Rect& viewport,
                  RestyleScope restyled);

    // The same decision for a frame in which no box moved and no scrollport scrolled, and only the
    // style of some nodes changed: `subtrees` were restyled whole, `nodes` one by one. Nothing
    // else can have crossed a scrollport or changed its mode, so only these are visited, each with
    // the origin and clip its ancestors give (a node under a parked ancestor is skipped, as the
    // full walk would not reach it). A hover restyles a handful of nodes; the full walk visited
    // every node of the scene. The pass counter does not move, so the expiry of `entries_` (counted
    // in full passes) is unaffected. The caller must have run a full `update` since the scene last
    // changed shape or scrolled; the host's dirt flags and scroll epoch give it that.
    Result update_scoped(Node& root, paint::StyleProvider& styles, const rhi::Rect& viewport,
                         std::span<const Node* const> subtrees, std::span<const Node* const> nodes);

    // Before a restyle: parks the `content-visibility` nodes that were never laid out (a node a
    // list just built), so their children are not styled, laid out and then parked. The node is
    // assumed to be outside the scrollport; `update` wakes it after layout if it is not. Only
    // subtrees with style dirt are visited. Returns how many nodes were parked.
    std::size_t park_unplaced(Node& root, paint::StyleProvider& styles);

    // Rewrites `style` (the style of the parked `node`) so layout gives it the size it keeps while
    // parked. Equal sizes over equal styles share one rewritten style, so the layout's per-style
    // template still applies to them.
    void shape_style(const Node& node, style::ComputedStyle& style);

    // Scroll anchoring for the wakes of the last `update` (ADR-087 Amendment 2): a row that woke
    // above the scrollport of its scroller and came out a different height than its placeholder
    // moves everything after it, so the scroller's offset moves by the same amount and the content
    // in view stays where it was. Call it after the layout that followed the wake. A row that woke
    // inside or below the viewport changes nothing here (it only shifts what is after it). Also
    // records the measured heights as the estimate for rows of the same style. Returns how many
    // scrollers moved.
    std::size_t anchor_woken();

private:
    struct Entry {
        std::uint32_t serial = 0;
        float height = 0.0f;
        std::uint64_t seen = 0; // the pass that last visited the node
    };
    struct Woken {
        Node* node = nullptr;
        float height = 0.0f; // the placeholder height it had when it woke
    };
    // The height a never-measured `auto` row takes while parked.
    float placeholder_height(const style::ComputedStyle& style) const;
    void learn(const style::ComputedStyle& style, float height);
    struct ShapeKey {
        const void* base = nullptr;
        std::uint32_t height_bits = 0;
        bool operator==(const ShapeKey&) const = default;
    };
    struct ShapeHash {
        std::size_t operator()(const ShapeKey& key) const noexcept {
            return std::hash<const void*>{}(key.base) ^
                   (static_cast<std::size_t>(key.height_bits) * 0x9E3779B97F4A7C15ULL);
        }
    };
    // What a pass learned about a wide parent: how many children it had, which ones were not
    // quiet (see `Walk::visit`), and the structure journal cursor the record is good from.
    struct WideState {
        std::uint64_t cursor = 0;
        bool recorded = false;
        std::size_t count = 0;
        std::vector<std::uint32_t> awake;
    };
    struct Walk;
    friend struct Walk;
    void stamp_wide();

    bool enabled_ = false;
    const style::CompiledStyleSheet* bound_ = nullptr;
    std::size_t bound_rules_ = 0;
    std::uint64_t pass_ = 0;
    std::unordered_map<const Node*, Entry> entries_;
    std::unordered_map<const Node*, WideState> wide_;
    std::vector<const Node*> wide_fresh_; // parents recorded by the running pass
    bool full_walk_ = false;
    std::unordered_map<ShapeKey, style::ComputedStyle, ShapeHash> shapes_;
    std::vector<Woken> woken_;
    // The last measured height per style identity: the estimate for a row of that style that was
    // never laid out. Bounded; cleared when full.
    std::unordered_map<const void*, float> learned_;
};

} // namespace tessera::ui::frame
