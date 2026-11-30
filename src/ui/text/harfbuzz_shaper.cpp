// SPDX-License-Identifier: MIT

#include "tessera/ui/text/freetype_metrics.hpp"
#include "tessera/ui/text/harfbuzz_shaper.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include <hb.h>

namespace tessera::ui::text {
namespace {

// One shaping buffer per thread, reset before each use. A shape call used to create and destroy
// its own buffer, and the wrap shapes every word and separator of a paragraph, so the first paint
// of a text-heavy page spent most of its time (and nearly all its allocations) building buffers.
// `hb_buffer_reset` returns the buffer to its freshly created state but keeps the arrays it grew.
// Thread-local rather than per shaper: `shape_impl` is const and a shaper may be shared.
struct ShapeBuffer {
    hb_buffer_t* buffer = hb_buffer_create();
    ShapeBuffer() = default;
    ShapeBuffer(const ShapeBuffer&) = delete;
    ShapeBuffer& operator=(const ShapeBuffer&) = delete;
    ~ShapeBuffer() {
        hb_buffer_destroy(buffer);
    }
};

hb_buffer_t* acquire_shape_buffer() {
    thread_local ShapeBuffer holder;
    hb_buffer_reset(holder.buffer);
    return holder.buffer;
}

} // namespace

struct HarfBuzzShaper::Impl {
    FontFace face;
    hb_blob_t* blob = nullptr;
    hb_face_t* hb_face = nullptr;
    hb_font_t* font = nullptr;

    Impl() = default;
    Impl(const Impl&) = delete;
    Impl& operator=(const Impl&) = delete;

    ~Impl() {
        if (font != nullptr) {
            hb_font_destroy(font);
        }
        if (hb_face != nullptr) {
            hb_face_destroy(hb_face);
        }
        if (blob != nullptr) {
            hb_blob_destroy(blob);
        }
    }
};

HarfBuzzShaper::HarfBuzzShaper(FontFace face)
    : impl_(std::make_unique<Impl>()) {
    impl_->face = std::move(face);
    const std::span<const std::uint8_t> bytes = impl_->face.data();
    if (bytes.empty()) {
        impl_.reset();
        return;
    }

    // HarfBuzz reads the same bytes FreeType validated; the blob references the face's buffer,
    // which outlives the shaper.
    impl_->blob = hb_blob_create(reinterpret_cast<const char*>(bytes.data()),
                                 static_cast<unsigned int>(bytes.size()), HB_MEMORY_MODE_READONLY,
                                 nullptr, nullptr);
    impl_->hb_face = hb_face_create(impl_->blob, 0);
    impl_->font = hb_font_create(impl_->hb_face);

    // Positions come out in font units; callers scale them to pixels instead of mutating the
    // font's scale per style.
    const unsigned int upem = hb_face_get_upem(impl_->hb_face);
    hb_font_set_scale(impl_->font, static_cast<int>(upem), static_cast<int>(upem));
}

HarfBuzzShaper::~HarfBuzzShaper() = default;
HarfBuzzShaper::HarfBuzzShaper(HarfBuzzShaper&&) noexcept = default;
HarfBuzzShaper& HarfBuzzShaper::operator=(HarfBuzzShaper&&) noexcept = default;

const FontFace& HarfBuzzShaper::face() const noexcept {
    return impl_->face;
}

ShapedRun HarfBuzzShaper::shape(std::string_view utf8, const TextStyle& style) const {
    return shape_impl(utf8, style, -1);
}

ShapedRun HarfBuzzShaper::shape_directed(std::string_view utf8, const TextStyle& style,
                                         bool right_to_left) const {
    return shape_impl(utf8, style, right_to_left ? 1 : 0);
}

ShapedRun HarfBuzzShaper::shape_with_ranges(std::string_view utf8, const TextStyle& style,
                                            std::span<const FontFeatureRange> ranges) const {
    return shape_impl(utf8, style, -1, ranges);
}

ShapedRun HarfBuzzShaper::shape_impl(std::string_view utf8, const TextStyle& style, int direction,
                                     std::span<const FontFeatureRange> ranges) const {
    ShapedRun run;
    if (impl_ == nullptr || impl_->font == nullptr || utf8.empty() || style.font_size <= 0.0f) {
        return run;
    }

    const float scale = style.font_size / static_cast<float>(hb_face_get_upem(impl_->hb_face));

    hb_buffer_t* buffer = acquire_shape_buffer();
    hb_buffer_add_utf8(buffer, utf8.data(), static_cast<int>(utf8.size()), 0,
                       static_cast<int>(utf8.size()));
    hb_buffer_guess_segment_properties(buffer);
    if (direction >= 0) {
        hb_buffer_set_direction(buffer, direction == 1 ? HB_DIRECTION_RTL : HB_DIRECTION_LTR);
    }
    // Later entries of the same tag win in HarfBuzz, and FontFeatures::set already collapsed
    // duplicates, so the list maps one to one.
    std::array<hb_feature_t, FontFeatures::kMax + kMaxFontFeatureRanges> features{};
    const FontFeatures requested = resolve_font_features(style.features);
    for (std::size_t i = 0; i < requested.count; ++i) {
        features[i] = hb_feature_t{requested.items[i].tag, requested.items[i].value,
                                   HB_FEATURE_GLOBAL_START, HB_FEATURE_GLOBAL_END};
    }
    std::size_t feature_count = requested.count;
    for (const FontFeatureRange& range :
         ranges.first(std::min(ranges.size(), kMaxFontFeatureRanges))) {
        if (range.begin >= range.end || range.begin >= utf8.size()) {
            continue;
        }
        features[feature_count++] = hb_feature_t{
            range.feature.tag, range.feature.value, range.begin,
            std::min<std::uint32_t>(range.end, static_cast<std::uint32_t>(utf8.size()))};
    }
    hb_shape(impl_->font, buffer, features.data(), static_cast<unsigned int>(feature_count));

    unsigned int count = 0;
    const hb_glyph_info_t* info = hb_buffer_get_glyph_infos(buffer, &count);
    const hb_glyph_position_t* positions = hb_buffer_get_glyph_positions(buffer, &count);

    run.right_to_left = hb_buffer_get_direction(buffer) == HB_DIRECTION_RTL;
    run.glyphs.reserve(count);
    for (unsigned int i = 0; i < count; ++i) {
        Glyph glyph;
        glyph.id = info[i].codepoint;
        glyph.cluster = info[i].cluster;
        glyph.advance = static_cast<float>(positions[i].x_advance) * scale;
        glyph.x_offset = static_cast<float>(positions[i].x_offset) * scale;
        glyph.y_offset = static_cast<float>(positions[i].y_offset) * scale;
        run.missing_glyphs += glyph.id == 0 ? 1U : 0U;
        run.advance += glyph.advance;
        run.glyphs.push_back(glyph);
    }

    const FontMetrics metrics = FreeTypeFontMetricsProvider(impl_->face).metrics(style);
    run.ascent = metrics.ascent;
    run.descent = metrics.descent;
    return run;
}

} // namespace tessera::ui::text
