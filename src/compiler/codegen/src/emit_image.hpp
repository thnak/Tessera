// SPDX-License-Identifier: MIT

#pragma once

#include "codegen_internal.hpp"

#include <string>
#include <string_view>

// `Image` -> `PaintKind::Image` (docs/specs/jsx-intrinsics-v1/elements-other.md section 1,
// docs/design/resources.md section 2.2). The intrinsic carries a project-relative literal `src`,
// and the embedded-asset name the sink looks up is that project path (the bundle generator keeps
// the path as the asset name). So codegen names the asset directly and emits no new file: the
// existing asset -> decode -> texture chain paints it.
namespace tessera::compiler::codegen::internal {

// (the `src`/`srcSet` resolution is internal to emit_image.cpp; a node with neither is rejected)

// Emits the `PaintData` of one `Image` node:
//
//   tessera::ui::PaintData paint_node_N;
//   paint_node_N.kind = tessera::ui::PaintKind::Image;
//   paint_node_N.image_mut().asset = "<src>";
//   paint_node_N.image_mut().decode_original = true;   // only for decodeSize="original"
//   node_N->set_paint_data(std::move(paint_node_N));
//
// `fit="contain"` (the default) is the content-box draw the sink already performs, so it emits
// nothing; every other `fit` value is rejected here, not silently ignored (`cover`/`fill`/`none`
// need a source-rectangle contract the draw does not carry yet).
//
// `image_load_ordinal` is the node's pre-order ordinal when it has `onLoad`/`onError` (#1358), 0
// otherwise. When set, the emitted block arms the generated tracker's handlers (record the report
// and `schedule_update()`) and points the payload's `load_observer` at it, before `set_paint_data`
// moves the payload into the node.
[[nodiscard]] bool emit_image_paint(CppWriter& writer, const ir::Node& node,
                                    std::string_view variable, std::string& error,
                                    unsigned image_load_ordinal = 0);

// Emits `alt` as the node's accessible name (`aria-label`), the channel the accessibility tree
// resolves a name from (accessibility-v1 section 2). `alt=""` marks the image decorative: the node
// gets `role="presentation"`, which the tree drops with its subtree. An absent `alt` is the schema
// `TESSERA_JSX_IMAGE_ALT` case and is left to the analysis pass; this function only maps a present
// value.
void emit_image_alt(CppWriter& writer, const ir::Node& node, std::string_view variable);

} // namespace tessera::compiler::codegen::internal
