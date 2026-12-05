// SPDX-License-Identifier: MIT
//
// Responsive image source selection in the paint pass (#1299 decision 4): a node carrying a
// `PaintImageStyle::sources` list selects its candidate by the paint context's `device_scale`, and
// the emitted draw carries the whole list so the sink can fall back (decision 5). The pure
// selection arithmetic is pinned by `image_source_tests`; this pins that the paint pass feeds it
// the right device scale and hands the full chain to the sink.

#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <iostream>
#include <map>
#include <memory>
#include <utility>
#include <vector>

namespace {

namespace rhi = tessera::rendering::rhi;
using tessera::ui::Node;
using tessera::ui::NodeId;
using tessera::ui::PaintData;
using tessera::ui::PaintKind;
using tessera::ui::paint::ImageDraw;
using tessera::ui::paint::paint_scene;
using tessera::ui::paint::PaintSink;
using tessera::ui::paint::StyleProvider;
using tessera::ui::style::ComputedStyle;

[[nodiscard]] bool expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "paint_image_sources: " << message << "\n";
    }
    return condition;
}

class StubStyles final : public StyleProvider {
public:
    void set(NodeId id, ComputedStyle style) {
        styles_[id] = std::move(style);
    }
    [[nodiscard]] ComputedStyle compute(const Node& node) override {
        const auto found = styles_.find(node.id());
        return found == styles_.end() ? ComputedStyle{} : found->second;
    }

private:
    std::map<NodeId, ComputedStyle> styles_;
};

struct RecordingSink final : PaintSink {
    // The bare image node paints no background, so the fills are no-ops; only images are recorded.
    void fill_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/) override {}
    void fill_rounded_rect(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/,
                           float /*radius*/) override {}
    void fill_rounded_ring(const rhi::Rect& /*rect*/, const rhi::Color& /*color*/, float /*radius*/,
                           float /*width*/) override {}
    void draw_image(const ImageDraw& draw) override {
        draws.push_back(draw);
    }
    std::vector<ImageDraw> draws;
};

bool responsive_selection_by_device_scale() {
    // One node with a 1x and a 2x candidate in a 100 px box. At DPR 1 the pass selects the 1x
    // asset and the 2x one is the fallback; at DPR 2 it selects 2x. Both draws carry the whole
    // list.
    Node node(1);
    node.set_bounds({0.0f, 0.0f, 100.0f, 100.0f});
    PaintData data;
    data.kind = PaintKind::Image;
    tessera::ui::paint::ResponseSources sources;
    sources.candidates[0] = tessera::ui::paint::ImageSourceCandidate{"a@1x.png", 1.0f, 0, true};
    sources.candidates[1] = tessera::ui::paint::ImageSourceCandidate{"a@2x.png", 2.0f, 0, true};
    sources.count = 2;
    data.image.sources = sources;
    node.set_paint_data(std::move(data));

    StubStyles styles;
    styles.set(1, ComputedStyle{});

    RecordingSink at1;
    tessera::ui::paint::PaintContext context1;
    context1.device_scale = 1.0f;
    paint_scene(node, styles, at1, context1);

    RecordingSink at2;
    tessera::ui::paint::PaintContext context2;
    context2.device_scale = 2.0f;
    paint_scene(node, styles, at2, context2);

    bool ok = expect(at1.draws.size() == 1, "DPR 1: one image draw") &&
              expect(at2.draws.size() == 1, "DPR 2: one image draw");
    if (at1.draws.size() == 1 && at2.draws.size() == 1) {
        ok = expect(at1.draws.front().asset == "a@1x.png", "DPR 1 selects the 1x candidate") && ok;
        ok = expect(at2.draws.front().asset == "a@2x.png", "DPR 2 selects the 2x candidate") && ok;
        ok = expect(at1.draws.front().sources.size() == 2 && at2.draws.front().sources.size() == 2,
                    "the draw carries the whole candidate list as the fallback chain") &&
             ok;
    }
    return ok;
}

} // namespace

int main() {
    if (!responsive_selection_by_device_scale()) {
        std::cerr << "paint_image_sources: FAILED\n";
        return 1;
    }
    std::cout << "paint_image_sources: ok\n";
    return 0;
}
