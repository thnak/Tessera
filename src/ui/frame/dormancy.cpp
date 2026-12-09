// SPDX-License-Identifier: MIT
//
// Dormant subtrees (ADR-087, level 1). See include/tessera/ui/dormancy.hpp.

#include "tessera/ui/dormancy.hpp"
#include "tessera/ui/scene/structure_journal.hpp"
#include "tessera/ui/scene/wide_children.hpp"
#include "tessera/ui/style/property_id.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::frame {

namespace {

enum class Mode : std::uint8_t { Visible, Auto, Hidden };

Mode mode_of(const style::ComputedStyle& style) {
    const style::StyleValue value = style.find(style::PropertyId::ContentVisibility);
    if (!value) {
        return Mode::Visible;
    }
    if (*value == "auto") {
        return Mode::Auto;
    }
    if (*value == "hidden") {
        return Mode::Hidden;
    }
    return Mode::Visible;
}

// The height `contain-intrinsic-size` gives: its last length (`auto 40px`, `100px 40px`, `40px`),
// zero for `none` or anything but px.
float intrinsic_height(const style::ComputedStyle& style) {
    const style::StyleValue value = style.find(style::PropertyId::ContainIntrinsicSize);
    if (!value || *value == "none") {
        return 0.0f;
    }
    std::string_view text = *value;
    const std::size_t space = text.find_last_of(' ');
    if (space != std::string_view::npos) {
        text = text.substr(space + 1);
    }
    if (text.size() < 3 || text.substr(text.size() - 2) != "px") {
        return 0.0f;
    }
    const std::string number(text.substr(0, text.size() - 2));
    char* end = nullptr;
    const float parsed = std::strtof(number.c_str(), &end);
    return end != number.c_str() && std::isfinite(parsed) && parsed > 0.0f ? parsed : 0.0f;
}

struct Rect {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

bool intersects(const Rect& a, const Rect& b) {
    return a.x < b.x + b.width && b.x < a.x + a.width && a.y < b.y + b.height &&
           b.y < a.y + a.height;
}

Rect intersection(const Rect& a, const Rect& b) {
    const float left = std::max(a.x, b.x);
    const float top = std::max(a.y, b.y);
    const float right = std::min(a.x + a.width, b.x + b.width);
    const float bottom = std::min(a.y + a.height, b.y + b.height);
    return {left, top, std::max(0.0f, right - left), std::max(0.0f, bottom - top)};
}

} // namespace

void Dormancy::bind(const style::CompiledStyleSheet& sheet) {
    if (bound_ == &sheet && bound_rules_ == sheet.rules().size()) {
        return;
    }
    bound_ = &sheet;
    bound_rules_ = sheet.rules().size();
    wide_.clear(); // a new sheet may change which nodes are `content-visibility`
    enabled_ = false;
    for (const style::CompiledRule& rule : sheet.rules()) {
        for (const style::Declaration& declaration : rule.declarations) {
            if (declaration.property == "content-visibility") {
                enabled_ = true;
                return;
            }
        }
    }
}

struct Dormancy::Walk {
    Dormancy& self;
    paint::StyleProvider& styles;
    Result result;
    // What the frame's last restyle touched (`known`), so a wide parent can tell which of its rows
    // may have changed their mode without being marked.
    RestyleScope restyled;
    Walk(Dormancy& owner, paint::StyleProvider& provider, RestyleScope scope = {})
        : self(owner),
          styles(provider),
          restyled(scope) {}
    // The journal records since one cursor, read once for the parents that share it.
    std::vector<StructureChange> changes;
    StructureJournal::Cursor changes_cursor = 0;
    bool changes_ok = false;
    bool changes_read = false;

