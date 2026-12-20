// SPDX-License-Identifier: MIT
//
// The acceptance gate for the retained formatting-context store (ADR-143 slice 7, the successor of
// the old engine's retained-tree gate of issue #735): a randomized edit sequence over one tree,
// where every frame's `layout_update` result must equal a from-scratch `layout` box for box. The
// store is only worth having if it produces the same boxes; this test is what proves it.
//
// The edit sequence covers every way a frame can change the tree: a size change, a CSS `order`
// change, `display: none`/`display: block` flips, text changes, a child added and removed, a grid
// container whose tracks change, and a nested flex subtree. The generator is a fixed-seed LCG, so a
// failure is reproducible from the printed frame number. The store's work counters replace the old
// old engine visit counters: a steady frame runs no context and lists no changed box.

#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::ui::layout::LayoutBox;
using tessera::ui::layout::LayoutEngine;
using tessera::ui::layout::LayoutInput;
using tessera::ui::layout::LayoutResult;
using tessera::ui::layout::LayoutViewport;
using tessera::ui::style::ComputedStyle;
namespace perf = tessera::ui::perf;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "retained: " << message << "\n";
    }
    return condition;
}

// A fixed-seed LCG: deterministic, so a failing frame is reproducible, and no `<random>` engine
// whose output differs between standard libraries.
class Rng {
public:
    explicit Rng(std::uint64_t seed)
        : state_(seed) {}

    std::uint32_t next() {
        state_ = state_ * 6364136223846793005ULL + 1442695040888963407ULL;
        return static_cast<std::uint32_t>(state_ >> 33);
    }

    std::uint32_t below(std::uint32_t bound) {
        return bound == 0 ? 0 : next() % bound;
    }

private:
    std::uint64_t state_;
};

ComputedStyle style(std::initializer_list<std::pair<const char*, const char*>> values) {
    ComputedStyle result;
    for (const auto& [property, value] : values) {
        result.set(property, value);
    }
    return result;
}

LayoutInput node(std::uint64_t id, ComputedStyle computed, std::vector<LayoutInput> children = {}) {
    LayoutInput result;
    result.id = id;
    result.style = std::move(computed);
    result.children = std::move(children);
    return result;
}

LayoutInput text_node(std::uint64_t id, ComputedStyle computed, std::string text) {
    LayoutInput result;
    result.id = id;
    result.style = std::move(computed);
    result.set_text(std::move(text));
    return result;
}

// The tree the edit sequence mutates. Ids are stable, so the store can match nodes across frames;
// the shape is a page with a flex row of cards, one of which holds a nested flex column and one a
// grid container.
struct Scene {
    LayoutInput root;

    explicit Scene() {
        std::vector<LayoutInput> cards;
        cards.push_back(node(10,
                             style({{"display", "flex"},
                                    {"flex-direction", "column"},
                                    {"width", "120px"},
                                    {"height", "40px"},
                                    {"padding-top", "4px"},
                                    {"padding-right", "4px"},
                                    {"padding-bottom", "4px"},
                                    {"padding-left", "4px"},
                                    {"margin-top", "2px"},
                                    {"margin-right", "2px"},
                                    {"margin-bottom", "2px"},
                                    {"margin-left", "2px"}}),
                             {text_node(11, style({{"font-size", "14px"}}), "alpha"),
                              text_node(12, style({{"font-size", "14px"}}), "beta")}));
        cards.push_back(node(20,
                             style({{"display", "flex"},
                                    {"flex-direction", "row"},
                                    {"width", "120px"},
                                    {"height", "40px"}}),
                             {node(21, style({{"width", "50px"}, {"height", "20px"}})),
                              node(22, style({{"width", "50px"}, {"height", "20px"}}))}));
        cards.push_back(node(30,
                             style({{"display", "grid"},
                                    {"width", "200px"},
                                    {"height", "80px"},
                                    {"grid-template-columns", "100px 100px"},
                                    {"grid-template-rows", "40px 40px"}}),
                             {node(31, {}), node(32, {}), node(33, {}), node(34, {})}));
        cards.push_back(node(40, style({{"width", "120px"}, {"height", "40px"}}),
                             {text_node(41, style({{"font-size", "12px"}}), "gamma")}));
        root = node(1,
                    style({{"display", "flex"},
                           {"flex-direction", "row"},
                           {"width", "600px"},
                           {"height", "200px"}}),
                    std::move(cards));
    }
};

