// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/cache_line.hpp"
#include "tessera/detail/copy_ptr.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/paint/image_draw.hpp"
#include "tessera/ui/paint/image_load.hpp"
#include "tessera/ui/paint/image_source.hpp"
#include "tessera/ui/paint/image_src.hpp"
#include "tessera/ui/paint/remote_image.hpp"
#include "tessera/ui/scene/boxed_optional.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace tessera::ui {

// Optional app/compiler-supplied paint payload on a scene node (D9). It is intentionally tiny: a
// text run with an optional style override. Visual properties (background, borders, overflow,
// opacity) keep coming from computed style; layout never reads this payload, and changing it marks
// only Paint/Render dirty.
//
// Length rule: at most kMaxTextBytes UTF-8 bytes are stored; longer input is truncated at a UTF-8
// code-point boundary by Node::set_paint_data (documented, no exception).
struct PaintTextStyle {
    // 0 means "use the computed style value"; otherwise the explicit override wins.
    float font_size = 0.0f;
    int font_weight = 0;
    // Empty means "use the computed style color (`color` longhand)".
    std::optional<rendering::rhi::Color> color;

    bool operator==(const PaintTextStyle& other) const {
        if (font_size != other.font_size || font_weight != other.font_weight ||
            color.has_value() != other.color.has_value()) {
            return false;
        }
        if (!color) {
            return true;
        }
        const rendering::rhi::Color& a = *color;
        const rendering::rhi::Color& b = *other.color;
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }
};

enum class PaintKind : std::uint8_t { Text, Vector, Image };

// PaintData image options (embedded PNG/JPEG asset). Mirrors PaintVectorStyle: the payload carries
// the borrowed asset name, optional device-pixel raster size, scale hint, tint and opacity, and the
// active PaintKind selects it (text/vector/image are mutually exclusive per node).
// The rarely set parts of an image payload, boxed in `PaintImageStyle::extras`.
struct PaintImageExtras {
    // Receives the load outcome (`onLoad`/`onError`, #1358). Borrowed: the owner outlives the node.
    paint::ImageLoadObserver* load_observer = nullptr;
    // Network sources (#1300). `remote` is the node's lease holder (`RemoteImageBinding`): shared
    // so a payload copy (a paint-cache key) keeps it valid, and detached by the node when it leaves
    // the tree, which cancels a fetch nobody else wants. Null when no source is a URL.
    std::shared_ptr<paint::RemoteImageHandle> remote;
    // `Image placeholder`: a colour or an embedded asset shown until the image is decoded.
    std::optional<rendering::rhi::Color> placeholder_color;
    std::string_view placeholder_asset;
    // `loading="lazy"`: the fetch starts when the paint pass first reaches the node (near the
    // viewport) instead of when the node is built.
    bool lazy = false;

    bool operator==(const PaintImageExtras& other) const {
        if (load_observer != other.load_observer || remote != other.remote ||
            placeholder_asset != other.placeholder_asset || lazy != other.lazy ||
            placeholder_color.has_value() != other.placeholder_color.has_value()) {
            return false;
        }
        if (!placeholder_color) {
            return true;
        }
        const rendering::rhi::Color& a = *placeholder_color;
        const rendering::rhi::Color& b = *other.placeholder_color;
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }
};

struct PaintImageStyle {
    std::string_view asset;
    std::uint32_t raster_width = 0;
    std::uint32_t raster_height = 0;
    float scale = 0.0f;
    std::optional<rendering::rhi::Color> tint;
    float opacity = 1.0f;
    // `Image decodeSize="original"`: decode at source size instead of display size x DPR.
    bool decode_original = false;
    // CSS `object-fit` for the decoded raster (`Image fit=` / `img object-fit`, issue #1311): how
    // it maps into the content box. `Contain` (the default) fits the whole image inside the box.
    paint::ImageFit fit = paint::ImageFit::Contain;
    // Responsive candidates (#1299 decision 4). Absent (the default) means the node has the single
    // source in `asset`; present means the paint pass picks by the draw's device scale and display
    // width (`select_image_source`) and the sink falls back through the list on a failed load.
    // Boxed so a single-source image's payload keeps its size; a candidate is 24 bytes and the
    // array is fixed at `kMaxImageSources`, so the box is heap-allocated only when a node lists
    // sources.
    BoxedOptional<paint::ResponseSources> sources;
    // The load observer and the network-image options (#1358, #1300), boxed: most images have
    // neither, so a plain image's payload keeps its size (node_ledger `paint_image_style`).
    BoxedOptional<PaintImageExtras> extras;

