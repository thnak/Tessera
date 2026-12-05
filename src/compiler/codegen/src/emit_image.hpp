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

// Resolves the embedded-asset name of one `Image` node: its literal `src`, normalized as an asset
// name. Returns false with `error` (TESSERA_CODEGEN_UNSUPPORTED) when `src` is missing, not a
// literal, or not a valid asset name (an absolute path, a `..` escape, a backslash, an empty
// segment). A scheme (`https:` and friends) is rejected here in this slice: network sources are
// issue #1300.
[[nodiscard]] bool image_asset_name(const ir::Node& node, std::string& name, std::string& error);

// Emits the `PaintData` of one `Image` node:
//
//   tessera::ui::PaintData paint_node_N;
//   paint_node_N.kind = tessera::ui::PaintKind::Image;
//   paint_node_N.image.asset = "<src>";
//   paint_node_N.image.decode_original = true;   // only for decodeSize="original"
//   node_N->set_paint_data(std::move(paint_node_N));
//
// `fit="contain"` (the default) is the content-box draw the sink already performs, so it emits
// nothing; every other `fit` value is rejected here, not silently ignored (`cover`/`fill`/`none`
// need a source-rectangle contract the draw does not carry yet).
[[nodiscard]] bool emit_image_paint(CppWriter& writer, const ir::Node& node,
                                    std::string_view variable, std::string& error);

// Emits `alt` as the node's accessible name (`aria-label`), the channel the accessibility tree
// resolves a name from (accessibility-v1 section 2). `alt=""` marks the image decorative: the node
// gets `role="presentation"`, which the tree drops with its subtree. An absent `alt` is the schema
// `TESSERA_JSX_IMAGE_ALT` case and is left to the analysis pass; this function only maps a present
// value.
void emit_image_alt(CppWriter& writer, const ir::Node& node, std::string_view variable);

} // namespace tessera::compiler::codegen::internal