LayoutInput* find(LayoutInput& root, std::uint64_t id) {
    if (root.id == id) {
        return &root;
    }
    for (LayoutInput& child : root.children) {
        if (LayoutInput* found = find(child, id)) {
            return found;
        }
    }
    return nullptr;
}

// One edit. Every branch is a change the store has to notice: a style digest change, a reorder, a
// display flip, a text change, a child count change, or a grid track change.
void edit(Scene& scene, Rng& rng, std::uint32_t frame) {
    switch (rng.below(9)) {
    case 0: {
        LayoutInput* card = find(scene.root, 10);
        card->style.set("width", (frame % 2) == 0 ? "121px" : "123px");
        break;
    }
    case 1: {
        LayoutInput* card = find(scene.root, 20);
        card->style.set("order", std::to_string(static_cast<int>(rng.below(5)) - 2));
        break;
    }
    case 2: {
        LayoutInput* card = find(scene.root, 40);
        const bool hidden = card->style.find("display") != nullptr;
        if (hidden) {
            card->style.erase("display");
        } else {
            card->style.set("display", "none");
        }
        break;
    }
    case 3: {
        LayoutInput* label = find(scene.root, 11);
        label->set_text((frame % 2) == 0 ? "alpha" : "alpha beta gamma");
        break;
    }
    case 4: {
        LayoutInput* card = find(scene.root, 20);
        if (card->children.size() > 2) {
            card->children.pop_back();
        } else {
            card->children.push_back(node(23, style({{"width", "30px"}, {"height", "20px"}})));
        }
        break;
    }
    case 5: {
        LayoutInput* grid = find(scene.root, 30);
        grid->style.set("grid-template-columns", (frame % 2) == 0 ? "100px 100px" : "60px 140px");
        break;
    }
    case 6: {
        LayoutInput* card = find(scene.root, 10);
        card->style.set("flex-direction", (frame % 2) == 0 ? "column" : "row");
        break;
    }
    case 7: {
        // A longhand *removed*, not just changed: a kept resolved style that patched in place
        // would keep the old `width`.
        LayoutInput* card = find(scene.root, 40);
        if (card->style.find("width") != nullptr) {
            card->style.erase("width");
        } else {
            card->style.set("width", "120px");
        }
        break;
    }
    default: {
        LayoutInput* card = find(scene.root, 40);
        card->style.set("padding-left", (frame % 2) == 0 ? "0px" : "8px");
        break;
    }
    }
}

bool same_boxes(const LayoutResult& retained, const LayoutResult& cold, std::uint32_t frame) {
    if (retained.boxes.size() != cold.boxes.size()) {
        tessera::testing::err() << "  frame " << frame << ": box count " << retained.boxes.size()
                                << " vs " << cold.boxes.size() << "\n";
        return false;
    }
    for (std::size_t i = 0; i < retained.boxes.size(); ++i) {
        const LayoutBox& lhs = retained.boxes[i];
        const LayoutBox& rhs = cold.boxes[i];
        const bool same = lhs.id == rhs.id && std::abs(lhs.bounds.x - rhs.bounds.x) <= 0.01f &&
                          std::abs(lhs.bounds.y - rhs.bounds.y) <= 0.01f &&
                          std::abs(lhs.bounds.width - rhs.bounds.width) <= 0.01f &&
                          std::abs(lhs.bounds.height - rhs.bounds.height) <= 0.01f &&
                          lhs.content_insets == rhs.content_insets && lhs.text_fit == rhs.text_fit;
        if (!same) {
            tessera::testing::err()
                << "  frame " << frame << " box " << i << " id " << lhs.id << " vs " << rhs.id
                << ": retained " << lhs.bounds.x << "," << lhs.bounds.y << " " << lhs.bounds.width
                << "x" << lhs.bounds.height << " cold " << rhs.bounds.x << "," << rhs.bounds.y
                << " " << rhs.bounds.width << "x" << rhs.bounds.height << "\n";
            return false;
        }
    }
    return true;
}

