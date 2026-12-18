// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/glass_blur.hpp"
#include "tessera/ui/paint/background_layer_cache.hpp"
#include "tessera/ui/paint/image_media.hpp"
#include "tessera/ui/paint/layer_promotion.hpp"
#include "tessera/ui/paint/paint_cache.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/subtree_paint_cache.hpp"
#include "tessera/ui/paint/text_layout_cache.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/scene_style.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace tessera::ui::style {
class FontFeatureValuesTable;
} // namespace tessera::ui::style

namespace tessera::ui::paint {

// Resolves the computed style of one scene node. The paint pass never parses CSS; the caller
// owns the stylesheet and decides how a style is produced (a compiled stylesheet, an animation
// overlay, or a test stub).
class StyleProvider {
public:
    virtual ~StyleProvider() = default;

    [[nodiscard]] virtual style::ComputedStyle compute(const Node& node) = 0;

    // The compiled sheet's `@font-feature-values` table, so a text style can resolve a named
    // `font-variant-alternates` argument (issue #1031). Null (the default, and every test stub)
    // leaves names unresolved, which is the pre-#1668 behaviour.
    [[nodiscard]] virtual const style::FontFeatureValuesTable* font_feature_values() const {
        return nullptr;
    }

    // Read-only access that a caching provider serves without copying the ~100-entry map. The
    // reference is valid until the next `resolve` or `compute` on this provider that is not
    // answered from a cache the provider documents as stable; read it before resolving another
    // node unless the provider says otherwise (`MemoStyleProvider` does).
    [[nodiscard]] virtual const style::ComputedStyle& resolve(const Node& node) {
        scratch_ = compute(node);
        return scratch_;
    }

    // The element's starting style (CSS Transitions Level 2, issue #1313): the after-change style
    // with matching `@starting-style` rules applied in addition, for a node entering the rendered
    // tree. Null (the default, and every provider with no starting rules) means the sheet has no
    // starting style, so the bridge treats the first style as a plain baseline. Providers that do
    // not support it inherit the default.
    [[nodiscard]] virtual std::optional<style::ComputedStyle> starting_style(const Node& node) {
        (void)node;
        return std::nullopt;
    }
    // True when the provider's sheet carries any `@starting-style` rule, so the bridge tracks which
    // nodes were rendered before. False by default keeps the steady-state path allocation-free.
    [[nodiscard]] virtual bool has_starting_style() const noexcept {
        return false;
    }

    // The style of `node`'s `::<element>` pseudo-element over `element_style` (see
    // `CompiledStyleSheet::compute_pseudo_element`); null when the provider has none, which is
    // the default (a test stub, an animation overlay).
    [[nodiscard]] virtual std::optional<style::ComputedStyle>
    compute_pseudo_element(const Node& node, std::string_view element,
                           const style::ComputedStyle& element_style) {
        (void)node;
        (void)element;
        (void)element_style;
        return std::nullopt;
    }

    // Resolves a `::marker` `content` value with the scene's CSS counters (issue #1005): the
    // provider substitutes `counter()`/`counters()` from the snapshot it computed for this style
    // generation. Nullopt (the default) means the provider does not resolve counters, so the
    // marker keeps its `list-style-type` rendering.
    [[nodiscard]] virtual std::optional<std::string> marker_content(const Node& node,
                                                                    std::string_view content) {
        (void)node;
        (void)content;
        return std::nullopt;
    }

private:
    style::ComputedStyle scratch_;
};

// The default provider over a compiled stylesheet and a SceneStyleTree captured from the same
// scene. Reconstruct the tree when children are added or removed (see SceneStyleTree).
class SceneStyleProvider final : public StyleProvider {
public:
    SceneStyleProvider(const style::CompiledStyleSheet& sheet, style::SceneStyleTree& tree);

