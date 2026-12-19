// SPDX-License-Identifier: MIT
//
// What a keyed list reorder costs the host's layout input (the "sort 3000 rows" probe of
// docs/design/perf-native-gpu). A list whose rows are `display: contents` component wrappers around
// a box is reordered the way a keyed list does it: every wrapper is detached and inserted again,
// which marks each wrapper Layout, Paint and Render without changing anything its layout input is
// made of. The retained input of an unchanged row must be kept (the pass enters a handful of nodes,
// not one per row), and the boxes must equal what a host laying out the final tree from nothing
// produces, also when a row is edited in the same frame.

#include "layout_gate_scene.hpp"
#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using tessera::test::layout_gate::Boxes;
using tessera::test::layout_gate::clone_tree;
using tessera::test::layout_gate::collect_boxes;
using tessera::test::layout_gate::Lcg;
using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
namespace perf = tessera::ui::perf;

constexpr const char* kSheet =
    R"(.list { width: 400px; flex-direction: column; }
.wrap { display: contents; }
.row { width: 200px; height: 20px; flex-shrink: 0; flex-direction: row; }
.row.tall { height: 30px; }
Text { width: 50px; height: 10px; flex-shrink: 0; }
)";

struct NullSink final : tessera::ui::paint::PaintSink {
    void fill_rect(const tessera::rendering::rhi::Rect&,
                   const tessera::rendering::rhi::Color&) override {}
    void fill_rounded_rect(const tessera::rendering::rhi::Rect&,
                           const tessera::rendering::rhi::Color&, float) override {}
    void draw_text(const tessera::ui::paint::TextDraw&) override {}
};

// root > list > N x (wrapper > row > two labels). Ids are unique and stable per row.
struct List {
    std::unique_ptr<Node> root = std::make_unique<Node>(1);
    Node* list = nullptr;
    std::vector<Node*> wrappers; // by row number
    std::vector<Node*> rows;     // by row number

    explicit List(std::size_t count) {
        list = &root->add_child(std::make_unique<Node>(2));
        list->set_element_kind("View");
        list->set_class_name("list");
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint64_t id = 100 + i * 10;
            Node& wrapper = list->add_child(std::make_unique<Node>(id));
            wrapper.set_element_kind("View");
            wrapper.set_class_name("wrap");
            Node& row = wrapper.add_child(std::make_unique<Node>(id + 1));
            row.set_element_kind("View");
            row.set_class_name("row");
            for (std::uint64_t cell = 2; cell <= 3; ++cell) {
                Node& label = row.add_child(std::make_unique<Node>(id + cell));
                label.set_element_kind("Text");
            }
            wrappers.push_back(&wrapper);
            rows.push_back(&row);
        }
    }

    // Detaches every wrapper and inserts them again in `order`, as a keyed list reconcile does.
    void reorder(const std::vector<std::size_t>& order) {
        std::vector<std::unique_ptr<Node>> held;
        for (Node* wrapper : wrappers) {
            held.push_back(list->remove_child(*wrapper));
        }
        for (const std::size_t index : order) {
            list->add_child(std::move(held[index]));
        }
    }
};

bool same(const Boxes& a, const Boxes& b) {
    if (a.size() != b.size()) {
        return false;
    }
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (a[i].first != b[i].first) {
            return false;
        }
        for (std::size_t c = 0; c < 4; ++c) {
            if (std::fabs(a[i].second[c] - b[i].second[c]) > 0.001F) {
                return false;
            }
        }
    }
    return true;
}

tessera::app::HostConfig host_config() {
    tessera::app::HostConfig config;
    config.width = 800.0F;
    config.height = 600.0F;
    return config;
}

Boxes cold_layout(const Node& tree) {
    std::unique_ptr<Node> root = clone_tree(tree);
    tessera::runtime::ManualClock clock;
    tessera::runtime::RuntimeLoop loop(clock);
    tessera::app::AppHost cold(*root, compile_stylesheet(kSheet), loop, host_config());
    (void)cold.begin_frame(0.0);
    Boxes boxes;
    collect_boxes(*root, boxes);
    return boxes;
}

