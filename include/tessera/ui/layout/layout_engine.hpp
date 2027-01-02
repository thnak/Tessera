// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/detail/copy_ptr.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/text/size_runs.hpp"
#include "tessera/ui/text/text_feature_runs.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace tessera::ui::text {
class TextMeasureCache;
class TextMeasurer;
} // namespace tessera::ui::text

namespace tessera::ui::layout {

namespace rhi = tessera::rendering::rhi;

// Whether a node's text payload provably paints inside its own content box (issue #490). Layout
// computes it from the same measure paint uses, so the paint-pass cull can trust a text node's box
// instead of refusing every text node. `Unknown` is the default and means "paint must stay
// conservative": a node that paints no text, a node layout could not measure, and a node whose box
// came from a `display: none`/zero-box path all stay `Unknown`.
enum class TextFit : std::uint8_t {
    Unknown,
    Fits,
    Overflows,
};

// The content box of the nearest eligible query container (`container-type: size` or
// `inline-size`) of the node being laid out, as of the last published layout. Container-query
// length units (`cqw`/`cqh`/`cqi`/`cqb`/`cqmin`/`cqmax`) resolve against it; there is deliberately
// no viewport fallback, because a viewport value under a container would be silently wrong
// (docs/specs/stylesheet-v1.md). `height_valid` is false for an `inline-size` container, which
// contains its inline axis only, so the block-axis units are invalid there.
struct ContainerUnits {
    bool valid = false;
    bool height_valid = false;
    float width = 0.0f;
    float height = 0.0f;

    bool operator==(const ContainerUnits&) const = default;
};

// What only some nodes carry: a Text's characters and their inline size runs, the wrap opt-in and
// the list-marker indent, and a table cell's spans. `LayoutInput` is a per-node record held for
// every node of the scene and its size is one cache line (`sizeof_layout_input`), so these sit
// behind one pointer a plain View never allocates.
struct LayoutInputExtras {
    std::string text;
    // Font-size runs of the inline spans of this Text (docs/design/inline-size-runs.md): the same
    // table paint hands the measurer, so a shrunk `sub`/`sup`/`small` is measured as it is drawn.
    text::TextSizeRunsId text_runs{};
    // Per-span OpenType feature runs of this Text (issue #1031): the same table paint hands the
    // measurer, so a span's glyph advances affect the line boxes layout produces.
    text::TextFeatureRunsId text_feature_runs{};
    // The paragraph's own resolved OpenType features (TextStyle::features), already resolved
    // against the sheet's `@font-feature-values` table by the input builder. Layout's measure
    // callback does not see the sheet, so it applies this id instead of re-parsing the style
    // (which would leave a named `font-variant-alternates` unresolved).
    text::FontFeaturesId text_features{};
    // True when the input builder resolved `text_features` against the sheet. Zero is a valid
    // resolved value (no features), so the value alone cannot say whether a reader should apply it
    // over the style's own tableless parse.
    std::uint32_t text_features_set : 1 = 0;
    // Paint's wrap opt-in (`PaintData::wrap == PaintWrap::Wrap`). Layout does not use it for its
    // own boxes - the leaf context decides those - but the text-fit fact must use the very
    // wrap decision paint will, so the caller forwards it here. It is part of the layout-input
    // signature because it changes the fact, which is part of the layout result.
    std::uint32_t text_wrap : 1 = 0;
    // Width of the first-line box a `list-style-position: inside` marker takes at the start of this
    // Text (TextStyle::first_line_indent, docs/design/list-style-inside.md), in sixteenths of a px;
    // `inside_marker` already rounds the box up to that grid, so layout and paint agree exactly.
    std::uint32_t text_indent_q : 16 = 0;
    // The `colspan`/`rowspan` of a table cell and the `span` of a `col`/`colgroup` (ARIA
    // `aria-colspan`/`aria-rowspan`, docs/design/table-layout.md section 2). Columns: 1 is none,
    // at most 255. Rows: 0 spans to the end of the row group, as `rowspan="0"`, at most 127.
    // Larger authored values clamp. Part of the layout signature.
    std::uint32_t col_span : 8 = 1;
    std::uint32_t row_span : 7 = 1;
    // The nearest eligible ancestor container's content box; see `ContainerUnits`. Absent (the
    // common case) until a host resolves it, so this costs a text node a few bytes and every other
    // node nothing.
    ContainerUnits container_units;
};

// What an empty text field's input carries: nothing to draw, but one line to be as tall as, which a
// browser's field is (a zero-width space).
inline constexpr std::string_view kEmptyFieldLine = "\xE2\x80\x8B";

// The text a node's input carries: its own, or the empty field's line.
[[nodiscard]] inline std::string_view input_text(std::string_view text, bool text_field) noexcept {
    return text_field && text.empty() ? kEmptyFieldLine : text;
}

struct LayoutInput {
    LayoutInput() = default;
    LayoutInput(std::uint64_t id_value, style::ComputedStyle style_value,
                std::vector<LayoutInput> child_inputs, std::string text_value = {})
        : id(id_value),
          style(std::move(style_value)),
          children(std::move(child_inputs)) {
        set_text(text_value);
    }