    [[nodiscard]] style::ComputedStyle compute(const Node& node) override;
    // Served from the tree's restyle memo while one is open (`begin_restyle`), else a copy.
    [[nodiscard]] const style::ComputedStyle& resolve(const Node& node) override;
    [[nodiscard]] std::optional<style::ComputedStyle> starting_style(const Node& node) override;
    [[nodiscard]] bool has_starting_style() const noexcept override;
    [[nodiscard]] const style::FontFeatureValuesTable* font_feature_values() const override;
    [[nodiscard]] std::optional<style::ComputedStyle>
    compute_pseudo_element(const Node& node, std::string_view element,
                           const style::ComputedStyle& element_style) override;
    [[nodiscard]] std::optional<std::string> marker_content(const Node& node,
                                                            std::string_view content) override;

    // Brackets one restyle: every node resolves once, from its parent's memoised style.
    void begin_restyle(bool keep_entries = false);
    void end_restyle();

private:
    const style::CompiledStyleSheet* sheet_ = nullptr;
    style::SceneStyleTree* tree_ = nullptr;
};

struct PaintStats {
    // Nodes that painted their own visuals (a cache hit replays instead of counting). A culled node
    // is counted in `culled_nodes`, including the ones whose style was resolved to decide the clip.
    std::size_t nodes = 0;
    std::size_t backgrounds = 0;     // background quads emitted
    std::size_t borders = 0;         // border edge quads emitted
    std::size_t hidden_subtrees = 0; // invisible roots skipped (their subtrees are not visited)
    std::size_t clips = 0;           // overflow clips pushed (rounded or rectangular)
    std::size_t texts = 0;           // text runs emitted (non-empty PaintData)
    std::size_t vectors = 0;         // embedded-vector draws emitted (PaintKind::Vector)
    std::size_t images = 0;          // raster-image draws emitted (PaintKind::Image)
    std::size_t gradients = 0;       // linear-gradient fills emitted
    std::size_t shadows = 0;         // box-shadow primitives emitted (one per shadow layer)
    // text-shadow primitives emitted (one per offset copy of a run, issue #616). A blurred shadow
    // is a bounded stack of copies, so this counts copies, not declarations.
    std::size_t text_shadows = 0;
    std::size_t transforms = 0; // nodes painted in their own transformed frame
    std::size_t paths = 0;      // path draws emitted by hosted content (issue #1723)
    std::size_t backdrops = 0;  // glass backdrop draws emitted
    std::size_t scrollbars = 0; // overlay scrollbar thumbs emitted
    // Paint-pass culling (issue #487): nodes whose own emission could not reach the cull rect and
    // was skipped, and of those, how many were clipping parents whose whole subtree was skipped.
    // Both are zero for an unculled paint.
    std::size_t culled_nodes = 0;
    std::size_t culled_subtrees = 0;
    // Mask layers (issue #617) whose repeat needed more than 256 tiles, so only the first 256 were
    // drawn. Zero for a mask that fits; a non-zero count means a mask-size that is too small.
    std::size_t mask_layers_truncated = 0;
    // Background layers (issue #1883 slice 5) whose geometry repeat needed more than 256 tiles,
    // so only the first 256 were drawn. Zero when every layer fits or is on the fast path.
    std::size_t background_layers_truncated = 0;
    // Layers the sink composited from pixels it retained (issue #617): their box, children and mask
    // were not emitted, so their nodes are counted in neither `nodes` nor the draw counters.
    std::size_t retained_layers = 0;
    // Layers the pass opened because the promotion policy chose the node (issue #967), whether the
    // sink then held its pixels or recorded them. Zero without a `LayerPromotion`.
    std::size_t promoted_layers = 0;
    // Layers the pass opened for the node's own style (mask, filter, group opacity), retained or
    // not; a promoted layer is not counted. The promotion policy refuses a subtree with one inside.
    std::size_t layers = 0;
};

// Read-only, paint-only override of a node's visual state, used by fixed-step interpolation
// (ui/frame_interpolation.hpp). The pass applies it to its own copy of the computed style and to
// the transform it paints with. The scene graph is never touched: Node::bounds()/transform(),
// Node::world_bounds()/hit_test(), dirty flags, damage, and layout keep the tick geometry, so a
// render between ticks can never move a box or make hit testing disagree with layout.
class PaintView {
public:
    virtual ~PaintView() = default;

