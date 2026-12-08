// SPDX-License-Identifier: MIT
//
// TreeChart labels (tree_chart_text.hpp): centred labels under the view transform, ellipsis
// trimming, the readability, viewport and visibility rules, the device scale and the node readout.
// A block font makes every width exact.

#include "chart_text_support.hpp"
#include "tessera/ui/chart/chart_companion_text.hpp"
#include "tessera/ui/chart/chart_tree_layout.hpp"
#include "tessera/ui/chart/tree_chart_text.hpp"

#include <string>
#include <vector>

namespace {

namespace ct = tessera::test::chart_text;
namespace chart = tessera::ui::chart;
using ct::expect;

struct Tree {
    chart::TreeLayoutResult layout;
    std::vector<std::string_view> labels;
};

Tree make(std::vector<std::string_view> labels) {
    const std::vector<std::int32_t> parents = {-1, 0, 0, 1, 1};
    const std::vector<chart::TreeNodeSize> sizes(5, chart::TreeNodeSize{100.0f, 40.0f});
    return {chart::layout_tree(parents, sizes, {}), std::move(labels)};
}

chart::TreeTextOptions options() {
    chart::TreeTextOptions o;
    o.viewport_width = 600.0f;
    o.viewport_height = 400.0f;
    return o;
}

void centred_labels() {
    ct::BlockBackend backend;
    const Tree tree = make({"Root", "Left", "Right", "LL", "LR"});
    const chart::ChartTextPalette pal = chart::companion_text_palette(false);
    const auto runs =
        chart::tree_text_runs(tree.layout.rects, {}, tree.labels, options(), {&backend, 1.0f}, pal);
    expect(runs.size() == 5, "one label per node");
    for (std::size_t i = 0; i < runs.size(); ++i) {
        const auto& r = tree.layout.rects[i];
        expect(runs[i].text == tree.labels[i] && runs[i].anchor == chart::ChartTextAnchor::Middle &&
                   ct::near(runs[i].x, r.x + 0.5 * r.width) &&
                   ct::near(runs[i].y, r.y + 0.5 * r.height + 0.5 * (10.4 - 2.6)),
               "a label is centred in its box");
    }
    expect(runs[0].color.r == pal.text.r, "labels use the text colour");
}

void view_transform() {
    ct::BlockBackend backend;
    const Tree tree = make({"Root", "Left", "Right", "LL", "LR"});
    const auto pal = chart::companion_text_palette(false);
    auto o = options();
    o.scale = 2.0f;
    o.tx = 10.0f;
    o.ty = 20.0f;
    o.viewport_width = 4000.0f;
    o.viewport_height = 4000.0f;
    const auto runs =
        chart::tree_text_runs(tree.layout.rects, {}, tree.labels, o, {&backend, 1.0f}, pal);
    const auto& r = tree.layout.rects[0];
    expect(runs.size() == 5 && ct::near(runs[0].x, (r.x + 0.5 * r.width) * 2.0 + 10.0) &&
               ct::near(runs[0].px, 26.0),
           "positions and the font size follow the view scale");
    const chart::ChartTextContext device{&backend, 2.0f};
    const auto doubled =
        chart::tree_text_runs(tree.layout.rects, {}, tree.labels, options(), device, pal);
    expect(ct::near(doubled[0].x, 2.0 * (r.x + 0.5 * r.width)) && ct::near(doubled[0].px, 26.0),
           "the device scale multiplies positions and size");
}

void skipped_nodes() {
    ct::BlockBackend backend;
    const auto pal = chart::companion_text_palette(false);
    const Tree tree = make({"Root", "Left", "Right", "LL", "LR"});
    auto o = options();
    o.scale = 0.4f; // 5.2 px text
    expect(
        chart::tree_text_runs(tree.layout.rects, {}, tree.labels, o, {&backend, 1.0f}, pal).empty(),
        "unreadably small text is not drawn");
    o = options();
    o.tx = -5000.0f;
    expect(
        chart::tree_text_runs(tree.layout.rects, {}, tree.labels, o, {&backend, 1.0f}, pal).empty(),
        "nodes outside the viewport get no label");
    const std::vector<std::uint8_t> visible = {1, 1, 0, 1, 0};
    const auto some = chart::tree_text_runs(tree.layout.rects, visible, tree.labels, options(),
                                            {&backend, 1.0f}, pal);
    expect(some.size() == 3 && ct::find_run(some, "Right") == nullptr, "hidden nodes get no label");
    const Tree sparse = make({"Root", "", "Right"});
    expect(chart::tree_text_runs(sparse.layout.rects, {}, sparse.labels, options(),
                                 {&backend, 1.0f}, pal)
                   .size() == 2,
           "empty and missing labels are skipped");
    expect(chart::tree_text_runs(tree.layout.rects, {}, tree.labels, options(), {}, pal).empty(),
           "no backend, no runs");
}

void trimming() {
    ct::BlockBackend backend;
    const auto pal = chart::companion_text_palette(false);
    const Tree tree = make({"A very long label indeed", "b", "c", "d", "e"});
    const auto runs =
        chart::tree_text_runs(tree.layout.rects, {}, tree.labels, options(), {&backend, 1.0f}, pal);
    expect(!runs.empty() && runs[0].text != tree.labels[0] &&
               backend.width(runs[0].text, runs[0].px) <= 100.0f - 16.0f,
           "a label wider than the box is cut with an ellipsis");
}

void node_lines() {
    const auto root = chart::tree_node_lines("Root", 0, 2);
    expect(root.size() == 3 && root[0] == "Root" && root[1] == "Level 1" && root[2] == "2 children",
           "a node readout");
    expect(chart::tree_node_lines("x", 2, 1)[2] == "1 child" &&
               chart::tree_node_lines("x", 2, 0)[2] == "No children",
           "singular and empty");
}

} // namespace

int main() {
    centred_labels();
    view_transform();
    skipped_nodes();
    trimming();
    node_lines();
    return ct::g_failures == 0 ? 0 : 1;
}
