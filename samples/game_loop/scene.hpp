// SPDX-License-Identifier: MIT
//
// The fixed-step sample's scene and simulation (issue #1852). The app owns the simulation: it
// advances a bouncing square on a fixed timestep and writes the result into the scene as inline
// `left`/`top`, exactly as game logic writes game state. The host then turns the dirtied scene
// into at most one present per `run_once`, so the app and the UI render stay decoupled.

#pragma once

#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>

namespace game_loop {

inline constexpr std::uint32_t kWidth = 480;
inline constexpr std::uint32_t kHeight = 320;
inline constexpr float kBox = 36.0F;

// The app's game state. `box` is borrowed from the scene the sample owns; the simulation writes
// into it only through inline styles, so layout and paint stay the framework's job.
struct State {
    float x = 24.0F;
    float y = 24.0F;
    float vx = 210.0F;
    float vy = 150.0F;
    tessera::ui::Node* box = nullptr;
};

// Builds the root: a dark background and one absolutely positioned square.
void build(tessera::ui::Node& root, State& state);

// One fixed simulation step: integrate, bounce at the content edges, and publish the position to
// the scene. Only the inline styles are written; no layout or paint work happens here.
void simulate(State& state, float dt);

// The square's class (`position: absolute`, its size, radius and colour). Kept in a stylesheet
// rather than inline so the sample shows the framework's normal styling path.
tessera::ui::style::CompiledStyleSheet stylesheet();

} // namespace game_loop