    // Local transform (around the node's own box origin, the shape Node::set_transform takes) to
    // paint with instead of Node::transform(). Nullopt paints the node's authoritative transform.
    // Inside an overridden subtree, painted descendants compose from this matrix, so a translated
    // node moves its children rigidly.
    [[nodiscard]] virtual std::optional<rendering::rhi::Mat3>
    local_transform(NodeId node) const = 0;

    // Overrides the paint-visible properties of `style` that this view knows for `node`, in place.
    // The paint pass reads colors and opacity from the result; nothing is written back to the
    // scene.
    virtual void overlay_style(NodeId node, style::ComputedStyle& style) const = 0;

    // False when `overlay_style` would leave `node`'s style untouched, so the paint pass can read
    // a cached style by reference instead of copying it to overlay nothing.
    [[nodiscard]] virtual bool overlays(NodeId /*node*/) const {
        return true;
    }
};

// Per-node content hook (issue #1112): lets an owner draw caller-owned content (a chart's texture
// quads) in the node's own paint slot - after its background and borders, inside its overflow clip,
// before its children - so z-order, siblings and overlays treat it like any other content. It is
// called only when the node is painted (not on a per-node cache hit or a draw-list replay): what it
// emits through `sink` is recorded into those caches, texture draws included, so the owner must
// mark the node paint-dirty whenever the content changes or a borrowed texture is replaced.
class NodePaintHook {
public:
    virtual ~NodePaintHook() = default;
    // `border_box` is in the sink's current space (a transformed node paints in its own frame) and
    // `opacity` is the effective opacity. Must be a no-op for a node it does not host.
    virtual void paint_node_content(const Node& node, const rendering::rhi::Rect& border_box,
                                    float opacity, PaintSink& sink) const = 0;
};

// Optional per-paint context. Both caches are caller-owned (paint frame/sink) and deliberately not
// global singletons: pass the same instances across frames to reuse wrapped line boxes and per-node
// paint records. Null means every paint recomputes text layout / re-emits every node (the uncached
// path, byte-identical to the pre-cache pass). `text_metrics_source` selects the wrap measurement
// source: null = the deterministic stub (existing goldens/tests byte-identical), or a caller-owned
// `PaintTextMetricsSource` (for example `FontPaintTextMetrics` for real FreeType metrics + HarfBuzz
// advances). Its id is part of both cache keys, so sources never mix. `paint_cache` records one
// node's own sink calls and replays them while the node is clean and its sink-space mapping,
// payload, clip stack and context are unchanged (see paint_cache.hpp); it is bypassed entirely when
// `view` is set.
struct PaintContext {
    TextLayoutCache* text_layout_cache = nullptr;
    PaintCache* paint_cache = nullptr;
    // Retained draw list per clean subtree (issue #476, subtree_paint_cache.hpp). Used only when
    // the per-node cache is also in use; null paints every subtree by walking it.
    SubtreePaintCache* subtree_cache = nullptr;
    // Whether this paint may record and replay subtree lists. A paint that does not (a partial
    // repaint culled to a moving damage box) must still be given the store: every dirty subtree it
    // visits drops its list, so a later full repaint cannot replay a list that predates the change.
    bool retain_draw_list = true;
    // Memoises the `background-image` parse per style identity (issue #733 item 2): the value is
    // re-parsed for every painted node on every frame otherwise. Null parses per call, which is the
    // uncached path and produces identical output.
    BackgroundLayerCache* background_layers = nullptr;
    // Memoises `<source media>` parses for responsive images (#1299 decision 4). Keyed by the
    // authored query text, so one list shared by many rows parses once. Null parses per candidate,
    // which is the uncached path and produces identical output.
    ImageMediaQueryCache* image_media = nullptr;
    // The media snapshot a responsive image's `<source media>` queries are evaluated against. The
    // host routes `@media` and this field through one writer, so a breakpoint, a theme switch and a
    // DPR change re-select together; the default is the stylesheet default (1280x720, light).
    style::MediaContext media;
    const PaintTextMetricsSource* text_metrics_source = nullptr;
    // Whether a `list-style-image` asset can be drawn (docs/design/list-style-image.md): a marker
    // whose image is not available falls back to its `list-style-type`, as CSS does. Null assumes
    // every named asset loads, so a context that does not wire it paints the image and a missing
    // asset is the sink's documented no-op.
    bool (*marker_image_available)(const void* user, std::string_view asset) = nullptr;
    const void* marker_image_user = nullptr;
    // Style provider used to resolve the run style of inline-span child nodes (issue #229). Null
    // falls back to the parent's style for every run; `paint_scene` fills it with its own provider,
    // so direct callers only need to leave it alone.
    StyleProvider* styles = nullptr;
    // Device scale used for caret width (1 px at scale 1, 2 px at scale >= 2) and future
    // decoration metrics. Defaults to 1 so tests/goldens are unchanged.
    float device_scale = 1.0f;
    // Adaptive quality's first ladder position (performance.md section 6.1, #147): paint optional
    // effects in a cheaper form. Today that is the blurred box-shadow stack, which keeps its box,
    // reach and colour but is emitted with fewer concentric layers. Painted reach never changes, so
    // damage stays valid. False paints at full quality.
    bool reduce_effects = false;
    // Glass (docs/specs/glass-v1.md sections 2, 3, 5, 8). `high_contrast` is the accessibility rule
    // of section 3: the engine ignores `backdrop-filter` entirely and the stylesheet's opaque
    // fallback shows. `glass` carries the configured cost limits so the emitted sigma and the
    // half-resolution decision match the runtime config instead of a hard-coded default.
    bool high_contrast = false;
    // Window-level permission for LCD text: the resolved policy is `LcdWhenEligible`, which already
    // implies an opaque window and a known horizontal-stripe panel. The pass narrows it per node
    // (opacity 1, translate-only, not animated) before a run is marked `TextDraw::lcd`. False is
    // the golden and every pre-LCD behaviour.
    bool lcd_text = false;
    // Isolate a faded group (issue #227, docs/design/gpu/offscreen-layers.md section 5.2): a node
    // with `opacity` below 1 and children paints as one offscreen layer composited once, so
    // overlapping children fade as a single image (CSS group opacity) instead of each primitive
    // carrying the ancestor product. Only a sink that reports supports_layers() sees layers; every
    // other sink, and a culled node, keeps the non-isolated rule of paint-pass.md 14.1. False (the
    // default) is every golden and every pre-layer behaviour.
    bool isolate_group_opacity = false;
    // Retained layers (issue #617, docs/design/gpu/offscreen-layers-retention.md): a masked,
    // filtered or isolated-opacity node asks the sink whether it holds the node's pixels before it
    // paints, and skips its whole subtree when it does. Needs the per-node cache and no PaintView
    // (both fingerprint what the key covers). Off by default: only a sink that retains layers
    // (Batched2DSink on a renderer with the offscreen pool) answers yes, so it changes nothing
    // else.
    bool retain_layers = false;
    // Folded into every retained-layer key: the owner bumps it when anything the key and the dirty
    // flags cannot see may have changed (a style generation, a frame painted without the pass).
    std::uint64_t retain_epoch = 0;
    // Generic layer promotion (issue #967): a clean, expensive, big container with no glass inside
    // takes the retained-layer path too. Null (the default) promotes nothing and paints exactly as
    // before. Needs `retain_layers`, and is ignored while `lcd_text` is on (a layer cannot carry
    // LCD text). The policy is owned by the caller so its history outlives one frame.
    LayerPromotion* layer_promotion = nullptr;
    rendering::gpu::GlassLimits glass{};
    // Optional paint-only visual override (fixed-step interpolation). Null paints the scene's
    // authoritative visual state. The view never mutates the scene.
    const PaintView* view = nullptr;
    // Content hook for hosted nodes (NodePaintHook); null paints nothing extra.
    const NodePaintHook* node_hook = nullptr;
    // Shared-element snapshot capture (ADR-139, element-transitions-v1 section 4.3): node ids
    // whose whole subtrees are omitted from this paint. Null/0 paints everything. The root capture
    // of a view transition passes the ids of the named nodes whose snapshot stands in for them, so
    // a shared element is not drawn twice; a subtree snapshot passes none.
    const NodeId* omit_nodes = nullptr;
    std::size_t omit_count = 0;
    // Paint-pass culling (issue #487). A world-space rect - the coordinates of Node::world_bounds()
    // - that bounds everything the paint can show; the frame pipeline sets it to the redraw plan's
    // scissor bounding box. A node whose painted reach (border box grown by the synced box-shadow
    // outsets, three glass sigmas and a pixel of anti-aliasing slack) misses it skips style
    // resolution and emission, and a node the pass clips its children to skips the whole subtree.
    // Unset paints everything, byte-identical to before this field existed.
    //
    // Soundness rules (dirty-rendering.md section 6.7): a node that paints in its own transform
    // frame is never culled, a node whose own content can leave its box (an unclipped text payload,
    // whose wrapped lines advance past the content box) only has its children considered, and a
    // subtree is skipped only when the pass actually pushes a clip around those children.
    std::optional<rendering::rhi::Rect> cull;
    // The canvas colour (`canvas_background`): laid over the whole root box before the root paints,
    // so the app's page colour reaches every edge of the window. The caller computes it where the
    // style is already resolved (the host, on a restyle) because the pass itself must not resolve
    // a style for a node it replays from the cache. Unset paints exactly what the scene says.
    std::optional<rendering::rhi::Color> canvas;
};

// Paints the box visuals of a scene subtree: background-color and the four border edges, in
// pre-order (parent before children, children in paint order). The scene is never mutated except
// for inline-span run rectangles (issue #229): a text span's bounds are derived paint data that the
// hit test reads, so `set_span_bounds` stores them without marking a dirty domain.
//
// Coordinates: bounds() are parent-relative and Node::world_bounds() composes their origins,
// transforms, and any ancestor scroll offset into absolute coordinates, so the pass paints that
// rect. Rotation/scale are approximated by the world_bounds() AABB. Scroll containers (see
// Node::scrollable_x/scrollable_y) clip their children to their padding box - the border box inset
// by the painted border widths - through `PaintSink::push_clip`; their children are offset by
// -scroll by the world transform.
//
// Limits (deliberate): no isolated group layers, no percentage/em lengths, and no per-node
// compositing. Opacity is effective opacity: the product of the node's own `opacity` and every
// ancestor's multiplies each primitive the node emits, so children fade with their parent
// (paint-pass.md section 14.1) - without isolation, an overlapping group composites per primitive
// instead of as one layer. Content runs come from PaintData: text (section 10 of the paint-pass
// note) or a single embedded vector asset (section 11) or raster image (section 12), one active
// kind per node.
//
// Paint order per node: background, then the top, right, bottom, and left border edges. A uniform
// non-zero corner radius paints the background as one rounded rect; borders stay plain edge rects,
// so their corners are square over the rounded background. Border styles other than none/hidden are
// painted solid. Unparseable color values and zero-alpha colors are skipped.
PaintStats paint_scene(const Node& root, StyleProvider& styles, PaintSink& sink,
                       const PaintContext& context = {});

// The colour to put in `PaintContext::canvas`. A browser paints the root element's background over
// the entire canvas, and when the root has none, the first child's takes its place (`body`). Here
// the root is the window and its first child the app's root view, so the app's page colour reaches
// every edge of the window however short the content is, without the view's layout changing.
// Opaque colours only; empty when the root paints its own background. It resolves two styles, so
// call it where the style is being resolved anyway. The host latches a full redraw when it changes,
// because the strip it covers is outside every dirty node's damage.
[[nodiscard]] std::optional<rendering::rhi::Color> canvas_background(const Node& root,
                                                                     StyleProvider& styles);

} // namespace tessera::ui::paint
