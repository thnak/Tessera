// SPDX-License-Identifier: MIT
//
// `calc()`/`min()`/`max()`/`clamp()` that mix a percentage with px, viewport or container units in
// box offsets, sizes, margins and padding: layout resolves them against the containing block and
// again after a resize. Also the paint half of a padding the style cannot resolve alone: text
// starts where layout made room for it.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"
#include "tessera/ui/style/stylesheet/stylesheet_blob.hpp"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;

int failures = 0;

void expect_near(const char* what, float actual, float wanted) {
    if (std::fabs(actual - wanted) > 0.51f) {
        tessera::testing::err() << "calc_percent: " << what << " is " << actual << ", wanted "
                                << wanted << "\n";
        ++failures;
    }
}

Node& add(Node& parent, std::uint64_t id, const char* cls, const char* kind = "View") {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_element_kind(kind);
    node.set_class_name(cls);
    return node;
}

// Where each text run starts: the content box paint gave it.
class TextSink final : public tessera::ui::paint::PaintSink {
public:
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const tessera::ui::paint::TextDraw& run) override {
        tops.push_back(run.rect.y);
        lefts.push_back(run.rect.x);
    }
    std::vector<float> tops;
    std::vector<float> lefts;
};

struct Fixture {
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop{clock};
    std::unique_ptr<tessera::app::AppHost> host;

    Fixture() {
        root->set_element_kind("View");
        root->set_class_name("root");
    }
    void start(const tessera::ui::style::CompiledStyleSheet& sheet, float width, float height) {
        tessera::app::HostConfig config;
        config.width = width;
        config.height = height;
        host = std::make_unique<tessera::app::AppHost>(*root, sheet, loop, config);
        frame();
    }
    TextSink frame() {
        TextSink sink;
        const auto planned = host->begin_frame(1.0 / 60.0);
        if (planned.frame_due) {
            (void)host->paint(sink, true);
        }
        host->end_frame();
        return sink;
    }
    void resize(float width, float height) {
        host->resize(width, height, 1.0f);
        (void)frame();
        (void)frame(); // a container settles within the tick
    }
    void verify(const char* what) {
        if (const auto stale = host->verify_incremental()) {
            tessera::testing::err() << "calc_percent: " << what << ": " << *stale << "\n";
            ++failures;
        }
    }
};

constexpr const char* kBoxes = R"(
.root { width: 100%; height: 100%; }
.stage { container-type: inline-size; position: relative; width: 100%; height: 600px;
         flex-shrink: 0; }
.offset { position: absolute; top: calc(30% + 9cqw); left: calc(50% - 20px);
          width: 10px; height: 10px; }
.corner { position: absolute; right: calc(10% + 1vw); bottom: max(5%, 40px);
          width: 10px; height: 10px; }
.sheet { width: min(100% - 32px, 480px); height: clamp(100px, 50%, 250px); }
.floor { width: max(25%, 150px); height: 10px; min-width: calc(1% + 1px); }
.capped { width: 100%; max-width: calc(50% + 10px); height: 10px; }
.shift { margin-left: calc(10% + 1vw); margin-top: calc(1% + 2px); width: 10px; height: 10px; }
.basis { display: flex; flex-direction: row; width: 100%; height: 10px; }
.grow { flex-basis: calc(25% + 10px); height: 10px; }
.pad { padding-left: calc(5% + 3px); width: 200px; }
.inner { width: 10px; height: 10px; }
.none { height: 10px; width: calc(10% - 5000px); }
.auto { height: calc(50% + 10px); width: 10px; }
.half { height: 50%; width: 10px; }
.host { display: contents; margin-left: calc(10% + 5px); }
.guest { width: 10px; height: 10px; }
.gap { display: flex; flex-direction: column; row-gap: calc(1% + 4px); height: 400px; width: 50px; }
.cell { width: 10px; height: 10px; }
.unsized { width: 100px; }
)";

