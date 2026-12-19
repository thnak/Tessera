// SPDX-License-Identifier: MIT
//
// Text repaint allocation probe (audit F1, Campaign loop P6-part-1). The alloc-budget scenes run
// on the deterministic text stub, which undercounts the paint text-layout term: every repaint
// builds fresh TextLayout line-box vectors at the single-line/flex probe, the no-wrap fast path,
// the field-decoration path, spanned text, text-field geometry, and list markers, bypassing the
// TextLayoutCache the wrapped path consults (#1691). This probe counts global operator new calls
// per repaint of each site shape with the REAL shaping path (HarfBuzz via FontPaintTextMetrics),
// so the before/after cost of routing those sites through the cache is visible in one run.
//
// Usage: text_repaint_alloc_probe <font.ttf> [warm paints] [measured paints]
// No font path: prints a skip line and exits 0, like text_paint_probe. Never add a system font
// to CI; pass any local font explicitly. Measurement only, never a test.

// GCC at -O3 inlines the replaced operator new/delete pair into std::make_unique and then flags the
// free() inside our operator delete; the pair is intentionally malloc/free. Same suppression, and
// the same reason, as frame_alloc_probe.cpp / alloc_per_frame_tests.cpp.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC diagnostic ignored "-Wmismatched-new-delete"
#endif

#include "tessera/detail/aligned_alloc.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/paint/text_field_geometry.hpp"
#include "tessera/ui/paint/text_layout_cache.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/text/font_face.hpp"

#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <new>
#include <string>
#include <utility>
#include <vector>

namespace {

bool g_counting = false;
std::size_t g_allocations = 0;

void count() {
    if (g_counting) {
        ++g_allocations;
    }
}

} // namespace

void* operator new(std::size_t size) {
    count();
    if (void* p = std::malloc(size == 0 ? 1 : size)) {
        return p;
    }
    throw std::bad_alloc();
}

void operator delete(void* pointer, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}

void operator delete(void* pointer, std::size_t, std::align_val_t) noexcept {
    tessera::detail::aligned_release(pointer);
}
void* operator new(std::size_t size, std::align_val_t alignment) {
    count();
    return tessera::detail::aligned_allocate(size, alignment);
}
void* operator new(std::size_t size, const std::nothrow_t&) noexcept {
    count();
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size, const std::nothrow_t&) noexcept {
    count();
    return std::malloc(size == 0 ? 1 : size);
}
void* operator new[](std::size_t size) {
    return ::operator new(size);
}
void operator delete(void* p) noexcept {
    std::free(p);
}
void operator delete[](void* p) noexcept {
    std::free(p);
}
void operator delete(void* p, std::size_t) noexcept {
    std::free(p);
}
void operator delete[](void* p, std::size_t) noexcept {
    std::free(p);
}

namespace {

using tessera::ui::Node;
using tessera::ui::PaintData;
using tessera::ui::TextDecoration;
namespace paint = tessera::ui::paint;

class QuietSink final : public paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const paint::TextDraw& run) override {
        ++runs;
        bytes += run.text.size();
    }
    std::size_t runs = 0;
    std::size_t bytes = 0;
};

class FixedStyle final : public paint::StyleProvider {
public:
    explicit FixedStyle(bool flex_centre = false) {
        style_.set("color", "#e2e8f0");
        style_.set("font-size", "14px");
        if (flex_centre) {
            style_.set("display", "flex");
            style_.set("align-items", "center");
        }
    }
    tessera::ui::style::ComputedStyle compute(const Node&) override {
        return style_;
    }

private:
    tessera::ui::style::ComputedStyle style_;
};

// One row of the scene: a single node painted alone in its own root, so the count is the site's
// term only. `warm` runs first (cache fills, shaper caches warm), then the measured paints run
// with the counter on; the printed number is allocations per repaint.
struct Row {
    const char* name;
    std::unique_ptr<Node> root;
    Node* node = nullptr;
};

Row make_row(const char* name, std::unique_ptr<Node> root, Node* node) {
    return Row{name, std::move(root), node};
}

