// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <string>
#include <vector>

// The `Video` and `AudioPlayer` nodes of a component (#1301). Each owns one `MediaBinding` member
// of the generated base, which lives through the behavior seam, so the hooks area asks for them
// too.
namespace tessera::compiler::codegen::internal {

struct MediaSite {
    unsigned ordinal = 0; // pre-order ordinal, matching node_N and the metadata table
    const ir::Node* node = nullptr;
};

[[nodiscard]] bool is_media_node(const ir::Node& node);
// A `Lottie` (#1323): it owns a `LottieBinding` through the same seam as a media node's binding.
[[nodiscard]] bool is_lottie_node(const ir::Node& node);

// The `Video`, `AudioPlayer` and `Lottie` nodes. Walks the node tree in the same pre-order as
// emit_node and the metadata collectors.
[[nodiscard]] std::vector<MediaSite> collect_media_sites(const ir::Node& root);

// The generated member name (`media_3_`) of the binding of one node.
[[nodiscard]] std::string media_member(unsigned ordinal);

} // namespace tessera::compiler::codegen::internal