void boxes(const tessera::ui::style::CompiledStyleSheet& sheet) {
    Fixture f;
    Node& stage = add(*f.root, 2, "stage");
    Node& offset = add(stage, 3, "offset");
    Node& corner = add(stage, 4, "corner");
    Node& page = add(*f.root, 5, "page");
    Node& sheet_box = add(stage, 6, "sheet");
    Node& floor = add(page, 7, "floor");
    Node& capped = add(page, 8, "capped");
    Node& shift = add(page, 9, "shift");
    Node& basis = add(page, 10, "basis");
    Node& grow = add(basis, 11, "grow");
    Node& pad = add(page, 12, "pad");
    Node& inner = add(pad, 13, "inner");
    Node& none = add(page, 14, "none");
    Node& unsized = add(page, 15, "unsized");
    Node& indefinite = add(unsized, 16, "auto");
    Node& plain = add(unsized, 23, "half");
    Node& host = add(page, 17, "host");
    Node& guest = add(host, 18, "guest");
    Node& gap = add(page, 19, "gap");
    (void)add(gap, 20, "cell");
    Node& second = add(gap, 21, "cell");

    f.start(sheet, 400.0f, 800.0f);
    (void)f.frame();
    expect_near("top: calc(30% + 9cqw)", offset.bounds().y, 216.0f);
    expect_near("left: calc(50% - 20px)", offset.bounds().x, 180.0f);
    expect_near("right: calc(10% + 1vw)", corner.bounds().x, 400.0f - 44.0f - 10.0f);
    expect_near("bottom: max(5%, 40px)", corner.bounds().y, 600.0f - 40.0f - 10.0f);
    expect_near("width: min(100% - 32px, 480px)", sheet_box.bounds().width, 368.0f);
    expect_near("height: clamp(100px, 50%, 250px)", sheet_box.bounds().height, 250.0f);
    expect_near("width: max(25%, 150px)", floor.bounds().width, 150.0f);
    expect_near("max-width: calc(50% + 10px)", capped.bounds().width, 210.0f);
    expect_near("margin-left: calc(10% + 1vw)", shift.bounds().x, 44.0f);
    expect_near("margin-top: calc(1% + 2px)", shift.bounds().y - capped.bounds().bottom(), 6.0f);
    expect_near("flex-basis: calc(25% + 10px)", grow.bounds().width, 110.0f);
    expect_near("padding-left: calc(5% + 3px)", inner.bounds().x, 23.0f);
    expect_near("a negative width clamps to zero", none.bounds().width, 0.0f);
    // Whatever the engine makes of a plain percentage there, the function follows it.
    expect_near("calc(50% + 10px) beside 50%", indefinite.bounds().height,
                plain.bounds().height > 0.0f ? plain.bounds().height + 10.0f : 0.0f);
    expect_near("a margin forwarded by display: contents", guest.bounds().x, 45.0f);
    expect_near("row-gap: calc(1% + 4px)", second.bounds().y, 18.0f);

    f.resize(800.0f, 800.0f);
    expect_near("top after resize", offset.bounds().y, 252.0f);
    expect_near("left after resize", offset.bounds().x, 380.0f);
    expect_near("right after resize", corner.bounds().x, 800.0f - 88.0f - 10.0f);
    expect_near("width: min() after resize", sheet_box.bounds().width, 480.0f);
    expect_near("width: max() after resize", floor.bounds().width, 200.0f);
    expect_near("max-width after resize", capped.bounds().width, 410.0f);
    expect_near("margin-left after resize", shift.bounds().x, 88.0f);
    expect_near("flex-basis after resize", grow.bounds().width, 210.0f);
    expect_near("padding after resize", inner.bounds().x, 43.0f);
    expect_near("forwarded margin after resize", guest.bounds().x, 85.0f);
    f.verify("boxes");
}

