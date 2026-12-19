// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <string_view>

// `Canvas` (P18, docs/design/canvas-seam.md section 5): a leaf box whose painting belongs to
// an embedding library, never to a PaintData payload of its own. Codegen therefore emits no
// paint for it - the node is an ordinary styled, evented scene node of element kind `Canvas`,
// and the app's canvas::CanvasHost draws into its paint slot through the NodePaintHook. The
// only prop is `label`, the accessible name (the Path rule): a literal becomes `aria-label`,
// an explicit `aria-label` wins, and anything else is rejected loudly rather than dropped.
namespace tessera::compiler::codegen::internal {

// Emits the `label` prop as the node's accessible name (`aria-label`), the channel the
// accessibility tree resolves a name from. A non-literal label is rejected loudly.
[[nodiscard]] bool emit_canvas_label(CppWriter& writer, const ir::Node& node,
                                     std::string_view variable, std::string& error);

} // namespace tessera::compiler::codegen::internal
