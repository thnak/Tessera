// SPDX-License-Identifier: MIT
//
// Math functions that need a context (`clamp()`, `min()`, `max()`, `calc()` over viewport,
// container, `em` and `rem` units) in box lengths and `font-size`: layout and the cascade resolve
// them, a window or container resize re-resolves them, and only what depends on the size restyles.
// A box of `height: 1em` shows the computed `font-size` in its bounds.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
namespace perf = tessera::ui::perf;

int failures = 0;

void expect_near(const char* what, float actual, float wanted) {
    if (std::fabs(actual - wanted) > 0.51f) {
        tessera::testing::err() << "length_math: " << what << " is " << actual << ", wanted "
                                << wanted << "\n";
        ++failures;
    }
}

Node& add(Node& parent, std::uint64_t id, const char* cls) {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_element_kind("View");
    node.set_class_name(cls);
    return node;
}

struct Fixture {
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    std::unique_ptr<tessera::app::AppHost> host;

    void start(const tessera::ui::style::CompiledStyleSheet& sheet, float width, float height) {
        tessera::app::HostConfig config;
        config.width = width;
        config.height = height;
        host = std::make_unique<tessera::app::AppHost>(*root, sheet, loop, config);
        frame();
    }
    // Returns the nodes the frame restyled.
    std::uint64_t frame() {
        const auto before = perf::snapshot();
        (void)host->begin_frame(1.0 / 60.0);
        host->end_frame();
        const auto moved = perf::delta(before, perf::snapshot());
        return moved[static_cast<std::size_t>(perf::Counter::StyleNodesResolved)];
    }
    std::uint64_t resize(float width, float height) {
        host->resize(width, height, 1.0f);
        std::uint64_t restyled = frame();
        restyled += frame(); // a container settles within the tick; the second frame is idle
        return restyled;
    }
};

constexpr const char* kBoxes = R"(
.clamp { height: clamp(100px, 50vw, 300px); width: calc(100vw - 40px); }
.min { height: min(10vh, 50px); width: max(10vw, 100px); }
.pad { padding-left: calc(1vw + 2px); height: calc(2 * 1vh + 1rem); }
.inner { width: 10px; height: 10px; }
.neg { height: calc(10px - 5vh); width: 10px; }
.pct { width: calc(100% - 8px); height: 10px; }
.bad { width: calc(10px * 1vw); height: 10px; }
.plain { height: 10px; width: 10px; }
.em { font-size: 20px; height: calc(1em + 1vh); }
)";

void box_lengths(const tessera::ui::style::CompiledStyleSheet& sheet) {
    Fixture f;
    Node& clamped = add(*f.root, 2, "clamp");
    Node& least = add(*f.root, 3, "min");
    Node& padded = add(*f.root, 4, "pad");
    Node& inner = add(padded, 5, "inner");
    Node& negative = add(*f.root, 6, "neg");
    Node& percent = add(*f.root, 7, "pct");
    Node& em = add(*f.root, 8, "em");
    f.start(sheet, 400.0f, 600.0f);
    expect_near("clamp height", clamped.bounds().height, 200.0f);
    expect_near("calc(100vw - 40px)", clamped.bounds().width, 360.0f);
    expect_near("min(10vh, 50px)", least.bounds().height, 50.0f);
    expect_near("max(10vw, 100px)", least.bounds().width, 100.0f);
    expect_near("calc(2 * 1vh + 1rem)", padded.bounds().height, 28.0f);
    expect_near("padding calc(1vw + 2px)", inner.bounds().x - padded.bounds().x, 6.0f);
    expect_near("a negative height clamps to zero", negative.bounds().height, 0.0f);
    expect_near("calc(1em + 1vh)", em.bounds().height, 26.0f);
    expect_near("calc(100% - 8px)", percent.bounds().width, 392.0f);

    const std::uint64_t restyled = f.resize(1000.0f, 400.0f);
    expect_near("clamp height after resize", clamped.bounds().height, 300.0f);
    expect_near("width after resize", clamped.bounds().width, 960.0f);
    expect_near("min() after resize", least.bounds().height, 40.0f);
    expect_near("max() after resize", least.bounds().width, 100.0f);
    expect_near("padding after resize", inner.bounds().x - padded.bounds().x, 12.0f);
    expect_near("calc(1em + 1vh) after resize", em.bounds().height, 24.0f);
    expect_near("calc(100% - 8px) after resize", percent.bounds().width, 992.0f);
    // Box lengths re-resolve in layout: only the root, whose size moved, restyles.
    if (restyled > 1) {
        tessera::testing::err() << "length_math: a resize with viewport box lengths restyled "
                                << restyled << "\n";
        ++failures;
    }
    if (f.frame() != 0) {
        tessera::testing::err() << "length_math: an idle frame restyled\n";
        ++failures;
    }
}