std::unique_ptr<Node> fresh_root(float height) {
    auto root = std::make_unique<Node>(1);
    root->set_bounds({0, 0, 420, height});
    return root;
}

Node& add_child(Node& root, std::uint64_t id, float y, float height) {
    Node& child = root.add_child(std::make_unique<Node>(id));
    child.set_bounds({0, y, 360, height});
    return child;
}

PaintData text_payload(std::string text) {
    PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = std::move(text);
    return data;
}

void measure(const Row& row, paint::StyleProvider& styles, paint::PaintContext& context,
             QuietSink& sink, int warm, int paints) {
    for (int i = 0; i < warm; ++i) {
        paint::paint_scene(*row.root, styles, sink, context);
    }
    g_allocations = 0;
    g_counting = true;
    sink.runs = 0;
    sink.bytes = 0;
    for (int i = 0; i < paints; ++i) {
        paint::paint_scene(*row.root, styles, sink, context);
    }
    g_counting = false;
    std::printf("%-24s %8zu\",\n", row.name, g_allocations / static_cast<std::size_t>(paints));
    (void)sink;
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::puts("text_repaint_alloc_probe: skipped (usage: text_repaint_alloc_probe <font.ttf> "
                  "[warm paints] [measured paints])");
        return 0;
    }
    const int warm = argc > 2 ? std::atoi(argv[2]) : 3;
    const int paints = argc > 3 ? std::atoi(argv[3]) : 25;
    auto face = tessera::ui::text::FontFace::load_from_file(argv[1]);
    if (!face) {
        std::puts("text_repaint_alloc_probe: skipped (cannot load font)");
        return 0;
    }
    paint::FontPaintTextMetrics metrics(*face, 1);
    paint::TextLayoutCache cache;
    // One cache shared across rows (the pipeline-owned shape); rows run sequentially.
    paint::PaintContext context;
    context.text_metrics_source = &metrics;
    context.text_layout_cache = &cache;

    const std::string wrapped = "The quick brown fox jumps over the lazy dog repeatedly";
    const std::string single = "Row 7: the quick brown fox";

    // single_line: a one-line Text whose wrap decision is PaintWrap::Default, so paint probes the
    // wrap (paint_text_flex) and then takes the no-wrap fast path: probe + fast path.
    {
        auto root = fresh_root(24.0f);
        Node& child = add_child(*root, 2, 0, 24.0f);
        child.set_element_kind("Text");
        child.set_paint_data(text_payload(wrapped));
        FixedStyle styles;
        QuietSink sink;
        measure(make_row("single_line_probe+fast", std::move(root), &child), styles, context, sink,
                warm, paints);
    }
    // flex_vertical: a flex-centred Text leaf takes the paint_text.cpp:135 probe on every paint.
    {
        auto root = fresh_root(48.0f);
        Node& child = add_child(*root, 2, 0, 48.0f);
        child.set_element_kind("Text");
        child.set_paint_data(text_payload(single));
        FixedStyle styles(true);
        QuietSink sink;
        measure(make_row("flex_vertical_probe", std::move(root), &child), styles, context, sink,
                warm, paints);
    }
    // no_wrap: PaintWrap::NoWrap skips the wrap probe entirely; the fast path layout remains.
    {
        auto root = fresh_root(24.0f);
        Node& child = add_child(*root, 2, 0, 24.0f);
        child.set_element_kind("Text");
        PaintData data = text_payload(wrapped);
        data.wrap = tessera::ui::PaintWrap::NoWrap;
        child.set_paint_data(std::move(data));
        FixedStyle styles;
        QuietSink sink;
        measure(make_row("no_wrap_fast_path", std::move(root), &child), styles, context, sink, warm,
                paints);
    }
    // wrapped: the control row, already cached by #1691; proves the counter sees the wired path.
    {
        auto root = fresh_root(72.0f);
        Node& child = add_child(*root, 2, 0, 72.0f);
        child.set_element_kind("Text");
        PaintData data = text_payload(wrapped);
        data.wrap = tessera::ui::PaintWrap::Wrap;
        child.set_paint_data(std::move(data));
        FixedStyle styles;
        QuietSink sink;
        measure(make_row("wrapped_control", std::move(root), &child), styles, context, sink, warm,
                paints);
    }
    // field_decoration: a TextInput with a decoration payload paints through
    // paint_text_decoration (caret + selection), the layout site at its :48.
    {
        auto root = fresh_root(24.0f);
        Node& child = add_child(*root, 2, 0, 24.0f);
        child.set_element_kind("TextInput");
        PaintData data = text_payload("editable value");
        TextDecoration decoration;
        decoration.caret_byte_offset = 5;
        decoration.selection_begin = 2;
        decoration.selection_end = 8;
        data.decoration_mut() = decoration;
        child.set_paint_data(std::move(data));
        FixedStyle styles;
        QuietSink sink;
        measure(make_row("field_decoration", std::move(root), &child), styles, context, sink, warm,
                paints);
    }
    // spanned: a Text with two inline spans (span-resolved styles need a provider that maps the
    // child ids; FixedStyle answers the same style for every node, which still exercises the
    // per-span vectors and the paragraph layout).
    {
        auto root = fresh_root(24.0f);
        Node& child = add_child(*root, 2, 0, 24.0f);
        child.set_element_kind("Text");
        Node& bold = child.add_child(std::make_unique<Node>(3));
        bold.set_bounds({0, 0, 60, 24});
        Node& plain = child.add_child(std::make_unique<Node>(4));
        plain.set_bounds({0, 0, 60, 24});
        PaintData data = text_payload("before bold after");
        data.spans_mut() = {tessera::ui::PaintSpan{3, 7, 11}, tessera::ui::PaintSpan{4, 12, 17}};
        child.set_paint_data(std::move(data));
        FixedStyle styles;
        QuietSink sink;
        measure(make_row("spanned", std::move(root), &child), styles, context, sink, warm, paints);
    }
    // list_marker: an ordered list item; the marker probe lays out "0" per repaint.
    {
        auto root = fresh_root(24.0f);
        Node& child = add_child(*root, 2, 0, 24.0f);
        child.set_element_kind("View");
        child.set_role("listitem");
        FixedStyle styles;
        styles.compute(child).set("list-style-type", "decimal");
        QuietSink sink;
        measure(make_row("list_marker", std::move(root), &child), styles, context, sink, warm,
                paints);
    }
    // field_geometry: no paint; resolve() through text_field_caret_box, the two layouts at
    // text_field_geometry.cpp:79/:97. Counted separately (not through paint_scene).
    {
        auto root = fresh_root(24.0f);
        Node& child = add_child(*root, 2, 0, 24.0f);
        child.set_element_kind("TextInput");
        PaintData data = text_payload("editable value");
        TextDecoration decoration;
        decoration.caret_byte_offset = 5;
        data.decoration_mut() = decoration;
        child.set_paint_data(std::move(data));
        FixedStyle styles;
        const tessera::ui::style::ComputedStyle style = styles.compute(child);
        for (int i = 0; i < warm; ++i) {
            (void)paint::text_field_caret_box(child, style, child.bounds(), 5, &metrics, 1.0f);
        }
        g_allocations = 0;
        g_counting = true;
        for (int i = 0; i < paints; ++i) {
            (void)paint::text_field_caret_box(child, style, child.bounds(), 5, &metrics, 1.0f);
        }
        g_counting = false;
        std::printf("%-24s %8zu\",\n", "field_geometry_caret",
                    g_allocations / static_cast<std::size_t>(paints));
    }
    const paint::TextLayoutCacheStats stats = cache.stats();
    std::printf("cache: hits=%llu misses=%llu entries=%zu bytes=%zu\n",
                static_cast<unsigned long long>(stats.hits),
                static_cast<unsigned long long>(stats.misses), stats.entries, stats.bytes);
    return 0;
}
