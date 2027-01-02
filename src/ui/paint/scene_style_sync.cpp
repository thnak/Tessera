// SPDX-License-Identifier: MIT
//
// Computed style -> scene graph, for the properties the graph (not the paint pass) consumes:
// z-index, transform, box-shadow reach and the glass backdrop sigma. A steady scene stays clean:
// every setter is a no-op when the value it stores is unchanged.

#include "paint_filter.hpp"
#include "paint_outline.hpp"
#include "paint_properties.hpp"
#include "paint_shadow.hpp"
#include "paint_text_shadow.hpp"
#include "paint_typed.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/paint/scene_style_sync.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/sticky.hpp"
#include "tessera/ui/style/transform/transform.hpp"
#include "tessera/ui/style_apply/scroll_style_apply.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::paint {

using tessera::detail::trim;
namespace {

// How far `node` is from the root, for ordering the scoped sync's ancestor refold.
std::size_t depth_of(const Node& node) {
    std::size_t depth = 0;
    for (const Node* parent = node.parent(); parent != nullptr; parent = parent->parent()) {
        ++depth;
    }
    return depth;
}

// `auto` and anything that is not an integer resolve to 0, the CSS stacking default.
int z_index_value(const style::ComputedStyle& style) {
    if (!detail::parsed_paint_style(style).has_z_index) {
        return 0;
    }
    if (const auto typed = style.find_typed(style::PropertyId::ZIndex)) {
        if (typed->tag == style::ValueTag::Number) {
            return static_cast<int>(
                std::clamp<float>(typed->as_float(), -2147483648.0f, 2147483647.0f));
        }
        if (typed->tag == style::ValueTag::Integer) {
            return static_cast<int>(static_cast<std::int32_t>(typed->payload));
        }
    }
    const std::string owned = style.value_text(style::PropertyId::ZIndex);
    if (owned.empty()) {
        return 0;
    }
    std::string token;
    token.assign(trim(owned));
    if (token.empty()) {
        return 0;
    }
    errno = 0;
    char* end = nullptr;
    const long parsed = std::strtol(token.c_str(), &end, 10);
    constexpr char kTerminator = '\0';
    if (end == nullptr || *end != kTerminator || errno == ERANGE) {
        return 0;
    }
    return static_cast<int>(std::clamp<long>(parsed, INT_MIN, INT_MAX));
}

// A cascaded style carries the keyword typed; a hand-built one only as text.
bool is_keyword(const style::ComputedStyle& style, style::PropertyId id, style::Keyword keyword,
                std::string_view text) {
    if (style.keyword(id) == keyword) {
        return true;
    }
    const style::StyleValue value = style.find(id);
    return value != nullptr && *value == text;
}

// A component host (`display: contents`) has no box, so the stacking of what it renders is what
// ranks against the host's siblings: the level its rendered children agree on, or the top sticky
// one (a sticky box stacks above the in-flow boxes it slides over). Read from the host's style
// before its children are synced: `resolve` may reuse the storage.
struct HostStacking {
    bool host = false;
    int z_index = 0;
};

HostStacking host_stacking(const style::ComputedStyle& style) {
    if (!is_keyword(style, style::PropertyId::Display, style::Keyword::Contents, "contents")) {
        return {};
    }
    return {true, z_index_value(style)};
}

// Runs after the children's sync, and alone sets a host's level.
void lift_host(Node& node, const HostStacking& stacking, SceneStyleSyncResult& result) {
    if (!stacking.host) {
        return;
    }
    std::optional<int> shared;
    bool agree = true;
    bool sticky_child = false;
    int sticky_top = stacking.z_index;
    for (const auto& child : node.live_children()) {
        if (!child->rendered()) {
            continue;
        }
        agree = agree && (!shared || *shared == child->z_index());
        shared = child->z_index();
        if (child->sticky()) {
            sticky_child = true;
            sticky_top = std::max(sticky_top, child->z_index());
        }
    }
    int z_index = agree && shared && *shared != 0 ? *shared : stacking.z_index;
    if (sticky_child) {
        z_index = sticky_top;
    }
    node.set_sticky(sticky_child);
    if (z_index != node.z_index()) {
        node.set_z_index(z_index);
        ++result.changed_z_index;
    }
}

// Whether a scoped sync has to look at an ancestor of its roots again: it may be a host whose level
// comes, or came, from below.
bool may_lift(const Node& node) {
    if (sticky::size() != 0 || node.z_index() != 0) {
        return true;
    }
    const auto& children = node.live_children();
    return std::any_of(children.begin(), children.end(),
                       [](const auto& child) { return child->z_index() != 0; });
}

// Which dependency kinds a subtree contains (the node itself included).
struct SubtreeLayers {
    bool glass = false;
    bool filter = false;
    bool blend = false;