    std::uint64_t id = 0;
    style::ComputedStyle style;
    std::vector<LayoutInput> children;
    // The signature of this subtree as the last pass that visited it computed it (zero: never).
    // A caller that retains the input between passes keeps it so an unchanged subtree can be
    // skipped (`LayoutSignatureBuilder::reuse`). It is derived data and is not part of the input's
    // meaning; `layout_signature` ignores it.
    std::uint64_t subtree_signature = 0;

    // Readers answer the default for a node with no extras and never allocate; a writer of a
    // non-default value creates them.
    [[nodiscard]] const std::string& text() const {
        static const std::string kNone;
        return extras_ ? extras_.get()->text : kNone;
    }
    [[nodiscard]] text::TextSizeRunsId text_runs() const {
        return extras_ ? extras_.get()->text_runs : text::TextSizeRunsId{};
    }
    [[nodiscard]] text::TextFeatureRunsId text_feature_runs() const {
        return extras_ ? extras_.get()->text_feature_runs : text::TextFeatureRunsId{};
    }
    [[nodiscard]] text::FontFeaturesId text_features() const {
        return extras_ ? extras_.get()->text_features : text::FontFeaturesId{};
    }
    [[nodiscard]] bool has_text_features() const {
        return extras_ && extras_.get()->text_features_set != 0;
    }
    [[nodiscard]] bool text_wrap() const {
        return extras_ && extras_.get()->text_wrap != 0;
    }
    [[nodiscard]] std::uint32_t text_indent_q() const {
        return extras_ ? extras_.get()->text_indent_q : 0;
    }
    [[nodiscard]] float text_indent_px() const {
        return static_cast<float>(text_indent_q()) / 16.0f;
    }
    [[nodiscard]] std::uint32_t col_span() const {
        return extras_ ? extras_.get()->col_span : 1;
    }
    [[nodiscard]] std::uint32_t row_span() const {
        return extras_ ? extras_.get()->row_span : 1;
    }
    // The nearest eligible ancestor container's content box, resolved by the host from the last
    // published layout. Default (and for a node with no extras) is "no eligible container", which
    // makes every `cq*` length invalid. Part of the layout signature, because it changes boxes.
    [[nodiscard]] ContainerUnits container_units() const {
        return extras_ ? extras_.get()->container_units : ContainerUnits{};
    }
    void set_container_units(const ContainerUnits& units) {
        if (!units.valid && !extras_) {
            return;
        }
        extras_.ensure().container_units = units;
    }
    // Assigns into the retained string, so a pass over unchanged text copies bytes and allocates
    // nothing.
    void set_text(std::string_view value) {
        if (value.empty() && !extras_) {
            return;
        }
        extras_.ensure().text.assign(value);
    }
    void set_text_runs(text::TextSizeRunsId runs) {
        if (runs == text::TextSizeRunsId{} && !extras_) {
            return;
        }
        extras_.ensure().text_runs = runs;
    }
    void set_text_feature_runs(text::TextFeatureRunsId runs) {
        if (runs == text::TextFeatureRunsId{} && !extras_) {
            return;
        }
        extras_.ensure().text_feature_runs = runs;
    }
    // Records the paragraph's resolved features, including an explicit zero (a table that resolves
    // no alias), which `has_text_features` then distinguishes from "not resolved here".
    void set_text_features(text::FontFeaturesId features) {
        LayoutInputExtras& extras = extras_.ensure();
        extras.text_features = features;
        extras.text_features_set = 1;
    }
    // Resets both the value and the resolved flag without allocating for a node with no extras.
    void clear_text_features() {
        if (extras_) {
            extras_.get()->text_features = text::FontFeaturesId{};
            extras_.get()->text_features_set = 0;
        }
    }
    void set_text_wrap(bool wrap) {
        if (!wrap && !extras_) {
            return;
        }
        extras_.ensure().text_wrap = wrap ? 1U : 0U;
    }
    void set_text_indent_q(std::uint32_t quantized) {
        if (quantized == 0 && !extras_) {
            return;
        }
        extras_.ensure().text_indent_q = quantized;
    }
    void set_col_span(std::uint32_t span) {
        if (span == 1 && !extras_) {
            return;
        }
        extras_.ensure().col_span = span;
    }
    void set_row_span(std::uint32_t span) {
        if (span == 1 && !extras_) {
            return;
        }
        extras_.ensure().row_span = span;
    }

private:
    tessera::detail::CopyPtr<LayoutInputExtras> extras_;
};

struct LayoutViewport {
    LayoutViewport() = default;
    // The three window fields, the form every caller uses. (`container` and `font_size` are
    // per-element and the engine overwrites them.)
    LayoutViewport(float width_value, float height_value, float dpi = 1.0f)
        : width(width_value),
          height(height_value),
          dpi_scale(dpi) {}

