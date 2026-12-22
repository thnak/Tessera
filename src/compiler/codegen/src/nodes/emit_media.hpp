// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"
#include "emit_node.hpp"
#include "emit_node_groups.hpp"
#include "plan/media_sites.hpp"

#include <span>
#include <string>
#include <vector>

// `Video` and `AudioPlayer` emission (#1301, docs/design/media-engine/runtime.md section 8): the
// generated base owns one MediaBinding per element. build() names its handlers and sources and
// builds its parts under the element's node, apply_state() writes the props, and the behavior seam
// (hooks/emit_behaviors.cpp) attaches, ticks and detaches it.
namespace tessera::compiler::codegen::internal {

// Header: the binding include, and one member plus one `update_media_N()` per element.
void emit_media_header_include(CppWriter& writer, const std::vector<MediaSite>& sites);
void emit_media_declarations(CppWriter& writer, const std::vector<MediaSite>& sites);

// The definitions of `update_media_N()`.
[[nodiscard]] bool emit_media_sources(CppWriter& writer, const ir::Component& component,
                                      std::span<const ir::RecordType> records,
                                      const std::vector<MediaSite>& sites, std::string& error);

// The calls apply_state() makes. Ungated: the binding compares each value itself, and a controlled
// prop must be offered again after a handler left the state unchanged.
void emit_media_update(CppWriter& writer, const std::vector<MediaSite>& sites);

// The build() half of one node. A no-op for every other kind.
void emit_media_node(NodeEmitContext& context);

} // namespace tessera::compiler::codegen::internal
