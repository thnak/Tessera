// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/foundation/value/value_fwd.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node_fwd.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/syntax/parser.hpp"

#include <algorithm>
#include <array>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

// Paint-only interpolation between two simulation ticks (docs/design/game-loop.md section 3.1).
//
// The fixed-step loop reports an `alpha` fraction of a step elapsed since the last tick
// (runtime::interpolation_alpha). A render that happens between ticks blends the *previous* and the
// *current* tick sample with that alpha, so motion is smooth at render rate while simulation stays
// deterministic.
//
// Only paint-time visual state is sampled: transform, opacity and colors. Layout boxes, scroll
// offsets that feed layout, and text advances are never part of a sample, so no render-rate pass
// can move a box or change what hit testing sees. The scene graph stays authoritative for geometry.
namespace tessera::ui::frame {

// The interpolated CSS text of the SVG presentation properties (issue #1322). They ride as text
// because paint already reads each one from the computed style (`fill`, `stroke`,
// `stroke-dasharray`, `stroke-dashoffset`), including the `none`/`currentColor` keywords the typed
// paint overlay cannot express on its own. A steady frame stores the sampler's canonical text.
struct SvgPaintSample {
    std::optional<std::string> fill;
    std::optional<std::string> stroke;
    std::optional<std::string> stroke_dashoffset;
    std::optional<std::string> stroke_dasharray;

    [[nodiscard]] bool empty() const noexcept {
        return !fill && !stroke && !stroke_dashoffset && !stroke_dasharray;
    }
};

// One node's paint-only visual state at one simulation tick. Absent fields keep whatever the
// caller's style provider resolved for that node.
struct PaintSample {
    // Local transform around the node's box origin, in the shape Node::set_transform receives.
    std::optional<rendering::rhi::Mat3> transform;
    std::optional<float> opacity; // clamped 0..1
    std::optional<style::ColorRgba> color;
    std::optional<style::ColorRgba> background_color;
    // Border colors in paint order: top, right, bottom, left.
    std::array<std::optional<style::ColorRgba>, 4> border_colors;
    // The paint-only aggregate values (ADR-085 slice 7): shadows, clip-path, background layers and
    // geometry, filters and mask-image, held typed so the paint overlay applies them without
    // re-parsing. Shared with the animation sample that produced them; null when none was sampled.
    // `raw_paint` is the text fallback for a genuinely untyped hole (`var()`, relative unit,
    // `calc()`) and stays null on typed steady frames.
    std::shared_ptr<const style::SampledPaintValues> paint;
    std::shared_ptr<const style::SampledRawPaintValues> raw_paint;
    // The SVG presentation properties from the same tick (issue #1322), applied as style text.
    std::shared_ptr<const SvgPaintSample> svg;
};

// The transform-family values of one node. A sample overrides the ones it animates and keeps the
// rest, which come from the computed style.
struct TransformBasis {
    std::optional<style::TransformValue> transform;
    std::optional<style::TransformOriginValue> origin;
    std::optional<style::TranslateValue> translate;
    std::optional<style::RotateValue> rotate;
    std::optional<style::ScaleValue> scale;
};

using TransformBases = std::unordered_map<NodeId, TransformBasis>;

// What a transform-sampled node painted when it was last damaged: its corners (x0,y0..x3,y3,
// device px), which the suppression distance is measured from, and its subtree's window box.
struct DamagedMotion {
    std::array<float, 8> corners{};
    rendering::rhi::Rect rect{};
};

// Stores `style`'s transform-family values for `node`, or drops its entry when it has none.
void record_transform_basis(TransformBases& bases, NodeId node, const style::ComputedStyle& style);

// The local matrix of a sample that moves a transform-family property, for a `width` x `height`
// box; `basis` takes the sampled values. Empty when the sample moves none.
[[nodiscard]] std::optional<rendering::rhi::Mat3>
sampled_transform_matrix(const std::vector<style::Declaration>& declarations,
                         const style::TransformValue* sampled_transform, TransformBasis& basis,
                         float width, float height);

// A sorted flat map of node id -> sample. std::map allocated a node per entry every tick (and a
// sentinel on MSVC); this keeps its storage across ticks, so a steady animation allocates nothing
// for samples once the vector has grown (issue #701). Same interface the pipeline and tests use.
class PaintSamples {
public:
    using value_type = std::pair<NodeId, PaintSample>;
    using Storage = std::vector<value_type>;
    using iterator = Storage::iterator;
    using const_iterator = Storage::const_iterator;

    [[nodiscard]] iterator begin() {
        return items_.begin();
    }
    [[nodiscard]] iterator end() {
        return items_.end();
    }
    [[nodiscard]] const_iterator begin() const {
        return items_.begin();
    }
    [[nodiscard]] const_iterator end() const {
        return items_.end();
    }
    [[nodiscard]] bool empty() const {
        return items_.empty();
    }
    [[nodiscard]] std::size_t size() const {
        return items_.size();
    }
    void clear() {
        items_.clear();
    }
    void swap(PaintSamples& other) noexcept {
        items_.swap(other.items_);
    }