    float width = 800.0f;
    float height = 600.0f;
    float dpi_scale = 1.0f;
    // What `em` means for the element being styled: its own computed font size (issue #608).
    // The engine sets it per element; `rem` is always the 16px root.
    float font_size = 16.0f;
    // What `cq*` lengths mean for the element being styled: the nearest ancestor query container's
    // content box, from the last published layout. Like `font_size`, this is per element and the
    // engine overwrites it per node; the base viewport leaves it invalid. `cq*` is never resolved
    // against `width`/`height` above - a viewport fallback under a container is silently wrong.
    ContainerUnits container;
};

// Resolved padding plus border on each side, in logical pixels: the distance from the border box
// to the content box (docs/design/layout-observation.md section 5.3).
struct LayoutInsets {
    float left = 0.0f;
    float top = 0.0f;
    float right = 0.0f;
    float bottom = 0.0f;

    bool operator==(const LayoutInsets&) const = default;
};

struct LayoutBox {
    std::uint64_t id = 0;
    rhi::Rect bounds;
    // Border box is `bounds`; the content box is `bounds` inset by these.
    LayoutInsets content_insets = {};
    // Whether this node's text payload provably stays inside the content box paint uses (the border
    // box minus the `padding-*` longhands, NOT `content_insets`, which also counts the border).
    // `Unknown` unless the node paints text and layout measured it; see `TextFit`.
    TextFit text_fit = TextFit::Unknown;
    // What a scroll container's content extent needs to know about a box (apply_layout): a box
    // that clips keeps its own descendants' overflow to itself, and an out-of-flow box does not
    // carry the scroll container's end padding after it. Both fit the struct's padding.
    bool clips = false;
    bool out_of_flow = false;
    // Declares `overflow: auto|scroll`, so its content size is measured for scrolling.
    bool scroll_container = false;
};

struct LayoutResult {
    std::vector<LayoutBox> boxes;