constexpr const char* kFonts = R"(
:root { --title: clamp(12px, 5vw, 40px); }
.probe { height: 1em; width: 10px; }
.vw { font-size: 5vw; }
.clamp { font-size: clamp(12px, 2vw, 40px); }
.token { font-size: var(--title); }
.mixed { font-size: calc(1em + 1vw); }
.shorthand { font: 600 clamp(12px, 3vw, 24px) sans-serif; }
.em { font-size: calc(1em + 4px); }
.half { font-size: 50%; }
.static { font-size: 14px; }
)";

void font_sizes(const tessera::ui::style::CompiledStyleSheet& sheet) {
    Fixture f;
    Node& vw = add(*f.root, 2, "vw");
    Node& vw_probe = add(vw, 3, "probe");
    Node& half = add(vw, 4, "half");
    Node& half_probe = add(half, 5, "probe");
    Node& clamped = add(*f.root, 6, "clamp");
    Node& clamp_probe = add(clamped, 7, "probe");
    Node& token = add(*f.root, 8, "token");
    Node& token_probe = add(token, 9, "probe");
    Node& mixed = add(*f.root, 10, "mixed");
    Node& mixed_probe = add(mixed, 11, "probe");
    Node& shorthand = add(*f.root, 12, "shorthand");
    Node& shorthand_probe = add(shorthand, 13, "probe");
    Node& em = add(*f.root, 14, "em");
    Node& em_probe = add(em, 15, "probe");
    Node& still = add(*f.root, 16, "static");
    Node* last = &still;
    for (std::uint64_t id = 100; id < 140; ++id) {
        last = &add(still, id, "probe");
    }
    f.start(sheet, 400.0f, 600.0f);
    expect_near("font-size: 5vw", vw_probe.bounds().height, 20.0f);
    expect_near("50% of an inherited vw size", half_probe.bounds().height, 10.0f);
    expect_near("font-size: clamp()", clamp_probe.bounds().height, 12.0f);
    expect_near("font-size from a var() token", token_probe.bounds().height, 20.0f);
    expect_near("font-size: calc(1em + 1vw)", mixed_probe.bounds().height, 20.0f);
    expect_near("font shorthand with clamp()", shorthand_probe.bounds().height, 12.0f);
    expect_near("font-size: calc(1em + 4px)", em_probe.bounds().height, 20.0f);
    expect_near("static text", last->bounds().height, 14.0f);

    const std::uint64_t restyled = f.resize(1000.0f, 600.0f);
    expect_near("font-size: 5vw after resize", vw_probe.bounds().height, 50.0f);
    expect_near("inherited child after resize", half_probe.bounds().height, 25.0f);
    expect_near("clamp() after resize", clamp_probe.bounds().height, 20.0f);
    expect_near("var() token after resize", token_probe.bounds().height, 40.0f);
    expect_near("calc(1em + 1vw) after resize", mixed_probe.bounds().height, 26.0f);
    expect_near("shorthand after resize", shorthand_probe.bounds().height, 24.0f);
    // 57 nodes; the 41 under the static subtree and the px-sized ones keep their styles.
    if (restyled == 0 || restyled > 16) {
        tessera::testing::err() << "length_math: a resize restyled " << restyled
                                << " nodes, wanted only the viewport-sized subtrees\n";
        ++failures;
    }
    if (f.frame() != 0) {
        tessera::testing::err() << "length_math: an idle frame restyled\n";
        ++failures;
    }
    if (const auto stale = f.host->verify_incremental()) {
        tessera::testing::err() << "length_math: verify_incremental: " << *stale << "\n";
        ++failures;
    }
}

constexpr const char* kContainer = R"(
.box { container-type: inline-size; width: 50vw; }
.probe { height: 1em; width: 10px; }
.title { font-size: 10cqw; }
.fluid { font-size: clamp(12px, 5cqi, 30px); }
.tall { height: calc(10cqw + 2px); width: min(50cqw, 80px); }
)";

