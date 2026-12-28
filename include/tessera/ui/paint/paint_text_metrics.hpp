// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/text/font_face.hpp"
#include "tessera/ui/text/font_metrics.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::paint {

// Metrics-source id used by the deterministic stub source (the default). It is part of the paint
// text-layout cache key, so stub and real-font line boxes can never mix.
inline constexpr std::uint32_t kStubTextMetricsId = 0;

// The seam between paint's wrapping and the text stack. `layout` returns the line boxes (byte
// ranges, widths, heights, baselines) for a wrapped run; the paint pass emits those boxes verbatim.
//
// The default is `StubPaintTextMetrics`: deterministic stub metrics and the fixed-advance
// `text::layout_text` path, which keeps existing CPU goldens and tests byte-identical. A real-face
// source (`FontPaintTextMetrics`) uses FreeType metrics and HarfBuzz shaping advances, so wrapped
// lines match what the glyph renderer draws.
class PaintTextMetricsSource {
public:
    virtual ~PaintTextMetricsSource() = default;

    [[nodiscard]] virtual std::uint32_t id() const = 0;
    [[nodiscard]] virtual text::FontMetrics metrics(const text::TextStyle& style) const = 0;
    // Advance of one painted run in the same units/rounding the line layout uses, including the
    // `word-spacing` the wrap added for every separator in the run. Used to place caret and
    // selection boundaries inside a line box and to emit the painted segment sequence (paint never
    // shapes the full line again), so summing it over a line's segments equals the line width.
    [[nodiscard]] virtual float advance(std::string_view text,
                                        const text::TextStyle& style) const = 0;
    [[nodiscard]] virtual text::TextLayout
    layout(std::string_view text, const text::TextStyle& style,
           const text::TextConstraints& constraints) const = 0;
    // `layout` without the copy: a source that keeps its results returns the kept one, any other
    // fills `scratch` and returns that. Valid until the source's next layout.
    [[nodiscard]] virtual const text::TextLayout&
    borrow_layout(std::string_view text, const text::TextStyle& style,
                  const text::TextConstraints& constraints, text::TextLayout& scratch) const {
        scratch = layout(text, style, constraints);
        return scratch;
    }
};

class StubPaintTextMetrics final : public PaintTextMetricsSource {
public:
    [[nodiscard]] std::uint32_t id() const override {
        return kStubTextMetricsId;
    }
    [[nodiscard]] text::FontMetrics metrics(const text::TextStyle& style) const override {
        return text::StubFontMetricsProvider{}.metrics(style);
    }
    [[nodiscard]] float advance(std::string_view text,
                                const text::TextStyle& style) const override {
        // The raw advance seam is literal: it must never trim or collapse, because the wrap adds
        // `advance(" ")` for a collapsed run and paint measures that same one-space segment with
        // this call. `word-spacing` is the one addition the wrap and the painted cursor share, so a
        // painted segment sequence sums to the line width; zero it for the literal measure.
        //
        // `text-transform` is applied here, before measuring, so paint advances the transformed
        // glyphs; the literal layout then runs with the transform cleared (the wrap would otherwise
        // apply it a second time) and the separator count uses the same transformed bytes.
        text::TextStyle literal = style;
        literal.white_space = text::WhiteSpace::Pre;
        literal.word_spacing = 0.0f;
        literal.text_transform = text::TextTransform::None;
        std::string transformed;
        std::string_view measured = text;
        if (style.text_transform != text::TextTransform::None) {
            transformed = text::apply_text_transform(text, style.text_transform);
            measured = transformed;
        }
        text::TextConstraints no_wrap;
        no_wrap.wrap = false;
        const float raw = layout(measured, literal, no_wrap).width;
        const float spacing = style.word_spacing > 0.0f ? style.word_spacing : 0.0f;
        return raw + spacing * static_cast<float>(text::word_separator_count(measured));
    }
    [[nodiscard]] text::TextLayout layout(std::string_view text, const text::TextStyle& style,
                                          const text::TextConstraints& constraints) const override {
        return text::layout_text(text, style, metrics(style), constraints);
    }
};

// Real-font source: FreeType line metrics from the loaded face plus HarfBuzz shaping advances for
// the line boxes. `id` must be stable per face/generation and distinct from other sources; the
// caller owns the source and invalidates the cache when the face changes.
class FontPaintTextMetrics final : public PaintTextMetricsSource {
public:
    FontPaintTextMetrics(text::FontFace face, std::uint32_t id);
    // The faces of one family, picked per run by `font-weight` (see `text::WeightedShaper`).
    FontPaintTextMetrics(std::vector<text::FontFace> faces, std::uint32_t id);
    ~FontPaintTextMetrics() override;

    FontPaintTextMetrics(const FontPaintTextMetrics&) = delete;
    FontPaintTextMetrics& operator=(const FontPaintTextMetrics&) = delete;
    FontPaintTextMetrics(FontPaintTextMetrics&&) noexcept;
    FontPaintTextMetrics& operator=(FontPaintTextMetrics&&) noexcept;

    [[nodiscard]] std::uint32_t id() const override;
    [[nodiscard]] text::FontMetrics metrics(const text::TextStyle& style) const override;
    [[nodiscard]] float advance(std::string_view text, const text::TextStyle& style) const override;
    [[nodiscard]] text::TextLayout layout(std::string_view text, const text::TextStyle& style,
                                          const text::TextConstraints& constraints) const override;
    [[nodiscard]] const text::TextLayout& borrow_layout(std::string_view text,
                                                        const text::TextStyle& style,
                                                        const text::TextConstraints& constraints,
                                                        text::TextLayout& scratch) const override;

private:
    [[nodiscard]] float measure_advance(std::string_view text, const text::TextStyle& style) const;

    struct Impl;
    std::unique_ptr<Impl> impl_;
};

// The caret's box for one byte offset, in the same coordinates the painted lines use (relative to
// the content box's top-left).
//
// This is the geometry paint draws, exposed so a platform IME can answer `requestCursorUpdates`
// with the SAME box: an IME that gets a different one places its suggestion strip in the wrong
// place, and the two would drift the moment either changed. `line_x`/`line_top` are the first
// line's origin, which paint already knows (a centred or end-aligned line starts right of the
// content box); a caller with no alignment passes 0.
struct CaretBox {
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

[[nodiscard]] CaretBox caret_box(std::string_view text, const text::TextLayout& layout,
                                 std::size_t byte_offset, const text::TextStyle& style,
                                 const PaintTextMetricsSource& source, float device_scale,
                                 float line_x = 0.0f, float line_top = 0.0f);

} // namespace tessera::ui::paint
