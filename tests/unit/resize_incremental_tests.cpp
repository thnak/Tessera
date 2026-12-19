// SPDX-License-Identifier: MIT
//
// A window resize keeps the style tree, the retained layout input and the frame pipeline (the
// live-resize cost fix): it restyles the root node alone instead of rebuilding the selector tree
// and restyling every node on each size message.
//
// The claim is "same pixels, less work", so the test checks both halves:
//   * after every resize of a scene whose boxes depend on the viewport (percentages, flex growth,
//   vh)
//     the boxes and the painted commands equal those of a host that was built at that size and
//     never resized, and AppHost::verify_incremental() finds nothing stale;
//   * the whole-tree work counters stay at zero across the resizes (no selector tree rebuild, no
//     whole-tree layout input rebuild).
// A second scene reads the root's size with `height: inherit`, which a root-only restyle cannot
// serve; the host must notice and fall back to the full restyle, and the boxes must still match.

#include "tessera/app/host.hpp"
#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "tessera/testing/err_stream.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/perf_counters.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/scene_style.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>

namespace {

using tessera::ui::Node;
using tessera::ui::style::compile_stylesheet;
namespace perf = tessera::ui::perf;

// `.c` is the one node whose height reads the viewport; the plain variant has no viewport unit at
// all, so a resize applies no layout style and the retained layout can skip clean subtrees.
constexpr const char* kSheetVh =
    R"(.bar { height: 40px; background-color: #123456; }
.row { display: flex; flex: 1; }
.side { width: 25%; background-color: #abcdef; }
.main { flex: 1; display: flex; flex-direction: column; background-color: #222222; }
.c { height: 10vh; width: 80%; background-color: #445566; }
.c2 { flex: 1; background-color: #665544; border-radius: 8px; }
.inh { height: inherit; background-color: #ff00ff; }
)";

constexpr const char* kSheetPlain =
    R"(.bar { height: 40px; background-color: #123456; }
.row { display: flex; flex: 1; }
.side { width: 25%; background-color: #abcdef; }
.main { flex: 1; display: flex; flex-direction: column; background-color: #222222; }
.c { height: 90px; width: 80%; background-color: #445566; }
.c2 { flex: 1; background-color: #665544; border-radius: 8px; }
.inh { height: inherit; background-color: #ff00ff; }
)";

Node& add(Node& parent, std::uint64_t id, const char* cls) {
    Node& node = parent.add_child(std::make_unique<Node>(id));
    node.set_element_kind("View");
    node.set_class_name(cls);
    return node;
}

std::unique_ptr<Node> make_scene(bool with_inherit) {
    auto root = std::make_unique<Node>(1);
    add(*root, 2, "bar");
    Node& body = add(*root, 3, "row");
    add(body, 4, "side");
    Node& main = add(body, 5, "main");
    add(main, 6, "c");
    add(main, 7, "c2");
    add(*root, 8, "bar");
    if (with_inherit) {
        add(*root, 9, "inh");
    }
    return root;
}

using Boxes = std::vector<std::array<float, 5>>;

void collect(const Node& node, Boxes& out) {
    const auto& b = node.bounds();
    out.push_back({static_cast<float>(node.id()), b.x, b.y, b.width, b.height});
    for (const auto& child : node.children()) {
        collect(*child, out);
    }
}

// Records every command as text, so two frames compare exactly.
struct Recorder final : tessera::ui::paint::PaintSink {
    std::vector<std::string> commands;

    static std::string num(float v) {
        char buffer[32];
        std::snprintf(buffer, sizeof(buffer), "%.2f", static_cast<double>(v));
        return buffer;
    }
    void fill_rect(const tessera::rendering::rhi::Rect& r,
                   const tessera::rendering::rhi::Color& c) override {
        commands.push_back("rect " + num(r.x) + " " + num(r.y) + " " + num(r.width) + " " +
                           num(r.height) + " " + num(c.r) + " " + num(c.g) + " " + num(c.b));
    }
    void fill_rounded_rect(const tessera::rendering::rhi::Rect& r,
                           const tessera::rendering::rhi::Color& c, float radius) override {
        commands.push_back("rrect " + num(r.x) + " " + num(r.y) + " " + num(r.width) + " " +
                           num(r.height) + " " + num(c.r) + " " + num(c.g) + " " + num(c.b) + " " +
                           num(radius));
    }
};

bool run(const char* sheet_text, bool with_inherit, bool expect_no_whole_tree_work) {
    const std::vector<std::array<float, 2>> sizes = {
        {800.0f, 600.0f}, {640.0f, 480.0f},  {1000.0f, 700.0f}, {1000.0f, 500.0f},
        {300.0f, 400.0f}, {1280.0f, 720.0f}, {800.0f, 600.0f},  {799.0f, 599.0f}};

    // Two passes, as layout_gate_tests does: building a second scene bumps the process-wide
    // structure epoch, which the warm host would read as a shape change on its next frame. Pass 1
    // drives the warm host alone; pass 2 builds a cold host per size and compares.
    std::vector<Boxes> warm_boxes;
    std::vector<std::vector<std::string>> warm_commands;
    perf::CounterSnapshot moved{};
    {
        std::unique_ptr<Node> root = make_scene(with_inherit);
        tessera::runtime::ManualClock clock;
        tessera::runtime::RuntimeLoop loop(clock);
        tessera::app::HostConfig config;
        config.width = sizes[0][0];
        config.height = sizes[0][1];
        tessera::app::AppHost host(*root, compile_stylesheet(sheet_text), loop, config);
        Recorder first;
        (void)host.begin_frame(1.0 / 60.0);
        (void)host.paint(first);
        host.end_frame();
        warm_boxes.emplace_back();
        collect(*root, warm_boxes.back());
        warm_commands.push_back(first.commands);

        for (std::size_t i = 1; i < sizes.size(); ++i) {
            const perf::CounterSnapshot before = perf::snapshot();
            host.resize(sizes[i][0], sizes[i][1], 1.0f);
            Recorder warm;
            (void)host.begin_frame(1.0 / 60.0);
            (void)host.paint(warm);
            host.end_frame();
            const perf::CounterSnapshot step = perf::delta(before, perf::snapshot());
            for (std::size_t n = 0; n < perf::kCounterCount; ++n) {
                moved[n] += step[n];
            }
            warm_boxes.emplace_back();
            collect(*root, warm_boxes.back());
            warm_commands.push_back(warm.commands);
        }
        // verify_incremental() rebuilds a selector tree, which is whole-tree work of its own, so it
        // runs once after the counted frames.
        if (const auto stale = host.verify_incremental(); stale.has_value()) {
            tessera::testing::err() << "resize_incremental: verify_incremental: " << *stale << "\n";
            return false;
        }
    }

    for (std::size_t i = 0; i < sizes.size(); ++i) {
        std::unique_ptr<Node> cold_root = make_scene(with_inherit);
        tessera::runtime::ManualClock cold_clock;
        tessera::runtime::RuntimeLoop cold_loop(cold_clock);
        tessera::app::HostConfig cold_config;
        cold_config.width = sizes[i][0];
        cold_config.height = sizes[i][1];
        tessera::app::AppHost cold(*cold_root, compile_stylesheet(sheet_text), cold_loop,
                                   cold_config);
        Recorder cold_sink;
        (void)cold.begin_frame(0.0);
        (void)cold.paint(cold_sink);
        Boxes cold_boxes;
        collect(*cold_root, cold_boxes);

        if (warm_boxes[i].size() != cold_boxes.size()) {
            tessera::testing::err() << "resize_incremental: size " << i << " box count differs\n";
            return false;
        }
        for (std::size_t n = 0; n < cold_boxes.size(); ++n) {
            for (std::size_t c = 0; c < 5; ++c) {
                if (std::fabs(warm_boxes[i][n][c] - cold_boxes[n][c]) > 0.01f) {
                    tessera::testing::err()
                        << "resize_incremental: " << sizes[i][0] << "x" << sizes[i][1] << " node "
                        << warm_boxes[i][n][0] << " component " << c << " is "
                        << warm_boxes[i][n][c] << ", a cold host at that size gives "
                        << cold_boxes[n][c] << "\n";
                    return false;
                }
            }
        }
        if (warm_commands[i] != cold_sink.commands) {
            tessera::testing::err()
                << "resize_incremental: " << sizes[i][0] << "x" << sizes[i][1] << " painted "
                << warm_commands[i].size() << " commands, a cold host paints "
                << cold_sink.commands.size() << " (or they differ)\n";
            return false;
        }
    }

    const auto count = [&moved](perf::Counter counter) {
        return moved[static_cast<std::size_t>(counter)];
    };
    if (expect_no_whole_tree_work) {
        if (count(perf::Counter::StyleTreeRebuild) != 0 ||
            count(perf::Counter::LayoutInputForceAll) != 0) {
            tessera::testing::err()
                << "resize_incremental: resizes rebuilt the style tree ("
                << count(perf::Counter::StyleTreeRebuild) << ") or the whole layout input ("
                << count(perf::Counter::LayoutInputForceAll) << ")\n";
            return false;
        }
        if (count(perf::Counter::StyleNodesResolved) > (sizes.size() - 1) * 3) {
            tessera::testing::err()
                << "resize_incremental: resizes resolved "
                << count(perf::Counter::StyleNodesResolved) << " nodes; the root alone was owed\n";
            return false;
        }
    } else if (count(perf::Counter::StyleTreeRebuild) == 0) {
        tessera::testing::err()
            << "resize_incremental: a height:inherit scene must fall back to the full "
               "restyle, but the tree was never rebuilt\n";
        return false;
    }
    return true;
}

} // namespace

int main() {
    if (!run(kSheetVh, false, true)) {
        return 1;
    }
    if (!run(kSheetPlain, false, true)) {
        return 3;
    }
    if (!run(kSheetVh, true, false)) {
        return 2;
    }
    tessera::testing::out()
        << "resize_incremental: every resize matched a cold host (boxes and paint), and the "
           "plain scene restyled only the root\n";
    return 0;
}