// The reported case: an absolutely positioned text node inside an inline-size container.
constexpr const char* kTitle = R"(
.root { width: 100%; height: 100%; }
.stage { container-type: inline-size; position: relative; width: 100%; height: 300px; }
.title { position: absolute; top: 0; left: 0; padding-top: 9cqw; padding-left: calc(2% + 1cqw); }
.px { position: absolute; top: 0; left: 0; padding-top: 100px; }
.fixed { position: absolute; top: 0; left: 0; width: 100px; height: 200px; padding-top: 10%; }
.item { position: absolute; top: 0; left: 40px; display: list-item; list-style-type: decimal;
  list-style-position: outside; padding-top: 10%; }
)";

tessera::ui::PaintData text_payload(const char* text) {
    tessera::ui::PaintData data;
    data.kind = tessera::ui::PaintKind::Text;
    data.text = text;
    return data;
}

void title_padding(const tessera::ui::style::CompiledStyleSheet& sheet) {
    Fixture f;
    Node& stage = add(*f.root, 2, "stage");
    Node& title = add(stage, 3, "title", "Text");
    title.set_paint_data(text_payload("Title"));
    Node& px = add(stage, 4, "px", "Text");
    px.set_paint_data(text_payload("Px"));
    Node& fixed = add(stage, 5, "fixed", "Text");
    fixed.set_paint_data(text_payload("Fixed"));

    f.start(sheet, 400.0f, 600.0f);
    (void)f.frame();
    TextSink sink;
    (void)f.host->paint(sink, true);
    if (sink.tops.size() != 3) {
        tessera::testing::err() << "calc_percent: " << sink.tops.size() << " text runs\n";
        ++failures;
        return;
    }
    expect_near("text below padding-top: 9cqw", sink.tops[0], 36.0f);
    expect_near("text after padding-left: calc(2% + 1cqw)", sink.lefts[0], 12.0f);
    expect_near("text below padding-top: 100px", sink.tops[1], 100.0f);
    expect_near("text below padding-top: 10%", sink.tops[2], 40.0f);

    f.resize(800.0f, 600.0f);
    sink = {};
    (void)f.host->paint(sink, true);
    if (sink.tops.size() == 3) {
        expect_near("9cqw after resize", sink.tops[0], 72.0f);
        expect_near("10% after resize, in a box of fixed size", sink.tops[2], 80.0f);
    } else {
        tessera::testing::err() << "calc_percent: runs missing after resize\n";
        ++failures;
    }
    f.verify("title");

    // An outside list marker sits on the item's first line, below the same padding as its text.
    Node& item = add(stage, 6, "item", "Text");
    item.set_paint_data(text_payload("Item"));
    (void)f.frame();
    sink = {};
    (void)f.host->paint(sink, true);
    if (sink.tops.size() == 5) {
        expect_near("list marker below padding-top: 10%", sink.tops[3], 80.0f);
        expect_near("list text below padding-top: 10%", sink.tops[4], 80.0f);
    } else {
        tessera::testing::err() << "calc_percent: " << sink.tops.size()
                                << " runs with a list item\n";
        ++failures;
    }
}

} // namespace

int main() {
    const auto sheet = compile_stylesheet(kBoxes);
    if (!sheet.diagnostics().empty()) {
        tessera::testing::err() << "calc_percent: diagnostics: " << sheet.diagnostics()[0].message
                                << "\n";
        ++failures;
    }
    boxes(sheet);
    title_padding(compile_stylesheet(kTitle));

    // The compiled blob keeps the percentage programs.
    const auto loaded = tessera::ui::style::load_stylesheet_blob(
        tessera::ui::style::serialize_stylesheet(tessera::ui::style::prepare_stylesheet(kBoxes)));
    if (!loaded) {
        tessera::testing::err() << "calc_percent: the blob did not load: " << loaded.error().message
                                << "\n";
        ++failures;
    } else {
        boxes(tessera::ui::style::CompiledStyleSheet(*loaded));
    }
    if (failures != 0) {
        return 1;
    }
    tessera::testing::out() << "calc_percent: ok\n";
    return 0;
}