    // `origin` is where `node`'s parent's content space starts on screen; `clip` is the nearest
    // scrollport already expanded by its margin. Answers whether nothing below `node` can need
    // parking later (it is parked, or it holds no awake `auto` node), which is what lets a wide
    // parent skip it on the next pass.
    bool visit(Node& node, float origin_x, float origin_y, const Rect& clip, bool recurse = true) {
        const Mode mode = mode_of(styles.resolve(node));
        const rhi::Rect& bounds = node.bounds();
        const Rect box{origin_x + bounds.x, origin_y + bounds.y, bounds.width, bounds.height};
        bool woke = false;
        if (mode == Mode::Hidden || (mode == Mode::Auto && !intersects(box, clip))) {
            if (!node.parked() && !node.children().empty()) {
                self.entries_[&node] = {node.serial(), bounds.height, self.pass_};
                node.park();
                ++result.parked;
            }
        } else if (node.parked()) {
            node.unpark();
            ++result.woken;
            woke = true;
        }
        // Only a parked node's entry is read (`shape_style`), so only its `seen` needs refreshing;
        // a lookup for every other node was a hash probe per node of the scene on every pass. A
        // stale entry of a woken node expires with the others.
        if (node.parked()) {
            if (auto found = self.entries_.find(&node); found != self.entries_.end()) {
                found->second.seen = self.pass_;
            }
            return true;
        }
        if (woke || !recurse) {
            return false; // the woken children have no layout yet; the next round visits them
        }
        const float content_x = box.x - node.scroll_x();
        const float content_y = box.y - node.scroll_y();
        Rect child_clip = clip;
        if (node.scrollable_x() || node.scrollable_y()) {
            const Rect port{box.x - box.width, box.y - box.height, box.width * 3.0f,
                            box.height * 3.0f};
            child_clip = intersection(clip, port);
        }
        const bool quiet = visit_children(node, content_x, content_y, child_clip);
        return quiet && (mode == Mode::Visible || node.children().empty());
    }

    bool visit_children(Node& node, float content_x, float content_y, const Rect& clip) {
        const auto& children = node.live_children();
        bool quiet = true;
        if (children.size() >= kWideChildren &&
            visit_wide(node, content_x, content_y, clip, quiet)) {
            return quiet;
        }
        for (const auto& child : children) {
            quiet = visit(*child, content_x, content_y, clip) && quiet;
        }
        return quiet;
    }

    // A wide parent (a table body with thousands of rows) is walked through its vertical index:
    // after a pass that saw every child, the ones outside the scrollport are parked or hold nothing
    // that could wake, so the next pass visits only the rows that can reach the port now, the ones
    // that were awake, the dirty and the pinned ones, and those a restyle touched. Anything the
    // proof does not cover (the shape of the scene moved, an unknown restyle, a first visit)
    // walks every child, as before, and records what it found.
    bool visit_wide(Node& node, float content_x, float content_y, const Rect& clip, bool& quiet) {
        (void)node.subtree_paint_bounds(); // fills the vertical index when it is stale
        WideChildren wide;
        const auto& children = node.live_children();
        if (!node.wide_children(wide) || !wide.has_y_index() ||
            wide.y_min.size() != children.size() || !std::isfinite(clip.y) ||
            !std::isfinite(clip.height)) {
            self.wide_.erase(&node);
            return false;
        }
        WideState& state = self.wide_[&node];
        // A restyle of more nodes than this is a theme-sized change, not a hover: walk everything.
        constexpr std::size_t kMaxRestyled = 4096;
        const bool proven = restyled.known && !self.full_walk_ &&
                            restyled.roots.size() + restyled.nodes.size() <= kMaxRestyled &&
                            state.recorded && state.count == children.size() &&
                            children_unchanged_since(state.cursor, node) && !restyle_reaches(node);
        std::vector<std::uint32_t> awake;
        if (!proven) {
            for (std::size_t i = 0; i < children.size(); ++i) {
                if (!visit(*children[i], content_x, content_y, clip)) {
                    awake.push_back(static_cast<std::uint32_t>(i));
                }
            }
        } else {
            constexpr float kSlack = 1.0f;
            const float low = clip.y - content_y - kSlack;
            const float high = clip.y + clip.height - content_y + kSlack;
            const std::size_t first = static_cast<std::size_t>(
                std::upper_bound(wide.y_max.begin(), wide.y_max.end(), low) - wide.y_max.begin());
            std::size_t last = static_cast<std::size_t>(
                std::lower_bound(wide.y_min.begin(), wide.y_min.end(), high) - wide.y_min.begin());
            last = std::max(last, first);
            std::vector<std::uint32_t> candidates;
            candidates.reserve(last - first + state.awake.size() + wide.dirty.size() +
                               wide.pinned.size() + 8);
            for (std::size_t i = first; i < last; ++i) {
                candidates.push_back(static_cast<std::uint32_t>(i));
            }
            candidates.insert(candidates.end(), state.awake.begin(), state.awake.end());
            candidates.insert(candidates.end(), wide.dirty.begin(), wide.dirty.end());
            candidates.insert(candidates.end(), wide.pinned.begin(), wide.pinned.end());
            add_restyled_children(node, candidates);
            std::sort(candidates.begin(), candidates.end());
            candidates.erase(std::unique(candidates.begin(), candidates.end()), candidates.end());
            for (const std::uint32_t index : candidates) {
                if (index < children.size() &&
                    !visit(*children[index], content_x, content_y, clip)) {
                    awake.push_back(index);
                }
            }
        }
        state.count = children.size();
        state.awake = std::move(awake);
        self.wide_fresh_.push_back(&node);
        quiet = state.awake.empty();
        return true;
    }

