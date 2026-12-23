// SPDX-License-Identifier: MIT

#include "paint_text_flex.hpp"
#include "tessera/ui/scene/text_wrap.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>

namespace tessera::ui {

namespace {

// How far past the content box the wrap probe may reach before it calls the text "wrapped".
// Layout's measurer and paint's metrics source can round an exact-fit line a hair apart (a pixel
// snap is the documented bound), and such a label must not switch to the multi-line path.
constexpr float kExactFitTolerance = 1.0f;

bool is(const style::ComputedStyle& style, const char* property, std::string_view keyword) {
    const auto id = style::property_id(property);
    if (id == style::PropertyId::Count) {
        return false;
    }
    const style::StyleValue value = style.keyword_or_raw(id);
    return value != nullptr && *value == keyword;
}

// Trimmed, lower-cased value of a computed property; empty when the property is absent. A typed
// keyword is already lower-case and trimmed, so the steady path returns its view without
// allocating; a raw/hand-built value falls back to `storage`.
std::string_view keyword_view(const style::ComputedStyle& style, const char* property,
                              std::string& storage) {
    const auto id = style::property_id(property);
    if (id == style::PropertyId::Count) {
        return {};
    }
    const style::StyleValue value = style.keyword_or_raw(id);
    if (value == nullptr) {
        return {};
    }
    const std::string_view token = *value;
    const bool simple = std::all_of(token.begin(), token.end(), [](char c) {
        constexpr char kDash = '-';
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == kDash;
    });
    if (simple) {
        return token;
    }
    std::size_t first = 0;
    while (first < token.size() && std::isspace(static_cast<unsigned char>(token[first])) != 0) {
        ++first;
    }
    std::size_t last = token.size();
    while (last > first && std::isspace(static_cast<unsigned char>(token[last - 1])) != 0) {
        --last;
    }
    storage.assign(token.substr(first, last - first));
    std::transform(storage.begin(), storage.end(), storage.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return storage;
}
} // namespace

// `start`/`end` are logical keywords: the inline start is the right edge under RTL, so the same
// stylesheet mirrors its text between LTR and RTL (stylesheet-v1 section 11). `left`/`right` stay
// physical; an unknown value (including the unimplemented `justify`) falls back to the logical
// start, as before.
PaintTextAlign computed_text_align(const style::ComputedStyle& style) {
    std::string storage;
    const std::string_view token = keyword_view(style, "text-align", storage);
    if (style::keyword_equals(token, "center")) {
        return PaintTextAlign::Center;
    }
    if (style::keyword_equals(token, "right")) {
        return PaintTextAlign::End;
    }
    if (style::keyword_equals(token, "left")) {
        return PaintTextAlign::Start;
    }
    std::string rtl_storage;
    const bool rtl = style::keyword_equals(keyword_view(style, "direction", rtl_storage), "rtl");
    const bool physical_end = (style::keyword_equals(token, "end")) != rtl;
    return physical_end ? PaintTextAlign::End : PaintTextAlign::Start;
}

std::optional<PaintTextAlign> computed_text_align_last(const style::ComputedStyle& style) {
    std::string storage;
    const std::string_view token = keyword_view(style, "text-align-last", storage);
    if (token.empty() || style::keyword_equals(token, "auto")) {
        return std::nullopt;
    }
    // The same keywords as `text-align`, resolved the same way (logical start/end mirror under
    // RTL). `justify` is not a V1 line effect, so it falls back to the start, like `text-align`.
    if (style::keyword_equals(token, "center")) {
        return PaintTextAlign::Center;
    }
    if (style::keyword_equals(token, "right")) {
        return PaintTextAlign::End;
    }
    if (style::keyword_equals(token, "left")) {
        return PaintTextAlign::Start;
    }
    std::string rtl_storage;
    const bool rtl = style::keyword_equals(keyword_view(style, "direction", rtl_storage), "rtl");
    return (style::keyword_equals(token, "end")) != rtl ? PaintTextAlign::End
                                                        : PaintTextAlign::Start;
}

float aligned_line_x(PaintTextAlign align, float content_left, float content_width,
                     float line_width) {
    float x = content_left;
    if (align == PaintTextAlign::Center) {
        x += (content_width - line_width) * 0.5f;
    } else if (align == PaintTextAlign::End) {
        x += content_width - line_width;
    }
    // A line wider than its box overflows from the start edge, as a browser's does.
    return x < content_left ? content_left : x;
}

float field_scroll_x(float stored_scroll_x, float caret_x, float line_width, float content_width) {
    const float maximum = std::max(0.0f, line_width - content_width);
    float scroll = std::clamp(stored_scroll_x, 0.0f, maximum);
    if (caret_x < scroll) {
        scroll = caret_x;
    } else if (caret_x > scroll + content_width) {
        scroll = caret_x - content_width;
    }
    return std::clamp(scroll, 0.0f, maximum);
}

FlexTextCentering flex_text_centering(ElementKind element_kind, const style::ComputedStyle& style) {
    FlexTextCentering result;
    if (element_kind != ElementKind::Text ||
        !(is(style, "display", "flex") || is(style, "display", "inline-flex"))) {
        return result;
    }
    const bool column =
        is(style, "flex-direction", "column") || is(style, "flex-direction", "column-reverse");
    const bool justify = is(style, "justify-content", "center");
    const bool align = is(style, "align-items", "center");
    result.horizontal = column ? align : justify;
    result.vertical = column ? justify : align;
    return result;
}

bool text_wraps(ElementKind element_kind, const PaintData& data, text::WhiteSpace white_space,
                const paint::PaintTextMetricsSource& metrics, const text::TextStyle& style,
                float content_width, float content_height, paint::TextLayoutCache* layout_cache) {
    if (!paint_wraps(element_kind, data) || !text::white_space_wraps(white_space)) {
        return false;
    }
    // An explicit `Wrap` in a box with room for two lines needs no probe. A one-line box does: it
    // can be snapped narrower than the measured line by a fraction of a pixel, which must not break
    // the last glyph onto a second line (a Markdown table cell did).
    if (data.wrap == PaintWrap::Wrap && content_height >= style.font_size * 2.0f) {
        return true;
    }
    // The box height used to be the only signal, on the theory that layout gives a wrapped text a
    // multi-line box. Layout can measure a multi-line wrap and then have the box's height shrunk by
    // its parent (a column `Stack`/card with a height budget and a shrinkable child), so the height
    // says nothing about the wrap (issue #1252 item 3). Ask the wrap itself at the content width
    // layout measured.
    //
    // The width is probed one pixel over the box: layout's measurer and paint's metrics source can
    // disagree by a hair on an exact-fit line (the same reason the height test below exists), and a
    // label measured as one line must keep its one-run fast path rather than switch to the wrapped
    // path over a rounding difference.
    text::TextConstraints constraints;
    constraints.wrap = true;
    constraints.max_width = content_width + kExactFitTolerance;
    // Through the caller's layout cache when lent (the wrapped paint path already consults it):
    // the probe re-measures the same paragraph every frame otherwise, and its wrap vectors were
    // the alloc-budget regression of #1684. max_lines 0: the probe needs the true line count.
    // Bound by reference, never copied: the cached branch returns a reference into the cache (a
    // by-value copy allocates the line-box vector every repaint -- the +4 allocations/frame
    // `card-grid/paint-dirty` measured 13 against its 9 budget after P6-part-1 routed the other
    // probes through pointers but left this one by value), and the uncached branch moves the
    // fresh layout into the local. The reference is read only here, before any further cache
    // call can insert or evict.
    text::TextLayout local_probe;
    const text::TextLayout* probe = nullptr;
    if (data.text.empty()) {
        probe = &local_probe;
    } else if (layout_cache != nullptr && layout_cache->enabled()) {
        probe = &layout_cache->get(data.text, style, constraints, metrics, 0);
    } else {
        local_probe = metrics.layout(data.text, style, constraints);
        probe = &local_probe;
    }
    if (probe->lines.size() > 1) {
        return true;
    }
    // A single measured line in a box with room for several keeps painting through the wrapped
    // path, exactly as before; only the height proxy for a genuinely wrapped text is gone.
    if (!probe->lines.empty()) {
        return content_height >= probe->lines.front().height * 1.5f;
    }
    text::TextConstraints one_line;
    one_line.wrap = false;
    // Keyed through the pipeline cache (max_lines 0: the height probe needs the true line).
    text::TextLayout local_fallback;
    const text::TextLayout* fallback_ptr = nullptr;
    if (layout_cache != nullptr && layout_cache->enabled()) {
        fallback_ptr = &layout_cache->get("x", style, one_line, metrics, 0);
    } else {
        local_fallback = metrics.layout("x", style, one_line);
        fallback_ptr = &local_fallback;
    }
    const text::TextLayout& fallback = *fallback_ptr;
    return fallback.lines.empty() || content_height >= fallback.lines.front().height * 1.5f;
}

} // namespace tessera::ui
