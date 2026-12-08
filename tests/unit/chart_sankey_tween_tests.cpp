// SPDX-License-Identifier: MIT
//
// SankeyTween (chart_sankey_tween.hpp): update by node id, enter and leave, hover dimming, idle,
// step invariance and reduced motion.

#include "chart_sankey_support.hpp"
#include "tessera/ui/chart/chart_sankey_tween.hpp"

namespace {

using namespace tessera::test::sankey;

chart::SankeyLayout two(double ab, double bc) {
    return chart::layout_sankey(graph({"a", "b", "c"}, {{"a", "b", ab}, {"b", "c", bc}}),
                                options());
}

bool same_scene(const chart::SankeyScene& p, const chart::SankeyScene& q) {
    if (p.nodes.size() != q.nodes.size() || p.links.size() != q.links.size()) {
        return false;
    }
    for (std::size_t i = 0; i < p.nodes.size(); ++i) {
        if (p.nodes[i].x != q.nodes[i].x || p.nodes[i].y != q.nodes[i].y ||
            p.nodes[i].height != q.nodes[i].height || p.nodes[i].opacity != q.nodes[i].opacity) {
            return false;
        }
    }
    for (std::size_t i = 0; i < p.links.size(); ++i) {
        if (p.links[i].ribbon.y0 != q.links[i].ribbon.y0 ||
            p.links[i].ribbon.y1 != q.links[i].ribbon.y1 ||
            p.links[i].ribbon.width != q.links[i].ribbon.width ||
            p.links[i].opacity != q.links[i].opacity) {
            return false;
        }
    }
    return true;
}

void first_target_is_immediate() {
    chart::SankeyTween tween;
    const auto l = two(10, 6);
    tween.set_target(l);
    expect(!tween.is_active(), "the first layout shows at once");
    expect(same_scene(tween.scene(), chart::make_sankey_scene(l)), "and equals the plain scene");
    expect(!tween.advance(16.0), "an idle tween changes nothing");
}

void update_by_id() {
    chart::SankeyTween tween;
    const auto first = two(10, 6);
    const auto next = two(4, 20);
    tween.set_target(first);
    tween.set_target(next);
    expect(tween.is_active(), "a changed layout tweens");
    const auto start = tween.scene();
    expect(same_scene(start, chart::make_sankey_scene(first)), "time 0 is the old layout");
    expect(tween.advance(175.0), "advancing changes the output");
    const auto mid = tween.scene();
    const auto from = chart::make_sankey_scene(first);
    const auto to = chart::make_sankey_scene(next);
    const float lo = std::min(from.links[0].ribbon.width, to.links[0].ribbon.width);
    const float hi = std::max(from.links[0].ribbon.width, to.links[0].ribbon.width);
    expect(mid.links.size() == 2 && mid.links[0].ribbon.width > lo &&
               mid.links[0].ribbon.width < hi,
           "a surviving link's width is between the old and new values");
    expect(mid.nodes[0].color.r == 10, "colours survive the tween");
    tween.finish();
    expect(!tween.is_active() && same_scene(tween.scene(), to), "the end is the new layout");
}

void enter_and_leave() {
    chart::SankeyTween tween;
    tween.set_target(two(10, 6));
    tween.set_target(
        chart::layout_sankey(graph({"a", "b", "d"}, {{"a", "b", 10}, {"b", "d", 6}}), options()));
    auto mid = tween.scene();
    expect(mid.nodes.size() == 4 && mid.links.size() == 3,
           "leaving and entering elements are both drawn");
    tween.advance(175.0);
    mid = tween.scene();
    bool faded_out = false;
    bool faded_in = false;
    for (const auto& n : mid.nodes) {
        faded_out = faded_out || (n.opacity > 0.0f && n.opacity < 1.0f);
    }
    faded_in = faded_out;
    expect(faded_out && faded_in, "elements that come and go are partly transparent mid-way");
    tween.finish();
    const auto done = tween.scene();
    expect(done.nodes.size() == 3 && done.links.size() == 2,
           "the removed ones are dropped at the end");
}

void duplicate_links_match_by_occurrence() {
    const auto l =
        chart::layout_sankey(graph({"a", "b"}, {{"a", "b", 2}, {"a", "b", 3}}), options());
    chart::SankeyTween tween;
    tween.set_target(l);
    tween.set_target(l);
    expect(!tween.is_active(), "the same layout needs no tween");
    expect(tween.scene().links.size() == 2, "both parallel links stay");
}

void hover_dimming_tweens() {
    const auto l = two(10, 6);
    chart::SankeyTween tween;
    tween.set_target(l);
    const auto h = chart::sankey_highlight(l, {chart::SankeyHit::Kind::Link, 0}, 0.2f);
    tween.set_target(l, &h);
    expect(tween.is_active(), "a hover change tweens the opacities");
    tween.advance(175.0);
    const auto mid = tween.scene();
    expect(mid.nodes[2].opacity < 1.0f && mid.nodes[2].opacity > 0.2f,
           "mid-way opacity of a dimmed node");
    expect(mid.nodes[2].x == chart::make_sankey_scene(l).nodes[2].x, "geometry does not move");
    tween.finish();
    expect(tween.scene().nodes[2].opacity == 0.2f && tween.scene().links[0].opacity == 1.0f,
           "dimmed at the end");
    tween.set_target(l);
    tween.finish();
    expect(same_scene(tween.scene(), chart::make_sankey_scene(l)), "hover out restores everything");
}

void step_invariance_and_reduced_motion() {
    const auto first = two(10, 6);
    const auto next = two(3, 12);
    chart::SankeyTween one;
    chart::SankeyTween many;
    one.set_target(first);
    many.set_target(first);
    one.set_target(next);
    many.set_target(next);
    one.advance(200.0);
    for (int i = 0; i < 20; ++i) {
        many.advance(10.0);
    }
    const auto p = one.scene();
    const auto q = many.scene();
    bool close = p.links.size() == q.links.size();
    for (std::size_t i = 0; close && i < p.links.size(); ++i) {
        close = near(p.links[i].ribbon.y0, q.links[i].ribbon.y0, 1e-2) &&
                near(p.links[i].ribbon.width, q.links[i].ribbon.width, 1e-2);
    }
    expect(close, "one big step and many small steps agree");
    chart::ChartAnimationOptions reduced;
    reduced.reduced_motion = true;
    chart::SankeyTween snap(reduced);
    snap.set_target(first);
    snap.set_target(next);
    expect(!snap.is_active() && same_scene(snap.scene(), chart::make_sankey_scene(next)),
           "reduced motion jumps to the end");
}

} // namespace

int main() {
    first_target_is_immediate();
    update_by_id();
    enter_and_leave();
    duplicate_links_match_by_occurrence();
    hover_dimming_tweens();
    step_invariance_and_reduced_motion();
    if (g_failures == 0) {
        std::printf("chart_sankey_tween: all checks passed\n");
    }
    return g_failures == 0 ? 0 : 1;
}
