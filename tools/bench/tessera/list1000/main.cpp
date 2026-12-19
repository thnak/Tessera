// SPDX-License-Identifier: MIT
// Tessera twin of tools/bench/qt/list1000: 1000 rows of 40 px (dot plus "Row N" on alternating
// backgrounds) in an 800x600 scroll container advanced a fixed 8 px per frame, wrapping at the end.
// Unlike Qt's ListView the rows are not virtualized: all 1000 exist in the scene, and culling is
// the painter's. The design note records that difference beside the numbers.

#include "../bench_common.hpp"
#include "tessera/foundation/value/typed_value.hpp"

#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace style = tessera::ui::style;

constexpr int kRows = 1000;
constexpr float kRowHeight = 40.0f;
constexpr float kScrollStepPx = 8.0f; // per frame, independent of frame time

struct Scene {
    Scene() {
        root.set_inline_style(style::PropertyId::BackgroundColor, std::string_view("#202124"));
        ui::Node& list_node = root.add_child(std::make_unique<ui::Node>(1));
        list_node.set_element_kind("View");
        list_node.set_class_name("list");
        list = &list_node;
        ui::NodeId next_id = 2;
        for (int i = 0; i < kRows; ++i) {
            ui::Node& row = list_node.add_child(std::make_unique<ui::Node>(next_id++));
            row.set_element_kind("View");
            row.set_class_name(i % 2 == 0 ? "row-a" : "row-b");
            ui::Node& dot = row.add_child(std::make_unique<ui::Node>(next_id++));
            dot.set_element_kind("View");
            dot.set_class_name(i % 3 == 0 ? "dot-g" : "dot-y");
            ui::Node& label = row.add_child(std::make_unique<ui::Node>(next_id++));
            label.set_element_kind("Text");
            ui::PaintData text;
            text.kind = ui::PaintKind::Text;
            text.text = "Row " + std::to_string(i);
            label.set_paint_data(std::move(text));
        }
        ticket.update = [](void*) {};
        ticket.tick = &Scene::tick;
        ticket.context = this;
        scheduler.attach(ticket);
    }
    ~Scene() {
        scheduler.detach(ticket);
    }
    Scene(const Scene&) = delete;
    Scene& operator=(const Scene&) = delete;

    static bool tick(void* context, double) {
        auto* self = static_cast<Scene*>(context);
        self->offset += kScrollStepPx;
        if (self->offset > kRows * kRowHeight - static_cast<float>(tessera_bench::kHeight)) {
            self->offset = 0.0f; // wrap instead of overscrolling
        }
        self->list->set_scroll_offset(0.0f, self->offset);
        return true;
    }

    ui::Node root{900};
    ui::UpdateScheduler scheduler;
    ui::UpdateTicket ticket;
    ui::Node* list = nullptr;
    float offset = 0.0f;
};

constexpr const char* kSheet = R"(
.list { width: 800px; height: 600px; overflow-y: scroll; display: flex; flex-direction: column; }
.row-a, .row-b { display: flex; flex-direction: row; align-items: center; height: 40px;
                 flex-shrink: 0; width: 800px; }
.row-a { background-color: #2b2d31; }
.row-b { background-color: #232427; }
.dot-g, .dot-y { width: 24px; height: 24px; border-radius: 12px; margin-left: 8px;
                 margin-right: 12px; }
.dot-g { background-color: #34a853; }
.dot-y { background-color: #fbbc04; }
Text { font-size: 16px; color: #ffffff; }
)";

} // namespace

int main(int argc, char** argv) {
    const double main_start = tessera::hal::steady_now_seconds();
    const auto options = tessera_bench::parse_options(argc, argv);
    Scene scene;
    return tessera_bench::run("tessera-list1000", options, main_start, scene.root,
                              ui::style::compile_stylesheet(kSheet), scene.scheduler);
}
