// SPDX-License-Identifier: MIT
// Tessera twin of tools/bench/qt/hello: a centered label and one rotating rectangle, the smallest
// scene that keeps presenting frames. The rotation is a 2 s turn driven by the frame dt.

#include "../bench_common.hpp"
#include "tessera/foundation/value/typed_value.hpp"

#include <cmath>
#include <string>
#include <string_view>

namespace {

namespace ui = tessera::ui;
namespace style = tessera::ui::style;

struct Scene {
    Scene() {
        root.set_inline_style(style::PropertyId::BackgroundColor, std::string_view("#202124"));
        root.set_inline_style(style::PropertyId::AlignItems, std::string_view("center"));
        root.set_inline_style(style::PropertyId::JustifyContent, std::string_view("center"));

        auto label_node = std::make_unique<ui::Node>(1);
        ui::Node& label = root.add_child(std::move(label_node));
        label.set_element_kind("Text");
        ui::PaintData text;
        text.kind = ui::PaintKind::Text;
        text.text = "Hello, Tessera";
        label.set_paint_data(std::move(text));

        auto box_node = std::make_unique<ui::Node>(2);
        box_ = &root.add_child(std::move(box_node));
        box_->set_element_kind("View");
        box_->set_class_name("box");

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

    static bool tick(void* context, double dt) {
        auto* self = static_cast<Scene*>(context);
        self->degrees += dt * 180.0; // 360 degrees per 2 s
        if (self->degrees >= 360.0) {
            self->degrees -= 360.0;
        }
        const std::string value = "rotate(" + std::to_string(self->degrees) + "deg)";
        self->box_->set_inline_style(style::PropertyId::Transform, std::string_view(value));
        return true; // always animating: keeps frames coming like the Qt animation
    }

    ui::Node root{900};
    ui::UpdateScheduler scheduler;
    ui::UpdateTicket ticket;
    ui::Node* box_ = nullptr;
    double degrees = 0.0;
};

constexpr const char* kSheet = R"(
Text { font-size: 32px; color: #ffffff; }
.box { position: absolute; left: 40px; top: 40px; width: 120px; height: 120px;
       border-radius: 12px; background-color: #4285f4; }
)";

} // namespace

int main(int argc, char** argv) {
    const double main_start = tessera::hal::steady_now_seconds();
    const auto options = tessera_bench::parse_options(argc, argv);
    Scene scene;
    return tessera_bench::run("tessera-hello", options, main_start, scene.root,
                              ui::style::compile_stylesheet(kSheet), scene.scheduler);
}
