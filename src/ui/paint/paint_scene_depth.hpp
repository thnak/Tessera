// SPDX-License-Identifier: MIT
//
// The paint walk's depth refusal: see paint_scene_depth.cpp.

#pragma once

#include "tessera/ui/scene/node_fwd.hpp"

namespace tessera::ui::paint {

// Throws `std::invalid_argument` when `root`'s cached subtree height is at the scene depth cap
// (a saturated value no legally built scene can have). Called once per `paint_scene`.
void check_scene_depth(const Node& root);

} // namespace tessera::ui::paint