    // The extras, created on first write.
    [[nodiscard]] PaintImageExtras& extras_mut() {
        return extras ? *extras : extras.emplace();
    }
    [[nodiscard]] paint::ImageLoadObserver* load_observer() const noexcept {
        return extras ? extras->load_observer : nullptr;
    }
    [[nodiscard]] paint::RemoteImageHandle* remote() const noexcept {
        return extras ? extras->remote.get() : nullptr;
    }
    [[nodiscard]] bool lazy() const noexcept {
        return extras && extras->lazy;
    }

    bool operator==(const PaintImageStyle& other) const {
        if (!(extras == other.extras) || asset != other.asset ||
            raster_width != other.raster_width || raster_height != other.raster_height ||
            scale != other.scale || opacity != other.opacity ||
            decode_original != other.decode_original || fit != other.fit ||
            !(sources == other.sources)) {
            return false;
        }
        if (tint.has_value() != other.tint.has_value()) {
            return false;
        }
        if (!tint) {
            return true;
        }
        const rendering::rhi::Color& a = *tint;
        const rendering::rhi::Color& b = *other.tint;
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }
};

// PaintData vector options (embedded SVG asset). The asset name is a BORROWED view, consistent with
// the node metadata rule (generated code passes string literals, whose storage is static); the
// paint pass hands it straight to the sink for the duration of the paint call.
//
// Precedence: `PaintKind` selects the payload that is painted; fields of the other kind are ignored
// (a node is either text or a vector asset, never both). `empty()` follows the active kind.
//
// Raster size:
// - raster_width/height are device pixels; 0 in both means "derive from the content box and the
//   sink's device scale";
// - scale > 0 is an explicit uniform scale multiplier applied to the sink device scale (0 = use the
//   sink default). Explicit raster sizes take precedence over scale-derived sizes.
// Tint multiplies the sampled colors (white opaque by default); its alpha is further multiplied by
// the node opacity and `opacity` (clamped 0..1).
struct PaintVectorStyle {
    std::string_view asset;
    std::uint32_t raster_width = 0;
    std::uint32_t raster_height = 0;
    float scale = 0.0f;
    std::optional<rendering::rhi::Color> tint;
    float opacity = 1.0f;
    // The document paints in white and the node's computed `color` is the tint (an explicit `tint`
    // wins). This is how a `currentColor` `Path` follows its text color (issue #530): ThorVG has no
    // current color of its own, so the synthesized document carries white and the tint colors it.
    bool tint_current_color = false;

    bool operator==(const PaintVectorStyle& other) const {
        if (asset != other.asset || raster_width != other.raster_width ||
            raster_height != other.raster_height || scale != other.scale ||
            opacity != other.opacity || tint_current_color != other.tint_current_color) {
            return false;
        }
        if (tint.has_value() != other.tint.has_value()) {
            return false;
        }
        if (!tint) {
            return true;
        }
        const rendering::rhi::Color& a = *tint;
        const rendering::rhi::Color& b = *other.tint;
        return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
    }
};

// PaintData text options. Precedence is documented in docs/design/paint-pass.md section 10:
// `wrap` is authoritative for the paint pass (computed `white-space: nowrap|pre` can only suppress
// wrapping, never enable it); nullopt `text_align` falls back to computed `text-align`, then Start;
// `max_lines == 0` means unlimited.
enum class PaintWrap : std::uint8_t { NoWrap, Wrap };
enum class PaintTextAlign : std::uint8_t { Start, Center, End };