// The from-scratch oracle: a fresh engine over the same input and viewport.
LayoutResult cold(const LayoutInput& root, const LayoutViewport& viewport) {
    LayoutEngine scratch;
    return scratch.layout(root, viewport);
}

std::uint64_t counter(const perf::CounterSnapshot& snap, perf::Counter which) {
    return snap[static_cast<std::size_t>(which)];
}

} // namespace

int main() {
    const LayoutViewport viewport{600.0f, 200.0f};
    LayoutEngine engine;
    LayoutResult result;
    Scene scene;
    Rng rng(0x7350dULL);

    constexpr std::uint32_t kFrames = 400;
    for (std::uint32_t frame = 0; frame < kFrames; ++frame) {
        if (frame > 0) {
            edit(scene, rng, frame);
        }
        engine.layout_update(result, scene.root, viewport);
        if (!same_boxes(result, cold(scene.root, viewport), frame)) {
            return 1;
        }
    }

    // A steady frame must run no context: the per-node cache answers the root and the box walk
    // finds nothing changed. This is the property the old engine's visit counter asserted.
    const perf::CounterSnapshot before = perf::snapshot();
    engine.layout_update(result, scene.root, viewport);
    const perf::CounterSnapshot after = perf::snapshot();
    if (!expect(counter(after, perf::Counter::LayoutComputed) ==
                    counter(before, perf::Counter::LayoutComputed),
                "a steady frame recomputed a context") ||
        !expect(!result.changed_all && result.changed.empty(), "a steady frame changed a box")) {
        return 1;
    }

    // A viewport change must lay everything out again but keep the tree.
    const std::size_t nodes_before = engine.node_stats().live_nodes;
    const LayoutViewport resized{500.0f, 180.0f};
    engine.layout_update(result, scene.root, resized);
    if (!same_boxes(result, cold(scene.root, resized), kFrames)) {
        return 1;
    }
    if (!expect(engine.node_stats().live_nodes == nodes_before,
                "a viewport change rebuilt the tree")) {
        return 1;
    }

    // A different root id must rebuild rather than reuse the old tree.
    Scene other;
    other.root.id = 99;
    engine.layout_update(result, other.root, viewport);
    if (!same_boxes(result, cold(other.root, viewport), kFrames + 1)) {
        return 1;
    }

    // A negative viewport axis means "unconstrained", and the page adjustments must not apply: the
    // store has to gate them exactly as the from-scratch path does.
    for (const LayoutViewport& unbounded :
         {LayoutViewport{-1.0f, 200.0f}, LayoutViewport{600.0f, -1.0f},
          LayoutViewport{-1.0f, -1.0f}}) {
        engine.layout_update(result, scene.root, unbounded);
        if (!same_boxes(result, cold(scene.root, unbounded), kFrames + 2)) {
            return 1;
        }
    }

    // `display: contents` skipped as a box but still a node: a flip must not desynchronise the
    // tree.
    Scene contents;
    contents.root.children[1].style.set("display", "contents");
    for (int frame = 0; frame < 4; ++frame) {
        if (frame == 2) {
            contents.root.children[1].style.erase("display");
        }
        engine.layout_update(result, contents.root, viewport);
        if (!same_boxes(result, cold(contents.root, viewport), kFrames + 3)) {
            return 1;
        }
    }

    // Every way a child list can move must still equal a from-scratch layout: a rotation, a
    // removal in the middle, the container turning into a text leaf (children destroyed) and back
    // into a container with the very same child ids, and a reversal.
    {
        const auto box = [](std::uint64_t id, const char* width) {
            return node(id, style({{"width", width}, {"height", "20px"}}));
        };
        const auto page = [&](std::vector<LayoutInput> kids, const char* text) {
            LayoutInput container = node(5,
                                         style({{"display", "flex"},
                                                {"flex-direction", "row"},
                                                {"width", "300px"},
                                                {"height", "40px"}}),
                                         std::move(kids));
            container.set_text(text);
            return node(1,
                        style({{"display", "flex"},
                               {"flex-direction", "column"},
                               {"width", "600px"},
                               {"height", "200px"}}),
                        {std::move(container)});
        };
        LayoutEngine moving;
        LayoutResult moving_result;
        std::uint32_t step = 0;
        const auto check_step = [&](const LayoutInput& scene_input) {
            moving.layout_update(moving_result, scene_input, viewport);
            return same_boxes(moving_result, cold(scene_input, viewport), 10000 + step++);
        };
        const auto kids = [&](std::initializer_list<std::pair<std::uint64_t, const char*>> list) {
            std::vector<LayoutInput> out;
            for (const auto& [id, width] : list) {
                out.push_back(box(id, width));
            }
            return out;
        };
        const std::vector<LayoutInput> steps[] = {
            kids({{6, "40px"}, {7, "50px"}, {8, "60px"}}),
            kids({{7, "50px"}, {8, "60px"}, {6, "40px"}}),
            kids({{7, "50px"}, {6, "40px"}}),
            kids({}),
            kids({{6, "40px"}, {7, "50px"}, {8, "60px"}}),
            kids({{8, "60px"}, {7, "50px"}, {6, "40px"}}),
        };
        for (const std::vector<LayoutInput>& children : steps) {
            if (!check_step(page(children, ""))) {
                return 1;
            }
        }
        if (!check_step(page({}, "label")) ||
            !check_step(page(kids({{6, "40px"}, {7, "50px"}, {8, "60px"}}), "")) ||
            !check_step(page(kids({{6, "40px"}, {7, "50px"}, {8, "60px"}}), ""))) {
            return 1;
        }
    }

    // Siblings shift and a percentage padding re-resolves when an unrelated node's width changes,
    // without those nodes' own styles moving; each change has to reach the box walk.
    {
        const auto cell = [](std::uint64_t id, const char* width) {
            return node(id, style({{"width", width}, {"height", "20px"}}));
        };
        LayoutInput padded = node(30,
                                  style({{"display", "flex"},
                                         {"flex-direction", "row"},
                                         {"padding-left", "10%"},
                                         {"padding-top", "5%"},
                                         {"height", "60px"}}),
                                  {cell(31, "30px"), cell(32, "30px")});
        const auto page = [&](const char* first_width, const char* container_width) {
            LayoutInput row = node(10,
                                   style({{"display", "flex"},
                                          {"flex-direction", "row"},
                                          {"width", "500px"},
                                          {"height", "80px"}}),
                                   {cell(11, first_width), cell(12, "70px"), cell(13, "80px")});
            LayoutInput wrap = node(20,
                                    style({{"display", "flex"},
                                           {"flex-direction", "column"},
                                           {"width", container_width}}),
                                    {padded});
            return node(1,
                        style({{"display", "flex"},
                               {"flex-direction", "column"},
                               {"width", "600px"},
                               {"height", "300px"}}),
                        {std::move(row), std::move(wrap)});
        };
        LayoutEngine walking;
        LayoutResult walking_result;
        std::uint32_t step = 0;
        const auto check_page = [&](const LayoutInput& scene_input) {
            walking.layout_update(walking_result, scene_input, viewport);
            return same_boxes(walking_result, cold(scene_input, viewport), 20000 + step++);
        };
        if (!check_page(page("40px", "200px")) || !check_page(page("40px", "200px")) ||
            !check_page(page("40px", "200px")) || !check_page(page("90px", "200px")) ||
            !check_page(page("90px", "120px")) || !check_page(page("40px", "200px")) ||
            !check_page(page("40px", "200px"))) {
            return 1;
        }
    }

    tessera::testing::out() << "retained: " << kFrames << " frames, "
                            << engine.node_stats().live_nodes << " nodes, "
                            << engine.node_stats().node_bytes << " bytes per node\n";
    return 0;
}
