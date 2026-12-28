// SPDX-License-Identifier: MIT

#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/text/freetype_metrics.hpp"
#include "tessera/ui/text/weighted_shaper.hpp"
#include "text_request_cache.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::paint {
struct FontPaintTextMetrics::Impl {
    Impl(std::vector<text::FontFace> faces, std::uint32_t source_id)
        : id(source_id),
          shaper(faces) {
        for (text::FontFace& face : faces) {
            if (face.valid()) {
                metrics_providers.emplace_back(std::move(face));
            }
        }
    }

    // Repainting unchanged text asks the same two questions again, and each answer is a HarfBuzz
    // shape per word. Both caches belong to this source because the faces they answer for do:
    // there is nothing to invalidate, and every caller (window, capture, codegen) gets them.
    static constexpr std::size_t kLayoutEntries = 4096;
    static constexpr std::size_t kAdvanceEntries = 8192;

    std::uint32_t id = 0;
    text::WeightedShaper shaper;
    mutable detail::TextRequestCache<text::TextLayout> layouts{kLayoutEntries};
    mutable detail::TextRequestCache<float> advances{kAdvanceEntries};
    // One per valid face in the shaper's order, so `shaper.index_for(weight)` indexes both.
    std::vector<text::FreeTypeFontMetricsProvider> metrics_providers;
    // The raw advance the wrap asks for: one shape per word and one per interior separator. A
    // paragraph repeats the space and most labels repeat their words, so a lookup (a hash of a few
    // bytes) replaces a HarfBuzz shape (about 0.8 microseconds). Kept apart from `advances`, whose
    // entries include word-spacing and text-transform.
    mutable detail::TextRequestCache<float> raw_advances{kAdvanceEntries};

    [[nodiscard]] float raw_advance(std::string_view text, const text::TextStyle& style) const {
        static const text::TextConstraints kNoConstraints{};
        if (const float* hit = raw_advances.find(text, style, kNoConstraints)) {
            return *hit;
        }
        return raw_advances.insert(text, style, kNoConstraints, shaper.shape(text, style).advance);
    }
};

FontPaintTextMetrics::FontPaintTextMetrics(text::FontFace face, std::uint32_t id)
    : FontPaintTextMetrics(std::vector<text::FontFace>{std::move(face)}, id) {}

FontPaintTextMetrics::FontPaintTextMetrics(std::vector<text::FontFace> faces, std::uint32_t id)
    : impl_(std::make_unique<Impl>(std::move(faces), id)) {}

FontPaintTextMetrics::~FontPaintTextMetrics() = default;

FontPaintTextMetrics::FontPaintTextMetrics(FontPaintTextMetrics&&) noexcept = default;
FontPaintTextMetrics& FontPaintTextMetrics::operator=(FontPaintTextMetrics&&) noexcept = default;

std::uint32_t FontPaintTextMetrics::id() const {
    return impl_->id;
}

text::FontMetrics FontPaintTextMetrics::metrics(const text::TextStyle& style) const {
    if (impl_->metrics_providers.empty()) {
        return {};
    }
    return impl_->metrics_providers[impl_->shaper.index_for(style.font_weight)].metrics(style);
}

float FontPaintTextMetrics::advance(std::string_view text, const text::TextStyle& style) const {
    static const text::TextConstraints kNoConstraints{};
    if (const float* hit = impl_->advances.find(text, style, kNoConstraints)) {
        return *hit;
    }
    return impl_->advances.insert(text, style, kNoConstraints, measure_advance(text, style));
}

float FontPaintTextMetrics::measure_advance(std::string_view text,
                                            const text::TextStyle& style) const {
    // Raw HarfBuzz advance plus the `word-spacing` the wrap added per separator: the painted cursor
    // and the laid-out line use the same additive rule, so their sums agree.
    //
    // `text-transform` is applied before shaping so the advance is the width of the glyphs paint is
    // about to emit (uppercase advances can differ from lowercase in a real face). The mapping is
    // 1:1 in bytes, so callers' source offsets are unchanged.
    std::string transformed;
    std::string_view measured = text;
    if (style.text_transform != text::TextTransform::None) {
        transformed = text::apply_text_transform(text, style.text_transform);
        measured = transformed;
    }
    const float spacing = style.word_spacing > 0.0f ? style.word_spacing : 0.0f;
    return impl_->shaper.shape(measured, style).advance +
           spacing * static_cast<float>(text::word_separator_count(measured));
}

text::TextLayout FontPaintTextMetrics::layout(std::string_view text, const text::TextStyle& style,
                                              const text::TextConstraints& constraints) const {
    text::TextLayout unused; // never filled: this source keeps every result
    return borrow_layout(text, style, constraints, unused);
}

const text::TextLayout&
FontPaintTextMetrics::borrow_layout(std::string_view text, const text::TextStyle& style,
                                    const text::TextConstraints& constraints,
                                    text::TextLayout& /*scratch*/) const {
    if (const text::TextLayout* hit = impl_->layouts.find(text, style, constraints)) {
        return *hit;
    }
    return impl_->layouts.insert(
        text, style, constraints,
        text::layout_text_measured(
            text, style, metrics(style), constraints,
            +[](std::string_view run, const text::TextStyle& run_style, const void* user) {
                return static_cast<const Impl*>(user)->raw_advance(run, run_style);
            },
            impl_.get()));
}

} // namespace tessera::ui::paint
