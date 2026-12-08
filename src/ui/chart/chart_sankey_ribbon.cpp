// SPDX-License-Identifier: MIT

#include "tessera/ui/chart/chart_sankey_draw.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace tessera::ui::chart {
namespace {

constexpr float kLoopReachPx = 24.0f;
constexpr int kProbeSteps = 24;

path::PointF cubic_at(path::PointF a, path::PointF b, path::PointF c, path::PointF d, float t) {
    const float u = 1.0f - t;
    const float w0 = u * u * u;
    const float w1 = 3.0f * u * u * t;
    const float w2 = 3.0f * u * t * t;
    const float w3 = t * t * t;
    return {w0 * a.x + w1 * b.x + w2 * c.x + w3 * d.x, w0 * a.y + w1 * b.y + w2 * c.y + w3 * d.y};
}

bool inside_polygon(const std::vector<path::PointF>& poly, path::PointF p) {
    bool in = false;
    for (std::size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const path::PointF a = poly[i];
        const path::PointF b = poly[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) {
            in = !in;
        }
    }
    return in;
}

} // namespace

SankeyRibbon sankey_ribbon(const SankeyLayout& layout, const SankeyLinkLayout& link) noexcept {
    const SankeyNodeLayout& s = layout.nodes[link.source];
    const SankeyNodeLayout& t = layout.nodes[link.target];
    return SankeyRibbon{s.x + s.width, link.source_y, t.x, link.target_y, link.width, link.loop};
}

float sankey_ribbon_reach(const SankeyRibbon& r) noexcept {
    return r.loop ? kLoopReachPx + 0.25f * (r.x0 - r.x1) : 0.5f * (r.x1 - r.x0);
}

void build_sankey_ribbon_path(const SankeyRibbon& r, path::Path& out) {
    const float d = sankey_ribbon_reach(r);
    out.segments.clear();
    out.fill_rule = path::FillRule::non_zero;
    using K = path::SegmentKind;
    out.segments.push_back({K::move_to, {r.x0, r.y0}, {}, {}});
    out.segments.push_back({K::cubic_to, {r.x0 + d, r.y0}, {r.x1 - d, r.y1}, {r.x1, r.y1}});
    out.segments.push_back({K::line_to, {r.x1, r.y1 + r.width}, {}, {}});
    out.segments.push_back({K::cubic_to,
                            {r.x1 - d, r.y1 + r.width},
                            {r.x0 + d, r.y0 + r.width},
                            {r.x0, r.y0 + r.width}});
    out.segments.push_back({K::close, {}, {}, {}});
}

void flatten_sankey_ribbon(const SankeyRibbon& r, int steps, std::vector<path::PointF>& out) {
    steps = std::clamp(steps, 1, 256);
    const float d = sankey_ribbon_reach(r);
    out.clear();
    out.reserve(static_cast<std::size_t>(steps + 1) * 2);
    for (int i = 0; i <= steps; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        out.push_back(cubic_at({r.x0, r.y0}, {r.x0 + d, r.y0}, {r.x1 - d, r.y1}, {r.x1, r.y1}, t));
    }
    for (int i = steps; i >= 0; --i) {
        const float t = static_cast<float>(i) / static_cast<float>(steps);
        out.push_back(cubic_at({r.x0, r.y0 + r.width}, {r.x0 + d, r.y0 + r.width},
                               {r.x1 - d, r.y1 + r.width}, {r.x1, r.y1 + r.width}, t));
    }
}

SankeyHit sankey_hit_test(const SankeyLayout& layout, path::PointF p) {
    for (std::size_t i = layout.nodes.size(); i-- > 0;) {
        const SankeyNodeLayout& n = layout.nodes[i];
        if (p.x >= n.x && p.x <= n.x + n.width && p.y >= n.y && p.y <= n.y + n.height &&
            n.height > 0.0f) {
            return {SankeyHit::Kind::Node, i};
        }
    }
    std::vector<path::PointF> poly;
    for (std::size_t i = layout.links.size(); i-- > 0;) {
        const SankeyRibbon r = sankey_ribbon(layout, layout.links[i]);
        if (!(r.width > 0.0f)) {
            continue;
        }
        const float d = sankey_ribbon_reach(r);
        const float lo_x = std::min({r.x0, r.x1, r.x0 + d, r.x1 - d});
        const float hi_x = std::max({r.x0, r.x1, r.x0 + d, r.x1 - d});
        if (p.x < lo_x || p.x > hi_x || p.y < std::min(r.y0, r.y1) ||
            p.y > std::max(r.y0, r.y1) + r.width) {
            continue;
        }
        flatten_sankey_ribbon(r, kProbeSteps, poly);
        if (inside_polygon(poly, p)) {
            return {SankeyHit::Kind::Link, i};
        }
    }
    return {};
}

SankeyHighlight sankey_highlight(const SankeyLayout& layout, SankeyHit hit, float dim) {
    SankeyHighlight out;
    out.node_opacity.assign(layout.nodes.size(), 1.0f);
    out.link_opacity.assign(layout.links.size(), 1.0f);
    if (hit.kind == SankeyHit::Kind::None) {
        return out;
    }
    dim = std::isfinite(dim) ? std::clamp(dim, 0.0f, 1.0f) : 0.25f;
    std::ranges::fill(out.node_opacity, dim);
    std::ranges::fill(out.link_opacity, dim);
    if (hit.kind == SankeyHit::Kind::Link && hit.index < layout.links.size()) {
        const SankeyLinkLayout& l = layout.links[hit.index];
        out.link_opacity[hit.index] = 1.0f;
        out.node_opacity[l.source] = 1.0f;
        out.node_opacity[l.target] = 1.0f;
    } else if (hit.kind == SankeyHit::Kind::Node && hit.index < layout.nodes.size()) {
        out.node_opacity[hit.index] = 1.0f;
        for (std::size_t i = 0; i < layout.links.size(); ++i) {
            const SankeyLinkLayout& l = layout.links[i];
            if (l.source == hit.index || l.target == hit.index) {
                out.link_opacity[i] = 1.0f;
                out.node_opacity[l.source] = 1.0f;
                out.node_opacity[l.target] = 1.0f;
            }
        }
    }
    return out;
}

SankeyScene make_sankey_scene(const SankeyLayout& layout, const SankeyHighlight* highlight) {
    const bool lit = highlight != nullptr &&
                     highlight->node_opacity.size() == layout.nodes.size() &&
                     highlight->link_opacity.size() == layout.links.size();
    SankeyScene scene;
    scene.nodes.reserve(layout.nodes.size());
    scene.links.reserve(layout.links.size());
    for (std::size_t i = 0; i < layout.nodes.size(); ++i) {
        const SankeyNodeLayout& n = layout.nodes[i];
        scene.nodes.push_back(
            {n.x, n.y, n.width, n.height, n.color, lit ? highlight->node_opacity[i] : 1.0f});
    }
    for (std::size_t i = 0; i < layout.links.size(); ++i) {
        const SankeyLinkLayout& l = layout.links[i];
        const SankeyRibbon r = sankey_ribbon(layout, l);
        path::Rgba8 from = layout.nodes[l.source].color;
        path::Rgba8 to = layout.nodes[l.target].color;
        if (l.loop) {
            std::swap(from, to); // a loop reads left to right from its target to its source
        }
        scene.links.push_back({r, from, to, lit ? highlight->link_opacity[i] : 1.0f});
    }
    return scene;
}

} // namespace tessera::ui::chart