void container_sizes(const tessera::ui::style::CompiledStyleSheet& sheet) {
    Fixture f;
    Node& box = add(*f.root, 2, "box");
    Node& title = add(box, 3, "title");
    Node& title_probe = add(title, 4, "probe");
    Node& fluid = add(box, 5, "fluid");
    Node& fluid_probe = add(fluid, 6, "probe");
    Node& tall = add(box, 7, "tall");
    Node& outside = add(*f.root, 8, "title");
    Node& outside_probe = add(outside, 9, "probe");
    f.start(sheet, 400.0f, 600.0f);
    (void)f.frame();
    expect_near("font-size: 10cqw", title_probe.bounds().height, 20.0f);
    expect_near("font-size: clamp(cqi)", fluid_probe.bounds().height, 12.0f);
    expect_near("height: calc(cqw)", tall.bounds().height, 22.0f);
    expect_near("width: min(cqw)", tall.bounds().width, 80.0f);
    expect_near("no container inherits", outside_probe.bounds().height, 16.0f);

    (void)f.resize(800.0f, 600.0f);
    expect_near("font-size: 10cqw after resize", title_probe.bounds().height, 40.0f);
    expect_near("clamp(cqi) after resize", fluid_probe.bounds().height, 20.0f);
    expect_near("height: calc(cqw) after resize", tall.bounds().height, 42.0f);
    if (f.frame() != 0) {
        tessera::testing::err() << "length_math: an idle container frame restyled\n";
        ++failures;
    }
}

// A sheet with a sibling combinator is not subtree-local, so a child-list change rebuilds the whole
// style tree. The new tree has to see the published container sizes: nothing restyles a container
// that did not resize, so a fallback computed here would stay (Voyage V-40).
constexpr const char* kRebuild = R"(
.box { container-type: inline-size; width: 400px; }
.title { font-size: 10cqw; }
.probe { height: 1em; width: 10px; margin-top: 1em; }
.a + .b { width: 1px; }
)";

void tree_rebuild(const tessera::ui::style::CompiledStyleSheet& sheet) {
    Fixture f;
    Node& box = add(*f.root, 2, "box");
    Node& title = add(box, 3, "title");
    Node& probe = add(title, 4, "probe");
    f.start(sheet, 800.0f, 600.0f);
    (void)f.frame();
    expect_near("font-size: 10cqw before the rebuild", probe.bounds().height, 40.0f);
    (void)add(*f.root, 5, "unrelated");
    (void)f.frame();
    (void)f.frame();
    expect_near("font-size: 10cqw after the rebuild", probe.bounds().height, 40.0f);
    expect_near("margin-top: 1em after the rebuild", probe.bounds().y, 40.0f);
    if (const auto stale = f.host->verify_incremental()) {
        tessera::testing::err() << "length_math: verify_incremental: " << *stale << "\n";
        ++failures;
    }
}

} // namespace

int main() {
    const auto boxes = compile_stylesheet(kBoxes);
    box_lengths(boxes);
    // The one math function with no effect (two lengths multiplied) says so.
    std::size_t diagnosed = 0;
    for (const auto& diagnostic : boxes.diagnostics()) {
        diagnosed += diagnostic.property == "width" ? 1 : 0;
    }
    // `.pct` is not diagnosed: a percentage mixed with px works.
    if (diagnosed != 1) {
        tessera::testing::err() << "length_math: " << diagnosed << " width diagnostics\n";
        ++failures;
    }
    font_sizes(compile_stylesheet(kFonts));
    container_sizes(compile_stylesheet(kContainer));
    tree_rebuild(compile_stylesheet(kRebuild));

    // The compiled blob keeps math values.
    const auto prepared = tessera::ui::style::prepare_stylesheet(kBoxes);
    const auto loaded = tessera::ui::style::load_stylesheet_blob(
        tessera::ui::style::serialize_stylesheet(prepared));
    if (!loaded) {
        tessera::testing::err() << "length_math: the blob did not load: " << loaded.error().message
                                << "\n";
        ++failures;
    } else {
        box_lengths(tessera::ui::style::CompiledStyleSheet(*loaded));
    }
    // The loader's kind range covers the last aggregate kinds (`d` sits below `LengthMath`).
    if (!tessera::ui::style::load_stylesheet_blob(tessera::ui::style::serialize_stylesheet(
            tessera::ui::style::prepare_stylesheet(".p { d: path('M0 0 L1 1'); }")))) {
        tessera::testing::err() << "length_math: a blob with path data did not load\n";
        ++failures;
    }
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "length_math: ok\n";
    return 0;
}
