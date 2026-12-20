// SPDX-License-Identifier: MIT

#include "scene.hpp"

#include <cmath>
#include <cstdlib>
#include <memory>
#include <string_view>

namespace game_loop {

namespace {

namespace ui = tessera::ui;
namespace style = tessera::ui::style;

} // namespace

void build(ui::Node& root, State& state) {
    root.set_inline_style(style::PropertyId::BackgroundColor, std::string_view("#0b1220"));
    auto box = std::make_unique<ui::Node>(2);
    box->set_element_kind("View");
    box->set_class_name("box");
    box->set_inline_style(style::PropertyId::Left, style::ComputedValue::px(state.x));
    box->set_inline_style(style::PropertyId::Top, style::ComputedValue::px(state.y));
    state.box = &root.add_child(std::move(box));
}

void simulate(State& state, float dt) {
    state.x += state.vx * dt;
    state.y += state.vy * dt;
    const float max_x = static_cast<float>(kWidth) - kBox;
    const float max_y = static_cast<float>(kHeight) - kBox;
    if (state.x < 0.0F) {
        state.x = 0.0F;
        state.vx = std::abs(state.vx);
    } else if (state.x > max_x) {
        state.x = max_x;
        state.vx = -std::abs(state.vx);
    }
    if (state.y < 0.0F) {
        state.y = 0.0F;
        state.vy = std::abs(state.vy);
    } else if (state.y > max_y) {
        state.y = max_y;
        state.vy = -std::abs(state.vy);
    }
    // The one write into the scene: inline geometry. `set_inline_style` marks style dirty, so the
    // next host iteration re-cascades, lays out and paints; this function allocates nothing.
    if (state.box != nullptr) {
        state.box->set_inline_style(style::PropertyId::Left, style::ComputedValue::px(state.x));
        state.box->set_inline_style(style::PropertyId::Top, style::ComputedValue::px(state.y));
    }
}

style::CompiledStyleSheet stylesheet() {
    return style::compile_stylesheet(R"(
.box {
  position: absolute;
  width: 36px;
  height: 36px;
  border-radius: 8px;
  background-color: #38bdf8;
}
)");
}

} // namespace game_loop