    // True when no node was added to or removed from `node` since the journal cursor. The pass's
    // own parks and wakes are changes of the rows, not of `node`, so they do not count.
    bool children_unchanged_since(StructureJournal::Cursor cursor, const Node& node) {
        if (!changes_read || changes_cursor != cursor) {
            changes_ok = scene_structure_journal().read_since(cursor, changes);
            changes_cursor = cursor;
            changes_read = true;
        }
        if (!changes_ok) {
            return false; // the window moved past the cursor: assume everything changed
        }
        return std::none_of(changes.begin(), changes.end(), [&](const StructureChange& change) {
            return change.parent == node.id();
        });
    }

    // True when a restyled subtree contains `node` (or is it): every row below may have a new mode.
    bool restyle_reaches(const Node& node) const {
        for (const Node* root : restyled.roots) {
            for (const Node* at = &node; at != nullptr; at = at->parent()) {
                if (at == root) {
                    return true;
                }
            }
        }
        return false;
    }

    // The children of `node` that hold a restyled node or subtree root, so a changed mode is seen.
    // One pass over the child pointers (not the nodes) against the sorted owners.
    void add_restyled_children(const Node& node, std::vector<std::uint32_t>& into) const {
        std::vector<const Node*> owners;
        const auto own = [&](const Node* changed) {
            const Node* child = changed;
            while (child != nullptr && child->parent() != &node) {
                child = child->parent();
            }
            if (child != nullptr) {
                owners.push_back(child);
            }
        };
        for (const Node* changed : restyled.roots) {
            own(changed);
        }
        for (const Node* changed : restyled.nodes) {
            own(changed);
        }
        if (owners.empty()) {
            return;
        }
        std::sort(owners.begin(), owners.end());
        const auto& children = node.live_children();
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (std::binary_search(owners.begin(), owners.end(), children[i].get())) {
                into.push_back(static_cast<std::uint32_t>(i));
            }
        }
    }
};

Dormancy::Result Dormancy::update(Node& root, paint::StyleProvider& styles,
                                  const rhi::Rect& viewport) {
    return update(root, styles, viewport, RestyleScope{});
}

Dormancy::Result Dormancy::update(Node& root, paint::StyleProvider& styles,
                                  const rhi::Rect& viewport, RestyleScope restyled) {
    if (!enabled_) {
        return {};
    }
    ++pass_;
    // An entry nobody visited for a long time belongs to a node that is gone, or detached for good.
    // The walk that sweeps them visits every node (a wide parent's skipped rows would otherwise
    // look unvisited), and starts the wide parents' records over.
    constexpr std::uint64_t kExpiry = 4096;
    full_walk_ = pass_ % kExpiry == 0;
    if (full_walk_) {
        wide_.clear();
    }
    Walk walk(*this, styles, restyled);
    const Rect port{viewport.x - viewport.width, viewport.y - viewport.height,
                    viewport.width * 3.0f, viewport.height * 3.0f};
    // The root's own box is the origin of the screen: its children sit in its content space.
    walk.visit(root, -root.bounds().x, -root.bounds().y, port);
    if (full_walk_) {
        std::erase_if(entries_,
                      [this](const auto& item) { return pass_ - item.second.seen > kExpiry; });
    }
    stamp_wide();
    return walk.result;
}

namespace {

// The origin and clip `visit` would arrive at `node` with, found by walking down the ancestors it
// would pass. False when `node` is not under `root` or sits below a parked node.
bool context_of(const Node& node, const Node& root, const Rect& port, float& origin_x,
                float& origin_y, Rect& clip) {
    std::vector<const Node*> chain;
    for (const Node* ancestor = node.parent(); ancestor != nullptr; ancestor = ancestor->parent()) {
        chain.push_back(ancestor);
        if (ancestor == &root) {
            break;
        }
    }
    if (chain.empty() || chain.back() != &root) {
        return false;
    }
    origin_x = -root.bounds().x;
    origin_y = -root.bounds().y;
    clip = port;
    for (auto at = chain.rbegin(); at != chain.rend(); ++at) {
        const Node& ancestor = **at;
        if (ancestor.parked()) {
            return false;
        }
        const rhi::Rect& bounds = ancestor.bounds();
        const Rect box{origin_x + bounds.x, origin_y + bounds.y, bounds.width, bounds.height};
        if (ancestor.scrollable_x() || ancestor.scrollable_y()) {
            clip = intersection(clip, Rect{box.x - box.width, box.y - box.height, box.width * 3.0f,
                                           box.height * 3.0f});
        }
        origin_x = box.x - ancestor.scroll_x();
        origin_y = box.y - ancestor.scroll_y();
    }
    return true;
}

} // namespace

