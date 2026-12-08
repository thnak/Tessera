// SPDX-License-Identifier: MIT
//
// Sankey ribbons, probe, hover model, scene and raster (chart_sankey_draw.hpp).

#include "chart_sankey_support.hpp"
#include "tessera/ui/chart/chart_sankey_draw.hpp"

#include <expected>
#include <stdexcept>

namespace {

using namespace tessera::test::sankey;
namespace path = tessera::rendering::path;

double polygon_area(const std::vector<path::PointF>& poly) {
    double sum = 0.0;
    for (std::size_t i = 0; i < poly.size(); ++i) {
        const path::PointF a = poly[i];
        const path::PointF b = poly[(i + 1) % poly.size()];
        sum += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    return std::fabs(sum * 0.5);
}

class CountingRasterizer final : public path::PathRasterizer {
public:
    [[nodiscard]] std::string_view backend_name() const noexcept override {
        return "counting";
    }
    [[nodiscard]] std::expected<path::RasterStats, path::RasterError>
    rasterize(std::span<const path::PathShape> shapes, const path::RasterTarget&) override {
        ++calls;
        total += shapes.size();
        for (const auto& s : shapes) {
            last_fill = s.paint.fill.value_or(path::Rgba8{});
            segments_of_last = s.path.segments.size();
        }
        if (fail) {
            return std::unexpected(path::RasterError::backend_failure);
        }
        return path::RasterStats{static_cast<std::uint32_t>(shapes.size())};
    }
    int calls = 0;
    std::size_t total = 0;
    std::size_t segments_of_last = 0;
    path::Rgba8 last_fill{};
    bool fail = false;
};

chart::SankeyLayout chain() {
    return chart::layout_sankey(graph({"a", "b", "c"}, {{"a", "b", 10}, {"b", "c", 6}}),
                                options(300, 120));
}

void ribbon_geometry() {
    const chart::SankeyRibbon flat{10, 40, 110, 40, 12, false};
    std::vector<path::PointF> poly;
    chart::flatten_sankey_ribbon(flat, 24, poly);
    expect(poly.size() == 50, "two edges of steps + 1 points");
    expect(near(polygon_area(poly), 12.0 * 100.0, 1e-2),
           "a flat ribbon's area is width times length");
    const chart::SankeyRibbon sloped{10, 10, 210, 90, 7, false};
    chart::flatten_sankey_ribbon(sloped, 32, poly);
    expect(near(polygon_area(poly), 7.0 * 200.0, 1e-1),
           "a sloped ribbon's area is still width times length");
    float lo = 1e9f;
    float hi = -1e9f;
    for (const auto& p : poly) {
        lo = std::min(lo, p.y);
        hi = std::max(hi, p.y);
    }
    expect(near(lo, 10.0) && near(hi, 97.0),
           "the band spans from the first top to the last bottom");
    path::Path p;
    chart::build_sankey_ribbon_path(sloped, p);
    expect(p.segments.size() == 5 && p.segments[1].kind == path::SegmentKind::cubic_to &&
               p.segments[3].kind == path::SegmentKind::cubic_to &&
               p.segments[4].kind == path::SegmentKind::close,
           "the path is two cubics, a line and a close");
    expect(near(p.segments[1].p0.x, 110.0) && near(p.segments[1].p1.x, 110.0),
           "the control points sit halfway");
    const chart::SankeyRibbon loop{300, 50, 20, 100, 10, true};
    chart::flatten_sankey_ribbon(loop, 32, poly);
    float max_x = 0.0f;
    float min_x = 1e9f;
    for (const auto& q : poly) {
        max_x = std::max(max_x, q.x);
        min_x = std::min(min_x, q.x);
    }
    expect(max_x > 300.0f && min_x < 20.0f, "a loop bulges past both ends");
    expect(chart::sankey_ribbon_reach(loop) > 0.0f, "a loop reaches outwards");
}

void probe() {
    const auto l = chain();
    const auto& a = l.nodes[0];
    auto hit = chart::sankey_hit_test(l, {a.x + 2, a.y + a.height * 0.5f});
    expect(hit.kind == chart::SankeyHit::Kind::Node && hit.index == 0,
           "a point in a node hits the node");
    const chart::SankeyRibbon r = chart::sankey_ribbon(l, l.links[0]);
    const path::PointF mid{0.5f * (r.x0 + r.x1), 0.5f * (r.y0 + r.y1) + 0.5f * r.width};
    hit = chart::sankey_hit_test(l, mid);
    expect(hit.kind == chart::SankeyHit::Kind::Link && hit.index == 0,
           "the middle of a ribbon hits the link");
    hit = chart::sankey_hit_test(l, {mid.x, std::min(r.y0, r.y1) - 5.0f});
    expect(hit.kind == chart::SankeyHit::Kind::None, "above the ribbon misses");
    hit = chart::sankey_hit_test(l, {-5.0f, 5.0f});
    expect(hit.kind == chart::SankeyHit::Kind::None, "outside the layout misses");
    // A point inside a node's x range and also inside a ribbon's box: the node wins.
    const auto& b = l.nodes[1];
    hit = chart::sankey_hit_test(l, {b.x + 1.0f, b.y + 0.5f * b.height});
    expect(hit.kind == chart::SankeyHit::Kind::Node && hit.index == 1,
           "a node wins over the ribbons at its edge");
    // The two ribbons of a fan-out are told apart.
    const auto fan =
        chart::layout_sankey(graph({"s", "x", "y"}, {{"s", "x", 5}, {"s", "y", 5}}), options());
    for (std::size_t i = 0; i < 2; ++i) {
        const chart::SankeyRibbon fr = chart::sankey_ribbon(fan, fan.links[i]);
        const auto h = chart::sankey_hit_test(fan, {fr.x0 + 1.0f, fr.y0 + 0.5f * fr.width});
        expect(h.kind == chart::SankeyHit::Kind::Link && h.index == i,
               "each fan-out ribbon is hit on its own");
    }
}

void highlight() {
    const auto l = chart::layout_sankey(
        graph({"a", "b", "c", "d"}, {{"a", "b", 3}, {"b", "c", 3}, {"d", "c", 2}}), options());
    auto h = chart::sankey_highlight(l, {}, 0.2f);
    expect(std::ranges::all_of(h.node_opacity, [](float v) { return v == 1.0f; }) &&
               std::ranges::all_of(h.link_opacity, [](float v) { return v == 1.0f; }),
           "no hit keeps everything lit");
    const std::size_t b = 1;
    h = chart::sankey_highlight(l, {chart::SankeyHit::Kind::Node, b}, 0.2f);
    expect(h.node_opacity[0] == 1.0f && h.node_opacity[1] == 1.0f && h.node_opacity[2] == 1.0f &&
               h.node_opacity[3] == 0.2f,
           "a hovered node keeps its neighbours and dims the rest");
    expect(h.link_opacity[0] == 1.0f && h.link_opacity[1] == 1.0f && h.link_opacity[2] == 0.2f,
           "and its links");
    h = chart::sankey_highlight(l, {chart::SankeyHit::Kind::Link, 2}, 0.0f);
    expect(h.link_opacity[2] == 1.0f && h.link_opacity[0] == 0.0f && h.node_opacity[3] == 1.0f &&
               h.node_opacity[2] == 1.0f && h.node_opacity[1] == 0.0f,
           "a hovered link keeps itself and its two nodes");
    h = chart::sankey_highlight(l, {chart::SankeyHit::Kind::Link, 0}, 7.0f);
    expect(h.link_opacity[1] == 1.0f, "dim is clamped to 1");
}

void scene() {
    auto data = graph({"a", "b", "c"}, {{"a", "b", 4}, {"b", "c", 4}, {"c", "a", 2}});
    data.nodes[0].color = {255, 0, 0, 255};
    data.nodes[2].color = {0, 0, 255, 255};
    chart::SankeyOptions o = options();
    o.loop_back_edges = true;
    const auto l = chart::layout_sankey(data, o);
    chart::SankeyScene s = chart::make_sankey_scene(l);
    expect(s.nodes.size() == 3 && s.links.size() == 3, "one entry per node and link");
    expect(s.links[0].from.r == 255 && s.links[1].to.b == 255, "colours come from the end nodes");
    expect(s.links[2].ribbon.loop && s.links[2].from.r == 255 && s.links[2].to.b == 255,
           "a loop reads left to right from its target");
    const auto h = chart::sankey_highlight(l, {chart::SankeyHit::Kind::Node, 0}, 0.3f);
    s = chart::make_sankey_scene(l, &h);
    expect(s.nodes[2].opacity == 1.0f && s.links[1].opacity == 0.3f,
           "highlight opacities reach the scene");
    chart::SankeyHighlight wrong;
    wrong.node_opacity = {0.5f};
    s = chart::make_sankey_scene(l, &wrong);
    expect(s.nodes[0].opacity == 1.0f, "a highlight of the wrong size is ignored");
}

void raster() {
    CountingRasterizer rast;
    bool threw = false;
    try {
        chart::SankeyRaster bad(rast, 0, 10);
    } catch (const std::invalid_argument&) {
        threw = true;
    }
    expect(threw, "a zero raster throws");
    const auto l = chain();
    const auto scene = chart::make_sankey_scene(l);
    chart::SankeyRaster r(rast, 300, 120, {1, 2, 3, 255});
    expect(r.pixels()[0] == 0, "no pixels before the first draw");
    chart::SankeyDrawOptions solid;
    solid.gradient = false;
    auto u = r.draw(scene, solid);
    expect(u.changed && u.full && !u.failed && u.band_count == 1 && u.bands[0].width == 300,
           "a full update");
    expect(r.pixels()[0] == 1 && r.pixels()[3] == 255, "the background is cleared first");
    expect(rast.calls == 3 && rast.total == 5,
           "solid: one shape per ribbon, then the nodes in one call");
    expect(rast.last_fill.r == 10 && rast.last_fill.a == 255, "the last shapes are opaque nodes");
    rast.calls = 0;
    rast.total = 0;
    (void)r.draw(scene, {});
    expect(rast.calls == 3 && rast.total > 5, "gradient: a ribbon is several bands");
    rast.fail = true;
    expect(r.draw(scene, {}).failed, "a rasterizer failure is reported");
    rast.fail = false;
    rast.calls = 0;
    chart::SankeyScene empty;
    empty.links.push_back(scene.links[0]);
    empty.links[0].ribbon.width = 0.0f;
    empty.nodes.push_back({1, 1, 0, 5, {}, 1.0f});
    (void)r.draw(empty, {});
    expect(rast.calls == 0, "zero-size ribbons and nodes draw nothing");
}

} // namespace

int main() {
    ribbon_geometry();
    probe();
    highlight();
    scene();
    raster();
    if (g_failures == 0) {
        std::printf("chart_sankey_draw: all checks passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