// Caret/selection decoration for a paint text run. Paint consumes only byte offsets: it resolves
// them to line boxes through the same metrics source/layout the wrap uses, so the paint pass needs
// no edit-buffer knowledge. `selection_begin/end` are a half-open UTF-8 byte range (end may be less
// than begin in the payload; paint normalizes). Newline bytes map to the end of the preceding line;
// a caret at a line break is drawn at the line end (before the break), and a caret at the text end
// is drawn after the last glyph. `blink_phase < 0.5` hides the caret; paint has no timers.
struct TextDecoration {
    std::size_t caret_byte_offset = 0;
    std::size_t selection_begin = 0;
    std::size_t selection_end = 0;
    // The caret blink phase shares the padding after `caret_visible`; the single-line scroll
    // (below) rides in the same hole, so the record keeps its 128-byte ledger ceiling.
    bool caret_visible = true;
    float blink_phase = 1.0f;
    // Horizontal scroll of a single-line field's text window, in logical pixels from the content
    // box's start edge (CSS `scrollLeft` semantics): glyph runs, selection, preedit and caret all
    // paint at `x - scroll_x`, and the node's own `overflow: hidden` clip shows only the window.
    // Zero (the default) is the pre-scroll behaviour byte-for-byte. The runtime owns the value
    // (it follows the caret) and paint only consumes it, like every other offset here; a multiline
    // field wraps onto new lines instead and leaves it at zero.
    float scroll_x = 0.0f;
    // IME preedit (paint-pass.md section 10.2, text-editing-v1 section 12). While composing, the
    // preedit bytes are NOT part of `PaintData::text`: `preedit_begin`/`preedit_end` are the
    // half-open buffer bytes the composition will replace (equal offsets = insertion point) and
    // `preedit_text` holds the uncommitted UTF-8 bytes to render at that point. Paint has no timers
    // and never reads the edit controller; `composition_active` gates the descriptor and
    // `preedit_underline` draws the underline under the preedit run (or under the replaced range
    // when `preedit_text` is empty, i.e. the composition is already in the painted text).
    bool composition_active = false;
    std::size_t preedit_begin = 0;
    std::size_t preedit_end = 0;
    bool preedit_underline = true;
    std::string preedit_text;
    // Hint painted (muted, at half the text alpha) while the painted text is empty and no
    // composition is active (issue #1101). It lives here, in the boxed decoration, because
    // PaintData is at its recorded slot budget; the runtime publishes it only while the buffer is
    // empty, so a non-empty field carries none. The caret still draws at the line start over it.
    std::string placeholder;

    [[nodiscard]] bool has_selection() const {
        return selection_begin != selection_end;
    }
    bool operator==(const TextDecoration&) const = default;
};

// Gradient background (V1 linear, issue #613 radial). Stops are clamped to [0,1] and sorted by
// offset; equal offsets keep their input order and the later stop wins at the duplicate sample
// point (documented rule). Interpolation is encoded-space (sRGB bytes, no linearization) - the V1
// sRGB approximation - and the paint pass folds node opacity into each stop's alpha before handing
// the gradient to a sink.
//
// One struct with a shape tag rather than two types: a node paints one background image, and a
// second stop array would grow PaintData past its recorded budget
// (tests/golden/perf/memory_budget.json `paint_slot_bytes`).
struct LinearGradientStop {
    float offset = 0.0f;
    rendering::rhi::Color color;

    bool operator==(const LinearGradientStop& other) const {
        return offset == other.offset && color.r == other.color.r && color.g == other.color.g &&
               color.b == other.color.b && color.a == other.color.a;
    }
};

enum class GradientShape : std::uint8_t {
    Linear,
    Radial,
    // `conic-gradient()` (issue #617): the sweep starts at `from_angle_degrees` and runs clockwise
    // around the payload's centre.
    Conic,
};

// The radial geometry of a gradient payload (issue #613): `center_x`/`center_y` are fractions of
// the node's border box (0.5, 0.5 is the CSS default centre) and `radius_x`/`radius_y` are
// fractions of the box's width/height, so a payload set in code scales with the node instead of
// freezing a pixel size. The paint pass resolves both against the box it paints. A circle has
// `radius_x == radius_y`.
struct RadialGradientGeometry {
    float center_x = 0.5f;
    float center_y = 0.5f;
    float radius_x = 0.5f;
    float radius_y = 0.5f;

    bool operator==(const RadialGradientGeometry&) const = default;
};

struct LinearGradient {
    static constexpr std::size_t kMaxStops = 8;
    std::array<LinearGradientStop, kMaxStops> stops{};
    std::size_t stop_count = 0;
    // A payload is one shape, so the linear angle and the radial geometry share one slot rather
    // than sitting side by side. That keeps `PaintData` inside its recorded budget
    // (tests/golden/perf/memory_budget.json `paint_slot_bytes`). `angle_degrees` uses the CSS
    // convention: 0 = to top, 90 = to right, 180 = to bottom.
    union {
        float angle_degrees;
        RadialGradientGeometry radial;
    };
    // Conic only: the sweep's start angle, measured from 12 o'clock clockwise.
    float from_angle_degrees = 0.0f;
    GradientShape shape = GradientShape::Linear;
    // `repeating-linear-gradient()` / `repeating-radial-gradient()` (issue #613): the authored ramp
    // repeats over the gradient line or radius. The paint pass expands it, so a sink still sees one
    // ordinary stop list.
    bool repeating = false;