    // The incremental contract (docs/design/performance-findings.md 3.4i). `LayoutEngine::
    // layout_update` keeps a result alive across frames and rewrites only the boxes that differ,
    // so a consumer that applies every result it is handed can apply only those boxes.
    //   * `changed_all`: every box must be treated as changed. True for a result built by
    //     `layout`, the first update, and any update whose grid content or text cache moved or
    //     whose surviving children changed order; a consumer then applies everything, as before.
    //     Nodes inserted or removed do not set it: the boxes are spliced in or out (ADR-089).
    //   * `changed`: otherwise, the ascending indexes of the boxes that differ from the same
    //     result as the previous update returned it. A box inserted since is listed; a removed one
    //     is simply gone.
    //   * `subtree_boxes[i]`: how many boxes (box `i` included) belong to box `i`'s subtree, so a
    //     consumer walking the scene can step over an unchanged one. Parallel to `boxes` when
    //     `changed_all` is false.
    // (Default member initializers, so `LayoutResult{boxes}` stays warning-free.)
    bool changed_all = true;
    std::vector<std::uint32_t> changed = {};
    std::vector<std::uint32_t> subtree_boxes = {};
    // Names the layout pass that wrote this result; an update only builds on a result it wrote.
    std::uint64_t token = 0;
};

// The layout store's footprint, the ledger ADR-143 section 5 item 6 reports instead of the old
// engine's arena: live nodes, the most that were ever live in this engine, and the bytes of one
// node record (which carries the style, cache, layout and tree links together).
struct LayoutNodeStats {
    std::size_t live_nodes = 0;
    std::size_t peak_live_nodes = 0;
    std::size_t node_bytes = 0;
};

class LayoutEngine {
public:
    // `text_cache_capacity` bounds the text measurement cache. It must comfortably exceed the
    // number of distinct text runs in a scene: the cache is a strict LRU, so a scene with more runs
    // than slots evicts the entry it is about to need again and every layout pass re-measures the
    // whole tree. That cliff is not gradual - at 1,024 labels a size-change frame costs 6,418
    // allocations, at 1,030 it costs 57,108 (issue #735). The default is sized for a large scene
    // rather than a small one, because the failure mode is a 10x regression, not a slow path.
    static constexpr std::size_t kDefaultTextCacheCapacity = 16384;

    explicit LayoutEngine(std::shared_ptr<const text::TextMeasurer> measurer = nullptr,
                          std::size_t text_cache_capacity = kDefaultTextCacheCapacity);
    ~LayoutEngine();

    LayoutEngine(LayoutEngine&&) noexcept;
    LayoutEngine& operator=(LayoutEngine&&) noexcept;
    LayoutEngine(const LayoutEngine&) = delete;
    LayoutEngine& operator=(const LayoutEngine&) = delete;

    [[nodiscard]] LayoutResult layout(const LayoutInput& root,
                                      const LayoutViewport& viewport) const;

    // Lays out like `layout`, but into `result`, which a previous `layout_update` of this engine
    // filled: boxes that did not change are left alone and the ones that did are listed in
    // `result.changed`. Falls back to a whole new result (`changed_all`) whenever it cannot prove
    // the previous one is still the base.
    void layout_update(LayoutResult& result, const LayoutInput& root,
                       const LayoutViewport& viewport) const;

    // Lays out one subtree in isolation, with the subtree root at (0, 0). Used for independent
    // overlays/popups; callers offset the returned boxes into parent coordinates.
    [[nodiscard]] LayoutResult layout_subtree(const LayoutInput& root, std::uint64_t id,
                                              const LayoutViewport& viewport) const;

    [[nodiscard]] std::shared_ptr<text::TextMeasureCache> text_cache() const;

    // The layout store's current footprint (see `LayoutNodeStats`). Diagnostics only: the values
    // are not inputs to layout, and a test or a probe reads them between passes.
    [[nodiscard]] LayoutNodeStats node_stats() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

TESSERA_CACHE_LINE_GROUP(LayoutBox);

} // namespace tessera::ui::layout