    [[nodiscard]] iterator find(NodeId node) {
        const iterator at = lower(node);
        return at != items_.end() && at->first == node ? at : items_.end();
    }
    [[nodiscard]] const_iterator find(NodeId node) const {
        const const_iterator at = lower(node);
        return at != items_.end() && at->first == node ? at : items_.end();
    }
    [[nodiscard]] bool contains(NodeId node) const {
        return find(node) != items_.end();
    }
    void erase(NodeId node) {
        if (const iterator at = find(node); at != items_.end()) {
            items_.erase(at);
        }
    }
    [[nodiscard]] const PaintSample& at(NodeId node) const {
        const const_iterator found = find(node);
        if (found == items_.end()) {
            throw std::out_of_range("PaintSamples::at");
        }
        return found->second;
    }
    // Inserts a default sample when absent. Ascending keys, the common case, append in O(1).
    PaintSample& operator[](NodeId node) {
        if (items_.empty() || items_.back().first < node) {
            items_.emplace_back(node, PaintSample{});
            return items_.back().second;
        }
        const iterator at = lower(node);
        if (at != items_.end() && at->first == node) {
            return at->second;
        }
        return items_.emplace(at, node, PaintSample{})->second;
    }

private:
    [[nodiscard]] iterator lower(NodeId node) {
        return std::lower_bound(
            items_.begin(), items_.end(), node,
            [](const value_type& item, NodeId key) { return item.first < key; });
    }
    [[nodiscard]] const_iterator lower(NodeId node) const {
        return std::lower_bound(
            items_.begin(), items_.end(), node,
            [](const value_type& item, NodeId key) { return item.first < key; });
    }

    Storage items_;
};

// Adds the paint-visible declarations of one animation sample to `scene_node`'s entry. A
// `transform`, `translate`, `rotate` or `scale` value is composed with `basis` (the node's static
// values) and resolved against the node's current box; malformed values are ignored. The
// string-valued paint properties
// (`box-shadow`, `text-shadow`, `clip-path`, `background-image`, `background-size`,
// `background-position`, `background-repeat`, `filter`, `backdrop-filter`, `mask-image`) are
// carried verbatim (the sampler already interpolated the blendable ones; the paint pass parses
// them). Layout-feeding and text properties are never captured: a `width` or `font-size` animation
// stays discrete per tick (its owner resolves it through style/layout, not through this sample).
void capture_paint_sample(
    PaintSamples& samples, const Node& scene_node,
    const std::vector<style::Declaration>& declarations,
    const style::TransformValue* sampled_transform = nullptr,
    const std::shared_ptr<const style::SampledPaintValues>& sampled_paint = {},
    const std::shared_ptr<const style::SampledRawPaintValues>& sampled_raw = {},
    TransformBasis* basis = nullptr);

// Blends two consecutive tick samples for a render that is `alpha` of the way from `previous` to
// `current` (alpha is expected in [0, 1]; anything else is clamped). The result has exactly the
// keys of `current`, because the current tick owns which properties are overridden: a property
// sampled on an earlier tick but no longer animated is dropped, not held. A key that is new in
// `current` keeps its current value (there is nothing to blend from), so alpha 0 reproduces
// `previous` for continuing values and `current` for first-tick values.
//
// Transforms blend as translate/scale/rotate components (rotation takes the shorter arc); a matrix
// that cannot be expressed that way (a skew or `matrix()` with a skew) holds the current value.
// Colors blend in sRGB, like the animation sampler.
[[nodiscard]] PaintSamples interpolate_paint_samples(const PaintSamples& previous,
                                                     const PaintSamples& current, double alpha);
// Same blend written into `out`, whose storage is reused (the pipeline keeps one per frame).
void interpolate_paint_samples_into(PaintSamples& out, const PaintSamples& previous,
                                    const PaintSamples& current, double alpha);

// The frame pipeline's paint seam: a read-only view over one frame's interpolated tick samples.
// The paint pass applies it to its local style copy and to the matrix it paints with, so a frame
// between ticks shows the blended visual state while Node::bounds()/transform(), damage and hit
// testing keep the authoritative tick geometry. Never mutates the scene. An empty view paints the
// authoritative state (the pass takes the untouched path), so callers can pass it unconditionally.
class InterpolationPaintView final : public paint::PaintView {
public:
    InterpolationPaintView() = default;
    // Owns `samples`. An empty set makes an empty view (the pass takes the untouched path).
    explicit InterpolationPaintView(PaintSamples samples)
        : owned_(std::move(samples)) {
        view_ = owned_.empty() ? nullptr : &owned_;
    }
    // Borrows samples the caller keeps alive (the pipeline caches one blended set per tick, so
    // building a view per paint allocates nothing, issue #701). It must not outlive them.
    explicit InterpolationPaintView(const PaintSamples* borrowed)
        : view_(borrowed != nullptr && !borrowed->empty() ? borrowed : nullptr) {}

    InterpolationPaintView(const InterpolationPaintView& other)
        : owned_(other.owned_),
          view_(other.view_ == &other.owned_ ? &owned_ : other.view_) {}
    InterpolationPaintView(InterpolationPaintView&& other) noexcept
        : owned_(std::move(other.owned_)),
          view_(other.view_ == &other.owned_ ? &owned_ : other.view_) {}
    InterpolationPaintView& operator=(const InterpolationPaintView&) = delete;
    InterpolationPaintView& operator=(InterpolationPaintView&&) = delete;
    ~InterpolationPaintView() override = default;

    [[nodiscard]] bool empty() const {
        return view_ == nullptr;
    }
    [[nodiscard]] const PaintSamples& samples() const {
        static const PaintSamples kNone;
        return view_ != nullptr ? *view_ : kNone;
    }

    [[nodiscard]] std::optional<rendering::rhi::Mat3> local_transform(NodeId node) const override;
    void overlay_style(NodeId node, style::ComputedStyle& style) const override;
    [[nodiscard]] bool overlays(NodeId node) const override {
        return view_ != nullptr && view_->contains(node);
    }

private:
    PaintSamples owned_;
    const PaintSamples* view_ = nullptr;
};

} // namespace tessera::ui::frame