    LinearGradient()
        : angle_degrees(180.0f) {}

    [[nodiscard]] bool is_radial() const {
        return shape == GradientShape::Radial;
    }

    bool operator==(const LinearGradient& other) const {
        if (shape != other.shape || stop_count != other.stop_count ||
            repeating != other.repeating) {
            return false;
        }
        if (shape == GradientShape::Radial) {
            if (!(radial == other.radial)) {
                return false;
            }
        } else if (angle_degrees != other.angle_degrees) {
            return false;
        }
        return std::equal(stops.begin(), stops.begin() + stop_count, other.stops.begin());
    }
};

// The radial payload is the same struct with `shape == Radial`; this alias keeps the call sites
// that name the shape readable without a second stop array.
using RadialGradient = LinearGradient;

// One inline span of a `Text` node (issue #229; elements-basic.md section 2.1, ir-v1 section 3.6).
// `node_id` is the span's child scene node, which carries the span class/style/role/onClick;
// `begin` and `end` are its half-open byte range in the parent's concatenated `text`. Spans are
// ordered and non-overlapping, so a byte offset or a line's source range resolves to one span
// slice.
struct PaintSpan {
    std::uint64_t node_id = 0;
    std::size_t begin = 0;
    std::size_t end = 0;

    bool operator==(const PaintSpan&) const = default;
};

// The run table lives in the parent's paint payload; the cap keeps Text nodes allocation-bounded.
inline constexpr std::size_t kMaxPaintSpans = 16;

// What only some text nodes carry: the resolved text style and the inline spans, in one cache-line
// group. A default-styled text with no spans never allocates it.
struct alignas(64) PaintDataTextBlock {
    PaintTextStyle text_style;
    // Inline spans of this text (empty for ordinary text). Ordered by `begin`; the ranges cover the
    // non-empty parts of `text`. Each entry names the child scene node that carries the run style.
    std::vector<PaintSpan> spans;

    bool operator==(const PaintDataTextBlock&) const = default;
};

// What only a vector, an image, a decorated text or a gradient background carries, one group per
// payload so each is a cache line (or two) of its own. A plain text never allocates it.
struct PaintDataRareBlock {
    // Vector payload; only painted when kind == PaintKind::Vector.
    alignas(64) PaintVectorStyle vector;
    // Image payload; only painted when kind == PaintKind::Image.
    alignas(64) PaintImageStyle image;
    // Optional caret/selection decoration (paint-only; the caller derives offsets from the edit
    // model). Absent keeps the previous output byte-identical.
    alignas(64) BoxedOptional<TextDecoration> decoration;
    // Optional gradient background, painted where the background would be (node box, rounded by
    // border-radius) under content/text/vector/image draws. Absent keeps the solid
    // background-color behavior. One payload with a shape tag: a node paints one background image.
    BoxedOptional<LinearGradient> gradient;

    bool operator==(const PaintDataRareBlock&) const = default;
};

// The paint payload of a node: the kind and the text with the fields a text always has in a
// 64-byte core, and the rest behind two copy-on-copy pointers that stay null until a non-default
// value is stored. Readers answer the default without allocating; `..._mut()` creates the block.
struct PaintData {
    static constexpr std::size_t kMaxTextBytes = 4096;
    // Embedded asset names are short by construction; longer names are ignored by the paint pass
    // (never truncated, because truncation would silently paint the wrong asset).
    static constexpr std::size_t kMaxAssetBytes = 256;

    // Whether an image `asset` value can be painted: an embedded name within `kMaxAssetBytes`, or
    // an `https://` URL within `paint::kMaxImageUrlBytes` (#1300). A rejected scheme is still
    // "storable" so the sink sees it and reports the failed source instead of painting nothing.
    [[nodiscard]] static bool image_source_storable(std::string_view src) noexcept {
        if (src.empty()) {
            return false;
        }
        const paint::ImageSrcKind kind = paint::classify_image_src(src);
        return kind == paint::ImageSrcKind::asset ? src.size() <= kMaxAssetBytes
                                                  : src.size() <= paint::kMaxImageUrlBytes;
    }