    void merge(const SubtreeLayers& other) {
        glass = glass || other.glass;
        filter = filter || other.filter;
        blend = blend || other.blend;
    }
};

// Folds a node's own facts and its children's flags into the node's subtree bits.
SubtreeLayers fold_subtree(Node& node, SubtreeLayers layers) {
    for (const auto& child : node.live_children()) {
        layers.merge({child->glass_subtree(), child->filter_subtree(), child->blend_subtree()});
    }
    node.set_glass_subtree(layers.glass);
    node.set_filter_subtree(layers.filter);
    node.set_blend_subtree(layers.blend);
    return layers;
}

void sync_clip_shape(Node& node, const style::ComputedStyle& style, SceneStyleSyncResult& result);

// `overflow: hidden|clip` keeps hits inside the box. An `auto` or `scroll` box does that through
// its scroll container.
bool clips_hit_testing(const Node& node, const style::ComputedStyle& style) {
    const style::Keyword x = style.keyword(style::PropertyId::OverflowX);
    const style::Keyword y = style.keyword(style::PropertyId::OverflowY);
    const auto hides = [](style::Keyword k) {
        return k == style::Keyword::Hidden || k == style::Keyword::Clip;
    };
    const auto scrolls = [](style::Keyword k) {
        return k == style::Keyword::Auto || k == style::Keyword::Scroll;
    };
    // A scroll container already clips the hit walk to its scrollport.
    return (hides(x) || hides(y)) && !scrolls(x) && !scrolls(y) && !node.scrollable_x() &&
           !node.scrollable_y();
}

// Resolves the node's `clip-path` (issue #615) against its current border box and stores it for
// hit testing. Exact shape equality decides the counter: set_clip_shape already no-ops on an
// unchanged shape, so a steady scene stays clean and re-resolving only re-parses.
void sync_clip_shape(Node& node, const style::ComputedStyle& style, SceneStyleSyncResult& result) {
    // `none` may or may not be held in the delta (a hand-built style keeps it, a cascaded
    // one drops it as the default): either way the resolver answers none and the stored
    // shape clears (issue #615).
    std::optional<NodeClip> shape = detail::parsed_paint_style(style).has_clip_path
                                        ? detail::clip_path_shape(style, node.bounds())
                                        : std::nullopt;
    const bool clips_overflow = clips_hit_testing(node, style);
    if (!shape.has_value() && !clips_overflow) {
        if (node.has_clip_shape()) {
            node.set_clip_shape(NodeClip{});
            ++result.changed_clip;
        }
        return;
    }
    if (shape.has_value()) {
        ++result.clip_nodes;
    } else {
        shape.emplace();
    }
    shape->clips_overflow = clips_overflow;
    if (!node.has_clip_shape() || !node.clip_shape().same_shape(*shape)) {
        node.set_clip_shape(*std::move(shape));
        ++result.changed_clip;
    }
}

SubtreeLayers sync_node(Node& node, StyleProvider& styles, const rendering::gpu::GlassLimits& glass,
                        style::SyncMemo* memo, SceneStyleSyncResult& result) {
    if (!node.rendered()) {
        return {};
    }
    const style::ComputedStyle& style = styles.resolve(node);
    ++result.nodes;
    if (memo != nullptr && memo->hit(node.id(), style, node.bounds().width, node.bounds().height)) {
        // Applied already with this exact style and box: only the subtree walk is left. One
        // exception, and it is also the recovery path: the snap records live outside the memo,
        // so a hit must still re-assert them (a no-op walk per node, an erase for a plain one).
        // That is what puts a node's snap role back after a memo eviction, a hidden pass, or a
        // style swap that kept the memo entry's identity: `apply_scroll_style` reports no
        // change when the record already matches, so this costs the side-table lookups only.
        (void)style_apply::apply_scroll_style(node, style);
        // The clip shape lives outside the memo: re-assert it like the scroll snap (issue #615).
        sync_clip_shape(node, style, result);
        const HostStacking stacking = host_stacking(style);
        SubtreeLayers layers{node.glass_blur_sigma() > 0.0f, node.filter_reach() > 0.0f,
                             node.blend_mode() != rendering::gpu::LayerBlendMode::Normal};
        result.glass_nodes += layers.glass ? 1 : 0;
        result.filter_nodes += layers.filter ? 1 : 0;
        result.blend_nodes += layers.blend ? 1 : 0;
        for (const auto& child : node.live_children()) {
            layers.merge(sync_node(*child, styles, glass, memo, result));
        }
        lift_host(node, stacking, result);
        node.set_glass_subtree(layers.glass);
        node.set_filter_subtree(layers.filter);
        node.set_blend_subtree(layers.blend);
        return layers;
    }

    // The scroll runtime inputs (`scroll-behavior`, `overscroll-*`, `scrollbar-*`, direction) reach
    // the node here, so a window honours them, not only the tests that call the sync directly.
    (void)style_apply::apply_scroll_style(node, style);

    // A host's level is decided after its children, by `lift_host`.
    const HostStacking stacking = host_stacking(style);
    const int z_index = z_index_value(style);
    if (!stacking.host && z_index != node.z_index()) {
        node.set_z_index(z_index);
        ++result.changed_z_index;
    }

    // No `transform` is the identity; the lookups and the parse only run for a node that has one.
    rendering::rhi::Mat3 next = rendering::rhi::Mat3::identity();
    if (detail::parsed_paint_style(style).has_transform) {
        const rendering::rhi::Rect& bounds = node.bounds();
        // The typed aggregate path (ADR-085 slice 5) resolves the matrix from prepared specs;
        // raw/hole values keep the text overload.
        bool typed_ready = true;
        const auto aggregate_of = [&style, &typed_ready](style::PropertyId id) {
            const auto effective = style.effective_typed(id);
            if (!effective) {
                typed_ready = false;
                return static_cast<const style::AggregateValue*>(nullptr);
            }
            if (effective->tag == style::ValueTag::Ref ||
                effective->tag == style::ValueTag::InlineRef) {
                const auto* aggregate = style.aggregate(id);
                if (aggregate == nullptr) {
                    typed_ready = false;
                }
                return aggregate;
            }
            if ((effective->tag == style::ValueTag::Keyword ||
                 effective->tag == style::ValueTag::InlineKeyword) &&
                style.keyword(id) == style::Keyword::None) {
                return static_cast<const style::AggregateValue*>(nullptr);
            }
            typed_ready = false;
            return static_cast<const style::AggregateValue*>(nullptr);
        };
        const auto* transform = aggregate_of(style::PropertyId::Transform);
        const auto* origin = aggregate_of(style::PropertyId::TransformOrigin);
        const auto* translate = aggregate_of(style::PropertyId::Translate);
        const auto* rotate = aggregate_of(style::PropertyId::Rotate);
        const auto* scale = aggregate_of(style::PropertyId::Scale);
        if (typed_ready) {
            next = style::compute_transform(
                transform != nullptr ? std::get_if<style::TransformValue>(transform) : nullptr,
                origin != nullptr ? std::get_if<style::TransformOriginValue>(origin) : nullptr,
                translate != nullptr ? std::get_if<style::TranslateValue>(translate) : nullptr,
                rotate != nullptr ? std::get_if<style::RotateValue>(rotate) : nullptr,
                scale != nullptr ? std::get_if<style::ScaleValue>(scale) : nullptr, bounds.width,
                bounds.height);
        } else {
            const auto transform_text = style.find(style::PropertyId::Transform);
            const auto origin_text = style.find(style::PropertyId::TransformOrigin);
            const auto translate_text = style.find(style::PropertyId::Translate);
            const auto rotate_text = style.find(style::PropertyId::Rotate);
            const auto scale_text = style.find(style::PropertyId::Scale);
            const style::IndividualTransforms individual{
                translate_text != nullptr ? *translate_text : "none",
                rotate_text != nullptr ? *rotate_text : "none",
                scale_text != nullptr ? *scale_text : "none"};
            next = style::compute_transform(transform_text != nullptr ? *transform_text : "none",
                                            origin_text != nullptr ? *origin_text : "50% 50%",
                                            individual, bounds.width, bounds.height)
                       .value_or(rendering::rhi::Mat3::identity());
        }
    }
    if (!std::equal(next.m, next.m + 9, node.transform().m)) {
        node.set_transform(next);
        ++result.changed_transform;
    }

    const detail::ShadowOutsets reach = detail::shadow_outsets(style);
    // `text-shadow` (issue #616) reaches beyond the text box too, and it is a property of the style
    // alone (not of the glyphs), so it folds into the same paint outsets. That is what keeps the
    // culling reach and the damage region correct without ever growing the glyph ink box the fit
    // and culling code reads.
    const detail::TextShadowOutsets text_reach = detail::text_shadow_outsets(style);
    // `filter` (issue #617) reaches past the box too: its blur halo and drop-shadow offset. The
    // layer holds the node's own shadows, so the chain blurs them as well: the halo is added to the
    // content's reach on each side, not maxed with it.
    const detail::ShadowOutsets filter_halo = detail::filter_outsets(style, glass);
    // The outline reaches evenly on every side and lies over the content, so it maxes with the
    // shadows like the text shadow does.
    const float ring = detail::outline_reach(style);
    const Node::PaintOutsets outsets{
        std::max({reach.left, text_reach.left, ring}) + filter_halo.left,
        std::max({reach.top, text_reach.top, ring}) + filter_halo.top,
        std::max({reach.right, text_reach.right, ring}) + filter_halo.right,
        std::max({reach.bottom, text_reach.bottom, ring}) + filter_halo.bottom,
        reach.blurred || text_reach.blurred || filter_halo.blurred};
    const Node::PaintOutsets& current = node.paint_outsets();
    if (outsets.left != current.left || outsets.top != current.top ||
        outsets.right != current.right || outsets.bottom != current.bottom ||
        outsets.blurred != current.blurred) {
        node.set_paint_outsets(outsets);
        ++result.changed_outsets;
    }

    // Glass: the resolved sigma the damage dependency region is derived from. The clamp uses the
    // configured limit, so the stored value is exactly what paint will emit.
    const std::optional<style::BackdropFilter> filter = detail::backdrop_filter_value(style);
    const float sigma =
        filter.has_value() ? rendering::gpu::clamp_glass_sigma(filter->blur_sigma, glass) : 0.0f;
    // The stored values are fixed point, so "changed" is read back from the node, not guessed by
    // comparing the unrounded input with the rounded store.
    const float stored_sigma = node.glass_blur_sigma();
    node.set_glass_blur_sigma(sigma);
    if (node.glass_blur_sigma() != stored_sigma) {
        ++result.changed_glass;
    }

    // Layer filter: its own dependency, never the backdrop sigma. The largest one-sided halo is the
    // conservative symmetric reach (a drop-shadow's offset makes the halo one-sided).
    const float filter_reach =
        std::max({filter_halo.left, filter_halo.top, filter_halo.right, filter_halo.bottom});
    const float stored_reach = node.filter_reach();
    node.set_filter_reach(filter_reach);
    if (node.filter_reach() != stored_reach) {
        ++result.changed_filter;
    }
    sync_clip_shape(node, style, result);
    // `mix-blend-mode`: the node's own resolved mode, for the damage dependency
    // (DamageTracker::add_blend_dependencies). Parsed once with the paint style.
    {
        const rendering::gpu::LayerBlendMode owned = detail::parsed_paint_style(style).blend_mode;
        const rendering::gpu::LayerBlendMode stored_blend = node.blend_mode();
        node.set_blend_mode(owned);
        if (node.blend_mode() != stored_blend) {
            ++result.changed_blend;
        }
    }
    SubtreeLayers layers{node.glass_blur_sigma() > 0.0f, node.filter_reach() > 0.0f,
                         node.blend_mode() != rendering::gpu::LayerBlendMode::Normal};
    result.glass_nodes += layers.glass ? 1 : 0;
    result.filter_nodes += layers.filter ? 1 : 0;
    result.blend_nodes += layers.blend ? 1 : 0;

    if (memo != nullptr) {
        memo->put(node.id(), style, node.bounds().width, node.bounds().height);
    }
    for (const auto& child : node.live_children()) {
        layers.merge(sync_node(*child, styles, glass, memo, result));
    }
    lift_host(node, stacking, result);
    node.set_glass_subtree(layers.glass);
    node.set_filter_subtree(layers.filter);
    node.set_blend_subtree(layers.blend);
    return layers;
}

} // namespace

