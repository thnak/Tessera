// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/layout/layout_settle.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

namespace tessera::ui::style {
class CompiledStyleSheet;
class SceneStyleTree;
} // namespace tessera::ui::style

namespace tessera::ui::layout {

// The two calls that couple the layout settle loop to the cascade. The loop itself
// (`tessera_layout`) never links the stylesheet: it takes a `ContainerSheet` and hands out a
// `ContainerBinding`, and these functions fill the one and install the other from a
// `CompiledStyleSheet` and the `SceneStyleTree` of the style pass.

// Points `tree`'s `@container` resolution at `settle`'s published layout. Call it on every style
// tree, before the style pass. A no-op while the gate is closed, so a sheet without `@container`
// never pays for it.
void install_container_source(LayoutSettle& settle, style::SceneStyleTree& tree);

// `LayoutSettle::register_containers` over `sheet`, then re-installs the source on `tree` (or
// clears it when the gate is closed). Call it after every style pass.
void register_containers(LayoutSettle& settle, const Node& root, style::SceneStyleTree& tree,
                         const style::CompiledStyleSheet& sheet, bool tree_rebuilt);

} // namespace tessera::ui::layout