    PaintKind kind = PaintKind::Text;
    // Wrap opt-in: NoWrap keeps the single-line behavior (V1 default). Wrap uses the content box
    // (border box minus padding) as the wrap width through the shared text-line-box layout.
    PaintWrap wrap = PaintWrap::NoWrap;
    // nullopt uses computed `text-align` (falling back to Start); an explicit value overrides it.
    std::optional<PaintTextAlign> text_align;
    // Maximum emitted lines; 0 means unlimited. Truncation is deterministic (whole computed lines,
    // no ellipsis).
    std::uint32_t max_lines = 0;
    // UTF-8 text. Empty text paints nothing (the node's background/borders still paint).
    std::string text;

    [[nodiscard]] const PaintTextStyle& text_style() const {
        static const PaintTextStyle kNone;
        return text_block_ ? text_block_.get()->text_style : kNone;
    }
    [[nodiscard]] PaintTextStyle& text_style_mut() {
        return text_block_.ensure().text_style;
    }
    [[nodiscard]] const std::vector<PaintSpan>& spans() const {
        static const std::vector<PaintSpan> kNone;
        return text_block_ ? text_block_.get()->spans : kNone;
    }
    [[nodiscard]] std::vector<PaintSpan>& spans_mut() {
        return text_block_.ensure().spans;
    }
    [[nodiscard]] const PaintVectorStyle& vector() const {
        static const PaintVectorStyle kNone;
        return rare_ ? rare_.get()->vector : kNone;
    }
    [[nodiscard]] PaintVectorStyle& vector_mut() {
        return rare_.ensure().vector;
    }
    [[nodiscard]] const PaintImageStyle& image() const {
        static const PaintImageStyle kNone;
        return rare_ ? rare_.get()->image : kNone;
    }
    [[nodiscard]] PaintImageStyle& image_mut() {
        return rare_.ensure().image;
    }
    [[nodiscard]] const BoxedOptional<TextDecoration>& decoration() const {
        static const BoxedOptional<TextDecoration> kNone;
        return rare_ ? rare_.get()->decoration : kNone;
    }
    [[nodiscard]] BoxedOptional<TextDecoration>& decoration_mut() {
        return rare_.ensure().decoration;
    }
    [[nodiscard]] const BoxedOptional<LinearGradient>& gradient() const {
        static const BoxedOptional<LinearGradient> kNone;
        return rare_ ? rare_.get()->gradient : kNone;
    }
    [[nodiscard]] BoxedOptional<LinearGradient>& gradient_mut() {
        return rare_.ensure().gradient;
    }
    [[nodiscard]] bool empty() const {
        if (kind == PaintKind::Vector) {
            return vector().asset.empty() || vector().asset.size() > kMaxAssetBytes;
        }
        if (kind == PaintKind::Image) {
            // A responsive image (#1299) may carry only a candidate list and no `asset`: the paint
            // pass selects from `sources`, so an image with any candidate is not empty. Without
            // this a `srcSet`-only node reports empty and a consumer that keys on `empty()` treats
            // a painted node as having no content.
            if (image().sources.has_value() && !image().sources->empty()) {
                return false;
            }
            return !image_source_storable(image().asset);
        }
        return text.empty() && spans().empty();
    }

    // True when `node_id` is one of this payload's inline span child nodes; the paint pass skips
    // those children and paints their runs as part of this node instead.
    [[nodiscard]] bool has_span(std::uint64_t node_id) const {
        return std::any_of(spans().begin(), spans().end(),
                           [node_id](const PaintSpan& span) { return span.node_id == node_id; });
    }

    // The span containing `offset`, or nullptr when the byte belongs to no attributed run.
    [[nodiscard]] const PaintSpan* span_at(std::size_t offset) const {
        for (const PaintSpan& span : spans()) {
            if (offset >= span.begin && offset < span.end) {
                return &span;
            }
        }
        return nullptr;
    }

    bool operator==(const PaintData& other) const {
        return kind == other.kind && wrap == other.wrap && text_align == other.text_align &&
               max_lines == other.max_lines && text == other.text &&
               text_style() == other.text_style() && spans() == other.spans() &&
               vector() == other.vector() && image() == other.image() &&
               decoration() == other.decoration() && gradient() == other.gradient();
    }

private:
    tessera::detail::CopyPtr<PaintDataTextBlock> text_block_;
    tessera::detail::CopyPtr<PaintDataRareBlock> rare_;
};

TESSERA_CACHE_LINE_GROUP(PaintData);
TESSERA_CACHE_LINE_SLAB_GROUP(PaintDataTextBlock);

} // namespace tessera::ui