SceneStyleSyncResult sync_scene_style(Node& root, StyleProvider& styles,
                                      const rendering::gpu::GlassLimits& glass,
                                      style::SyncMemo* memo) {
    SceneStyleSyncResult result;
    if (memo != nullptr) {
        memo->begin();
    }
    sync_node(root, styles, glass, memo, result);
    if (memo != nullptr) {
        memo->sweep();
    }
    return result;
}

SceneStyleSyncResult sync_scene_style_scoped(StyleProvider& styles,
                                             std::span<const Node* const> roots,
                                             const rendering::gpu::GlassLimits& glass,
                                             style::SyncMemo* memo) {
    SceneStyleSyncResult result;
    if (roots.empty()) {
        return result;
    }
    if (memo != nullptr) {
        memo->begin();
    }
    // The ancestors of every root, nearest-last, so `glass_subtree` and `filter_subtree` refold
    // bottom-up. A root's ancestors did not restyle, but those facts depend on their descendants,
    // so they must be revisited after the roots below them.
    std::vector<Node*> ancestors;
    for (const Node* root_node : roots) {
        for (Node* parent = root_node->parent(); parent != nullptr; parent = parent->parent()) {
            if (std::find(ancestors.begin(), ancestors.end(), parent) == ancestors.end()) {
                ancestors.push_back(parent);
            }
        }
    }
    // Deepest first, so a parent's refold sees its children's final value.
    std::sort(ancestors.begin(), ancestors.end(),
              [](const Node* a, const Node* b) { return depth_of(*a) > depth_of(*b); });
    for (const Node* root_node : roots) {
        sync_node(const_cast<Node&>(*root_node), styles, glass, memo, result);
    }
    for (Node* ancestor : ancestors) {
        // Only the subtree refold is owed here: the ancestor's own style and box are unchanged, so
        // its z-index/transform/outsets are already applied. Re-running the full sync would be
        // correct but would re-derive what the memo already proves.
        if (may_lift(*ancestor)) {
            lift_host(*ancestor, host_stacking(styles.resolve(*ancestor)), result);
        }
        fold_subtree(*ancestor,
                     {ancestor->glass_blur_sigma() > 0.0f, ancestor->filter_reach() > 0.0f,
                      ancestor->blend_mode() != rendering::gpu::LayerBlendMode::Normal});
    }
    if (memo != nullptr) {
        memo->sweep();
    }
    return result;
}

} // namespace tessera::ui::paint