Dormancy::Result Dormancy::update_scoped(Node& root, paint::StyleProvider& styles,
                                         const rhi::Rect& viewport,
                                         std::span<const Node* const> subtrees,
                                         std::span<const Node* const> nodes) {
    if (!enabled_) {
        return {};
    }
    // A restyled subtree may be a wide parent whose rows all changed: the visit is complete.
    full_walk_ = true;
    Walk walk(*this, styles);
    const Rect port{viewport.x - viewport.width, viewport.y - viewport.height,
                    viewport.width * 3.0f, viewport.height * 3.0f};
    const auto visit_from = [&](const Node* found, bool recurse) {
        float origin_x = 0.0f;
        float origin_y = 0.0f;
        Rect clip;
        if (found == &root) {
            walk.visit(root, -root.bounds().x, -root.bounds().y, port, recurse);
        } else if (context_of(*found, root, port, origin_x, origin_y, clip)) {
            // The restyled sets are const views of nodes this scene owns and the walk is the one
            // place that parks them; the nodes themselves are not const objects.
            walk.visit(*const_cast<Node*>(found), origin_x, origin_y, clip, recurse);
        }
    };
    for (const Node* subtree : subtrees) {
        visit_from(subtree, true);
    }
    for (const Node* node : nodes) {
        visit_from(node, false);
    }
    stamp_wide();
    return walk.result;
}

namespace {

std::size_t park_unplaced_below(Node& node, paint::StyleProvider& styles,
                                std::unordered_map<const Node*, float>& heights) {
    std::size_t parked = 0;
    if (has_flag(node.dirty(), Dirty::Style) && node.bounds().width == 0.0f &&
        node.bounds().height == 0.0f && !node.parked() && !node.children().empty() &&
        mode_of(styles.resolve(node)) != Mode::Visible) {
        node.park();
        heights.emplace(&node, 0.0f);
        return 1;
    }
    for (const auto& child : node.live_children()) {
        if (has_flag(child->subtree_dirty(), Dirty::Style)) {
            parked += park_unplaced_below(*child, styles, heights);
        }
    }
    return parked;
}

} // namespace

std::size_t Dormancy::park_unplaced(Node& root, paint::StyleProvider& styles) {
    if (!enabled_ || !has_flag(root.subtree_dirty(), Dirty::Style)) {
        return 0;
    }
    ++pass_;
    std::unordered_map<const Node*, float> parked;
    const std::size_t count = park_unplaced_below(root, styles, parked);
    for (const auto& item : parked) {
        entries_[item.first] = {item.first->serial(), 0.0f, pass_};
    }
    return count;
}

void Dormancy::stamp_wide() {
    // The journal head after this pass's own parks and wakes: they change what a row's children
    // are, not which rows a wide parent has, so the next pass accepts the record while the journal
    // shows no node added to or removed from that parent since.
    const StructureJournal::Cursor cursor = scene_structure_journal().head();
    for (const Node* parent : wide_fresh_) {
        if (const auto found = wide_.find(parent); found != wide_.end()) {
            found->second.cursor = cursor;
            found->second.recorded = true;
        }
    }
    wide_fresh_.clear();
}

void Dormancy::shape_style(const Node& node, style::ComputedStyle& style) {
    float height = intrinsic_height(style);
    const auto found = entries_.find(&node);
    if (found != entries_.end() && found->second.serial == node.serial() &&
        found->second.height > 0.0f) {
        height = found->second.height;
    }
    const ShapeKey key{style.identity().get(), std::bit_cast<std::uint32_t>(height)};
    if (const auto cached = shapes_.find(key); cached != shapes_.end()) {
        style = cached->second;
        return;
    }
    if (shapes_.size() >= 256) {
        shapes_.clear();
    }
    style::ComputedStyle shaped = style;
    shaped.set("box-sizing", "border-box");
    shaped.set("height", std::to_string(static_cast<int>(std::lround(height))) + "px");
    shapes_.emplace(key, shaped);
    style = std::move(shaped);
}

} // namespace tessera::ui::frame
