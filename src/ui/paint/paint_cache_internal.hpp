// SPDX-License-Identifier: MIT

#pragma once

#include "image_source_resolve.hpp"
#include "paint_frame.hpp"
#include "paint_list_marker.hpp"
#include "paint_payloads.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/paint/subtree_paint_cache.hpp"
#include "tessera/ui/scene/node.hpp"

#include <bit>
#include <cstdint>
#include <cstring>

// Internal seam between the paint recursion and the per-node paint cache. Not installed: the pass
// owns the recursion state (clip fingerprint, per-paint context inputs) and the cache owns the key
// contract, so the key construction lives next to the cache's comparison instead of inside the
// paint loop, which keeps paint_pass.cpp under the file limit.
namespace tessera::ui::paint::detail {

// Fingerprint of the clip stack inherited by a node. A record is never replayed under a different
// inherited clip even though a node's own draws do not read the ancestor clips: the conservative
// rule is the one paint_cache.hpp documents, and it keeps a clip change from ever reusing a record
// whose children were keyed under the old clip.
struct ClipScope {
    std::uint64_t hash = kPaintClipHashSeed;
    std::uint32_t depth = 0;
};

// Per-paint cache inputs threaded down the recursion instead of recomputing them per node.
struct PassState {
    PaintCache* cache = nullptr;
    bool cacheable = false; // cache != null, enabled, no PaintView installed
    std::uint32_t metrics_source_id = kStubTextMetricsId;
    std::uint32_t device_scale_bits = 0;
    bool reduce_effects = false;
    bool high_contrast = false;
    bool lcd_text = false;
    bool isolate_group_opacity = false;
    // PaintContext::retain_layers (issue #617) and the epoch folded into every retained-layer key.
    bool retain_layers = false;
    std::uint64_t retain_epoch = 0;
    LayerPromotion* promotion = nullptr; // PaintContext::layer_promotion (issue #967)
    float glass_max_blur_radius = 0.0f;
    std::uint64_t glass_max_backdrop_area = 0;
    // PaintContext::cull, world space; null paints everything (paint-pass culling, issue #487).
    const rhi::Rect* cull = nullptr;
    // Shared-element root capture: node ids whose subtrees are omitted (issue #1811).
    const NodeId* omit_nodes = nullptr;
    std::size_t omit_count = 0;
    // Retained draw list per clean subtree (issue #476); null when the store is off. `in_subtree`
    // is set while a subtree is being recorded, so the recursion under it records nothing nested.
    SubtreePaintCache* subtree = nullptr;
    bool subtree_replay = false; // PaintContext::retain_draw_list
    mutable bool in_subtree = false;
    // Responsive image resolution (#1299): the cache a `<source media>` query is parsed through,
    // the media snapshot it is evaluated against, and the scratch the answers are written into.
    // The media fingerprint is part of every image record's key: a record made under one snapshot
    // must not replay under another, because its `draw.asset` is the candidate that snapshot
    // selected. `mutable` because the scratch is filled per node during a const walk; it is never
    // read across nodes.
    ImageMediaQueryCache* image_media = nullptr;
    const style::MediaContext* media = nullptr;
    mutable ImageSourceScratch image_scratch;
};

inline std::uint32_t float_bits(float value) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

// The per-paint inputs of one `paint_scene` call, read once from the context.
inline PassState make_pass_state(const PaintContext& context) {
    PassState pass;
    pass.cache = context.paint_cache;
    pass.cacheable =
        context.paint_cache != nullptr && context.paint_cache->enabled() && context.view == nullptr;
    pass.metrics_source_id = context.text_metrics_source != nullptr
                                 ? context.text_metrics_source->id()
                                 : kStubTextMetricsId;
    pass.device_scale_bits = float_bits(context.device_scale);
    pass.reduce_effects = context.reduce_effects;
    pass.high_contrast = context.high_contrast;
    pass.lcd_text = context.lcd_text;
    pass.isolate_group_opacity = context.isolate_group_opacity;
    pass.retain_layers = context.retain_layers && pass.cacheable;
    pass.retain_epoch = context.retain_epoch;
    pass.promotion = context.layer_promotion;
    pass.glass_max_blur_radius = context.glass.max_blur_radius;
    pass.glass_max_backdrop_area = context.glass.max_backdrop_area;
    pass.cull = context.cull.has_value() ? &*context.cull : nullptr;
    pass.omit_nodes = context.omit_nodes;
    pass.omit_count = context.omit_count;
    if (pass.omit_count != 0) {
        // A filtered capture never replays or records finite caches: their keys do not name the
        // omitted subtrees, so a record made under one omission set could answer another.
        pass.cache = nullptr;
        pass.cacheable = false;
        pass.retain_layers = false;
        pass.subtree = nullptr;
        pass.promotion = nullptr;
    }
    pass.image_media = context.image_media;
    pass.media = &context.media;
    pass.subtree_replay = context.retain_draw_list;
    pass.subtree =
        pass.cacheable && context.subtree_cache != nullptr && context.subtree_cache->enabled()
            ? context.subtree_cache
            : nullptr;
    return pass;
}

// Every input of the key is read without resolving style, which is what lets a hit skip style
// resolution entirely (paint_cache.hpp holds the full validity contract). `frame_inverse` is the
// painting frame's inverse when the node opened one, else identity. `inherited_opacity` is the
// effective opacity of the ancestors, the product a record's colours were folded with.
inline PaintCacheSignature make_paint_cache_signature(
    const Node& node, const rhi::Mat3& painted_world, const rhi::Mat3& frame_inverse,
    bool frame_active, const rhi::Rect& rect, bool interpolated, bool supports_transform,
    const ClipScope& clip_scope, const PassState& pass, float inherited_opacity,
    bool sink_supports_layers, bool in_layer, bool sink_supports_shape_clip) {
    PaintCacheSignature signature;
    signature.node = node.id();
    signature.bounds = node.bounds();
    signature.transform = node.transform();
    signature.scrollable_x = node.scrollable_x();
    signature.scrollable_y = node.scrollable_y();
    signature.scroll_x = node.scroll_x();
    signature.scroll_y = node.scroll_y();
    signature.scrollport_left = node.scrollport_left();
    signature.scrollport_top = node.scrollport_top();
    signature.scrollport_right = node.scrollport_right();
    signature.scrollport_bottom = node.scrollport_bottom();
    signature.interpolated = interpolated;
    signature.painted_world = painted_world;
    signature.frame_active = frame_active;
    signature.frame_inverse = frame_inverse;
    signature.sink_supports_transform = supports_transform;
    signature.paint_rect = rect;
    signature.clip_hash = clip_scope.hash;
    signature.clip_depth = clip_scope.depth;
    signature.opacity_bits = float_bits(inherited_opacity);
    signature.metrics_source_id = pass.metrics_source_id;
    signature.device_scale_bits = pass.device_scale_bits;
    signature.reduce_effects = pass.reduce_effects;
    signature.high_contrast = pass.high_contrast;
    signature.lcd_text = pass.lcd_text;
    signature.isolate_groups = pass.isolate_group_opacity && sink_supports_layers;
    signature.in_layer = in_layer;
    signature.glass_max_blur_radius = pass.glass_max_blur_radius;
    signature.glass_max_backdrop_area = pass.glass_max_backdrop_area;
    // Responsive image (#1299): when the node carries a candidate list, the key records which
    // candidate the current media snapshot selects. The kernel is a per-node cache, so it has no
    // persistent resolved list; it resolves into the pass scratch here and `paint_node_body`
    // resolves again into the same scratch just before emitting. Both see one answer because both
    // read the same payload and the same snapshot.
    if (pass.media != nullptr) {
        const std::optional<paint::ImageSourceCandidate*> candidates = resolve_image_sources(
            node, pass.image_media, *pass.media, rect.width, pass.image_scratch);
        if (candidates.has_value()) {
            const paint::ImageSourceCandidate* selected = select_image_source(
                *candidates, pass.image_scratch.count, pass.image_scratch.group_layout_px,
                std::bit_cast<float>(pass.device_scale_bits));
            signature.image_selection = image_source_selection_hash(selected, /*responsive=*/true);
            // `sizes` changes the width a `w` candidate is measured against, and a change to it
            // can leave the selected candidate the same while the draw is still right; fold the
            // winning group's resolved width so a record made under another `sizes` (or viewport)
            // misses. The winning group's width is what its candidates competed on, so folding it
            // (not the whole array) keeps the key stable when an unrelated group's `sizes` changes.
            const float layout_px =
                selected != nullptr ? pass.image_scratch.group_layout_px[selected->group] : 0.0f;
            signature.image_layout_bits = float_bits(layout_px);
            signature.media_fingerprint = image_media_fingerprint(*pass.media);
        }
    }
    const ListNumber number = list_item_number(node);
    signature.list_ordinal = number.value;
    signature.list_item = number.item;
    signature.sink_supports_shape_clip = sink_supports_shape_clip;
    // The first Text of an item draws the item's inside marker, so the item's counter is part of
    // that Text's record; inserting a sibling before the item renumbers it without dirtying it.
    if (!number.item) {
        if (const Node* host = marker_host_item(node)) {
            signature.list_ordinal = list_item_number(*host).value;
        }
    }
    return signature;
}

// Counters this node's own emission produced; children keep emitting into `stats` directly.
inline PaintCounts paint_counts_since(const PaintStats& current, const PaintStats& before) {
    PaintCounts counts;
    counts.backgrounds = current.backgrounds - before.backgrounds;
    counts.borders = current.borders - before.borders;
    counts.clips = current.clips - before.clips;
    counts.texts = current.texts - before.texts;
    counts.vectors = current.vectors - before.vectors;
    counts.images = current.images - before.images;
    counts.gradients = current.gradients - before.gradients;
    counts.shadows = current.shadows - before.shadows;
    counts.text_shadows = current.text_shadows - before.text_shadows;
    counts.transforms = current.transforms - before.transforms;
    counts.backdrops = current.backdrops - before.backdrops;
    counts.paths = current.paths - before.paths;
    return counts;
}

// A replayed record emits the same draw composition as a cold paint, so the draw counters are
// restored; only PaintStats::nodes stays lower because no style was resolved for the node.
inline void add_paint_counts(PaintStats& stats, const PaintCounts& counts) {
    stats.backgrounds += counts.backgrounds;
    stats.borders += counts.borders;
    stats.clips += counts.clips;
    stats.texts += counts.texts;
    stats.vectors += counts.vectors;
    stats.images += counts.images;
    stats.gradients += counts.gradients;
    stats.shadows += counts.shadows;
    stats.text_shadows += counts.text_shadows;
    stats.transforms += counts.transforms;
    stats.backdrops += counts.backdrops;
    stats.paths += counts.paths;
}

// Retained draw list helpers (issue #476). A subtree list shorter than this loses to walking it, so
// it is stored as a tombstone instead.
inline constexpr std::size_t kMinSubtreeOps = 8;

inline std::optional<rhi::Rect> cull_key(const PassState& pass) {
    return pass.cull != nullptr ? std::optional<rhi::Rect>(*pass.cull) : std::nullopt;
}

inline void add_subtree_stats(PaintStats& stats, const SubtreeStatsDelta& delta) {
    add_paint_counts(stats, delta.counts);
    stats.hidden_subtrees += delta.hidden_subtrees;
    stats.culled_nodes += delta.culled_nodes;
    stats.culled_subtrees += delta.culled_subtrees;
    stats.layers += delta.layers;
}

// Turns what a recording pass captured into the stored value; `nodes` is left out on purpose.
inline SubtreeRecord make_subtree_record(PaintCache::Recorder& recorder, const PaintStats& current,
                                         const PaintStats& before) {
    SubtreeRecord record;
    PaintRecord captured = recorder.finish();
    record.stats.counts = paint_counts_since(current, before);
    record.stats.hidden_subtrees = current.hidden_subtrees - before.hidden_subtrees;
    record.stats.culled_nodes = current.culled_nodes - before.culled_nodes;
    record.stats.layers = current.layers - before.layers;
    record.stats.culled_subtrees = current.culled_subtrees - before.culled_subtrees;
    // A subtree holding a network image (#1300) or a CSS `d`/dash vector override (#1322) is
    // walked, not replayed: both resolve through borrowed state at draw time. Its tombstone goes
    // when the input changes and marks the path.
    if (captured.ops.size() < kMinSubtreeOps || recorder.has_remote_image() ||
        recorder.has_volatile_vector()) {
        record.tombstone = true;
        return record;
    }
    record.ops = std::move(captured.ops);
    record.gradients_mut() = std::move(captured.gradients_mut());
    record.shape_clips_mut() = std::move(captured.shape_clips_mut());
    if (!captured.paths().empty()) {
        record.paths_mut() = std::move(captured.paths_mut());
    }
    return record;
}

// Stores a node's own record. A network image (#1300) resolves through its node's handle at draw
// time, so its paint is never replayed: the node is painted live and its old entry is dropped. The
// same holds for an emission trimmed to one cull rect (`cull_bound`), which the key does not name.
inline void commit_paint_record(PaintCache& cache, PaintCache::Recorder& recording,
                                PaintCacheSignature signature, const Node& node,
                                const PaintCounts& counts, bool pushed_clip,
                                const RoundedClip& clip, float effective_opacity,
                                bool cull_bound = false) {
    if (cull_bound || recording.has_remote_image() || recording.has_volatile_vector()) {
        cache.erase(node.id());
        return;
    }
    PaintRecord record = recording.finish();
    record.set_counts(counts);
    record.pushed_clip = pushed_clip;
    record.set_clip(clip);
    record.effective_opacity = effective_opacity;
    cache.insert(std::move(signature), node.paint_data(), std::move(record));
}

inline ClipScope pushed_clip_scope(const ClipScope& parent, const RoundedClip& clip) {
    ClipScope child = parent;
    child.hash = extend_paint_clip_hash(parent.hash, clip);
    child.depth = parent.depth + 1;
    return child;
}

inline ClipScope pushed_shape_clip_scope(const ClipScope& parent, const ShapeClipDraw& clip) {
    ClipScope child = parent;
    child.hash = extend_paint_clip_hash(parent.hash, clip);
    child.depth = parent.depth + 1;
    return child;
}

// Replays one per-node record and walks the children under it (issue #615 extracted the hit
// tail out of paint_pass.cpp, which had reached the file-size limit). The caller prepares
// `child_scope` (opacity, layer flag, content world); the walk composes the record's clip
// flags and emits its pops in live order. `open_frame` pops the transform last.
struct ReplayWalk {
    const Node& node;
    PaintScope& child_scope;
    const ClipScope& clip_scope;
    Frame frame;
    bool open_frame;
};

// Replays `record`, then invokes `paint_child(child, content.frame)` for each child under the
// record's clips, and emits the record's pops in live order.
using PaintChildWalk = void (*)(const Node&, const Frame&, const PaintScope&, const ClipScope&,
                                PaintSink&, PaintStats&, void*);
void replay_record_walk(const PaintRecord& record, PaintSink& sink, PaintStats& stats,
                        const ReplayWalk& walk, PaintChildWalk paint_child, void* context);

// The recursive node paint (paint_pass.cpp), declared here so the hit walk in
// paint_cache_walk.cpp can reach it without the pass header naming the recursion. The
// promotion-aware entry and its impl are declared alongside for the paint_scene entry TU
// (paint_scene_entry.cpp), split out of paint_pass.cpp for the source-size budget.
void paint_node(const Node& node, StyleProvider& styles, PaintSink& sink, PaintStats& stats,
                const PaintContext& context, Frame frame, const PaintScope& scope,
                const ClipScope& clip_scope, const PassState& pass);
void paint_node_recursive_impl(const Node& node, StyleProvider& styles, PaintSink& sink,
                               PaintStats& stats, const PaintContext& context, Frame frame,
                               const PaintScope& scope, const ClipScope& clip_scope,
                               const PassState& pass);
void paint_node_recursive(const Node& node, StyleProvider& styles, PaintSink& sink,
                          PaintStats& stats, const PaintContext& context, Frame frame,
                          const PaintScope& scope, const ClipScope& clip_scope,
                          const PassState& pass);

// The hit-walk callback trampoline (paint_cache_walk.cpp): paints `parent`'s children through
// paint_children with the recursive entry above.
struct HitWalkContext {
    StyleProvider& styles;
    const PaintContext& context;
    const PassState& pass;
    bool interpolated;
    const rhi::Mat3& painted_world;
};
void walk_hit_children(const Node& parent, const Frame& child_frame, const PaintScope& child_scope,
                       const ClipScope& child_clip, PaintSink& sink, PaintStats& stats, void* raw);

// The record's child clip scope: the shape clip first (it wraps the whole node), then the
// overflow clip, matching the live push order.
inline ClipScope record_child_clip(const ClipScope& parent, const PaintRecord& record) {
    ClipScope child = parent;
    if (record.pushed_shape_clip && !record.shape_clips().empty()) {
        child = pushed_shape_clip_scope(child, record.shape_clips().front());
    }
    if (record.pushed_clip) {
        child = pushed_clip_scope(child, record.clip());
    }
    return child;
}

// Resolves this node's responsive candidates against the pass's media snapshot into the pass
// scratch, returning the view `paint_node_payloads` emits. Null for a node with no list. Lives here
// with the key construction, which resolves the same list into the same scratch for the signature,
// so the emitted draw and the key read one answer.
inline std::optional<ResolvedImageSources>
resolve_for_paint(const Node& node, const PassState& pass, float display_px) {
    if (pass.media == nullptr) {
        return std::nullopt;
    }
    const std::optional<paint::ImageSourceCandidate*> resolved =
        resolve_image_sources(node, pass.image_media, *pass.media, display_px, pass.image_scratch);
    if (!resolved.has_value()) {
        return std::nullopt;
    }
    ResolvedImageSources view;
    view.candidates = *resolved;
    view.count = pass.image_scratch.count;
    view.group_layout_px = pass.image_scratch.group_layout_px;
    view.group_count = pass.image_scratch.group_count;
    return view;
}

} // namespace tessera::ui::paint::detail