struct Frame {
    std::uint64_t input_nodes = 0;
    Boxes boxes;
};

class Harness {
public:
    explicit Harness(List& scene)
        : scene_(scene),
          loop_(clock_),
          host_(*scene.root, compile_stylesheet(kSheet), loop_, host_config()) {}

    Frame frame() {
        const perf::CounterSnapshot before = perf::snapshot();
        (void)host_.begin_frame(1.0 / 60.0);
        (void)host_.paint(sink_);
        host_.end_frame();
        const perf::CounterSnapshot moved = perf::delta(before, perf::snapshot());
        Frame result;
        result.input_nodes = moved[static_cast<std::size_t>(perf::Counter::LayoutInputNodes)];
        collect_boxes(*scene_.root, result.boxes);
        return result;
    }

private:
    List& scene_;
    tessera::runtime::ManualClock clock_;
    tessera::runtime::RuntimeLoop loop_;
    tessera::app::AppHost host_;
    NullSink sink_;
};

bool expect(bool condition, const char* what, std::uint64_t value) {
    if (!condition) {
        tessera::testing::err() << "layout_retained_reorder: " << what << " (" << value << ")\n";
    }
    return condition;
}

std::vector<std::size_t> reversed(std::size_t count) {
    std::vector<std::size_t> order(count);
    for (std::size_t i = 0; i < count; ++i) {
        order[i] = count - 1 - i;
    }
    return order;
}

std::vector<std::size_t> shuffled(std::size_t count, std::uint64_t seed) {
    std::vector<std::size_t> order(count);
    for (std::size_t i = 0; i < count; ++i) {
        order[i] = i;
    }
    Lcg rng(seed);
    for (std::size_t i = count; i > 1; --i) {
        std::swap(order[i - 1], order[rng.below(static_cast<std::uint32_t>(i))]);
    }
    return order;
}

} // namespace

int main() {
    constexpr std::size_t kRows = 200;
    bool ok = true;

    List scene(kRows);
    Harness harness(scene);
    const Frame first = harness.frame();
    ok &= expect(first.input_nodes >= kRows * 4, "the first layout builds every node",
                 first.input_nodes);

    // The reversal: every wrapper moves, no row changes.
    scene.reorder(reversed(kRows));
    const Frame reversed_frame = harness.frame();
    ok &= expect(reversed_frame.input_nodes <= kRows / 10,
                 "a reorder rebuilds no row's retained input", reversed_frame.input_nodes);
    ok &= expect(same(reversed_frame.boxes, cold_layout(*scene.root)),
                 "the boxes after a reorder equal a layout from scratch", 0);

    // A shuffle, and the boxes still follow the new order (the first row now sits at the top).
    scene.reorder(shuffled(kRows, 7));
    const Frame shuffled_frame = harness.frame();
    ok &= expect(shuffled_frame.input_nodes <= kRows / 10,
                 "a shuffle rebuilds no row's retained input", shuffled_frame.input_nodes);
    ok &= expect(same(shuffled_frame.boxes, cold_layout(*scene.root)),
                 "the boxes after a shuffle equal a layout from scratch", 0);

    // A reorder with an edit inside a moved row: that row alone is rebuilt, and its new height
    // moves every row after it.
    scene.rows[kRows / 2]->set_class_name("row tall");
    scene.reorder(reversed(kRows));
    const Frame edited_frame = harness.frame();
    ok &= expect(edited_frame.input_nodes <= kRows / 10 + 4,
                 "an edit in one moved row rebuilds that row only", edited_frame.input_nodes);
    ok &= expect(same(edited_frame.boxes, cold_layout(*scene.root)),
                 "the boxes after a reorder with an edit equal a layout from scratch", 0);
    const Frame again = harness.frame();
    ok &= expect(same(again.boxes, edited_frame.boxes), "a steady frame keeps the boxes", 0);

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "layout_retained_reorder: ok\n";
    return 0;
}
